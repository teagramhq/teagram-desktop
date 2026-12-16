/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_domain_policy.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_domain.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <functional>
#include <type_traits>
#include <utility>
#include <vector>

static_assert(!std::is_default_constructible_v<Main::PendingLinkedServer>);
static_assert(!std::is_aggregate_v<Main::PendingLinkedServer>);
static_assert(!std::is_default_constructible_v<Storage::AccountsWriteSnapshot>);

TEST_CASE(SignupInviteSlotSelectionSkipsSessionedAccounts) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
}

TEST_CASE(ReenrollmentAccountsAreNotReusableAtTheAccountLimit) {
	using Main::details::CanReuseSessionlessAccount;

	CHECK(CanReuseSessionlessAccount(false, true, false, false));
	CHECK(!CanReuseSessionlessAccount(false, true, true, false));
	CHECK(!CanReuseSessionlessAccount(false, true, false, true));
	CHECK(!CanReuseSessionlessAccount(true, true, false, false));
	CHECK(!CanReuseSessionlessAccount(false, false, false, false));
}

TEST_CASE(ReenrollmentAccountsAreNotChosenForActivation) {
	using Main::details::AccountActivationSlot;
	using Main::details::SelectAccountForActivation;

	const auto slots = std::vector<AccountActivationSlot>{
		{.index = 0, .reenrollmentPending = true},
		{.index = 1, .cleanupInProgress = true},
		{.index = 2},
	};
	const auto selected = SelectAccountForActivation(0, slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 2);
	}
	CHECK(SelectAccountForActivation(2, slots) == selected);
	CHECK(SelectAccountForActivation(1, slots) == selected);

	const auto reserved = std::vector<AccountActivationSlot>{
		{.index = 0, .reenrollmentPending = true},
		{.index = 1, .cleanupInProgress = true},
	};
	CHECK(!SelectAccountForActivation(0, reserved));
}

TEST_CASE(SignupInviteSlotSelectionFailsWhenAllSlotsAreUnavailable) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = false},
	};
	CHECK(!SelectSignupInviteSlot(slots).has_value());
}

TEST_CASE(SignupInviteSlotSelectionRequiresAnUnsessionedDefaultOriginSlot) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.sameEnvironment = false, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = false},
		{.sameEnvironment = true, .defaultServer = true, .blocked = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 3U);
	}
}

TEST_CASE(SignupInviteMayBeRetainedOnlyBeforeEnrollmentOrOnDefaultOrigin) {
	using Main::details::CanReceiveDefaultServerSignupInvite;

	CHECK(CanReceiveDefaultServerSignupInvite(false, false, false));
	CHECK(CanReceiveDefaultServerSignupInvite(true, true, false));
	CHECK(!CanReceiveDefaultServerSignupInvite(true, false, false));
	CHECK(!CanReceiveDefaultServerSignupInvite(false, false, true));
}

TEST_CASE(SignupInviteSlotReuseDeliversSecretToOpenPrimaryIntro) {
	using Main::details::DeliverSignupInviteToIntro;
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SelectSignupInviteWindow;
	using Main::details::SignupInviteSlot;
	struct IntroStub {
		QString secret;
		bool hasIntro() const { return true; }
		bool setSignupInviteSecret(const QString &value) {
			secret = value;
			return true;
		}
	};
	struct AccountStub {
		QString pendingInvite;
		void setPendingSignupInvite(const QString &value) {
			pendingInvite = value;
		}
	};

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	auto primaryWindow = IntroStub();
	auto primaryWindowLookups = 0;
	const auto window = SelectSignupInviteWindow(
		static_cast<IntroStub *>(nullptr), true, [&] {
			++primaryWindowLookups;
			return &primaryWindow;
		});
	CHECK(window == &primaryWindow);
	CHECK_EQ(primaryWindowLookups, 1);
	const auto secret = u"signup-secret"_q;
	auto account = AccountStub();
	if (selected && window) {
		CHECK(*selected == 1U);
		DeliverSignupInviteToIntro(
			false, window->hasIntro(),
			[&] { return window->setSignupInviteSecret(secret); },
			[&] { account.setPendingSignupInvite(secret); });
	}
	CHECK_EQ(primaryWindow.secret, secret);
	CHECK(account.pendingInvite.isEmpty());
}

