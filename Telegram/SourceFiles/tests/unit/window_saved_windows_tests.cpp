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

class RestoreHost final : public base::has_weak_ptr {
  public:
	void beginRestore() {
		Window::details::SavedWindowsRestore<RestoreHost>::Begin(this);
	}

	[[nodiscard]] bool quitting() const { return _quitting; }
	[[nodiscard]] bool passcodeLocked() const { return _locked.current(); }
	[[nodiscard]] rpl::producer<bool> passcodeLockValue() const {
		return _locked.value();
	}
	void hideOffer() { ++_offersHidden; }
	[[nodiscard]] RestoringAccount *
	accountFor(const Window::SavedWindow &data) {
		switch (data.accountIndex) {
		case 0:
			return &_restored;
		case 1:
			return &_failed;
		case 2:
			return &_ready;
		}
		return nullptr;
	}
	void startStep(Window::SavedWindow &&data) {
		CHECK(!_toRestore.empty());
		_started.push_back(data.accountIndex);
	}
	void checkRestoreFinished() { ++_finishedChecks; }

	RestoringAccount _restored{true};
	RestoringAccount _failed{true};
	RestoringAccount _ready{false};
	std::vector<Window::SavedWindow> _toRestore;
	std::vector<Window::SavedWindow> _undecided;
	std::vector<int> _started;
	int _offersHidden = 0;
	int _finishedChecks = 0;
	bool _restoring = false;
	bool _quitting = false;
	bool _waitingForUnlock = false;
	rpl::variable<bool> _locked = false;
	rpl::lifetime _lifetime;
};

[[nodiscard]] Window::SavedWindow WindowOfAccount(int accountIndex) {
	auto result = Window::SavedWindow();
	result.accountIndex = accountIndex;
	return result;
}

} // namespace

TEST_CASE(SessionRestoreRequestIsDroppedWhenTheRestoreFails) {
	auto restored = RestoringAccount(true);
	auto failed = RestoringAccount(true);
	auto lifetime = rpl::lifetime();
	auto restoredCalls = 0;
	auto failedCalls = 0;
	Window::details::WhenSessionRestored(
		&restored, [&] { ++restoredCalls; }, lifetime);
	Window::details::WhenSessionRestored(
		&failed, [&] { ++failedCalls; }, lifetime);

	restored.finishRestore(true);
	restored.finishRestore(true);
	failed.finishRestore(false);
	failed.finishRestore(true);

	CHECK_EQ(restoredCalls, 1);
	CHECK_EQ(failedCalls, 0);
}

TEST_CASE(SavedWindowsWaitForTheirAccountsSessionRestore) {
	auto host = RestoreHost();
	host._undecided = {WindowOfAccount(0)};
	host._toRestore = {WindowOfAccount(1), WindowOfAccount(2),
					   WindowOfAccount(0), WindowOfAccount(3)};
	const auto deliver = [] { QCoreApplication::processEvents(); };

	host.beginRestore();

	CHECK(host._restoring);
	CHECK_EQ(host._offersHidden, 1);
	CHECK(host._undecided.empty());
	CHECK((host._started == std::vector<int>{2, 3}));
	CHECK_EQ(int(host._toRestore.size()), 3);
	CHECK_EQ(host._finishedChecks, 1);

	host.beginRestore();

	CHECK_EQ(host._offersHidden, 1);
	CHECK_EQ(host._finishedChecks, 1);

	host._failed.finishRestore(false);
	deliver();

	CHECK((host._started == std::vector<int>{2, 3, 1}));
	CHECK_EQ(int(host._toRestore.size()), 2);
	CHECK_EQ(host._finishedChecks, 2);

	host._restored.finishRestore(true);
	deliver();

	CHECK((host._started == std::vector<int>{2, 3, 1, 0, 0}));
	CHECK(host._toRestore.empty());
	CHECK_EQ(host._finishedChecks, 3);
}

TEST_CASE(SavedWindowsAreNotRestoredWhileQuitting) {
	auto host = RestoreHost();
	host._quitting = true;
	host._toRestore = {WindowOfAccount(2)};

	host.beginRestore();

	CHECK(!host._restoring);
	CHECK(host._started.empty());
	CHECK_EQ(int(host._toRestore.size()), 1);
}

TEST_CASE(SavedWindowsStayQueuedWhileThePasscodeLockIsOn) {
	auto host = RestoreHost();
	host._toRestore = {WindowOfAccount(0), WindowOfAccount(1)};
	const auto deliver = [] { QCoreApplication::processEvents(); };

	host.beginRestore();
	host._locked = true;
	host._restored.finishRestore(true);
	deliver();
	host._failed.finishRestore(true);
	deliver();

	CHECK(host._started.empty());
	CHECK_EQ(int(host._toRestore.size()), 2);
	CHECK_EQ(host._finishedChecks, 1);

	host._locked = false;
	deliver();

	CHECK((host._started == std::vector<int>{0, 1}));
	CHECK(host._toRestore.empty());

	host._locked = true;
	host._locked = false;
	deliver();

	CHECK((host._started == std::vector<int>{0, 1}));
}

TEST_CASE(SavedWindowsAreKeptWhenQuittingDuringASessionRestore) {
	auto host = RestoreHost();
	host._toRestore = {WindowOfAccount(0)};

	host.beginRestore();
	host._quitting = true;
	host._restored.finishRestore(true);
	QCoreApplication::processEvents();

	CHECK(host._started.empty());
	CHECK_EQ(int(host._toRestore.size()), 1);
	CHECK_EQ(host._finishedChecks, 1);
}
