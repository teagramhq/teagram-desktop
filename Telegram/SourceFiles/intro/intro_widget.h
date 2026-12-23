/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/sender.h"
#include "intro/intro_username_validation.h"
#include "ui/rp_widget.h"
#include "ui/effects/animations.h"
#include "window/window_lock_widgets.h"
#include "core/core_cloud_password.h"
#include "core/fragment_link_v1.h"
#include "media/player/media_player_float.h"

#include <memory>
#include <optional>
#include <utility>
#include <variant>

namespace MTP {
struct PinnedServerFailureReport;
} // namespace MTP

namespace Main {
class Account;
} // namespace Main

namespace Ui {
class IconButton;
class RoundButton;
class LinkButton;
class FlatLabel;
class Show;
template <typename Widget>
class FadeWrap;
} // namespace Ui

namespace Window {
class ConnectionState;
class Controller;
class SlideAnimation;
} // namespace Window

namespace Intro {
namespace details {

enum class CallStatus {
	Waiting,
	Calling,
	Called,
	Disabled,
};

enum class EmailStatus {
	None,
	SetupRequired,
};

struct LinkedServer final {
	using Opening = std::variant<Core::FragmentLinkV1::Link, QString>;

	LinkedServer(QString selection, bool sameServerInvite, Opening opening,
				 QString displayHost = {})
		: _selection(std::move(selection)),
		  _displayHost(displayHost.isEmpty() ? _selection
											 : std::move(displayHost)),
		  _sameServerInvite(sameServerInvite), _opening(std::move(opening)) {
		Expects(!_selection.isEmpty());
	}

	[[nodiscard]] const QString &selection() const { return _selection; }
	[[nodiscard]] const QString &displayHost() const { return _displayHost; }
	[[nodiscard]] bool sameServerInvite() const { return _sameServerInvite; }
	[[nodiscard]] const std::optional<Opening> &opening() const {
		return _opening;
	}
	void clearInviteDestination() {
		if (_opening && std::holds_alternative<QString>(*_opening)) {
			_opening.reset();
		}
	}
	[[nodiscard]] std::optional<Core::FragmentLinkV1::Link> takeFragmentLink() {
		if (!_opening) {
			return std::nullopt;
		}
		const auto link = std::get_if<Core::FragmentLinkV1::Link>(&*_opening);
		if (!link) {
			return std::nullopt;
		}
		auto result = std::move(*link);
		_opening.reset();
		return result;
	}

  private:
	QString _selection;
	QString _displayHost;
	bool _sameServerInvite = false;
	std::optional<Opening> _opening;
};

struct Data {
	Data(not_null<Window::Controller *> controller,
		 base::weak_ptr<Main::Account> accountBeforeIntro)
		: controller(controller),
		  accountBeforeIntro(std::move(accountBeforeIntro)) {}

	// Required for the UserpicButton.
	const not_null<Window::Controller*> controller;

	base::weak_ptr<Main::Account> accountBeforeIntro;

	QString country;
	QString phone;
	QByteArray phoneHash;

	CallStatus callStatus = CallStatus::Disabled;
	int callTimeout = 0;

	int codeLength = 5;
	bool codeByTelegram = false;
	QString codeByFragmentUrl;

	EmailStatus emailStatus = EmailStatus::None;
	QString email;
	QString emailPatternSetup;
	QString emailPatternLogin;

	Core::CloudPasswordState pwdState;

	Window::TermsLock termsLock;

	// The editable draft stays local to this new account while the user
	// corrects discovery or walks back from the username step. It is never
	// sent to MTProto and is cleared by the account lifecycle.
	QString serverSelection;
	QString serverEndpoint;
	uint64 acceptedServerFingerprint = 0;

	// The phone_code_hash UsernameWidget obtained for its username, so
	// a back-and-forward loop reuses it instead of burning another
	// shared per-IP sendCode call. Fresh for 4 of the server's
	// 5-minute codeTTL, and only against the server that issued it —
	// Back to the server step can commit a different pair inside that
	// window. See UsernameCodeCache.
	UsernameCodeCache usernameCode;

	// Registration values shared by the two custom steps. The server pair
	// and the username hash are already committed before the name step.
	QString signupName;
	QString usernameError;
	QString signupNameError;
	bool signupInviteError = false;
	QString signupInviteSecret;
	QString signupInviteOrigin;

	rpl::event_stream<> updated;

	[[nodiscard]] bool hasLinkedServer() const {
		return _linkedServer.has_value();
	}
	[[nodiscard]] const std::optional<LinkedServer> &linkedServer() const {
		return _linkedServer;
	}
	[[nodiscard]] std::optional<QString> linkedServerSelection() const {
		return _linkedServer
				   ? std::optional<QString>(_linkedServer->selection())
				   : std::nullopt;
	}
	[[nodiscard]] std::optional<QString> signupInviteDestination() const {
		if (!_linkedServer || !_linkedServer->opening()
			|| !std::holds_alternative<QString>(*_linkedServer->opening())) {
			return std::nullopt;
		}
		return _linkedServer->selection();
	}
	void setLinkedServer(LinkedServer linkedServer) {
		_linkedServer = std::move(linkedServer);
	}
	void clearLinkedSignupInviteDestination() {
		if (_linkedServer) {
			_linkedServer->clearInviteDestination();
		}
	}
	[[nodiscard]] std::optional<Core::FragmentLinkV1::Link>
	takeLinkedFragmentLink() {
		if (!_linkedServer) {
			return std::nullopt;
		}
		return _linkedServer->takeFragmentLink();
	}