TEST_CASE(SignupInviteQueuesWhenNoIntroIsOpen) {
	using Main::details::DeliverSignupInviteToIntro;

	auto liveIntroCalled = false;
	auto pendingInvite = QString();
	DeliverSignupInviteToIntro(
		false, false,
		[&] {
			liveIntroCalled = true;
			return false;
		},
		[&] { pendingInvite = u"signup-secret"_q; });
	CHECK(!liveIntroCalled);
	CHECK_EQ(pendingInvite, u"signup-secret"_q);
}

TEST_CASE(PendingConfirmedLinkWaitsForAnUnlockedMainWindow) {
	using Main::details::CanOpenPendingConfirmedLink;

	CHECK(CanOpenPendingConfirmedLink(true, false, false));
	CHECK(!CanOpenPendingConfirmedLink(true, true, false));
	CHECK(!CanOpenPendingConfirmedLink(true, false, true));
	CHECK(!CanOpenPendingConfirmedLink(false, false, false));
}

TEST_CASE(AccountsWriteRetriesUntilSuccessWithoutShowingFailure) {
	using Main::details::WriteAccountsWithRetries;

	struct StorageStub {
		int writeAttempts = 0;
		bool beginWriteOperation() { return true; }
		bool writeAccounts(bool sync) {
			CHECK(sync);
			return ++writeAttempts == 3;
		}
	};
	auto storage = StorageStub();
	auto failedAttempts = std::vector<int>();
	auto failureToastCount = 0;
	const auto succeeded = WriteAccountsWithRetries(
		storage, [&](int attempt) { failedAttempts.push_back(attempt); },
		[&] { ++failureToastCount; });

	CHECK(succeeded);
	CHECK_EQ(storage.writeAttempts, 3);
	CHECK(failedAttempts == (std::vector<int>{1, 2}));
	CHECK_EQ(failureToastCount, 0);
}

TEST_CASE(AccountsWriteShowsFailureAfterExhaustingRetries) {
	using Main::details::WriteAccountsWithRetries;

	struct StorageStub {
		int writeAttempts = 0;
		bool beginWriteOperation() { return true; }
		bool writeAccounts(bool sync) {
			CHECK(sync);
			++writeAttempts;
			return false;
		}
	};
	auto storage = StorageStub();
	auto failedAttempts = std::vector<int>();
	auto failureToastCount = 0;
	const auto succeeded = WriteAccountsWithRetries(
		storage, [&](int attempt) { failedAttempts.push_back(attempt); },
		[&] { ++failureToastCount; });

	CHECK(!succeeded);
	CHECK_EQ(storage.writeAttempts, 3);
	CHECK(failedAttempts == (std::vector<int>{1, 2, 3}));
	CHECK_EQ(failureToastCount, 1);
}

TEST_CASE(AccountsWriteRetryFailureCompletesOnMainScheduler) {
	using Main::details::WriteAccountsWithRetriesAsync;

	struct StorageStub {
		int *writeAttempts = nullptr;
		int *leaseAttempts = nullptr;
		bool beginWriteOperation() {
			++*leaseAttempts;
			return true;
		}
		bool writeAccounts(bool sync) {
			CHECK(sync);
			++*writeAttempts;
			return false;
		}
	};
	auto writeAttempts = 0;
	auto leaseAttempts = 0;
	auto failedAttempts = std::vector<int>();
	auto worker = std::function<void()>();
	auto main = std::function<void()>();
	auto completed = false;
	auto succeeded = false;

	WriteAccountsWithRetriesAsync(
		[&](auto task) { worker = std::move(task); },
		[&](auto task) { main = std::move(task); },
		StorageStub{&writeAttempts, &leaseAttempts},
		[&](int attempt) { failedAttempts.push_back(attempt); },
		[&](bool result) {
			completed = true;
			succeeded = result;
		});

	CHECK_EQ(writeAttempts, 0);
	CHECK(!completed);
	CHECK(static_cast<bool>(worker));
	worker();

	CHECK_EQ(writeAttempts, 3);
	CHECK_EQ(leaseAttempts, 3);
	CHECK(failedAttempts == (std::vector<int>{1, 2, 3}));
	CHECK(!completed);
	CHECK(static_cast<bool>(main));
	main();

	CHECK(completed);
	CHECK(!succeeded);
}

