/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "core/file_utilities.h"
#include "settings.h"

// The console unit target links the WEB proxy transport without the
// application-only settings and URL launcher. The socket test does not use
// either implementation.
QString gWorkingDir;

namespace File {

void OpenUrl(const QString &, bool) {}

} // namespace File
