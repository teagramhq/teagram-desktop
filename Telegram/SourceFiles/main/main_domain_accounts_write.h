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
		details::ScheduleDomainAccountsWrite(
			this, runAsync,
			details::MakeAsyncAccountsWriteSnapshotAdapter(
				*_local, _local->prepareAccountsWrite()),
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
				}
			});
	};
	crl::on_main(this, [=] { _local->runAfterPasscodeChange(write); });
}

} // namespace Main
