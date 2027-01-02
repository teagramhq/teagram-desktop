/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_signup_password.h"

#include "base/bytes.h"
#include "base/random.h"
#include "config.h"
#include "intro/intro_signup_controls.h"
#include "intro/intro_signup_error.h"
#include "intro/intro_signup_terms.h"
#include "intro/intro_turnstile.h"
#include "intro/intro_turnstile_request.h"
#include "intro/intro_username_validation.h"
#include "intro/intro_widget.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "mtproto/type_utils.h"
#include "ui/text/format_values.h"
#include "ui/widgets/fields/password_input.h"

#include "styles/style_intro.h"

#include <variant>

namespace Intro {
namespace details {

SignUpPasswordWidget::SignUpPasswordWidget(
		QWidget *parent,
		not_null<Main::Account*> account,
		not_null<Data*> data)
: Step(parent, account, data)
, _password(
	this,
	st::introPassword,
	tr::lng_intro_signup_pwd_ph())
, _repeat(
	this,
	st::introPassword,
	tr::lng_intro_signup_pwd_ph2()) {
	setTitleText(tr::lng_intro_signup_pwd_title());
	setDescriptionText(tr::lng_intro_signup_pwd_desc());
	setErrorCentered(false);

	_password->setAccessibleName(tr::lng_intro_signup_pwd_ph(tr::now));
	_repeat->setAccessibleName(tr::lng_intro_signup_pwd_ph2(tr::now));
	_password->setAccessibleDescription(
		tr::lng_intro_signup_pwd_a11y(tr::now));
	_repeat->setAccessibleDescription(
		tr::lng_intro_signup_pwd_repeat_a11y(tr::now));

	setTabOrder(_password, _repeat);
	connect(_password, &Ui::PasswordInput::changed, [=] {
		passwordChanged();
	});
	connect(_repeat, &Ui::PasswordInput::changed, [=] {
		repeatChanged();
	});
	connect(_password, &Ui::PasswordInput::submitted, [=] {
		if (_repeat->getLastText().isEmpty()) {
			_repeat->setFocusFast();
		} else {
			submit();
		}
	});
	connect(_repeat, &Ui::PasswordInput::submitted, [=] {
		submit();
	});
}

int SignUpPasswordWidget::nextButtonTop() const {
	return contentTop() + st::introServerNextTop;
}

int SignUpPasswordWidget::errorTop() const {
	return contentTop() + st::introSignUpPasswordErrorTop;
}

QWidget *SignUpPasswordWidget::firstTabWidget() const {
	return _password.data();
}

rpl::producer<bool> SignUpPasswordWidget::backAvailable() const {
	return _backAvailable.value();
}

void SignUpPasswordWidget::setInnerFocus() {
	_password->setFocusFast();
}

void SignUpPasswordWidget::activate() {
	Step::activate();
	// showAnimated() hides every child while it paints the transition. Both
	// password controls must be restored before the first focus request.
	ShowSignupControls(this);
	_password->setFocusFast();
}

void SignUpPasswordWidget::showAnimated(Animate animate) {
	Step::showAnimated(animate);
	// historyMove() starts the arriving step here, without calling
	// activate(). Restore both real password controls on that transition.
	ShowSignupControls(this);
}

void SignUpPasswordWidget::resizeEvent(QResizeEvent *e) {
	Step::resizeEvent(e);
	_password->moveToLeft(
		contentLeft(),
		contentTop() + st::introStepFieldTop);
	_repeat->moveToLeft(
		contentLeft(),
		contentTop() + st::introStepFieldTop + st::introName.heightMin
			+ st::introPhoneTop);
}

void SignUpPasswordWidget::passwordChanged() {
	hideError();
	_passwordHash.clear();
	clearErrorDescriptions();
}

void SignUpPasswordWidget::repeatChanged() {
	hideError();
	_passwordHash.clear();
	clearErrorDescriptions();
}

void SignUpPasswordWidget::clearErrorDescriptions() {
	_password->setAccessibleDescription(
		tr::lng_intro_signup_pwd_a11y(tr::now));
	_repeat->setAccessibleDescription(
		tr::lng_intro_signup_pwd_repeat_a11y(tr::now));
	setAccessibleDescription(QString());
}

void SignUpPasswordWidget::showPasswordError(
		const QString &text,
		not_null<Ui::PasswordInput*> field) {
	field->showError();
	field->setAccessibleDescription(text);
	setAccessibleDescription(text);
	showError(rpl::single(text));
}

void SignUpPasswordWidget::showFormError(const QString &text) {
	setAccessibleDescription(text);
	showError(rpl::single(text));
}

void SignUpPasswordWidget::submit() {
	if (_sentRequest || _termsPromptPending || _turnstilePending
		|| returnToSavedServerIfPaused()) {
		return;
	}

	const auto password = _password->getLastText();
	const auto repeat = _repeat->getLastText();
	switch (ValidateSignupPassword(password, repeat)) {
	case SignupPasswordValidation::Empty:
		showPasswordError(
			tr::lng_intro_signup_pwd_empty(tr::now),
			_password);
		return;
	case SignupPasswordValidation::RepeatEmpty:
		showPasswordError(
			tr::lng_intro_signup_pwd_repeat(tr::now),
			_repeat);
		_repeat->setFocusFast();
		return;
	case SignupPasswordValidation::Mismatch:
		_repeat->selectAll();
		showPasswordError(
			tr::lng_intro_signup_pwd_mismatch(tr::now),
			_repeat);
		_repeat->setFocusFast();
		return;
	case SignupPasswordValidation::Valid:
		break;
	}

	hideError();
	clearErrorDescriptions();
	_passwordBytes = password.toUtf8();

	if (_signupDone && !_passwordHash.empty()) {
		sendPasswordUpdate();
	} else if (_signupDone) {
		requestPasswordData();
	} else {
		requestSignup();
	}
}

void SignUpPasswordWidget::requestSignup() {
	const auto &termsLock = getData()->termsLock;
	SubmitSignupWithTerms(
		_termsGate,
		{
			termsLock.id,
			termsLock.text,
			termsLock.minAge,
			termsLock.popup,
		},
		crl::guard(this,
				   [=] {
					   return SignupRequestData{
						   getData()->phone,
						   getData()->phoneHash,
						   getData()->signupName,
						   QString(),
					   };
				   }),
		[=](Fn<void()> accept, Fn<void()> decline) {
			_termsPromptPending = true;
			showSignupTerms(crl::guard(this,
									   [=] {
										   _termsPromptPending = false;
										   accept();
									   }),
							crl::guard(this, [=] {
								_termsPromptPending = false;
								decline();
							}));
		},
		crl::guard(
			this,
			[=](SignupTermsPermission permission, SignupRequestData request) {
				signUp(std::move(permission), std::move(request));
			}),
		crl::guard(this, [=] {
			showFormError(tr::lng_teagram_terms_declined(tr::now));
		}));
}

void SignUpPasswordWidget::signUp(SignupTermsPermission,
								  SignupRequestData request) {
	// A successful signUp creates a provisional account that cannot be
	// recovered without this step. Do not let Back cancel the request before
	// its outcome is known.
	_backAvailable = false;
	sendSignup(std::move(request));
}

void SignUpPasswordWidget::sendSignup(SignupRequestData request, QString token,
									  bool retried) {
	_sentRequest = SendAuthRequest(
		api(),
		MTPauth_SignUp(MTP_flags(0), MTP_string(request.phone),
					   MTP_bytes(request.phoneHash),
					   MTP_string(request.firstName),
					   MTP_string(request.lastName)),
		std::move(token), false,
		[=](const MTPauth_Authorization &result) {
			_sentRequest = 0;
			_turnstilePending = false;
			signUpDone(result);
		},
		[=](const MTP::Error &error) {
			_sentRequest = 0;
			signUpFail(error, request, retried);
		});
}

void SignUpPasswordWidget::signUpDone(
		const MTPauth_Authorization &result) {
	// The account is provisional as soon as signUp answers successfully.
	// Withdraw Back before asking for anything else, so Escape and the
	// button cannot abandon a username that has no usable password yet.
	_signupDone = true;
	_backAvailable = false;
	_authorization = result;
	requestPasswordData();
}

void SignUpPasswordWidget::signUpFail(const MTP::Error &error,
									  SignupRequestData request, bool retried) {
	if (IsTurnstileChallengeError(error.type())) {
		const auto challenge = ClassifyTurnstileFailure(error.type(), retried);
		if (!challenge) {
			LOG(("Intro Sign-up Error: Turnstile challenge rejected with %1")
					.arg(error.type()));
			_turnstilePending = false;
			_backAvailable = true;
			showFormError(tr::lng_intro_server_error(tr::now));
			return;
		}
		_turnstilePending = true;
		showTurnstileChallenge(
			*challenge,
			[=](QString token) {
				_turnstilePending = false;
				sendSignup(request, std::move(token), true);
			},
			[=] {
				_turnstilePending = false;
				_backAvailable = true;
				showFormError(tr::lng_intro_retry(tr::now));
			},
			[=](QString error) {
				_turnstilePending = false;
				_backAvailable = true;
				showFormError(error);
			});
		return;
	}
	const auto decision = ClassifySignupFailure(
		error.type(), error.code(), MTP::IsFloodError(error),
		_codeReissue.wasReissuedOnce(), retried);
	_backAvailable = decision.backAvailable;

	auto text = QString();
	switch (decision.message) {
	case SignupFailureMessage::RegistrationClosed:
		text = tr::lng_intro_signup_closed(tr::now);
		break;
	case SignupFailureMessage::UsernameTaken:
		text = tr::lng_intro_signup_taken(
			tr::now,
			lt_username,
			getData()->phone);
		break;
	case SignupFailureMessage::UsernameUnavailable:
		text = tr::lng_intro_username_unavailable(tr::now);
		break;
	case SignupFailureMessage::UsernameInvalid:
		text = tr::lng_intro_username_bad(tr::now);
		break;
	case SignupFailureMessage::NameInvalid:
		text = tr::lng_intro_signup_name_bad(tr::now);
		break;
	case SignupFailureMessage::InvitationUnavailable:
		text = tr::lng_intro_signup_invite_unusable(tr::now);
		break;
	case SignupFailureMessage::SessionCannotContinue:
		text = tr::lng_intro_signup_session_invalid(tr::now);
		break;
	case SignupFailureMessage::CodeTicketExpired:
		text = tr::lng_intro_signup_expired(tr::now);
		break;
	case SignupFailureMessage::FloodWait:
		text = tr::lng_intro_signup_flood(
			tr::now,
			lt_duration,
			Ui::FormatDurationWords(decision.floodWaitSeconds));
		break;
	case SignupFailureMessage::ServerError:
		text = tr::lng_intro_server_error(tr::now);
		break;
	}
	if (decision.message == SignupFailureMessage::ServerError) {
		LOG(("Intro Sign-up Error: auth.signUp failed with %1 (%2)")
			.arg(error.type())
			.arg(error.code()));
	}

	switch (decision.action) {
	case SignupFailureAction::ReissueCode:
		reissueCode();
		return;
	case SignupFailureAction::ReturnToInput:
		if (decision.destination == SignupFailureDestination::Username) {
			routeBackWithUsernameError(text);
			return;
		} else if (decision.destination == SignupFailureDestination::Name) {
			routeBackWithNameError(text);
			return;
		} else if (decision.destination == SignupFailureDestination::Invite) {
			routeBackWithInviteError();
			return;
		}
		break;
	case SignupFailureAction::ShowError:
		showFormError(text);
		return;
	}
	showFormError(text);
}

void SignUpPasswordWidget::reissueCode(QString token, bool retried) {
	if (!_codeReissue.begin(retried)) {
		showFormError(tr::lng_intro_signup_expired(tr::now));
		return;
	}
	getData()->usernameCode.drop();
	_sentRequest = SendAuthRequest(
		api(),
		MTPauth_SendCode(MTP_string(getData()->phone), MTP_int(ApiId),
						 MTP_string(ApiHash),
						 MTP_codeSettings(MTP_flags(0), MTPVector<MTPbytes>(),
										  MTPstring(), MTPBool())),
		std::move(token), false,
		[=](const MTPauth_SentCode &result) {
			_sentRequest = 0;
			reissueDone(result);
		},
		[=](const MTP::Error &error) {
			_sentRequest = 0;
			reissueFail(error, retried);
		});
}

void SignUpPasswordWidget::reissueDone(const MTPauth_SentCode &result) {
	result.match([&](const MTPDauth_sentCode &data) {
		const auto hash = qba(data.vphone_code_hash());
		if (hash.isEmpty()) {
			showFormError(tr::lng_intro_signup_expired(tr::now));
			return;
		}
		getData()->phoneHash = hash;
		requestSignup();
	}, [&](const MTPDauth_sentCodeSuccess &) {
		showFormError(tr::lng_intro_signup_expired(tr::now));
	}, [&](const MTPDauth_sentCodePaymentRequired &) {
		showFormError(tr::lng_intro_signup_expired(tr::now));
	});
}

void SignUpPasswordWidget::reissueFail(const MTP::Error &error, bool retried) {
	if (IsTurnstileChallengeError(error.type())) {
		const auto retryAllowed = _codeReissue.handleChallengeError(retried);
		const auto challenge
			= ClassifyTurnstileFailure(error.type(), !retryAllowed || retried);
		if (!challenge) {
			LOG(("Intro Sign-up Error: code reissue challenge rejected with %1")
					.arg(error.type()));
			showFormError(tr::lng_intro_server_error(tr::now));
			return;
		}
		_turnstilePending = true;
		showTurnstileChallenge(
			*challenge,
			[=](QString token) {
				_turnstilePending = false;
				reissueCode(std::move(token), true);
			},
			[=] {
				_turnstilePending = false;
				_codeReissue.challengeAborted();
				showFormError(tr::lng_intro_retry(tr::now));
			},
			[=](QString error) {
				_turnstilePending = false;
				_codeReissue.challengeAborted();
				showFormError(error);
			});
		return;
	}
	if (MTP::IsFloodError(error)) {
		showFormError(tr::lng_intro_signup_flood(
			tr::now,
			lt_duration,
			Ui::FormatDurationWords(FloodWaitSeconds(error.type()))));
	} else {
		LOG(("Intro Sign-up Error: auth.sendCode reissue failed with %1 (%2)")
			.arg(error.type())
			.arg(error.code()));
		showFormError(tr::lng_intro_server_error(tr::now));
	}
}

void SignUpPasswordWidget::requestPasswordData() {
	_sentRequest = api().request(MTPaccount_GetPassword(
	)).done([=](const MTPaccount_Password &result) {
		_sentRequest = 0;
		passwordDataDone(result);
	}).fail([=](const MTP::Error &error) {
		_sentRequest = 0;
		passwordDataFail(error);
	}).handleAllErrors().send();
}

void SignUpPasswordWidget::passwordDataDone(
		const MTPaccount_Password &result) {
	result.match([&](const MTPDaccount_password &data) {
		base::RandomAddSeed(bytes::make_span(data.vsecure_random().v));
		_passwordState = Core::ParseCloudPasswordState(data);
		if (!std::holds_alternative<Core::CloudPasswordAlgoModPow>(
			_passwordState.mtp.newPassword)) {
			LOG(("Intro Sign-up Error: getPassword returned no new algorithm."));
			showFormError(tr::lng_intro_retry(tr::now));
			return;
		}

		_passwordAlgo = _passwordState.mtp.newPassword;
		const auto digest = Core::ComputeCloudPasswordDigest(
			_passwordAlgo,
			bytes::make_span(_passwordBytes));
		if (digest.modpow.empty() || digest.salt1.empty()) {
			showFormError(tr::lng_intro_retry(tr::now));
			return;
		}
		// Serialize the exact salt returned with the digest, keeping the
		// verifier and KDF algorithm coupled if the digest path changes.
		std::get<Core::CloudPasswordAlgoModPow>(_passwordAlgo).salt1
			= digest.salt1;
		_passwordHash = digest.modpow;
		sendPasswordUpdate();
	});
}

void SignUpPasswordWidget::passwordDataFail(const MTP::Error &error) {
	LOG(("Intro Sign-up Error: account.getPassword failed with %1 (%2)")
		.arg(error.type())
		.arg(error.code()));
	showFormError(tr::lng_intro_server_error(tr::now));
}

void SignUpPasswordWidget::sendPasswordUpdate() {
	if (_sentRequest || _passwordHash.empty()) {
		return;
	}

	using Flag = MTPDaccount_passwordInputSettings::Flag;
	const auto flags = Flag::f_new_algo
		| Flag::f_new_password_hash
		| Flag::f_hint
		| Flag::f_email;
	const auto settings = MTP_account_passwordInputSettings(
		MTP_flags(flags),
		Core::PrepareCloudPasswordAlgo(_passwordAlgo),
		MTP_bytes(_passwordHash),
		MTP_string(QString()),
		MTP_string(QString()),
		MTPSecureSecretSettings());

	_sentRequest = api().request(MTPaccount_UpdatePasswordSettings(
		MTP_inputCheckPasswordEmpty(),
		settings
	)).done([=](const MTPBool &result) {
		_sentRequest = 0;
		passwordUpdateDone(result);
	}).fail([=](const MTP::Error &error) {
		_sentRequest = 0;
		passwordUpdateFail(error);
	}).handleAllErrors().send();
}

void SignUpPasswordWidget::passwordUpdateDone(const MTPBool &result) {
	if (mtpIsTrue(result)) {
		// The provisional account is usable only after this exact success.
		finish(_authorization);
	} else {
		passwordSaveFailed();
	}
}

void SignUpPasswordWidget::passwordUpdateFail(const MTP::Error &error) {
	LOG(("Intro Sign-up Error: account.updatePasswordSettings failed with "
		"%1 (%2)").arg(error.type()).arg(error.code()));
	switch (ClassifySignupPasswordUpdateFailure(error.type())) {
	case SignupPasswordUpdateFailure::Flood:
		showFormError(tr::lng_intro_signup_flood(
			tr::now,
			lt_duration,
			Ui::FormatDurationWords(FloodWaitSeconds(error.type()))));
		return;
	case SignupPasswordUpdateFailure::InvalidVerifier:
		showFormError(tr::lng_intro_retry(tr::now));
		return;
	case SignupPasswordUpdateFailure::Other:
		passwordSaveFailed();
		return;
	}
}

void SignUpPasswordWidget::passwordSaveFailed() {
	showFormError(tr::lng_intro_signup_pwd_unsaved(tr::now));
}

void SignUpPasswordWidget::routeBackWithUsernameError(
		const QString &text) {
	getData()->usernameError = text;
	goBack();
}

void SignUpPasswordWidget::routeBackWithInviteError() {
	getData()->signupInviteError = true;
	goBack();
}

void SignUpPasswordWidget::routeBackWithNameError(
		const QString &text) {
	getData()->signupNameError = text;
	goBack();
}

void SignUpPasswordWidget::cancelled() {
	_turnstilePending = false;
	Step::cancelled();
	if (_sentRequest) {
		api().request(base::take(_sentRequest)).cancel();
	}
}

rpl::producer<QString> SignUpPasswordWidget::nextButtonText() const {
	return tr::lng_intro_signup_create();
}

} // namespace details
} // namespace Intro