  private:
	std::optional<LinkedServer> _linkedServer;
};

enum class StackAction {
	Back,
	Forward,
	Replace,
};

enum class Animate {
	Back,
	Forward,
};

class Step;

} // namespace details

enum class EnterPoint : uchar {
	Start,
	Phone,
	Qr,
};

void ShowServerIdentityChange(not_null<Main::Account *> account,
							  const MTP::PinnedServerFailureReport &report,
							  std::shared_ptr<Ui::Show> show,
							  Fn<void()> resetDialog, Fn<void()> failed,
							  Fn<bool()> completeInPlace = {});

class Widget
	: public Ui::RpWidget
	, private Media::Player::FloatDelegate
	, private Media::Player::FloatSectionDelegate {
public:
	Widget(
		QWidget *parent,
		not_null<Window::Controller*> controller,
		not_null<Main::Account*> account,
		EnterPoint point,
		Main::Account *accountBeforeIntro);
	~Widget();

	void showAnimated(QPixmap oldContentCache, bool back = false);

	void setInnerFocus();
	void setSignupInviteSecret(QString secret, QString discoveryOrigin);
	[[nodiscard]] std::optional<Core::FragmentLinkV1::Link>
	takeLinkedFragmentLink() {
		return _data.takeLinkedFragmentLink();
	}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	// Test-only entry point that uses the same history/animation wiring as
	// the production intro flow before the signup steps are driven.
	void startSignupControlsRegressionStep();
#endif

	[[nodiscard]] rpl::producer<> showSettingsRequested() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;

private:
	void setupStep();
	void refreshLang();
	void showFinished();
	void createLanguageLink();
	void checkUpdateStatus();
	void setupNextButton();
	void handleUpdates(const MTPUpdates &updates);
	void handleUpdate(const MTPUpdate &update);
	void backRequested();

	void updateControlsGeometry();
	[[nodiscard]] not_null<details::Data*> getData() {
		return &_data;
	}

	void fixOrder();
	void showControls();
	void hideControls();

	void showTerms();
	void showSignupTerms(Fn<void()> accept, Fn<void()> decline);
	void hideAndDestroy(object_ptr<Ui::FadeWrap<Ui::RpWidget>> widget);

	[[nodiscard]] details::Step *getStep(int skip = 0) const {
		Expects(skip >= 0);
		Expects(skip < _stepHistory.size());

		return _stepHistory[_stepHistory.size() - skip - 1];
	}
	void historyMove(details::StackAction action, details::Animate animate);
	void moveToStep(
		details::Step *step,
		details::StackAction action,
		details::Animate animate);
	void appendStep(details::Step *step);

	void showServerIdentityChange(
		const MTP::PinnedServerFailureReport &report);
	void showServerCacheBindingMismatch();
	[[nodiscard]] bool
	completeLinkedServerReenrollmentInPlace(uint64 acceptedFingerprint = 0);
	void releaseStepApisBeforeMtpDestroy();

	// FloatDelegate
	[[nodiscard]] auto floatPlayerDelegate()
		-> not_null<Media::Player::FloatDelegate*>;
	[[nodiscard]] auto floatPlayerSectionDelegate()
		-> not_null<Media::Player::FloatSectionDelegate*>;
	not_null<Ui::RpWidget*> floatPlayerWidget() override;
	void floatPlayerToggleGifsPaused(bool paused) override;
	not_null<Media::Player::FloatSectionDelegate*> floatPlayerGetSection(
		Window::Column column) override;
	void floatPlayerEnumerateSections(Fn<void(
		not_null<Media::Player::FloatSectionDelegate*> widget,
		Window::Column widgetColumn)> callback) override;
	bool floatPlayerIsVisible(not_null<HistoryItem*> item) override;
	void floatPlayerDoubleClickEvent(
		not_null<const HistoryItem*> item) override;

	// FloatSectionDelegate
	QRect floatPlayerAvailableRect() override;
	bool floatPlayerHandleWheelEvent(QEvent *e) override;

	const not_null<Main::Account*> _account;
	std::optional<MTP::Sender> _api;
	mtpRequestId _nearestDcRequestId = 0;

	std::unique_ptr<Window::SlideAnimation> _showAnimation;

	std::vector<details::Step*> _stepHistory;
	rpl::lifetime _stepLifetime;

	details::Data _data;

	Ui::Animations::Simple _coverShownAnimation;
	int _nextTopFrom = 0;
	int _controlsTopFrom = 0;

	const style::RoundButton *_nextStyle = nullptr;

	object_ptr<Ui::FadeWrap<Ui::IconButton>> _back;
	object_ptr<Ui::FadeWrap<Ui::RoundButton>> _update = { nullptr };
	object_ptr<Ui::FadeWrap<Ui::RoundButton>> _settings;
	object_ptr<Ui::FadeWrap<Ui::FlatLabel>> _testModeLabel = { nullptr };

	object_ptr<Ui::FadeWrap<Ui::RoundButton>> _next;
	object_ptr<Ui::FadeWrap<Ui::LinkButton>> _changeLanguage = { nullptr };
	object_ptr<Ui::FadeWrap<Ui::FlatLabel>> _terms = { nullptr };

	std::unique_ptr<Window::ConnectionState> _connecting;

	bool _backAvailable = false;
	bool _nextShown = true;
	bool _serverReenrollmentDialogShown = false;
	Ui::Animations::Simple _nextShownAnimation;
};

} // namespace Intro
