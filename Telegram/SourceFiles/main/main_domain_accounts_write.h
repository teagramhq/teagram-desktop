/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "main/main_domain.h"
#include "storage/storage_domain.h"

namespace Main {

template <typename RunAsync>
void Domain::scheduleWriteAccountsOn(RunAsync runAsync) {
	_accountsUnsaved = true;
	if (_writeAccountsScheduled) {
		_writeAccountsAgain = true;
		return;
	}
	_writeAccountsScheduled = true;
	const auto write = [=] {
		if (_accounts.empty()) {
			_writeAccountsScheduled = false;
			_writeAccountsAgain = false;
			return;
		}
		const auto snapshot = _local->prepareAccountsWrite();
		details::ScheduleDomainAccountsWrite(
			this, runAsync,
			details::MakeAsyncAccountsWriteSnapshotAdapter(*_local, snapshot),
			[=](int attempt) {
				LOG(("App Error: could not write accounts list (attempt "
					 "%1).")
						.arg(attempt));
			},
			[=](bool succeeded) {
				_writeAccountsScheduled = false;
				if (_accounts.empty()) {
					_writeAccountsAgain = false;
					return;
				}
				if (!succeeded) {
					showAccountsSaveFailure();
				}
				if (_writeAccountsAgain) {
					_writeAccountsAgain = false;
					scheduleWriteAccountsOn(runAsync);
				} else if (succeeded && snapshot.isLatest()) {
					// A superseded write also succeeds without saving.
					_accountsUnsaved = false;
				}
			});
	};
	crl::on_main(this, [=] { _local->runAfterPasscodeChange(write); });
}

inline void Domain::saveUnsavedStateBeforeFinish() {
	// The passcode goes first: while a change is pending, the account flush
	// takes its snapshot with a key the worker can still reject.
	if (started()) {
		_local->finishPasscodeChange();
	}
	flushUnsavedAccounts();
	if (started()) {
		_local->recordUnsavedPasscodeChange();
	}
}

inline void Domain::flushUnsavedAccounts() {
	if (_accounts.empty() || !_accountsUnsaved) {
		return;
	}
	const auto flushed = details::FlushPendingAccountsWriteBeforeFinish(
		true, *_local,
		[](int attempt) {
			LOG(("App Error: could not write accounts list before shutdown "
				 "(attempt %1).")
					.arg(attempt));
		},
		[] {
			LOG(("App Error: could not persist accounts save failure "
				 "marker."));
		});
	if (!flushed) {
		auto indexes = QString();
		for (const auto &entry : _accounts) {
			if (!indexes.isEmpty()) {
				indexes += u", "_q;
			}
			indexes += QString::number(entry.index);
		}
		LOG(("App Error: could not flush accounts list before shutdown; "
			 "account indexes in the failed snapshot: %1.")
				.arg(indexes));
	}
}

} // namespace Main
