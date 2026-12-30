/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_server.h"

#include "intro/intro_server_discovery.h"
#include "intro/intro_username.h"
#include "intro/intro_widget.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "storage/storage_account.h"
#include "base/random.h"
#include "core/application.h"
#include "boxes/abstract_box.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "styles/style_intro.h"

#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QAccessible>
#include <QtGui/QColor>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QHostInfo>
#include <QtNetwork/QSslError>
#include <QtWidgets/QTextEdit>

#include <algorithm>
#include <optional>
#include <utility>

namespace Intro {
namespace details {
namespace {

constexpr auto kDiscoveryTimeout = 10 * 1000;
constexpr auto kMaxDiscoveryBody = 16 * 1024;
constexpr auto kMaxDiscoveryHeaders = 16 * 1024;

void ConfigureAddressField(not_null<Ui::InputField*> field) {
	field->setSubmitSettings(Ui::InputField::SubmitSettings::None);
	field->setMarkdownReplacesEnabled(false);
	field->setInstantReplacesEnabled(rpl::single(false));
	field->rawTextEdit()->setAcceptRichText(false);
	field->rawTextEdit()->setInputMethodHints(
		Qt::ImhNoPredictiveText
		| Qt::ImhNoAutoUppercase);
	field->rawTextEdit()->setTabChangesFocus(true);
}

[[nodiscard]] QString CustomServerEndpoint(const MTP::CustomServer &server) {
	const auto host = QString::fromStdString(server.hostname.empty()
		? server.ip
		: server.hostname);
	const auto formattedHost = server.hostname.empty() && server.ipv6
		? (u"["_q + host + u"]"_q)
		: host;
	return formattedHost + u":"_q + QString::number(server.port);
}

rpl::producer<QString> LinkedServerTitle(const Data &data) {
	Expects(data.linkedServer().has_value());
	const auto &linked = *data.linkedServer();
	return linked.sameServerInvite()
			   ? tr::lng_intro_server_same_server_invite_title(
					 lt_server, rpl::single(linked.displayHost()))
			   : tr::lng_intro_server_linked_title(
					 lt_server, rpl::single(linked.displayHost()));
}

rpl::producer<QString> LinkedServerDescription(const Data &data) {
	Expects(data.linkedServer().has_value());
	const auto &linked = *data.linkedServer();
	return linked.sameServerInvite()
			   ? tr::lng_intro_server_same_server_invite_desc(
					 lt_server, rpl::single(linked.displayHost()))
			   : tr::lng_intro_server_linked_desc(
					 lt_server, rpl::single(linked.displayHost()));
}

[[nodiscard]] bool DiscoveryHeadersWithinBound(
		QNetworkReply *reply) {
	auto size = 0;
	for (const auto &header : reply->rawHeaderPairs()) {
		size += header.first.size() + header.second.size() + 4;
		if (size > kMaxDiscoveryHeaders) {
			return false;
		}
	}
	return true;
}

} // namespace

ServerWidget::ServerWidget(
		QWidget *parent,
		not_null<Main::Account*> account,
		not_null<Data*> data)
: Step(parent, account, data)
, _scroll(this)
, _localDiscovery(new ServerWidgetDiscovery(this))
, _deadline(new QTimer(this))
, _readOnly(readOnly()) {
	_deadline->setSingleShot(true);
	connect(_deadline, &QTimer::timeout, this, [=] {
		discoveryTimeout();
	});

	const auto linkedServer = getData()->hasLinkedServer();
	setTitleText(linkedServer ? LinkedServerTitle(*getData())
				 : _readOnly  ? tr::lng_intro_server_saved_title()
							  : tr::lng_intro_server_title());
	setDescriptionText(linkedServer ? LinkedServerDescription(*getData())
					   : _readOnly	? tr::lng_intro_server_saved_desc()
									: tr::lng_intro_server_desc());

	_content = _scroll->setOwnedWidget(
		object_ptr<Ui::VerticalLayout>(_scroll));
	setupSelection();
	setupBound();
	if (!_readOnly) {
		_savedAddressLabel->hide();
		_savedAddress->hide();
		_savedStatus->hide();
		_savedContinue->hide();
		_addAccount->hide();
	} else {
		_addressLabel->hide();
		_address->hide();
		_status->hide();
		_continue->hide();
	}
	descriptionGeometryValue() | rpl::on_next([=](QRect) {
		if (_content) {
			layoutContent();
		}
	}, lifetime());
	layoutContent();

	holdContinueForServerCleanup();
	account->local().staleServerMarkerStuckValue()
		| rpl::filter([](bool stuck) { return stuck; })
		| rpl::on_next([=] { showStaleMarkerFailure(); }, lifetime());
}

bool ServerWidget::hasBack() const { return !getData()->hasLinkedServer(); }

bool ServerWidget::readOnly() const {
	return ServerStepIsReadOnly(serverStepState());
}

ServerStepMode ServerWidget::serverStepState() const {
	const auto &options = account().mtp().dcOptions();
	if (options.blocked()) {
		return ServerStepMode::Blocked;
	}
	if (account().local().serverReenrollmentPending()
		|| account().local().serverReenrollmentCleanupInProgress()) {
		return ServerStepMode::ReenrollmentPending;
	}
	const auto hasCustomServer = options.hasCustomServer();
	if (account().sessionExists()) {
		return hasCustomServer ? ServerStepMode::AuthorizedCustomServer
							   : ServerStepMode::AuthorizedSession;
	}
	if (account().mtp().hasBrowserOnlyServerRefusal()) {
		return hasCustomServer ? ServerStepMode::BrowserOnlyRefusedCustomServer
							   : ServerStepMode::BrowserOnlyRefused;
	}
	return hasCustomServer ? ServerStepMode::SavedCustomServer
						   : ServerStepMode::Selection;
}

void ServerWidget::refreshMode() {
	const auto state = serverStepState();
	const auto shouldBeReadOnly = ServerStepIsReadOnly(state);
	if (_readOnly != shouldBeReadOnly) {
		if (shouldBeReadOnly) {
			switchToBound();
		} else {
			switchToSelection();
		}
	}
	if (!_readOnly && ServerStepWasBrowserOnlyRefused(state)) {
		account().mtp().stopForServerEnrollment();
	}
}

void ServerWidget::setupSelection() {
	_addressLabel = Ui::CreateChild<Ui::FlatLabel>(
		_content,
		tr::lng_intro_server_address_label(),
		st::introDescription);
	_address = Ui::CreateChild<Ui::InputField>(
		_content,
		st::introCountry,
		Ui::InputField::Mode::SingleLine,
		tr::lng_intro_server_address_ph());
	_status = Ui::CreateChild<Ui::FlatLabel>(
		_content,
		QString(),
		st::introError);
	_continue = Ui::CreateChild<Ui::RoundButton>(
		_content,
		tr::lng_intro_server_continue(),
		st::introNextButton);

	_address->setAccessibleName(
		tr::lng_intro_server_address_label(tr::now));
	_address->setAccessibleDescription(
		tr::lng_intro_server_address_ph(tr::now));
	ConfigureAddressField(_address);
	_address->changes() | rpl::on_next([=] {
		selectionChanged();
	}, _address->lifetime());
	_address->submits() | rpl::on_next([=](Qt::KeyboardModifiers) {
		submitSelection();
	}, _address->lifetime());
	_continue->setClickedCallback([=] {
		submitSelection();
	});
	_status->setTextColorOverride(st::boxTextFgError->c);

	_content->add(
		object_ptr<Ui::FlatLabel>::fromRaw(_addressLabel),
		st::introServerAddressLabelMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::InputField>::fromRaw(_address),
		st::introServerAddressFieldMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::FlatLabel>::fromRaw(_status),
		st::introServerAddressStatusMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::RoundButton>::fromRaw(_continue),
		st::introServerAddressButtonMargins,
		style::al_justify);
	_status->hide();
	QWidget::setTabOrder(_address, _continue);

	auto selection = getData()->serverSelection;
	if (selection.isEmpty()) {
		const auto custom = account().mtp().dcOptions().customServer();
		if (!custom.empty()) {
			selection = custom.serverSelection.empty()
							? CustomServerEndpoint(custom)
							: QString::fromStdString(custom.serverSelection);
			getData()->serverSelection = selection;
		}
	}
	if (!selection.isEmpty()) {
		_suppressChanges = true;
		_address->setText(selection);
		_suppressChanges = false;
	}
	if (getData()->hasLinkedServer()) {
		_address->rawTextEdit()->setReadOnly(true);
		_address->setAccessibleDescription(
			getData()->linkedServer()->sameServerInvite()
				? tr::lng_intro_server_same_server_invite_desc(
					  tr::now, lt_server,
					  getData()->linkedServer()->displayHost())
				: tr::lng_intro_server_linked_desc(
					  tr::now, lt_server,
					  getData()->linkedServer()->displayHost()));
	}
}

void ServerWidget::setupBound() {
	const auto blocked = account().mtp().dcOptions().blocked();
	const auto authorized = account().sessionExists();
	const auto reenrollmentPending
		= account().local().serverReenrollmentPending()
		  || account().local().serverReenrollmentCleanupInProgress();
	const auto linkedServer = getData()->hasLinkedServer();
	const auto custom = account().mtp().dcOptions().customServer();
	const auto endpoint = custom.serverSelection.empty()
		? (custom.empty() ? QString() : CustomServerEndpoint(custom))
		: QString::fromStdString(custom.serverSelection);
	_savedAddressLabel = Ui::CreateChild<Ui::FlatLabel>(
		_content,
		tr::lng_intro_server_address_label(),
		st::introDescription);
	_savedAddress = Ui::CreateChild<Ui::FlatLabel>(
		_content,
		endpoint,
		st::introDescription);
	_savedStatus = Ui::CreateChild<Ui::FlatLabel>(
		_content,
		QString(),
		st::introError);
	_savedContinue = Ui::CreateChild<Ui::RoundButton>(
		_content,
		tr::lng_intro_server_continue(),
		st::introNextButton);
	_addAccount = Ui::CreateChild<Ui::LinkButton>(
		_content,
		tr::lng_intro_server_add_account(tr::now));

	_savedAddress->setSelectable(true);
	_savedAddress->setLayoutDirection(Qt::LeftToRight);
	_savedAddress->setBreakEverywhere(true);
	_savedAddress->setFocusPolicy(Qt::TabFocus);
	_savedAddress->setContextCopyText(
		tr::lng_context_copy_selected(tr::now));
	_savedAddress->setAccessibleName(
		tr::lng_intro_server_address_label(tr::now));
	_savedStatus->setTextColorOverride(st::boxTextFgError->c);
	_savedContinue->setClickedCallback([=] {
		submit();
	});
	_addAccount->setClickedCallback([=] {
		Core::App().domain().addActivated(account().mtp().environment());
	});

	_content->add(
		object_ptr<Ui::FlatLabel>::fromRaw(_savedAddressLabel),
		st::introServerSavedAddressLabelMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::FlatLabel>::fromRaw(_savedAddress),
		st::introServerSavedAddressMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::FlatLabel>::fromRaw(_savedStatus),
		st::introServerSavedStatusMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::RoundButton>::fromRaw(_savedContinue),
		st::introServerSavedContinueMargins,
		style::al_justify);
	_content->add(
		object_ptr<Ui::LinkButton>::fromRaw(_addAccount),
		st::introServerAddAccountMargins,
		style::al_left);
	_savedStatus->hide();

	if (blocked) {
		_savedStatus->setText(
			tr::lng_intro_server_saved_settings_unreadable(tr::now));
		_savedStatus->show();
		_savedContinue->setDisabled(true);
		_savedAddressLabel->hide();
		_savedAddress->hide();
		_savedContinue->hide();
	} else if (authorized) {
		_savedContinue->hide();
	} else if (reenrollmentPending) {
		_savedContinue->setDisabled(true);
	}
	if (linkedServer) {
		_addAccount->hide();
	}
	if (!endpoint.isEmpty() && !linkedServer) {
		QWidget::setTabOrder(_savedAddress, (!blocked && !authorized)
			? static_cast<QWidget*>(_savedContinue)
			: static_cast<QWidget*>(_addAccount));
	}
	if (!blocked && !authorized && !linkedServer) {
		QWidget::setTabOrder(_savedContinue, _addAccount);
	}
}

void ServerWidget::switchToBound() {
	_readOnly = true;
	const auto linkedServer = getData()->hasLinkedServer();
	setTitleText(linkedServer ? LinkedServerTitle(*getData())
							  : tr::lng_intro_server_saved_title());
	setDescriptionText(linkedServer ? LinkedServerDescription(*getData())
									: tr::lng_intro_server_saved_desc());
	_addressLabel->hide();
	_address->hide();
	_status->hide();
	_continue->hide();
	_savedAddressLabel->show();
	_savedAddress->show();
	_savedContinue->show();
	if (linkedServer) {
		_addAccount->hide();
	} else {
		_addAccount->show();
	}
	const auto custom = account().mtp().dcOptions().customServer();
	_savedAddress->setText(custom.serverSelection.empty()
		? CustomServerEndpoint(custom)
		: QString::fromStdString(custom.serverSelection));
	if (account().mtp().dcOptions().blocked()) {
		_savedStatus->setText(
			tr::lng_intro_server_saved_settings_unreadable(tr::now));
		_savedStatus->show();
		_savedContinue->setDisabled(true);
	} else if (account().local().serverReenrollmentPending()
			   || account().local().serverReenrollmentCleanupInProgress()) {
		_savedContinue->setDisabled(true);
	}
	layoutContent();
}

void ServerWidget::switchToSelection() {
	_readOnly = false;
	const auto linkedServer = getData()->hasLinkedServer();
	setTitleText(linkedServer ? LinkedServerTitle(*getData())
							  : tr::lng_intro_server_title());
	setDescriptionText(linkedServer ? LinkedServerDescription(*getData())
									: tr::lng_intro_server_desc());
	_addressLabel->show();
	_address->show();
	_address->rawTextEdit()->setReadOnly(linkedServer);
	_address->hideError();
	_address->setAccessibleDescription(
		tr::lng_intro_server_address_ph(tr::now));
	_status->hide();
	_continue->show();
	_continue->setDisabled(false);
	_continue->setText(tr::lng_intro_server_continue());
	_savedAddressLabel->hide();
	_savedAddress->hide();
	_savedStatus->hide();
	_savedContinue->hide();
	_addAccount->hide();
	clearStatus();
	layoutContent();
}

void ServerWidget::holdContinueForServerCleanup() {
	if (!account().local().staleServerRecordsPending()) {
		return;
	}
	_continue->setDisabled(true);
	_savedContinue->setDisabled(true);
	account().local().staleServerRecordsPendingValue()
		| rpl::filter([](bool pending) { return !pending; }) | rpl::take(1)
		| rpl::on_next(
			[=] {
				_continue->setDisabled(false);
				_savedContinue->setDisabled(
					!CanResumeSavedServer(serverStepState()));
			},
			lifetime());
}

// The linked intro has no way back, so it has to say how to recover.
void ServerWidget::showStaleMarkerFailure() {
	cancelDiscovery();
	refreshMode();
	if (account().mtp().dcOptions().customServer().empty()) {
		_savedAddressLabel->hide();
		_savedAddress->hide();
	}
	const auto text = tr::lng_intro_server_stale_marker(tr::now);
	_savedStatus->setText(text);
	_savedStatus->show();
	setAccessibleDescription(text);
	announceStatus();
	layoutContent();
}

int ServerWidget::nextButtonTop() const {
	return contentTop() + st::introServerNextTop;
}

void ServerWidget::setInnerFocus() {
	refreshMode();
	if (_readOnly) {
		if (account().mtp().dcOptions().blocked()
			|| account().sessionExists()) {
			_addAccount->setFocus(Qt::OtherFocusReason);
		} else {
			_savedContinue->setFocus(Qt::OtherFocusReason);
		}
	} else {
		_address->setFocusFast();
	}
}

void ServerWidget::activate() {
	Step::activate();
	_scroll->show();
	setInnerFocus();
}

void ServerWidget::submit() {
	const auto wasReadOnly = _readOnly;
	refreshMode();
	if (_readOnly != wasReadOnly) {
		return;
	}
	if (!_readOnly) {
		submitSelection();
		return;
	}
	const auto state = serverStepState();
	const auto show = [=] { showError(tr::lng_intro_server_browser_only()); };
	const auto next = [=] {
		const auto current = serverStepState();
		if (!CanResumeSavedServer(current)) {
			LOG(("Intro Error: cannot resume saved server after server step "
				 "changed from mode %1 to %2.")
					.arg(int(state))
					.arg(int(current)));
			return;
		}
		// A freshly restarted account is intentionally paused until its
		// stored binding is selected again. The binding was durably
		// committed before this point, so resuming cannot send an unbound
		// request.
		account().mtp().resume();
		getData()->serverEndpoint
			= CustomServerEndpoint(account().mtp().dcOptions().customServer());
		goNext<UsernameWidget>();
	};
	SubmitAfterServerCleanup(account().local(),
							 [&] { SubmitSavedServer(state, show, next); });
}

void ServerWidget::cancelled() {
	if (_connecting) {
		cancelDiscovery();
	}
	if (_readOnly) {
		return;
	}
	account().mtp().stopForServerEnrollment();
	getData()->phone.clear();
	getData()->phoneHash.clear();
	getData()->pwdState = {};
	getData()->usernameCode.drop();
	getData()->signupName.clear();
	getData()->usernameError.clear();
	getData()->signupNameError.clear();
	getData()->email.clear();
	getData()->emailPatternSetup.clear();
	getData()->emailPatternLogin.clear();
	getData()->emailStatus = EmailStatus::None;
	getData()->termsLock = Window::TermsLock();
}

void ServerWidget::resizeEvent(QResizeEvent *e) {
	Step::resizeEvent(e);
	layoutContent();
}

void ServerWidget::layoutContent() {
	const auto scrollWidth = std::min(st::introStepWidth, width());
	const auto scrollLeft = (width() - scrollWidth) / 2;
	const auto scrollTop = std::max(
		st::introServerScrollTop,
		descriptionBottom() - contentTop() + st::introServerScrollGap);
	const auto scrollHeight = std::max(
		0,
		height() - contentTop() - scrollTop - st::introServerScrollBottom);
	_scroll->setGeometry(
		scrollLeft,
		contentTop() + scrollTop,
		scrollWidth,
		scrollHeight);
	_content->resizeToWidth(scrollWidth);
}

QWidget *ServerWidget::firstTabWidget() const {
	if (_readOnly && account().mtp().dcOptions().blocked()) {
		return _addAccount;
	}
	return _readOnly
		? static_cast<QWidget*>(_savedAddress)
		: static_cast<QWidget*>(_address);
}

QWidget *ServerWidget::lastTabWidget() const {
	return _readOnly ? (getData()->hasLinkedServer()
							? static_cast<QWidget *>(_savedContinue)
							: static_cast<QWidget *>(_addAccount))
					 : static_cast<QWidget *>(_continue);
}

QWidget *ServerWidget::nextButtonFocusWidget() const {
	if (!_readOnly) {
		return _continue;
	} else if (account().mtp().dcOptions().blocked()
		|| account().sessionExists()) {
		return _addAccount;
	} else {
		return _savedContinue;
	}
}

rpl::producer<QString> ServerWidget::nextButtonText() const {
	return rpl::single(QString());
}

void ServerWidget::selectionChanged() {
	if (_suppressChanges || !_address || _connecting
		|| getData()->hasLinkedServer()) {
		return;
	}
	getData()->serverSelection = _address->getLastText();
	_address->hideError();
	clearStatus();
	_continue->setText(tr::lng_intro_server_continue());
}

QString ServerWidget::selectionError(MTP::ServerSelectionStatus status) const {
	switch (status) {
	case MTP::ServerSelectionStatus::Valid:
		return {};
	case MTP::ServerSelectionStatus::Empty:
		return tr::lng_intro_server_address_empty(tr::now);
	case MTP::ServerSelectionStatus::NoPort:
		return tr::lng_intro_server_address_no_port(tr::now);
	case MTP::ServerSelectionStatus::BadPort:
		return tr::lng_intro_server_address_bad_port(tr::now);
	case MTP::ServerSelectionStatus::EmptyHost:
		return tr::lng_intro_server_address_empty_host(tr::now);
	case MTP::ServerSelectionStatus::BadHost:
		return tr::lng_intro_server_address_invalid(tr::now);
	case MTP::ServerSelectionStatus::HostTooLong:
		return tr::lng_intro_server_address_too_long(tr::now);
	case MTP::ServerSelectionStatus::UnbracketedIPv6:
		return tr::lng_intro_server_address_ipv6(tr::now);
	case MTP::ServerSelectionStatus::InvalidSpecialAddress:
		return tr::lng_intro_server_address_invalid(tr::now);
	case MTP::ServerSelectionStatus::PublicIpLiteral:
		return tr::lng_intro_server_use_domain(tr::now);
	}
	Unexpected("Unhandled server selection status.");
}

void ServerWidget::submitSelection() {
	if (account().local().staleServerRecordsPending()) {
		return;
	}
	if (serverStepState() == ServerStepMode::ReenrollmentPending) {
		refreshMode();
		return;
	}
	if (_readOnly || _connecting || !_address) {
		return;
	}
	const auto selection = getData()->linkedServer()
							   ? getData()->linkedServer()->selection()
							   : _address->getLastText();
	if (!SubmitServerSelection(
			selection,
			[=](MTP::ServerSelectionStatus status) {
				_address->showError();
				showStatus(selectionError(status), true);
				_address->setFocusFast();
			},
			[=](const MTP::ServerSelectionCheck &checked) {
				auto acquisition = _localDiscovery->acquireAttempt();
				if (!acquisition.token) {
					const auto error
						= tr::lng_intro_server_connect_failed(tr::now);
					_address->showError();
					_address->rawTextEdit()->setReadOnly(
						getData()->hasLinkedServer()
						|| !acquisition.fieldEditable);
					_continue->setDisabled(!acquisition.retryable);
					if (acquisition.retryable) {
						_continue->setText(tr::lng_intro_server_try_again());
					}
					_address->setAccessibleDescription(error);
					showStatus(error, true);
					_address->setFocusFast();
					_scroll->scrollToWidget(_continue);
					return;
				}
				_selection = checked;
				getData()->serverSelection = _selection.normalizedSelection;
				_discoveryAttempt = std::move(acquisition.token);
				_connecting = true;
				++_attempt;
				_address->rawTextEdit()->setReadOnly(true);
				_continue->setDisabled(true);
				_continue->setText(tr::lng_intro_server_connecting());
				_address->setAccessibleDescription(
					tr::lng_intro_server_connecting(tr::now));
				showStatus(tr::lng_intro_server_connecting(tr::now), false);
				_deadline->start(kDiscoveryTimeout);
				const auto started = _discoveryFlow.start(
					_selection,
					{
						.publicHttps = [=] { beginPublicDiscovery(); },
						.localDirect = [=] { beginLocalDiscovery(); },
						.failed =
							[=](bool connectionFailure) {
								resetAfterDiscoveryFailure(connectionFailure);
							},
					});
				if (!started) {
					return;
				}
			})) {
		return;
	}
}

void ServerWidget::beginPublicDiscovery() {
	if (!_network) {
		_network = new QNetworkAccessManager(this);
		_network->setProxy(QNetworkProxy::NoProxy);
	}
	_publicResponse.clear();
	const auto url = QUrl(MTP::PublicDiscoveryUrl(_selection));
	QNetworkRequest request(url);
	MTP::ConfigurePublicDiscoveryRequest(request);
	_reply = _network->get(request);
	const auto reply = _reply;
	reply->setReadBufferSize(kMaxDiscoveryBody);
	connect(reply, &QNetworkReply::readyRead, this, [=] {
		if (!_connecting || _reply != reply) {
			return;
		}
		if (!DiscoveryHeadersWithinBound(reply)) {
			LOG(("Server discovery response headers are too large."));
			discoveryFailed(false);
			return;
		}
		const auto contentLength = reply->header(
			QNetworkRequest::ContentLengthHeader).toLongLong();
		if (contentLength > kMaxDiscoveryBody) {
			LOG(("Server discovery response is too large."));
			discoveryFailed(false);
			return;
		}
		_publicResponse += reply->readAll();
		if (_publicResponse.size() > kMaxDiscoveryBody) {
			LOG(("Server discovery response is too large."));
			discoveryFailed(false);
		}
	});
	connect(reply, &QNetworkReply::sslErrors, this, [=](const auto &errors) {
		if (_connecting && _reply == reply) {
			for (const auto &error : errors) {
				LOG(("Server discovery TLS error: %1")
						.arg(error.errorString()));
			}
			discoveryFailed(false);
		}
	});
	connect(reply, &QNetworkReply::redirected, this, [=](const QUrl &) {
		if (_connecting && _reply == reply) {
			LOG(("Server discovery was redirected."));
			discoveryFailed(false);
		}
	});
	connect(reply, &QNetworkReply::finished, this, [=] {
		if (!_connecting || _reply != reply) {
			return;
		}
		if (reply->error() != QNetworkReply::NoError) {
			LOG(("Server discovery request failed: %1")
					.arg(reply->errorString()));
			discoveryFailed(true);
			return;
		}
		if (!DiscoveryHeadersWithinBound(reply)) {
			LOG(("Server discovery response headers are too large."));
			discoveryFailed(false);
			return;
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto contentType = reply->header(
			QNetworkRequest::ContentTypeHeader).toString()
			.section(QChar::fromLatin1(';'), 0, 0)
			.trimmed();
		_publicResponse += reply->readAll();
		if (status != 200
			|| contentType.compare(
				u"application/json"_q,
				Qt::CaseInsensitive) != 0
			|| !reply->rawHeader("Content-Encoding").isEmpty()
			|| _publicResponse.size() > kMaxDiscoveryBody) {
			LOG(("Server discovery rejected: status %1, type %2, encoding %3, "
				 "size %4.")
					.arg(status)
					.arg(contentType)
					.arg(QString::fromLatin1(
						reply->rawHeader("Content-Encoding")))
					.arg(_publicResponse.size()));
			discoveryFailed(false);
			return;
		}
		discoveryFinished(MTP::ParsePublicDiscoveryResponse(
			_selection,
			_publicResponse));
	});
}

void ServerWidget::beginLocalDiscovery() {
	_localNonce.resize(32);
	base::RandomFill(_localNonce.data(), _localNonce.size());
	const auto address = QHostAddress(_selection.host);
	if (!address.isNull()) {
		startLocalDiscovery({ address });
		return;
	}
	const auto attempt = _attempt;
	_hostLookupId = QHostInfo::lookupHost(
		_selection.host,
		this,
		[=](const QHostInfo &info) {
			if (!_connecting || _attempt != attempt) {
				return;
			}
			_hostLookupId = -1;
			if (info.error() != QHostInfo::NoError) {
				discoveryFailed(true);
				return;
			}
			if (info.addresses().isEmpty()) {
				discoveryFailed(true);
				return;
			}
			_deadline->start(kDiscoveryTimeout);
			startLocalDiscovery(info.addresses());
		});
	if (_hostLookupId < 0) {
		discoveryFailed(true);
	}
}

void ServerWidget::startLocalDiscovery(
		const QList<QHostAddress> &addresses) {
	_localDiscovery->start(
		_selection,
		_localNonce,
		addresses,
		{
			.finished = [=](MTP::ServerDiscoveryResult result) {
				if (_connecting) {
					discoveryFinished(std::move(result));
				}
			},
			.failed = [=](bool connectionFailure) {
				if (_connecting) {
					discoveryFailed(connectionFailure);
				}
			},
			.candidateStarted = [=] {
				if (_connecting) {
					_deadline->start(kDiscoveryTimeout);
				}
			},
		});
}

void ServerWidget::discoveryTimeout() {
	if (!_connecting) {
		return;
	}
	if (_selection.policy == MTP::ServerDiscoveryPolicy::LocalDirect
		&& _localDiscovery->running()) {
		const auto advanced = _localDiscovery->timeout();
		if (!advanced && _connecting) {
			discoveryFailed(true);
		}
		return;
	}
	discoveryFailed(true);
}

void ServerWidget::discoveryFinished(MTP::ServerDiscoveryResult result) {
	if (!_connecting) {
		return;
	}
	const auto status = result.status;
	HandleServerDiscoveryResult(
		_discoveryFlow, std::move(result),
		[=](ServerDiscoveryFailurePresentation presentation) {
			resetAfterDiscoveryFailure(std::move(presentation));
		},
		[=] {
			LOG(("Server discovery response invalid: status %1.")
					.arg(int(status)));
			discoveryFailed(false);
		},
		[=](MTP::ServerDiscoveryResult result) {
			if (_reply) {
				const auto reply = _reply;
				_reply = nullptr;
				reply->deleteLater();
			}
			if (result.policy == MTP::ServerDiscoveryPolicy::PublicHttps) {
				resolvePublicEndpoint(std::move(result));
			} else {
				_deadline->stop();
				commitBinding(std::move(result));
			}
		});
}

void ServerWidget::resolvePublicEndpoint(
		MTP::ServerDiscoveryResult result) {
	const auto endpoint = MTP::CheckServerSelection(result.endpoint);
	if (!MTP::IsPublicMtprotoDiscoveryEndpoint(endpoint, _selection)) {
		if (result.webSocketOnly) {
			resolvePublicWebSocketEndpoint(std::move(result));
		} else {
			LOG(("Server discovery endpoint is not public."));
			discoveryFailed(false);
		}
		return;
	}
	auto address = QHostAddress();
	if (address.setAddress(endpoint.host)) {
		if (address.protocol() != QAbstractSocket::IPv4Protocol
			&& address.protocol() != QAbstractSocket::IPv6Protocol) {
			discoveryFailed(false);
			return;
		}
		if (!MTP::IsPublicDiscoveryAddress(_selection, address)) {
			discoveryFailed(false);
			return;
		}
		result.resolvedAddress = address.toString();
		commitBinding(std::move(result));
		return;
	}

	_deadline->start(kDiscoveryTimeout);
	const auto attempt = _attempt;
	_hostLookupId = QHostInfo::lookupHost(
		endpoint.host,
		this,
		[=](const QHostInfo &info) {
			if (!_connecting || _attempt != attempt) {
				return;
			}
			_hostLookupId = -1;
			publicEndpointResolved(result, info);
		});
	if (_hostLookupId < 0) {
		if (result.webSocketOnly) {
			resolvePublicWebSocketEndpoint(std::move(result));
		} else {
			discoveryFailed(true);
		}
	}
}

void ServerWidget::publicEndpointResolved(
		MTP::ServerDiscoveryResult result,
		const QHostInfo &info) {
	if (!_connecting) {
		return;
	}
	if (info.error() != QHostInfo::NoError) {
		if (Intro::details::ResolvePublicDiscoveryAddresses(
				_selection, result,
				Intro::details::PublicDiscoveryAddressRole::Mtproto, {})
			== Intro::details::PublicDiscoveryAddressResolution::
				NeedsWebSocket) {
			resolvePublicWebSocketEndpoint(std::move(result));
		} else {
			discoveryFailed(true);
		}
		return;
	}
	const auto resolution = Intro::details::ResolvePublicDiscoveryAddresses(
		_selection, result, Intro::details::PublicDiscoveryAddressRole::Mtproto,
		info.addresses());
	if (resolution
		== Intro::details::PublicDiscoveryAddressResolution::Resolved) {
		commitBinding(std::move(result));
		return;
	}
	if (resolution
		== Intro::details::PublicDiscoveryAddressResolution::NeedsWebSocket) {
		resolvePublicWebSocketEndpoint(std::move(result));
		return;
	}
	LOG(("Server discovery found no public address for the endpoint."));
	discoveryFailed(false);
}

void ServerWidget::resolvePublicWebSocketEndpoint(
	MTP::ServerDiscoveryResult result) {
	if (!_connecting) {
		return;
	}
	const auto normalized = MTP::NormalizePublicWebSocketEndpoint(
		result.webSocketEndpoint, _selection);
	if (!result.webSocketOnly
		|| result.policy != MTP::ServerDiscoveryPolicy::PublicHttps
		|| !normalized || *normalized != result.webSocketEndpoint) {
		discoveryFailed(false);
		return;
	}
	const auto url = QUrl(result.webSocketEndpoint, QUrl::StrictMode);
	auto address = QHostAddress();
	if (address.setAddress(url.host())) {
		if (Intro::details::ResolvePublicDiscoveryAddresses(
				_selection, result,
				Intro::details::PublicDiscoveryAddressRole::WebSocket,
				{address})
			!= Intro::details::PublicDiscoveryAddressResolution::Resolved) {
			discoveryFailed(false);
			return;
		}
		_deadline->stop();
		commitBinding(std::move(result));
		return;
	}

	_deadline->start(kDiscoveryTimeout);
	const auto attempt = _attempt;
	_hostLookupId
		= QHostInfo::lookupHost(url.host(), this, [=](const QHostInfo &info) {
			  if (!_connecting || _attempt != attempt) {
				  return;
			  }
			  _hostLookupId = -1;
			  publicWebSocketEndpointResolved(result, info);
		  });
	if (_hostLookupId < 0) {
		discoveryFailed(true);
	}
}

void ServerWidget::publicWebSocketEndpointResolved(
	MTP::ServerDiscoveryResult result, const QHostInfo &info) {
	if (!_connecting) {
		return;
	}
	if (info.error() != QHostInfo::NoError) {
		discoveryFailed(true);
		return;
	}
	if (Intro::details::ResolvePublicDiscoveryAddresses(
			_selection, result,
			Intro::details::PublicDiscoveryAddressRole::WebSocket,
			info.addresses())
		== Intro::details::PublicDiscoveryAddressResolution::Resolved) {
		_deadline->stop();
		commitBinding(std::move(result));
		return;
	}
	LOG(("Server discovery found no public address for the WebSocket "
		 "endpoint."));
	discoveryFailed(false);
}

void ServerWidget::discoveryFailed(bool connectionFailure) {
	if (!_discoveryFlow.discoveryFailed(connectionFailure)) {
		return;
	}
}

void ServerWidget::resetAfterDiscoveryFailure(bool connectionFailure) {
	if (!_connecting) {
		return;
	}
	const auto message = connectionFailure
							 ? tr::lng_intro_server_connect_failed(tr::now)
							 : tr::lng_intro_server_unsupported(tr::now);
	resetAfterDiscoveryFailure({
		.message = message,
		.selectionEditable = true,
		.continueEnabled = true,
	});
}

void ServerWidget::resetAfterDiscoveryFailure(
	ServerDiscoveryFailurePresentation presentation) {
	if (!_connecting) {
		return;
	}
	_connecting = false;
	_localDiscovery->cancel();
	_discoveryAttempt.reset();
	++_attempt;
	_deadline->stop();
	if (_hostLookupId >= 0) {
		QHostInfo::abortHostLookup(_hostLookupId);
		_hostLookupId = -1;
	}
	if (_reply) {
		const auto reply = _reply;
		_reply = nullptr;
		disconnect(reply, nullptr, this, nullptr);
		reply->abort();
		reply->deleteLater();
	}
	_address->rawTextEdit()->setReadOnly(getData()->hasLinkedServer()
										 || !presentation.selectionEditable);
	_continue->setDisabled(!presentation.continueEnabled);
	_continue->setText(tr::lng_intro_server_try_again());
	_address->setAccessibleDescription(presentation.message);
	showStatus(presentation.message, true);
	_address->setFocusFast();
	_scroll->scrollToWidget(_continue);
}

void ServerWidget::cancelDiscovery() {
	if (!_discoveryFlow.active()) {
		return;
	}
	const auto fingerprintBox = _fingerprintBox.get();
	_fingerprintBox = nullptr;
	_discoveryFlow.cancel();
	_connecting = false;
	_localDiscovery->cancel();
	_discoveryAttempt.reset();
	++_attempt;
	_deadline->stop();
	if (_hostLookupId >= 0) {
		QHostInfo::abortHostLookup(_hostLookupId);
		_hostLookupId = -1;
	}
	if (_reply) {
		const auto reply = _reply;
		_reply = nullptr;
		disconnect(reply, nullptr, this, nullptr);
		reply->abort();
		reply->deleteLater();
	}
	if (fingerprintBox) {
		fingerprintBox->closeBox();
	}
	_address->rawTextEdit()->setReadOnly(getData()->hasLinkedServer());
	_continue->setDisabled(false);
	_continue->setText(tr::lng_intro_server_continue());
	_address->hideError();
	clearStatus();
}

void ServerWidget::showStatus(const QString &text, bool error) {
	_status->setTextColorOverride(error
		? std::optional<QColor>(st::boxTextFgError->c)
		: std::optional<QColor>(st::windowSubTextFg->c));
	_status->setText(text);
	_status->show();
	setAccessibleDescription(text);
	announceStatus();
}

void ServerWidget::clearStatus() {
	_status->setText(QString());
	_status->hide();
	setAccessibleDescription(QString());
	_address->setAccessibleDescription(
		tr::lng_intro_server_address_ph(tr::now));
}

void ServerWidget::announceStatus() {
	auto event = QAccessibleEvent(this, QAccessible::Alert);
	QAccessible::updateAccessibility(&event);
}

void ServerWidget::commitBinding(
	const MTP::ServerDiscoveryResult &result,
	std::shared_ptr<const MTP::details::RSAPublicKey> confirmedKey) {
	const auto server = MTP::BuildCustomServerFromDiscovery(_selection, result);
	if (!server) {
		LOG(("Server discovery result could not be bound to a server."));
		discoveryFailed(false);
		return;
	}
	_deadline->stop();
	const auto weak = base::make_weak(this);
	const auto attempt = _attempt;
	LookupAcceptedServerKey(
		account().local(), MTP::CustomServerDestination(*server),
		[=] {
			return weak
				   && details::CanConfirmServerFingerprint(
					   weak->_connecting, weak->_attempt, attempt);
		},
		[=, server = *server](std::optional<uint64> reaccepted) {
			weak->finishBinding(result, server, confirmedKey.get(), reaccepted);
		});
}

void ServerWidget::finishBinding(const MTP::ServerDiscoveryResult &result,
								 const MTP::CustomServer &server,
								 const MTP::details::RSAPublicKey *confirmedKey,
								 std::optional<uint64> reaccepted) {
	const auto state = serverStepState();
	if (!CanCommitServerSelection(state)) {
		// Another flow may have bound this account while discovery ran.
		LOG(("Intro Error: concurrent account binding or state change "
			 "prevented discovery commit (server step mode %1).")
				.arg(int(state)));
		discoveryFailed(false);
		return;
	}
	const auto held = account().mtp().dcOptions().customServer();
	const auto [accepted, check] = details::CheckSelectedServerKey(
		confirmedKey, held, server, reaccepted);
	if (check == details::ServerKeyCheck::InvalidPresented
		|| check == details::ServerKeyCheck::InvalidPinned) {
		const auto invalidPinned
			= (check == details::ServerKeyCheck::InvalidPinned);
		const auto acceptedFingerprint
			= accepted && accepted->valid()
				  ? QString::number(qint64(accepted->fingerprint()))
				  : u"unavailable"_q;
		const auto presentedFingerprint
			= server.key && server.key->valid()
				  ? QString::number(qint64(server.key->fingerprint()))
				  : u"unavailable"_q;
		LOG(("Intro Error: server key check refused enrollment (%1; accepted "
			 "fingerprint %2, presented fingerprint %3).")
				.arg(invalidPinned ? u"invalid stored pin"_q
								   : u"invalid presented key"_q)
				.arg(acceptedFingerprint)
				.arg(presentedFingerprint));
		_discoveryFlow.cancel();
		resetAfterDiscoveryFailure({
			.message = invalidPinned
						   ? tr::lng_intro_server_key_pin_invalid(tr::now)
						   : tr::lng_intro_server_key_missing(tr::now),
			.selectionEditable = true,
			.continueEnabled = true,
		});
		return;
	}
	if (details::ServerKeyConfirmationRequired(check)) {
		const auto weak = base::make_weak(this);
		const auto attempt = _attempt;
		const auto host = getData()->linkedServer()
							  ? getData()->linkedServer()->displayHost()
							  : getData()->serverSelection;
		const auto text = tr::lng_intro_server_identity_changed_accept_now(
			tr::now, lt_server, host, lt_pinned_fingerprint,
			QString::number(qint64(accepted ? accepted->fingerprint()
											: reaccepted.value_or(0))),
			lt_presented_fingerprint,
			QString::number(qint64(server.key->fingerprint())));
		_fingerprintBox = getData()->controller->show(Ui::MakeConfirmBox({
			.text = text,
			.confirmed =
				[weak, attempt, confirmed = server.key,
				 result](Fn<void()> &&close) {
					if (weak
						&& details::CanConfirmServerFingerprint(
							weak->_connecting, weak->_attempt, attempt)) {
						weak->_fingerprintBox = nullptr;
						weak->commitBinding(result, confirmed);
					}
					close();
				},
			.cancelled =
				[weak, attempt](Fn<void()> &&close) {
					close();
					if (weak
						&& details::CanConfirmServerFingerprint(
							weak->_connecting, weak->_attempt, attempt)) {
						weak->_fingerprintBox = nullptr;
						weak->cancelDiscovery();
					}
				},
			.confirmText = tr::lng_intro_server_identity_accept_new_key_now(),
		}));
		return;
	}
	const auto previousMainDcId = account().mtp().mainDcId();
	const auto previousOptions = account().mtp().dcOptions().serialize();
	const auto previousWasBlocked = account().mtp().dcOptions().blocked();
	const auto previousWasUnenrolled = account().mtp().dcOptions().unenrolled();
	if (!MTP::CommitServerEnrollment(
			[&] {
				if (!details::CommitSelectedServer(account().mtp().dcOptions(),
												   server, confirmedKey,
												   reaccepted)) {
					return false;
				}
				MTP::ReinitializeMainDcAfterServerReplacement(
					{
						.browserOnlyServerRefused
						= details::ServerStepWasBrowserOnlyRefused(state),
						.hasAuthenticatedSession = account().sessionExists(),
						.currentMainDcId = previousMainDcId,
						.replacementDcId = server.dcId,
					},
					[&](MTP::DcId dcId) { account().mtp().setMainDcId(dcId); });
				return true;
			},
			[&] {
				return account().local().writeMtpData(true)
					   && account().local().writeMtpConfig(true);
			},
			[&] { account().mtp().resume(); },
			[&] {
				if (previousWasBlocked) {
					account().mtp().dcOptions().constructBlocked();
				} else if (previousWasUnenrolled) {
					account().mtp().dcOptions().constructUnenrolled();
				} else if (!account().mtp().dcOptions().constructFromSerialized(
							   previousOptions)) {
					account().mtp().dcOptions().constructBlocked();
				}
				if (account().mtp().mainDcId() != previousMainDcId) {
					account().mtp().setMainDcId(previousMainDcId);
				}
			})) {
		_discoveryFlow.finish();
		_connecting = false;
		_discoveryAttempt.reset();
		++_attempt;
		_deadline->stop();
		_readOnly = false;
		_addressLabel->show();
		_address->show();
		_status->show();
		_continue->show();
		_address->rawTextEdit()->setReadOnly(getData()->hasLinkedServer());
		_continue->setDisabled(false);
		_continue->setText(tr::lng_intro_server_try_again());
		showStatus(tr::lng_intro_server_save_failed(tr::now), true);
		_address->setAccessibleDescription(
			tr::lng_intro_server_save_failed(tr::now));
		_address->setFocusFast();
		_scroll->scrollToWidget(_continue);
		return;
	}

	_discoveryAttempt.reset();
	_discoveryFlow.finish();
	_connecting = false;
	getData()->serverEndpoint = result.endpoint;
	// Nothing to remove when no key was recorded for this server.
	if (reaccepted != std::optional<uint64>(0)) {
		account().local().clearAcceptedServerFingerprintAsync(
			MTP::CustomServerDestination(server), reaccepted.value_or(0),
			[](bool removed) {
				if (!removed) {
					LOG(("Intro Error: could not remove the accepted server "
						 "key record."));
				}
			});
	}
	switchToBound();
	goNext<UsernameWidget>();
}

} // namespace details
} // namespace Intro
