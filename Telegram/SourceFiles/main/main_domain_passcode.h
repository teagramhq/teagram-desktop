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

inline void Domain::showSaveFailures(bool windowVisible,
									 Fn<void()> accountsFailed,
									 Fn<void()> passcodeFailed) {
	if (!windowVisible || !started()) {
		return;
	}
	if (_local->consumeAccountsSaveFailureMarker()) {
		accountsFailed();
	}
	if (_local->consumePasscodeSaveFailureMarker()) {
		passcodeFailed();
	}
}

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
	// A save still in flight would otherwise restore the lock after logout.
	// The removal below waits behind it.
	if (!_local->hasLocalPasscode() && !_local->passcodeChangePending()) {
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
				LOG(("App Error: could not remove the passcode at last logout, "
					 "result %1.")
						.arg(int(result)));
				showPasscodeSaveFailure();
				return;
			}
			clearLock();
		});
	return true;
}

// Opening a linked server is not a logout, so the next launch must not treat
// the signed-out slots it leaves behind as one. done() gets false when that
// could not be recorded, and runs later when it has to wait for the disk.
inline void Domain::keepPreferencesForLinkedServer(
	Fn<void(bool)> done, std::shared_ptr<std::optional<bool>> markerExisted) {
	const auto signedIn = [](const AccountWithIndex &entry) {
		return entry.account->sessionExists();
	};
	if (ranges::any_of(_accounts, signedIn)) {
		done(true);
		return;
	}
	const auto weak = base::make_weak(this);
	_local->writeLinkedEnrollmentMarkerAsync(
		[weak, signedIn, done = std::move(done)](bool written) {
			if (!weak) {
				return;
			}
			// A sign-in during the write has already cleared the marker.
			if (ranges::any_of(weak->_accounts, signedIn)) {
				weak->_local->clearLinkedEnrollmentMarker();
			}
			done(written);
		},
		std::move(markerExisted));
}

// A marker added for an account that never got created would pass for a
// linked one at the next launch. Attempts replace each other, so the latest
// one takes back what any of them added, and an older marker stays.
inline void
Domain::enrollLinkedServer(Fn<bool(details::LinkedEnrollmentStart)> enroll) {
	using Start = details::LinkedEnrollmentStart;
	const auto attempt = ++_linkedEnrollmentAttempt;
	if (!_linkedMarkerExisted) {
		_linkedMarkerExisted = std::make_shared<std::optional<bool>>();
	}
	keepPreferencesForLinkedServer(
		[this, attempt, enroll = std::move(enroll)](bool kept) {
			if (attempt != _linkedEnrollmentAttempt) {
				enroll(Start::Superseded);
				return;
			}
			const auto existed = base::take(_linkedMarkerExisted);
			const auto added = enroll(_accounts.empty() ? Start::Superseded
									  : kept			? Start::Ready
														: Start::NotRecorded);
			// Unset when nothing was written, so nothing is taken back.
			if (!added && *existed == std::optional(false)) {
				_local->discardLinkedEnrollmentMarker();
			}
		},
		_linkedMarkerExisted);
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
