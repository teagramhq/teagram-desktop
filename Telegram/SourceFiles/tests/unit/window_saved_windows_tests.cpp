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

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

#include <thread>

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

	CHECK(domain.local().setPasscode("passcode")
		  == Storage::PasscodeChangeResult::Saved);

	CHECK_EQ(rewrites, 1);
	CHECK(saved.front().title.isEmpty());

	CHECK(domain.local().setPasscode(QByteArray())
		  == Storage::PasscodeChangeResult::Saved);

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
		CHECK(domain.local().setPasscode("passcode")
			  == Storage::PasscodeChangeResult::Saved);
		// The key file is written on a background thread.
		Storage::details::Sync();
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

// A reopened window looks its saved peers up only in the session matched here.
TEST_CASE(SavedWindowDoesNotMatchTheSameSlotAndUserOnAnotherServer) {
	using Window::details::SavedWindowMatchesSession;
	auto window = Window::SavedWindow();
	window.userPeer = 7;
	window.server = "a.example|443|1";

	CHECK(SavedWindowMatchesSession(window, 7, "a.example|443|1"));
	CHECK(!SavedWindowMatchesSession(window, 7, "b.example|443|2"));
	CHECK(!SavedWindowMatchesSession(window, 7, "a.example|443|2"));
	CHECK(!SavedWindowMatchesSession(window, 7, QByteArray()));
	CHECK(!SavedWindowMatchesSession(window, 8, "a.example|443|1"));

	// Saved by a version that did not record the server.
	window.server = QByteArray();
	CHECK(!SavedWindowMatchesSession(window, 7, "a.example|443|1"));
}

TEST_CASE(SavedWindowTitlesAreRedactedWhileTheFirstPasscodeIsBeingSaved) {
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
	auto windows = std::vector<Window::SavedWindow>{window};
	Window::details::RedactSavedWindowTitlesForStorage(windows, domain.local());
	CHECK(windows.front().title == u"Private chat"_q);

	auto worker = Fn<void()>();
	domain.local().setAccountsWriteAsyncRunnerForTest(
		[&](Fn<void()> task) { worker = std::move(task); });
	domain.local().setPasscodeAsync("passcode",
									[](Storage::PasscodeChangeResult) {});
	CHECK(!domain.local().hasLocalPasscode());
	Window::details::RedactSavedWindowTitlesForStorage(windows, domain.local());
	CHECK(windows.front().title.isEmpty());

	CHECK(static_cast<bool>(worker));
	if (worker) {
		std::thread(base::take(worker)).join();
		QCoreApplication::processEvents();
	}
}
