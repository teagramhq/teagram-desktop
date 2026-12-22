/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "window/window_saved_windows.h"

TEST_CASE(SavedWindowTitlesAreRedactedWhenLocalPasscodeIsSet) {
	auto windows = std::vector<Window::SavedWindow>();
	auto window = Window::SavedWindow();
	window.title = u"Private chat"_q;
	windows.push_back(window);

	Window::details::RedactSavedWindowTitlesForLocalPasscode(windows, true);

	CHECK(windows.front().title.isEmpty());

	windows.front().title = u"Private chat"_q;
	Window::details::RedactSavedWindowTitlesForLocalPasscode(windows, false);
	CHECK(windows.front().title == u"Private chat"_q);
}
