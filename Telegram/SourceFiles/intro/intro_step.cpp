/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_step.h"

#include "intro/intro_widget.h"
#include "intro/intro_server.h"
#include "intro/intro_signup.h"
#include "intro/intro_turnstile.h"
#include "intro/intro_turnstile_panel.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/localstorage.h"
#include "storage/storage_account.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "lang/lang_cloud_manager.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "boxes/abstract_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "apiwrap.h"
#include "api/api_peer_photo.h"
#include "mainwindow.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/fade_wrap.h"
#include "ui/effects/slide_animation.h"
#include "ui/ui_utility.h"
#include "data/data_user.h"
#include "data/data_auto_download.h"
#include "data/data_session.h"
#include "data/data_chat_filters.h"
#include "window/window_controller.h"
#include "styles/style_intro.h"
#include "styles/style_window.h"

#include <QtGui/QAccessible>

namespace Intro {
namespace details {
namespace {

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
Fn<void()> PostAuthBatchWriteForRegressionTest;

void RunPostAuthBatchWriteForRegressionTest() {
	auto callback = std::move(PostAuthBatchWriteForRegressionTest);
	PostAuthBatchWriteForRegressionTest = Fn<void()>();
	if (callback) {
		callback();
	}
}
#endif

void PrepareSupportMode(not_null<Main::Session*> session) {
	using ::Data::AutoDownload::Full;

	anim::SetDisabled(true);
	Core::App().settings().setDesktopNotify(false);
	Core::App().settings().setSoundNotify(false);
	Core::App().settings().setFlashBounceNotify(false);
	Core::App().saveSettings();

	session->settings().autoDownload() = Full::FullDisabled();
	session->saveSettings();
}

} // namespace

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
void SetPostAuthBatchWriteForRegressionTest(Fn<void()> callback) {
	PostAuthBatchWriteForRegressionTest = std::move(callback);
}
#endif

Step::CoverAnimation::~CoverAnimation() = default;

Step::Step(
	QWidget *parent,
	not_null<Main::Account*> account,
	not_null<Data*> data,
	bool hasCover)
: RpWidget(parent)
, _account(account)
, _data(data)
, _hasCover(hasCover)
, _title(this, _hasCover ? st::introCoverTitle : st::introTitle)
, _description(
	this,
	object_ptr<Ui::FlatLabel>(
		this,
		_hasCover
			? st::introCoverDescription
			: st::introDescription)) {
	_account->mtpValue() | rpl::skip(1)
		| rpl::on_next(
			[=](not_null<MTP::Instance *>) {
				_mtpReplaced = true;
				apiClear();
			},
			lifetime());

	hide();
	style::PaletteChanged(
	) | rpl::on_next([=] {
		if (!_coverMask.isNull()) {
			_coverMask = QPixmap();
			prepareCoverMask();
		}
	}, lifetime());

	_errorText.value(
	) | rpl::on_next([=](const QString &text) {
		refreshError(text);
	}, lifetime());

	_titleText.value(
	) | rpl::on_next([=](const QString &text) {
		_title->setText(text);
		accessibilityNameChanged();
		updateLabelsPosition();
	}, lifetime());

	_descriptionText.value(
	) | rpl::on_next([=](const TextWithEntities &text) {
		const auto label = _description->entity();
		const auto hasSpoiler = ranges::contains(
			text.entities,
			EntityType::Spoiler,
			&EntityInText::type);
		label->setMarkedText(text);
		label->setAttribute(Qt::WA_TransparentForMouseEvents, hasSpoiler);
		accessibilityDescriptionChanged();
		updateLabelsPosition();
	}, lifetime());
}

Step::~Step() { closeTurnstileChallenge(); }

bool Step::showTurnstileChallenge(TurnstileChallenge challenge,
								  Fn<void(QString)> token, Fn<void()> failed,
								  Fn<void(QString)> unavailable) {
	closeTurnstileChallenge();
	auto result = OpenTurnstilePanel(std::move(challenge),
									 crl::guard(this,
												[this, token](QString value) {
													_closeTurnstileChallenge
														= nullptr;
													if (token) {
														token(std::move(value));
													}
												}),
									 crl::guard(this, [this, failed] {
										 _closeTurnstileChallenge = nullptr;
										 if (failed) {
											 failed();
										 }
									 }));
	if (!result.error.isEmpty()) {
		if (unavailable) {
			unavailable(std::move(result.error));
		}
		return false;
	}
	_closeTurnstileChallenge = std::move(result.closeSilently);
	return true;
}

void Step::closeTurnstileChallenge() {
	const auto close = base::take(_closeTurnstileChallenge);
	if (close) {
		close();
	}
}

MTP::Sender &Step::api() const {
	if (!_api) {
		_api.emplace(&_account->mtp());
	}
	return *_api;
}

void Step::apiClear() {
	_api.reset();
}

rpl::producer<QString> Step::nextButtonText() const {
	return tr::lng_intro_next();
}

rpl::producer<const style::RoundButton*> Step::nextButtonStyle() const {
	return rpl::single((const style::RoundButton*)(nullptr));
}

rpl::producer<> Step::nextButtonFocusRequests() const {
	return rpl::never();
}

bool Step::returnToSavedServerIfPaused() {
	if (!_mtpReplaced || _account->mtp().isServerEnrollmentNetworkAllowed()) {
		return false;
	}
	// Deferred, because this deletes the step while it handles a submit.
	crl::on_main(this, [=] {
		if (dynamic_cast<ServerWidget *>(stepBelow())) {
			goBack();
		} else {
			goReplace<ServerWidget>(Animate::Back);
		}
	});
	return true;
}

void Step::goBack() {
	if (_goCallback) {
		_goCallback(nullptr, StackAction::Back, Animate::Back);
	}
}

void Step::goNext(Step *step) {
	if (_goCallback) {
		_goCallback(step, StackAction::Forward, Animate::Forward);
	}
}

void Step::goReplace(Step *step, Animate animate) {
	if (_goCallback) {
		_goCallback(step, StackAction::Replace, animate);
	}
}

Step *Step::stepBelow() const {
	return _stepBelowCallback ? _stepBelowCallback() : nullptr;
}

void Step::finish(const MTPauth_Authorization &auth, QImage &&photo) {
	auth.match([&](const MTPDauth_authorization &data) {
		if (data.vuser().type() != mtpc_user
			|| !data.vuser().c_user().is_self()) {
			showError(rpl::single(Lang::Hard::ServerError())); // wtf?
			return;
		}
		finish(data.vuser(), std::move(photo));
	}, [&](const MTPDauth_authorizationSignUpRequired &data) {
		if (const auto terms = data.vterms_of_service()) {
			terms->match([&](const MTPDhelp_termsOfService &data) {
				getData()->termsLock = Window::TermsLock::FromSignupMTP(data);
			});
		} else {
			getData()->termsLock = Window::TermsLock();
		}
		goReplace<SignupWidget>(Animate::Forward);
	});
}

void Step::finish(const MTPUser &user, QImage &&photo) {
	if (user.type() != mtpc_user
		|| !user.c_user().is_self()
		|| !user.c_user().vid().v) {
		// No idea what to do here.
		// We could've reset intro and MTP, but this really should not happen.
		Ui::show(Ui::MakeInformBox(
			"Internal error: bad user.is_self() after sign in."));
		return;
	}

	if (yieldToAccountOfUser(
			UserId(user.c_user().vid()),
			[=, photo = photo]() mutable { finish(user, std::move(photo)); })) {
		return;
	}

	api()
		.request(MTPmessages_GetDialogFilters())
		.done([=](const MTPmessages_DialogFilters &result) {
			const auto &d = result.data();
			createSession(user, photo, d.vfilters().v, d.is_tags_enabled());
		})
		.fail([=] {
			createSession(user, photo, QVector<MTPDialogFilter>(), false);
		})
		.send();
}

bool Step::yieldToAccountOfUser(UserId userId, Fn<void()> retry) {
	const auto environment = _account->mtp().environment();
	for (const auto &[index, existing] : Core::App().domain().accounts()) {
		const auto raw = existing.get();
		if (raw == _account || raw->mtp().environment() != environment) {
			continue;
		}
		if (const auto session = raw->maybeSession()) {
			if (session->userId() == userId) {
				_account->logOut();
				crl::on_main(raw, [=] {
					Core::App().domain().activate(raw);
					Local::sync();
				});
				return true;
			}
		} else if (raw->pendingSessionUserId() == userId) {
			// Publishing both would make the next launch drop one.
			raw->pendingSessionCleared() | rpl::take(1)
				| rpl::on_next([=] { crl::on_main(this, retry); }, lifetime());
			return true;
		} else if (raw->unclosedUserId() == userId) {
			// The next launch could keep that slot and drop this login.
			sessionCreationFailed();
			showError(rpl::single(Lang::Hard::ServerError()));
			return true;
		}
	}
	return false;
}

void Step::createSession(
		const MTPUser &user,
		QImage photo,
		const QVector<MTPDialogFilter> &filters,
		bool tagsEnabled) {
	// Another account may have started on this user during the request.
	if (yieldToAccountOfUser(UserId(user.c_user().vid()), [=] {
			createSession(user, photo, filters, tagsEnabled);
		})) {
		return;
	}

	// Save the default language if we've suggested some other and user ignored it.
	const auto currentId = Lang::Id();
	const auto defaultId = Lang::DefaultLanguageId();
	const auto suggested = Lang::CurrentCloudManager().suggestedLanguage();
	if (currentId.isEmpty() && !suggested.isEmpty() && suggested != defaultId) {
		Lang::GetInstance().switchToId(Lang::DefaultLanguage());
		Local::writeLangPack();
	}

	auto settings = std::make_unique<Main::SessionSettings>();
	const auto hasFilters = ranges::contains(
		filters,
		mtpc_dialogFilter,
		&MTPDialogFilter::type);
	settings->setDialogsFiltersEnabled(hasFilters);

	const auto account = _account;
	const auto weakAccount = base::make_weak(account);
	const auto showSessionError = crl::guard(this, [=] {
		sessionCreationFailed();
		const auto strong = weakAccount.get();
		if (!strong || !strong->sessionExists()) {
			showError(rpl::single(Lang::Hard::ServerError()));
		}
	});
	if (account->pendingSessionUserId()) {
		LOG(("MTP Info: refused a sign-in while another session creation "
			 "is pending."));
		// The step that started that attempt may be gone, so report its
		// failure here too.
		account->pendingSessionCleared() | rpl::take(1)
			| rpl::on_next(
				[=] {
					crl::on_main(this, [=] {
						const auto strong = weakAccount.get();
						if (!strong || !strong->sessionExists()) {
							showSessionError();
						}
					});
				},
				lifetime());
		return;
	}
	account->createSessionAsync(
		user, std::move(settings),
		[=, photo = std::move(photo)](bool created) mutable {
			if (!created) {
				showSessionError();
				return;
			}
			auto batch = std::make_shared<Storage::details::WriteBatch>();
			{
				Storage::details::WriteBatchScope scope(batch, nullptr);
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
				RunPostAuthBatchWriteForRegressionTest();
#endif
				account->local().enforceModernStorageIdBots();
				auto &session = account->session();
				session.data().chatsFilters().setPreloaded(filters,
														   tagsEnabled);
				if (!photo.isNull()) {
					session.api().peerPhoto().upload(session.user(),
													 {std::move(photo)});
				}
				account->appConfig().start();
				account->appConfig().refresh();
				if (session.supportMode()) {
					PrepareSupportMode(&session);
				}
				// Written now, not on the timer, so the batch sees it fail.
				session.saveSettingsDelayed();
				session.saveSettingsNowIfNeeded();
			}
			const auto dataName = account->local().dataName();
			const auto weak = base::make_weak(&account->session());
			batch->finish(true, [dataName, weak](bool written) {
				if (!written) {
					LOG(("Local Storage Error: could not flush post-auth "
						 "state for account '%1'.")
							.arg(dataName));
					if (const auto session = weak.get()) {
						session->saveSettingsDelayed();
						// The settings save doesn't rewrite a failed map.
						session->local().writeSelf();
						Ui::show(
							Ui::MakeInformBox(Lang::Hard::SecureSaveError()));
					}
				}
			});
		});
}

void Step::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	paintAnimated(p, e->rect());
}

void Step::resizeEvent(QResizeEvent *e) {
	updateLabelsPosition();
}

void Step::updateLabelsPosition() {
	Ui::SendPendingMoveResizeEvents(_description->entity());
	if (hasCover()) {
		_title->moveToLeft((width() - _title->width()) / 2, contentTop() + st::introCoverTitleTop);
		_description->moveToLeft((width() - _description->width()) / 2, contentTop() + st::introCoverDescriptionTop);
	} else {
		_title->moveToLeft(contentLeft() + st::buttonRadius, contentTop() + st::introTitleTop);
		_description->resizeToWidth(st::introDescription.minWidth);
		_description->moveToLeft(contentLeft() + st::buttonRadius, contentTop() + st::introDescriptionTop);
	}
	if (_error) {
		if (_errorCentered) {
			_error->entity()->resizeToWidth(width());
		}
		Ui::SendPendingMoveResizeEvents(_error->entity());
		auto errorLeft = _errorCentered ? 0 : (contentLeft() + st::buttonRadius);
		_error->moveToLeft(errorLeft, errorTop());
	}
}

int Step::errorTop() const {
	return contentTop() + st::introErrorTop;
}

int Step::nextButtonTop() const {
	return contentTop() + st::introNextTop;
}

rpl::producer<bool> Step::backAvailable() const {
	return rpl::single(hasBack());
}

QWidget *Step::firstTabWidget() const {
	return nullptr;
}

QWidget *Step::lastTabWidget() const {
	return nullptr;
}

QWidget *Step::nextButtonFocusWidget() const {
	return nullptr;
}

void Step::setTitleText(rpl::producer<QString> titleText) {
	_titleText = std::move(titleText);
}

void Step::setDescriptionText(v::text::data &&descriptionText) {
	_descriptionText = v::text::take_marked(std::move(descriptionText));
}

void Step::showFinished() {
	_a_show.stop();
	_coverAnimation = CoverAnimation();
	_slideAnimation.reset();
	prepareCoverMask();
	activate();
}

bool Step::paintAnimated(QPainter &p, QRect clip) {
	if (_slideAnimation) {
		_slideAnimation->paintFrame(p, (width() - st::introStepWidth) / 2, contentTop(), width());
		if (!_slideAnimation->animating()) {
			showFinished();
			return false;
		}
		return true;
	}

	auto dt = _a_show.value(1.);
	if (!_a_show.animating()) {
		if (hasCover()) {
			paintCover(p, 0);
		}
		if (_coverAnimation.title) {
			showFinished();
		}
		if (!QRect(0, contentTop(), width(), st::introStepHeight).intersects(clip)) {
			return true;
		}
		return false;
	}
	if (!_coverAnimation.clipping.isEmpty()) {
		p.setClipRect(_coverAnimation.clipping);
	}

	auto progress = (hasCover() ? anim::easeOutCirc(1., dt) : anim::linear(1., dt));
	auto arrivingAlpha = progress;
	auto departingAlpha = 1. - progress;
	auto showCoverMethod = progress;
	auto hideCoverMethod = progress;
	auto coverTop = (hasCover() ? anim::interpolate(-st::introCoverHeight, 0, showCoverMethod) : anim::interpolate(0, -st::introCoverHeight, hideCoverMethod));

	paintCover(p, coverTop);

	auto positionReady = hasCover() ? showCoverMethod : hideCoverMethod;
	_coverAnimation.title->paintFrame(p, positionReady, departingAlpha, arrivingAlpha);
	_coverAnimation.description->paintFrame(p, positionReady, departingAlpha, arrivingAlpha);

	paintContentSnapshot(p, _coverAnimation.contentSnapshotWas, departingAlpha, showCoverMethod);
	paintContentSnapshot(p, _coverAnimation.contentSnapshotNow, arrivingAlpha, 1. - hideCoverMethod);

	return true;
}

void Step::fillSentCodeData(const MTPDauth_sentCode &data) {
	const auto bad = [](const char *type) {
		LOG(("API Error: Should not be '%1'.").arg(type));
	};
	getData()->codeByTelegram = false;
	getData()->codeByFragmentUrl = QString();
	data.vtype().match([&](const MTPDauth_sentCodeTypeApp &data) {
		getData()->codeByTelegram = true;
		getData()->codeLength = data.vlength().v;
	}, [&](const MTPDauth_sentCodeTypeSms &data) {
		getData()->codeLength = data.vlength().v;
	}, [&](const MTPDauth_sentCodeTypeFragmentSms &data) {
		getData()->codeByFragmentUrl = qs(data.vurl());
		getData()->codeLength = data.vlength().v;
	}, [&](const MTPDauth_sentCodeTypeCall &data) {
		getData()->codeLength = data.vlength().v;
	}, [&](const MTPDauth_sentCodeTypeFlashCall &) {
		bad("FlashCall");
	}, [&](const MTPDauth_sentCodeTypeMissedCall &) {
		bad("MissedCall");
	}, [&](const MTPDauth_sentCodeTypeFirebaseSms &) {
		bad("FirebaseSms");
	}, [&](const MTPDauth_sentCodeTypeEmailCode &data) {
		getData()->emailPatternLogin = qs(data.vemail_pattern());
		getData()->codeLength = data.vlength().v;
	}, [&](const MTPDauth_sentCodeTypeSmsWord &) {
		bad("SmsWord");
	}, [&](const MTPDauth_sentCodeTypeSmsPhrase &) {
		bad("SmsPhrase");
	}, [&](const MTPDauth_sentCodeTypeSetUpEmailRequired &) {
		getData()->emailStatus = EmailStatus::SetupRequired;
	});
}

void Step::showDescription() {
	_description->show(anim::type::normal);
}

void Step::hideDescription() {
	_description->hide(anim::type::normal);
}

void Step::paintContentSnapshot(QPainter &p, const QPixmap &snapshot, float64 alpha, float64 howMuchHidden) {
	if (!snapshot.isNull()) {
		const auto contentTop = anim::interpolate(
			height() - (snapshot.height() / style::DevicePixelRatio()),
			height(),
			howMuchHidden);
		if (contentTop < height()) {
			p.setOpacity(alpha);
			p.drawPixmap(
				QPoint(contentLeft(), contentTop),
				snapshot,
				QRect(
					0,
					0,
					snapshot.width(),
					(height() - contentTop) * style::DevicePixelRatio()));
		}
	}
}

void Step::prepareCoverMask() {
	if (!_coverMask.isNull()) return;

	auto maskWidth = style::DevicePixelRatio();
	auto maskHeight = st::introCoverHeight * style::DevicePixelRatio();
	auto mask = QImage(maskWidth, maskHeight, QImage::Format_ARGB32_Premultiplied);
	auto maskInts = reinterpret_cast<uint32*>(mask.bits());
	Assert(mask.depth() == (sizeof(uint32) << 3));
	auto maskIntsPerLineAdded = (mask.bytesPerLine() >> 2) - maskWidth;
	Assert(maskIntsPerLineAdded >= 0);
	auto realHeight = static_cast<float64>(maskHeight - 1);
	for (auto y = 0; y != maskHeight; ++y) {
		auto color = anim::color(st::introCoverTopBg, st::introCoverBottomBg, y / realHeight);
		auto colorInt = anim::getPremultiplied(color);
		for (auto x = 0; x != maskWidth; ++x) {
			*maskInts++ = colorInt;
		}
		maskInts += maskIntsPerLineAdded;
	}
	_coverMask = Ui::PixmapFromImage(std::move(mask));
}

void Step::paintCover(QPainter &p, int top) {
	auto coverHeight = top + st::introCoverHeight;
	if (coverHeight > 0) {
		p.drawPixmap(
			QRect(0, 0, width(), coverHeight),
			_coverMask,
			QRect(
				0,
				-top * style::DevicePixelRatio(),
				_coverMask.width(),
				coverHeight * style::DevicePixelRatio()));
	}

	auto left = 0;
	auto right = 0;
	if (width() < st::introCoverMaxWidth) {
		auto iconsMaxSkip = st::introCoverMaxWidth - st::introCoverLeft.width() - st::introCoverRight.width();
		auto iconsSkip = st::introCoverIconsMinSkip + (iconsMaxSkip - st::introCoverIconsMinSkip) * (width() - st::introStepWidth) / (st::introCoverMaxWidth - st::introStepWidth);
		auto outside = iconsSkip + st::introCoverLeft.width() + st::introCoverRight.width() - width();
		left = -outside / 2;
		right = -outside - left;
	}
	if (top < 0) {
		auto shown = float64(coverHeight) / st::introCoverHeight;
		const auto leftFull = left + st::introCoverLeft.width();
		auto leftShown = int(base::SafeRound(shown * leftFull));
		left = leftShown - st::introCoverLeft.width();
		const auto rightFull = right + st::introCoverRight.width();
		auto rightShown = int(base::SafeRound(shown * rightFull));
		right = rightShown - st::introCoverRight.width();
	}
	st::introCoverLeft.paint(p, left, coverHeight - st::introCoverLeft.height(), width());
	st::introCoverRight.paint(p, width() - right - st::introCoverRight.width(), coverHeight - st::introCoverRight.height(), width());

	auto planeLeft = (width() - st::introCoverIcon.width()) / 2 - st::introCoverIconLeft;
	auto planeTop = top + st::introCoverIconTop;
	if (top < 0 && !_hasCover) {
		const auto ratio = float64(st::introPlaneWidth / st::introPlaneHeight);
		auto deltaLeft = -int(base::SafeRound(ratio * top));
//		auto deltaTop = top;
		planeLeft += deltaLeft;
	//	planeTop += top;
	}
	st::introCoverIcon.paint(p, planeLeft, planeTop, width());
}

int Step::contentLeft() const {
	return (width() - st::introNextButton.width) / 2;
}

int Step::contentTop() const {
	auto result = (height() - st::introHeight) / 2;
	accumulate_max(result, st::introStepTopMin);
	if (_hasCover) {
		const auto currentHeightFull = result + st::introNextTop + st::introContentTopAdd;
		auto added = 1. - std::clamp(
			float64(currentHeightFull - st::windowMinHeight)
				/ (st::introStepHeightFull - st::windowMinHeight),
			0.,
			1.);
		result += int(base::SafeRound(added * st::introContentTopAdd));
	}
	return result;
}

int Step::descriptionBottom() const {
	return _description->y() + _description->height();
}

rpl::producer<QRect> Step::descriptionGeometryValue() const {
	return _description->geometryValue();
}

void Step::setErrorCentered(bool centered) {
	_errorCentered = centered;
	_error.destroy();
}

void Step::showError(rpl::producer<QString> text) {
	_errorText = std::move(text);
}

void Step::refreshError(const QString &text) {
	if (text.isEmpty()) {
		if (_error) _error->hide(anim::type::normal);
	} else {
		if (!_error) {
			_error.create(
				this,
				object_ptr<Ui::FlatLabel>(
					this,
					_errorCentered
						? st::introErrorCentered
						: st::introError));
			_error->hide(anim::type::instant);
		}
		_error->entity()->setText(text);
		updateLabelsPosition();
		_error->show(anim::type::normal);

		// The inline error is the entire output of a step for six of its
		// states; without this it never reaches assistive technology.
		// Clearing announces nothing, or every keystroke would.
		auto alertEvent = QAccessibleEvent(this, QAccessible::Alert);
		QAccessible::updateAccessibility(&alertEvent);
	}
}

void Step::prepareShowAnimated(Step *after) {
	setInnerFocus();
	if (hasCover() || after->hasCover()) {
		_coverAnimation = prepareCoverAnimation(after);
		prepareCoverMask();
	} else {
		auto leftSnapshot = after->prepareSlideAnimation();
		auto rightSnapshot = prepareSlideAnimation();
		_slideAnimation = std::make_unique<Ui::SlideAnimation>();
		_slideAnimation->setSnapshots(std::move(leftSnapshot), std::move(rightSnapshot));
		_slideAnimation->setOverflowHidden(false);
	}
}

Step::CoverAnimation Step::prepareCoverAnimation(Step *after) {
	Ui::SendPendingMoveResizeEvents(this);

	auto result = CoverAnimation();
	result.title = Ui::FlatLabel::CrossFade(
		after->_title,
		_title,
		st::introBg);
	result.description = Ui::FlatLabel::CrossFade(
		after->_description->entity(),
		_description->entity(),
		st::introBg,
		after->_description->pos(),
		_description->pos());
	result.contentSnapshotWas = after->prepareContentSnapshot();
	result.contentSnapshotNow = prepareContentSnapshot();
	return result;
}

QPixmap Step::prepareContentSnapshot() {
	auto otherTop = _description->y() + _description->height();
	auto otherRect = myrtlrect(contentLeft(), otherTop, st::introStepWidth, height() - otherTop);
	return Ui::GrabWidget(this, otherRect);
}

QPixmap Step::prepareSlideAnimation() {
	auto grabLeft = (width() - st::introStepWidth) / 2;
	auto grabTop = contentTop();
	return Ui::GrabWidget(
		this,
		QRect(grabLeft, grabTop, st::introStepWidth, st::introStepHeight));
}

void Step::showAnimated(Animate animate) {
	setFocus();
	show();
	hideChildren();
	if (_slideAnimation) {
		auto slideLeft = (animate == Animate::Back);
		_slideAnimation->start(
			slideLeft,
			[=] { update(0, contentTop(), width(), st::introStepHeight); },
			st::introSlideDuration);
	} else {
		_a_show.start([this] { update(); }, 0., 1., st::introCoverDuration);
	}
}

void Step::setShowAnimationClipping(QRect clipping) {
	_coverAnimation.clipping = clipping;
}

void Step::setGoCallback(
		Fn<void(Step *step, StackAction action, Animate animate)> callback) {
	_goCallback = std::move(callback);
}

void Step::setStepBelowCallback(Fn<Step*()> callback) {
	_stepBelowCallback = std::move(callback);
}

void Step::setShowTermsCallback(Fn<void()> callback) {
	_showTermsCallback = std::move(callback);
}

void Step::setCancelNearestDcCallback(Fn<void()> callback) {
	_cancelNearestDcCallback = std::move(callback);
}

void Step::setSignupTermsCallback(
	Fn<void(Fn<void()> accept, Fn<void()> decline)> callback) {
	_showSignupTermsCallback = std::move(callback);
}

void Step::showFast() {
	show();
	showFinished();
}

bool Step::animating() const {
	return (_slideAnimation && _slideAnimation->animating())
		|| _a_show.animating();
}

bool Step::hasCover() const {
	return _hasCover;
}

bool Step::hasBack() const {
	return false;
}

void Step::activate() {
	_title->show();
	_description->show(anim::type::instant);
	if (!_errorText.current().isEmpty()) {
		_error->show(anim::type::instant);
	}
}

void Step::cancelled() { closeTurnstileChallenge(); }

void Step::finished() {
	closeTurnstileChallenge();
	hide();
}

} // namespace details
} // namespace Intro
