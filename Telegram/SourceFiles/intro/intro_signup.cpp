/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_signup.h"

#include "boxes/abstract_box.h"
#include "intro/intro_signup_error.h"
#include "intro/intro_signup_terms.h"
#include "intro/intro_turnstile.h"
#include "intro/intro_turnstile_request.h"
#include "intro/intro_widget.h"
#include "core/file_utilities.h"
#include "ui/boxes/confirm_box.h"
#include "lang/lang_keys.h"
#include "ui/controls/userpic_button.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "styles/style_intro.h"
#include "styles/style_userpic_button.h"

namespace Intro {
namespace details {

SignupWidget::SignupWidget(
	QWidget *parent,
	not_null<Main::Account*> account,
	not_null<Data*> data)
: Step(parent, account, data)
, _photo(
	this,
	data->controller,
	Ui::UserpicButton::Role::ChoosePhoto,
	st::defaultUserpicButton)
, _first(this, st::introName, tr::lng_signup_firstname())
, _last(this, st::introName, tr::lng_signup_lastname())
, _invertOrder(langFirstNameGoesSecond()) {
	_photo->showCustomOnChosen();
	_first->changes() | rpl::on_next([=] { hideError(); }, _first->lifetime());
	_last->changes() | rpl::on_next([=] { hideError(); }, _last->lifetime());

	Lang::Updated(
	) | rpl::on_next([=] {
		refreshLang();
	}, lifetime());

	const auto submitted = [=] { submit(); };
	_first->submits(
	) | rpl::on_next(submitted, _first->lifetime());
	_last->submits(
	) | rpl::on_next(submitted, _last->lifetime());

	if (_invertOrder) {
		setTabOrder(_last, _first);
	} else {
		setTabOrder(_first, _last);
	}

	setErrorCentered(true);

	setTitleText(tr::lng_signup_title());
	setDescriptionText(tr::lng_signup_desc());
	setMouseTracking(true);
}

void SignupWidget::refreshLang() {
	_invertOrder = langFirstNameGoesSecond();
	if (_invertOrder) {
		setTabOrder(_last, _first);
	} else {
		setTabOrder(_first, _last);
	}
	updateControlsGeometry();
}

void SignupWidget::resizeEvent(QResizeEvent *e) {
	Step::resizeEvent(e);
	updateControlsGeometry();
}

void SignupWidget::updateControlsGeometry() {
	auto photoRight = contentLeft() + st::introNextButton.width;
	auto photoTop = contentTop() + st::introPhotoTop;
	_photo->moveToLeft(photoRight - _photo->width(), photoTop);

	auto firstTop = contentTop() + st::introStepFieldTop;
	auto secondTop = firstTop + st::introName.heightMin + st::introPhoneTop;
	if (_invertOrder) {
		_last->moveToLeft(contentLeft(), firstTop);
		_first->moveToLeft(contentLeft(), secondTop);
	} else {
		_first->moveToLeft(contentLeft(), firstTop);
		_last->moveToLeft(contentLeft(), secondTop);
	}
}

void SignupWidget::setInnerFocus() {
	if (_invertOrder || _last->hasFocus()) {
		_last->setFocusFast();
	} else {
		_first->setFocusFast();
	}
}

void SignupWidget::activate() {
	Step::activate();
	_first->show();
	_last->show();
	_photo->show();
	setInnerFocus();
}

void SignupWidget::cancelled() {
	_turnstilePending = false;
	Step::cancelled();
	api().request(base::take(_sentRequest)).cancel();
}

void SignupWidget::nameSubmitDone(const MTPauth_Authorization &result) {
	_turnstilePending = false;
	finish(result);
}

void SignupWidget::sendSignup(SignupRequestData request, QString token,
							  bool retried) {
	_sentRequest = SendAuthRequest(
		api(),
		MTPauth_SignUp(MTP_flags(0), MTP_string(request.phone),
					   MTP_bytes(request.phoneHash),
					   MTP_string(request.firstName),
					   MTP_string(request.lastName)),
		std::move(token), true,
		[=](const MTPauth_Authorization &result) {
			_sentRequest = 0;
			nameSubmitDone(result);
		},
		[=](const MTP::Error &error) {
			_sentRequest = 0;
			nameSubmitFail(error, request, retried);
		});
}

void SignupWidget::nameSubmitFail(const MTP::Error &error,
								  SignupRequestData request, bool retried) {
	if (IsTurnstileChallengeError(error.type())) {
		const auto challenge = ClassifyTurnstileFailure(error.type(), retried);
		if (!challenge) {
			LOG(("Intro Sign-up Error: Turnstile challenge rejected with %1")
					.arg(error.type()));
			_turnstilePending = false;
			showError(tr::lng_intro_server_error());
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
				showError(tr::lng_intro_retry());
			},
			[=](QString error) {
				_turnstilePending = false;
				showError(rpl::single(std::move(error)));
			});
		return;
	}
	if (MTP::IsFloodError(error)) {
		showError(tr::lng_flood_error());
		if (_invertOrder) {
			_first->setFocus();
		} else {
			_last->setFocus();
		}
		return;
	}

	const auto &err = error.type();
	if (err == u"PHONE_NUMBER_FLOOD"_q) {
		Ui::show(Ui::MakeInformBox(tr::lng_error_phone_flood()));
	} else if (err == u"PHONE_NUMBER_INVALID"_q
		|| err == u"PHONE_NUMBER_BANNED"_q
		|| err == u"PHONE_CODE_EXPIRED"_q
		|| err == u"PHONE_CODE_EMPTY"_q
		|| err == u"PHONE_CODE_INVALID"_q
		|| err == u"PHONE_NUMBER_OCCUPIED"_q) {
		goBack();
	} else if (err == "FIRSTNAME_INVALID") {
		showError(tr::lng_bad_name());
		_first->setFocus();
	} else if (err == "LASTNAME_INVALID") {
		showError(tr::lng_bad_name());
		_last->setFocus();
	} else if (!MTP::IgnoreError(error)) {
		showError(rpl::single(err));
		if (_invertOrder) {
			_last->setFocus();
		} else {
			_first->setFocus();
		}
	}
}

void SignupWidget::submit() {
	if (_sentRequest || _termsPromptPending || _turnstilePending) {
		return;
	}
	hideError();
	if (_invertOrder) {
		if ((_last->hasFocus() || _last->getLastText().trimmed().length()) && !_first->getLastText().trimmed().length()) {
			_first->setFocus();
			return;
		} else if (!_last->getLastText().trimmed().length()) {
			_last->setFocus();
			return;
		}
	} else {
		if ((_first->hasFocus() || _first->getLastText().trimmed().length()) && !_last->getLastText().trimmed().length()) {
			_last->setFocus();
			return;
		} else if (!_first->getLastText().trimmed().length()) {
			_first->setFocus();
			return;
		}
	}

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
					   _firstName = _first->getLastText().trimmed();
					   _lastName = _last->getLastText().trimmed();
					   return SignupRequestData{
						   getData()->phone,
						   getData()->phoneHash,
						   _firstName,
						   _lastName,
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
			[=](SignupTermsPermission, SignupRequestData request) {
				hideError();
				sendSignup(std::move(request));
			}),
		crl::guard(this, [=] {
			showError(rpl::single(tr::lng_teagram_terms_declined(tr::now)));
		}));
}

rpl::producer<QString> SignupWidget::nextButtonText() const {
	return tr::lng_intro_finish();
}

} // namespace details
} // namespace Intro
