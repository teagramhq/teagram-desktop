/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/weak_ptr.h"
#include "main/main_domain.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_domain.h"
#include "window/window_saved_windows.h"

#include <QtCore/QCoreApplication>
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

namespace {

class RestoringAccount final {
  public:
	explicit RestoringAccount(bool pending) : _pending(pending) {}

	[[nodiscard]] bool storedSessionRestorePending() const { return _pending; }
	[[nodiscard]] rpl::producer<> sessionRestored() const {
		return _restored.events();
	}
	[[nodiscard]] rpl::producer<> sessionRestoreFailed() const {
		return _failed.events();
	}
	void finishRestore(bool success) {
		_pending = false;
		(success ? _restored : _failed).fire({});
	}

  private:
	rpl::event_stream<> _restored;
	rpl::event_stream<> _failed;
	bool _pending = false;
};

} // namespace

TEST_CASE(SavedWindowsWaitForTheirAccountsSessionRestore) {
	const auto window = [](int accountIndex) {
		auto result = Window::SavedWindow();
		result.accountIndex = accountIndex;
		return result;
	};
	auto restored = RestoringAccount(true);
	auto failed = RestoringAccount(true);
	auto ready = RestoringAccount(false);
	auto queued = std::vector<Window::SavedWindow>{
		window(0), window(1), window(2), window(0), window(3)};
	auto started = std::vector<int>();
	auto finishedChecks = 0;
	auto guard = base::has_weak_ptr();
	auto lifetime = rpl::lifetime();
	const auto deliver = [] { QCoreApplication::processEvents(); };

	Window::details::StartSavedWindowsAsSessionsRestore(
		queued,
		[&](const Window::SavedWindow &data) -> RestoringAccount * {
			switch (data.accountIndex) {
			case 0:
				return &restored;
			case 1:
				return &failed;
			case 2:
				return &ready;
			}
			return nullptr;
		},
		[&](Window::SavedWindow &&data) {
			CHECK(!queued.empty());
			started.push_back(data.accountIndex);
		},
		[&] { ++finishedChecks; }, &guard, lifetime);

	CHECK((started == std::vector<int>{2, 3}));
	CHECK_EQ(int(queued.size()), 3);
	CHECK_EQ(finishedChecks, 1);

	failed.finishRestore(false);
	deliver();

	CHECK((started == std::vector<int>{2, 3, 1}));
	CHECK_EQ(int(queued.size()), 2);
	CHECK_EQ(finishedChecks, 2);

	restored.finishRestore(true);
	deliver();

	CHECK((started == std::vector<int>{2, 3, 1, 0, 0}));
	CHECK(queued.empty());
	CHECK_EQ(finishedChecks, 3);
}