TEST_CASE(AccountsWriteWorkerDoesNotWriteAfterStorageShutdown) {
	using Main::details::WriteAccountsWithRetriesAsync;

	auto gate = Storage::details::WriteOperationGate();
	gate.stop([] {});
	auto writeAttempts = 0;
	auto leaseAttempts = 0;
	struct StorageStub {
		Storage::details::WriteOperationGate *gate = nullptr;
		int *writeAttempts = nullptr;
		int *leaseAttempts = nullptr;
		Storage::details::WriteOperation beginWriteOperation() {
			++*leaseAttempts;
			return gate->begin();
		}
		bool writeAccounts(bool sync) {
			CHECK(sync);
			++*writeAttempts;
			return false;
		}
	};
	auto storage = StorageStub{&gate, &writeAttempts, &leaseAttempts};
	auto worker = std::function<void()>();
	auto main = std::function<void()>();
	auto completed = false;
	auto succeeded = true;

	WriteAccountsWithRetriesAsync([&](auto task) { worker = std::move(task); },
								  [&](auto task) { main = std::move(task); },
								  std::move(storage), [](int) {},
								  [&](bool result) {
									  completed = true;
									  succeeded = result;
								  });

	CHECK(static_cast<bool>(worker));
	worker();
	CHECK_EQ(leaseAttempts, 1);
	CHECK_EQ(writeAttempts, 0);
	CHECK(static_cast<bool>(main));
	main();
	CHECK(completed);
	CHECK(!succeeded);
}

TEST_CASE(SupersededAccountWriteSnapshotDoesNotOverwriteNewerState) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	{
		auto domain = Main::Domain(u"accounts-write-snapshot"_q);
		domain.local().startFromScratch();
		auto oldSnapshot = domain.local().prepareAccountsWrite();
		domain.activateFromStorage(99);
		auto newSnapshot = domain.local().prepareAccountsWrite();
		CHECK(newSnapshot.writeAccounts(true));

		const auto destination
			= QDir(directory.path())
				  .filePath(u"tdata/key_accounts-write-snapshots"_q);
		auto read = [&] {
			auto file = QFile(destination);
			CHECK(file.open(QIODevice::ReadOnly));
			return file.readAll();
		};
		const auto before = read();
		CHECK(!before.isEmpty());

		CHECK(oldSnapshot.writeAccounts(true));
		CHECK_EQ(read(), before);
	}
	CHECK(QDir::setCurrent(originalPath));
}

TEST_CASE(AccountsWriteRetriesObserveARealDiskFailure) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	{
		auto domain = Main::Domain(u"accounts-write-failure"_q);
		domain.local().startFromScratch();
		CHECK(!domain.accounts().empty());

		const auto destination
			= QDir(directory.path())
				  .filePath(u"tdata/key_accounts-write-failure"_q);
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			const auto blocked = destination + suffix;
			QFile::remove(blocked);
			CHECK(QDir().mkpath(blocked));
		}
		CHECK(!domain.local().writeAccounts(true));

		struct StorageWriter {
			Storage::Domain &domain;
			int writeAttempts = 0;
			bool beginWriteOperation() { return true; }
			bool writeAccounts(bool sync) {
				CHECK(sync);
				++writeAttempts;
				return domain.writeAccounts(sync);
			}
		};
		auto storage = StorageWriter{domain.local()};
		auto failedAttempts = std::vector<int>();
		auto failureToastCount = 0;
		const auto succeeded = Main::details::WriteAccountsWithRetries(
			storage, [&](int attempt) { failedAttempts.push_back(attempt); },
			[&] { ++failureToastCount; });

		CHECK(!succeeded);
		CHECK_EQ(storage.writeAttempts, 3);
		CHECK(failedAttempts == (std::vector<int>{1, 2, 3}));
		CHECK_EQ(failureToastCount, 1);
		Storage::details::Sync();
	}
	CHECK(QDir::setCurrent(originalPath));
}
