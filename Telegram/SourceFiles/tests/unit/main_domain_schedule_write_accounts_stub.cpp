/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "main/main_domain.h"

namespace Main {

// The unit target omits main_domain.cpp but links storage_domain.cpp, which
// calls this application-only persistence scheduler during account startup.
void Domain::scheduleWriteAccounts() {}

} // namespace Main
