/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "main/main_account.h"
#include "main/main_domain.h"
#include "storage/localstorage.h"
#include "storage/storage_domain.h"

namespace Main {

template <typename Application>
bool Domain::removePasscodeIfEmpty(Application &app) {
	for (const auto &entry : _accounts) {
		if (entry.account->sessionExists()) {
			return false;
		}
	}
	Local::reset();

	const auto clearLock = [&app] {
		if (app.passcodeLocked()) {
			app.unlockPasscode();
		}
		app.settings().setSystemUnlockEnabled(false);
		app.saveSettingsDelayed();
	};
	if (!_local->hasLocalPasscode()) {
		clearLock();
		return false;
	}
	const auto weak = base::make_weak(this);
	_local->setPasscodeAsync(
		QByteArray(), [weak, clearLock](Storage::PasscodeChangeResult result) {
			if (!weak) {
				return;
			}
			if (result != Storage::PasscodeChangeResult::Saved) {
				showPasscodeSaveFailure();
				return;
			}
			clearLock();
		});
	return true;
}

} // namespace Main
