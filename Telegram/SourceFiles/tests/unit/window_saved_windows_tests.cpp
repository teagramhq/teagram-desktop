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

#include <set>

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
	CHECK(domain.local().start(QByteArray()) == Storage::StartResult::Success);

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

	domain.local().setPasscode("passcode");

	CHECK_EQ(rewrites, 1);
	CHECK(saved.front().title.isEmpty());

	domain.local().setPasscode(QByteArray());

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
		CHECK(domain.local().start(QByteArray())
			  == Storage::StartResult::Success);
		domain.local().setPasscode("passcode");
		// The key file is written on a background thread.
		CHECK(Storage::details::Sync());
	}
	auto relaunched = Main::Domain(u"saved_windows"_q);
	const auto locked = (relaunched.local().start(QByteArray())
						 != Storage::StartResult::Success);
	CHECK(locked);
	CHECK(!relaunched.local().hasLocalPasscode());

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

TEST_CASE(SavedWindowsWaitForTheirAccountsSessionRestore) {
	const auto window = [](int accountIndex) {
		auto result = Window::SavedWindow();
		result.accountIndex = accountIndex;
		return result;
	};
	auto queued
		= std::vector<Window::SavedWindow>{window(0), window(1), window(2)};
	auto restoring = std::set<int>{0, 1};
	auto started = std::vector<int>();
	const auto run = [&] {
		Window::details::StartReadySavedWindows(
			queued,
			[&](const Window::SavedWindow &data) {
				return restoring.contains(data.accountIndex);
			},
			[&](Window::SavedWindow &&data) {
				CHECK(!queued.empty());
				started.push_back(data.accountIndex);
			});
	};

	run();
	CHECK(started == std::vector<int>{2});
	CHECK(queued.size() == 2);

	restoring.erase(1);
	run();
	CHECK((started == std::vector<int>{2, 1}));
	CHECK(queued.size() == 1);

	restoring.erase(0);
	run();
	CHECK((started == std::vector<int>{2, 1, 0}));
	CHECK(queued.empty());
}
