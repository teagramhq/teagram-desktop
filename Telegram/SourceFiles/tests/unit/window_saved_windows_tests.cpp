/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "main/main_domain.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_domain.h"
#include "window/window_saved_windows.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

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

TEST_CASE(SavedWindowTitlesAreRewrittenWhenLocalPasscodeIsEnabled) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	auto domain = Main::Domain(u"saved_windows"_q);
	CHECK(domain.local().start(domain.local().prepareOpen(QByteArray()))
		  == Storage::StartResult::Success);

	auto window = Window::SavedWindow();
	window.title = u"Private chat"_q;
	auto saved = std::vector<Window::SavedWindow>{window};
	auto rewrites = 0;
	auto lifetime = rpl::lifetime();
	Window::details::RewriteSavedWindowsOnLocalPasscodeEnable(
		&domain.local(),
		[&] {
			++rewrites;
			Window::details::RedactSavedWindowTitlesForLocalPasscode(
				saved, domain.local().hasLocalPasscode());
		},
		lifetime);
	CHECK_EQ(rewrites, 0);

	CHECK(domain.local().setPasscode("passcode", {})
		  == Storage::SetPasscodeResult::Success);

	CHECK_EQ(rewrites, 1);
	CHECK(saved.front().title.isEmpty());

	const auto verified = domain.local().verifyPasscode("passcode");
	CHECK(verified.has_value());
	if (!verified) {
		return;
	}
	CHECK(domain.local().setPasscode(QByteArray(), *verified)
		  == Storage::SetPasscodeResult::Success);

	CHECK_EQ(rewrites, 1);
}

TEST_CASE(StoredSavedWindowTitlesAreRewrittenOnPasscodeLockedLaunch) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	{
		auto domain = Main::Domain(u"saved_windows"_q);
		CHECK(domain.local().start(domain.local().prepareOpen(QByteArray()))
			  == Storage::StartResult::Success);
		CHECK(domain.local().setPasscode("passcode", {})
			  == Storage::SetPasscodeResult::Success);
		// The key file is written on a background thread.
		Storage::details::Sync();
	}
	auto relaunched = Main::Domain(u"saved_windows"_q);
	const auto locked = (relaunched.local().start(
							 relaunched.local().prepareOpen(QByteArray()))
						 != Storage::StartResult::Success);
	CHECK(locked);
	// The app lock is already known before the domain starts.
	CHECK(relaunched.local().hasLocalPasscode());

	auto window = Window::SavedWindow();
	window.title = u"Private chat"_q;
	auto stored = std::vector<Window::SavedWindow>{window};
	auto rewrites = 0;
	const auto rewrite = [&] { ++rewrites; };

	Window::details::RewriteStoredSavedWindowsOnLockedLaunch(stored, false,
															 rewrite);

	CHECK_EQ(rewrites, 0);
	CHECK(stored.front().title == u"Private chat"_q);

	Window::details::RewriteStoredSavedWindowsOnLockedLaunch(stored, locked,
															 rewrite);

	CHECK_EQ(rewrites, 1);
	CHECK(stored.front().title.isEmpty());

	Window::details::RewriteStoredSavedWindowsOnLockedLaunch(stored, locked,
															 rewrite);

	CHECK_EQ(rewrites, 1);
}
