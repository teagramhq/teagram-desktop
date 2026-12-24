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

// Opening a linked server is not a logout, so the next launch must not treat
// the signed-out slots it leaves behind as one.
inline bool Domain::keepPreferencesForLinkedServer() {
	for (const auto &entry : _accounts) {
		if (entry.account->sessionExists()) {
			return true;
		}
	}
	return _local->writeLinkedEnrollmentMarker();
}

template <typename Application>
void Domain::removePasscodeIfEmptyAfterStarting(Application &app) {
	// No logout happened here, so several signed-out slots, or the one that
	// linked server enrollment left, keep the global preferences.
	if (_accounts.size() == 1 && !_local->hasLinkedEnrollmentMarker()) {
		removePasscodeIfEmpty(app);
	}
}

} // namespace Main
