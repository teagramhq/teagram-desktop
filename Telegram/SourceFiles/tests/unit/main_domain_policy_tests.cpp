/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/bytes.h"
#include "core/mac_protected_path_access.h"
#include "main/main_app_config.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_domain_accounts_write.h"
#include "main/main_domain_passcode.h"
#include "main/main_domain_policy.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtp_instance.h"
#include "storage/storage_account.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_domain.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QEventLoop>
#include <QtCore/QMutex>
#include <QtCore/QSemaphore>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QWaitCondition>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif // Q_OS_UNIX

namespace Local {

int resetCallCountForTest();
void clearResetCallCountForTest();
void setAppQuittingForTest(bool quitting);

} // namespace Local

namespace {

constexpr char kLinkedPinTestKey[]
	= "-----BEGIN RSA PUBLIC KEY-----\n"
	  "MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n"
	  "5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n"
	  "62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n"
	  "+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n"
	  "t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n"
	  "5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n"
	  "-----END RSA PUBLIC KEY-----";

} // namespace

static_assert(!std::is_default_constructible_v<Main::PendingLinkedServer>);
static_assert(!std::is_aggregate_v<Main::PendingLinkedServer>);
static_assert(!std::is_default_constructible_v<Storage::AccountsWriteSnapshot>);

TEST_CASE(LastLogoutWithALinkedServerWindowOpenKeepsTheAppRunning) {
	using Main::details::OtherWindowKeepsAppRunning;
	// The only account logged out and the linked server's window is open.
	CHECK(OtherWindowKeepsAppRunning({{.primary = true}}, 0));
	CHECK(!OtherWindowKeepsAppRunning({}, 0));
	CHECK(!OtherWindowKeepsAppRunning({{.primary = false}}, 0));
	CHECK(!OtherWindowKeepsAppRunning({{.primary = true, .closing = true}}, 0));
}

TEST_CASE(OnlySignedInWindowKeepsTheAppRunningBesideASignedInAccount) {
	using Main::details::OtherWindowKeepsAppRunning;
	CHECK(OtherWindowKeepsAppRunning(
		{{.primary = true}, {.primary = true, .hasSession = true}}, 1));
	// The signed-in account need not have a window of its own.
	CHECK(!OtherWindowKeepsAppRunning({{.primary = true}}, 1));
	CHECK(!OtherWindowKeepsAppRunning({{.hasSession = true}}, 1));
	CHECK(!OtherWindowKeepsAppRunning(
		{{.primary = true, .closing = true, .hasSession = true}}, 1));
}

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

TEST_CASE(DefaultServerLinkSelectsAnAvailablePinnedAccount) {
	using Main::details::DefaultServerLinkAccountSlot;
	using Main::details::SelectDefaultServerLinkAccount;

	const auto slots = std::vector<DefaultServerLinkAccountSlot>{
		{.hasSession = true, .sameEnvironment = true},
		{.sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true, .blocked = true},
		{.sameEnvironment = true,
		 .defaultServer = true,
		 .serverReenrollmentReserved = true},
	};
	const auto selected = SelectDefaultServerLinkAccount(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
}

TEST_CASE(DefaultServerLinkPrefersAnAuthorizedPinnedAccount) {
	using Main::details::DefaultServerLinkAccountSlot;
	using Main::details::SelectDefaultServerLinkAccount;

	const auto slots = std::vector<DefaultServerLinkAccountSlot>{
		{.sameEnvironment = true, .defaultServer = true},
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.hasSession = true, .sameEnvironment = false, .defaultServer = true},
		{.hasSession = true,
		 .sameEnvironment = true,
		 .defaultServer = true,
		 .serverReenrollmentReserved = true},
	};
	const auto selected = SelectDefaultServerLinkAccount(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
	CHECK(!SelectDefaultServerLinkAccount({
		{.sameEnvironment = false, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true, .blocked = true},
	}));
}

TEST_CASE(ReenrollmentAccountsAreNotReusableAtTheAccountLimit) {
	using Main::details::CanReuseSessionlessAccount;

	CHECK(CanReuseSessionlessAccount(false, true, false, false));
	CHECK(!CanReuseSessionlessAccount(false, true, true, false));
	CHECK(!CanReuseSessionlessAccount(true, true, false, false));
	CHECK(!CanReuseSessionlessAccount(false, false, false, false));
	CHECK(!CanReuseSessionlessAccount(false, true, false, true));
}

TEST_CASE(ReenrollmentAccountsAreNotChosenForActivation) {
	using Main::details::AccountActivationSlot;
	using Main::details::SelectAccountForActivation;

	const auto slots = std::vector<AccountActivationSlot>{
		{.index = 0, .serverReenrollmentReserved = true},
		{.index = 1, .serverReenrollmentReserved = true},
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
		{.index = 0, .serverReenrollmentReserved = true},
		{.index = 1, .serverReenrollmentReserved = true},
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

TEST_CASE(DefaultSignupInviteReachesTheOpenSessionlessDefaultIntro) {
	using Main::details::DeliverSignupInviteToIntro;
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .hasOpenIntro = true},
		{.sameEnvironment = true, .defaultServer = true, .hasOpenIntro = true},
	};
	auto intros = std::vector<QString>(slots.size());
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		DeliverSignupInviteToIntro(
			false, slots[*selected].hasOpenIntro,
			[&] {
				intros[*selected] = u"signup-secret"_q;
				return true;
			},
			[] { CHECK(false); });
	}
	CHECK(intros[0].isEmpty());
	CHECK(intros[1].isEmpty());
	CHECK_EQ(intros[2], u"signup-secret"_q);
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

TEST_CASE(AppConfigRefreshWaitsForReenrollmentResumeBeforeSignup) {
	struct InstanceStub {
		MTP::ServerEnrollmentGate *gate = nullptr;

		[[nodiscard]] bool isServerEnrollmentNetworkAllowed() const {
			return gate->networkAllowed();
		}
		[[nodiscard]] auto resumed() const { return gate->resumed(); }
	};

	auto gate = MTP::ServerEnrollmentGate(true);
	const auto instance = InstanceStub{.gate = &gate};
	auto lifetime = rpl::lifetime();
	auto events = std::vector<QString>();
	Main::details::RefreshAppConfigWhenServerReady(
		&instance, [&] { events.push_back(u"config"_q); }, lifetime);
	CHECK(events.empty());

	const auto committed = MTP::CommitServerEnrollment(
		[] { return true; }, [] { return true; },
		[&] { gate.resumeIf(true, [&] { CHECK(gate.start()); }, [] {}); });
	CHECK(committed);
	CHECK(events == (std::vector<QString>{u"config"_q}));

	events.push_back(u"signup"_q);
	CHECK(events == (std::vector<QString>{u"config"_q, u"signup"_q}));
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

TEST_CASE(DelayedAccountsWriteDropsReplyAfterDomainDestruction) {
	struct StoppedStorage {
		bool beginWriteOperation() const { return false; }
		bool writeAccounts(bool) const {
			CHECK(false);
			return false;
		}
	};
	auto domain = std::optional<Main::Domain>(std::in_place, u"original"_q);
	auto workers = std::vector<std::function<void()>>();
	const auto schedule = [&](auto onComplete) {
		Main::details::ScheduleDomainAccountsWrite(
			&*domain, [&](auto task) { workers.push_back(std::move(task)); },
			StoppedStorage(), [](int) { CHECK(false); }, std::move(onComplete));
	};
	auto originalCompleted = false;
	schedule([&](bool) { originalCompleted = true; });

	// Reuse the address so a guard created by the worker would attach
	// to the replacement domain and deliver the old reply.
	domain.emplace(u"replacement"_q);
	auto loop = QEventLoop();
	auto replacementCompleted = false;
	schedule([&](bool succeeded) {
		CHECK(!succeeded);
		replacementCompleted = true;
		loop.quit();
	});
	CHECK(workers.size() == 2U);
	auto thread = std::thread([&] {
		for (auto &worker : workers) {
			worker();
		}
	});
	thread.join();
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	CHECK(replacementCompleted);
	CHECK(!originalCompleted);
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
		CHECK(domain.local().writeAccounts(newSnapshot, true));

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

		CHECK(!domain.local().writeAccounts(oldSnapshot, true));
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

TEST_CASE(FailedLatestAccountWriteReschedulesAfterDelayedOlderWorker) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-write-reschedule"_q;
	auto delayedOldWorker = std::function<void()>();
	auto delayedOldCompletion = std::function<void()>();
	auto delayedOldSucceeded = false;
	auto retrySnapshot = std::optional<Storage::AccountsWriteSnapshot>();
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		const auto oldSnapshot = domain.local().prepareAccountsWrite();
		Main::details::WriteAccountsWithRetriesAsync(
			[&](auto task) { delayedOldWorker = std::move(task); },
			[&](auto task) { delayedOldCompletion = std::move(task); },
			Main::details::MakeAsyncAccountsWriteSnapshotAdapter(domain.local(),
																 oldSnapshot),
			[](int) {},
			[&](bool succeeded) { delayedOldSucceeded = succeeded; });
		auto added = std::make_unique<Main::Account>(&domain, dataName, 1);
		domain.accountAddedInStorage({.index = 1, .account = std::move(added)});
		auto latestSnapshot = domain.local().prepareAccountsWrite();
		const auto keyPath
			= QDir(directory.path())
				  .filePath(u"tdata/key_accounts-write-reschedule"_q);
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			const auto blocked = keyPath + suffix;
			QFile::remove(blocked);
			CHECK(QDir().mkpath(blocked));
		}
		CHECK(!domain.local().writeAccounts(latestSnapshot, true));
		Main::details::RetryAccountsWriteAfterFailure(false, [&] {
			retrySnapshot = domain.local().prepareAccountsWrite();
		});
		CHECK(retrySnapshot.has_value());
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			CHECK(QDir(keyPath + suffix).removeRecursively());
		}
		CHECK(static_cast<bool>(delayedOldWorker));
		if (delayedOldWorker) {
			delayedOldWorker();
		}
		CHECK(static_cast<bool>(delayedOldCompletion));
		if (delayedOldCompletion) {
			delayedOldCompletion();
		}
		CHECK(delayedOldSucceeded);
		CHECK(retrySnapshot
			  && domain.local().writeAccounts(*retrySnapshot, true));
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(QByteArray())
			  == Storage::StartResult::Success);
		CHECK_EQ(int(restarted.accounts().size()), 2);
	}
}

TEST_CASE(AsyncPasscodeChangePublishesAfterAccountsWrite) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-async"_q;
	const auto passcode = QByteArray("async-passcode");
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		auto passcodeSignals = 0;
		auto lifetime = rpl::lifetime();
		domain.local().localPasscodeChanged()
			| rpl::on_next([&] { ++passcodeSignals; }, lifetime);
		auto completed = false;
		auto result = Storage::PasscodeChangeResult::WriteFailed;
		auto loop = QEventLoop();
		QTimer::singleShot(5000, &loop, &QEventLoop::quit);
		domain.local().setPasscodeAsync(
			passcode, [&](Storage::PasscodeChangeResult changed) {
				completed = true;
				result = changed;
				loop.quit();
			});
		CHECK(domain.local().checkPasscode(QByteArray()));
		CHECK(!domain.local().checkPasscode(passcode));
		CHECK_EQ(passcodeSignals, 0);
		if (!completed) {
			loop.exec();
		}
		CHECK(completed);
		CHECK(result == Storage::PasscodeChangeResult::Saved);
		CHECK_EQ(passcodeSignals, 1);
		CHECK(domain.local().checkPasscode(passcode));
		CHECK(!domain.local().checkPasscode(QByteArray()));
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(passcode)
			  == Storage::StartResult::Success);
		CHECK(restarted.local().checkPasscode(passcode));
	}
}

TEST_CASE(AsyncPasscodeChangeSurvivesAccountSnapshotInterleavingAndRestart) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-interleaving"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode(oldPasscode)
			  == Storage::PasscodeChangeResult::Saved);

		auto workers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		const auto runWorker = [&](std::size_t index) {
			auto task = std::move(workers[index]);
			auto worker
				= std::thread([task = std::move(task)]() mutable { task(); });
			worker.join();
		};

		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		auto passcodeDone = false;
		auto passcodeResult = Storage::PasscodeChangeResult::WriteFailed;
		domain.local().setPasscodeAsync(
			newPasscode, [&](Storage::PasscodeChangeResult result) {
				passcodeDone = true;
				passcodeResult = result;
				loop.quit();
			});
		CHECK_EQ(int(workers.size()), 1);
		if (!workers.empty()) {
			runWorker(0);
		}
		// The first write is on disk, but its main-thread completion has not
		// run. An account switch writes a newer snapshot in this window.
		const auto accountSnapshot = domain.local().prepareAccountsWrite();
		CHECK(accountSnapshot.writeAccountsResult(true)
			  == Storage::AccountsWriteResult::Written);
		if (!passcodeDone) {
			timeout.start(5000);
			loop.exec();
		}
		CHECK(passcodeDone);
		CHECK(passcodeResult == Storage::PasscodeChangeResult::Saved);
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(newPasscode)
			  == Storage::StartResult::Success);
		CHECK(restarted.local().checkPasscode(newPasscode));
		CHECK(!restarted.local().checkPasscode(oldPasscode));
	}
}

TEST_CASE(AsyncPasscodeFailureInvalidatesPendingAccountSnapshot) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-failed-interleaving"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode(oldPasscode)
			  == Storage::PasscodeChangeResult::Saved);

		auto workers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		const auto runWorker = [&](std::size_t index) {
			auto task = std::move(workers[index]);
			auto worker
				= std::thread([task = std::move(task)]() mutable { task(); });
			worker.join();
		};

		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		auto passcodeDone = false;
		auto passcodeResult = Storage::PasscodeChangeResult::Saved;
		domain.local().setPasscodeAsync(
			newPasscode, [&](Storage::PasscodeChangeResult result) {
				passcodeDone = true;
				passcodeResult = result;
				loop.quit();
			});
		CHECK_EQ(int(workers.size()), 1);
		const auto lateSnapshot = domain.local().prepareAccountsWrite();
		auto lateWorker = Fn<void()>();
		auto lateCompletion = Fn<void()>();
		auto lateWriteSucceeded = false;
		Main::details::WriteAccountsWithRetriesAsync(
			[&](auto task) { lateWorker = std::move(task); },
			[&](auto task) { lateCompletion = std::move(task); },
			Main::details::MakeAsyncAccountsWriteSnapshotAdapter(domain.local(),
																 lateSnapshot),
			[](int) {},
			[&](bool succeeded) { lateWriteSucceeded = succeeded; });
		if (!workers.empty()) {
			runWorker(0);
		}
		if (!passcodeDone) {
			timeout.start(5000);
			loop.exec();
		}
		CHECK(passcodeDone);
		CHECK(passcodeResult == Storage::PasscodeChangeResult::WriteFailed);
		CHECK(domain.local().checkPasscode(oldPasscode));
		CHECK(!domain.local().checkPasscode(newPasscode));
		CHECK(static_cast<bool>(lateWorker));
		if (lateWorker) {
			lateWorker();
		}
		CHECK(static_cast<bool>(lateCompletion));
		if (lateCompletion) {
			lateCompletion();
		}
		CHECK(lateWriteSucceeded);
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(oldPasscode)
			  == Storage::StartResult::Success);
		CHECK(restarted.local().checkPasscode(oldPasscode));
		CHECK(!restarted.local().checkPasscode(newPasscode));
	}
}

TEST_CASE(RejectedPasscodeFallbackKeepsShutdownAccountSnapshot) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-shutdown-race"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode(oldPasscode)
			  == Storage::PasscodeChangeResult::Saved);

		auto workers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		domain.local().setPasscodeAsync(newPasscode,
										[](Storage::PasscodeChangeResult) {});
		CHECK_EQ(int(workers.size()), 1);
		auto pendingSnapshot = domain.local().prepareAccountsWrite();
		if (!workers.empty()) {
			auto worker = std::thread(
				[task = std::move(workers.front())]() mutable { task(); });
			worker.join();
		}

		auto reserveNewerSnapshot = true;
		auto shutdownSnapshot = std::optional<Storage::AccountsWriteSnapshot>();
		domain.local().setAccountsWriteBeforePasscodeFallbackForTest([&] {
			if (!std::exchange(reserveNewerSnapshot, false)) {
				return;
			}
			auto added = std::make_unique<Main::Account>(&domain, dataName, 1);
			domain.accountAddedInStorage({
				.index = 1,
				.account = std::move(added),
			});
			shutdownSnapshot = domain.local().prepareAccountsWrite();
		});

		Test::Unit::ClearCapturedLogs();
		CHECK(!domain.local().writeAccounts(pendingSnapshot, true));
		CHECK(Test::Unit::TakeCapturedLogs().contains(u"superseded"_q));
		CHECK(shutdownSnapshot.has_value());
		if (shutdownSnapshot) {
			CHECK(domain.local().writeAccounts(*shutdownSnapshot, true));
		}
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(oldPasscode)
			  == Storage::StartResult::Success);
		CHECK_EQ(int(restarted.accounts().size()), 2);
		CHECK(!restarted.local().checkPasscode(newPasscode));
	}
}

namespace Main {

struct DomainTestAccess {
	static void keepPreferencesForLinkedServer(Domain &domain,
											   Fn<void(bool)> done) {
		domain.keepPreferencesForLinkedServer(std::move(done));
	}
	static void
	enrollLinkedServer(Domain &domain,
					   Fn<bool(details::LinkedEnrollmentStart)> enroll) {
		domain.enrollLinkedServer(std::move(enroll));
	}
	// Stands in for the app cleanup, which needs windows: it drops every
	// inactive session-less account.
	template <typename ReadPin>
	static auto pruneAndSelectLinkedServerPin(Domain &domain, int activeSlot,
											  const QString &selection,
											  ReadPin &&readPin) {
		domain._active = domain._accounts[activeSlot].account.get();
		return domain.pruneAndSelectLinkedServerPin(selection, readPin, [&] {
			auto &list = domain._accounts;
			for (auto i = list.begin(); i != list.end();) {
				const auto account = i->account.get();
				if (details::CanRemoveRedundantAccount(
						account == domain._active.current(), false,
						account->sessionExists(), false, false)) {
					i = list.erase(i);
				} else {
					++i;
				}
			}
		});
	}
	template <typename App>
	static bool removePasscodeIfEmpty(Domain &domain, App &app) {
		return domain.removePasscodeIfEmpty(app);
	}
	template <typename RunAsync>
	static void scheduleWriteAccounts(Domain &domain, RunAsync runAsync) {
		domain.scheduleWriteAccountsOn(std::move(runAsync));
	}
	static void saveUnsavedStateBeforeFinish(Domain &domain) {
		domain.saveUnsavedStateBeforeFinish();
	}
	template <typename App>
	static void removePasscodeIfEmptyAfterStarting(Domain &domain, App &app) {
		domain._active = domain.accounts().front().account.get();
		domain.removePasscodeIfEmptyAfterStarting(app);
	}
	template <typename App>
	static void removeRedundantAccounts(Domain &domain, App &app) {
		domain._active = domain.accounts().front().account.get();
		domain.removeRedundantAccounts(
			[&](details::AccountCleanupReason reason) {
				details::RunAccountCleanup(
					reason, [] {},
					[&] { CHECK(!domain.removePasscodeIfEmpty(app)); });
			});
	}
	template <typename App>
	static void removeRedundantAccountsAfterLogout(Domain &domain, App &app) {
		domain._active = domain.accounts().front().account.get();
		domain.removeRedundantAccountsAfterLogout(
			[&](details::AccountCleanupReason reason) {
				details::RunAccountCleanup(
					reason, [] {},
					[&] { CHECK(!domain.removePasscodeIfEmpty(app)); });
			});
	}
};

struct MainDomainAppStub {
	bool locked = true;
	bool systemUnlockEnabled = true;
	int settingsSaves = 0;

	bool passcodeLocked() const { return locked; }
	void unlockPasscode() { locked = false; }
	MainDomainAppStub &settings() { return *this; }
	void setSystemUnlockEnabled(bool enabled) { systemUnlockEnabled = enabled; }
	void saveSettingsDelayed() { ++settingsSaves; }
};

} // namespace Main

namespace {

bool KeepPreferencesForLinkedServerAndWait(Main::Domain &domain) {
	auto kept = std::optional<bool>();
	auto loop = QEventLoop();
	Main::DomainTestAccess::keepPreferencesForLinkedServer(domain,
														   [&](bool result) {
															   kept = result;
															   loop.quit();
														   });
	if (!kept) {
		QTimer::singleShot(5000, &loop, &QEventLoop::quit);
		loop.exec();
	}
	return kept.value_or(false);
}

// Returns how the attempt was let through. addsAccount stands in for the
// account limit and the pin copy, which live in the app target.
Main::details::LinkedEnrollmentStart
EnrollLinkedServerAndWait(Main::Domain &domain, bool addsAccount) {
	using Start = Main::details::LinkedEnrollmentStart;
	auto started = std::optional<Start>();
	auto loop = QEventLoop();
	Main::DomainTestAccess::enrollLinkedServer(domain, [&](Start start) {
		started = start;
		loop.quit();
		return addsAccount;
	});
	if (!started) {
		QTimer::singleShot(5000, &loop, &QEventLoop::quit);
		loop.exec();
	}
	CHECK(started.has_value());
	return started.value_or(Start::Superseded);
}

template <typename Predicate> bool ProcessEventsUntil(Predicate &&done) {
	auto timer = QElapsedTimer();
	timer.start();
	while (!done() && timer.elapsed() < 5000) {
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	}
	return done();
}

} // namespace

TEST_CASE(StartupLogoutClearsPasscodeLockWithoutRestart) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto app = Main::MainDomainAppStub();
	auto domain = Main::Domain(u"startup-logout"_q);
	domain.local().startFromScratch();
	CHECK(!domain.local().hasLocalPasscode());
	Main::DomainTestAccess::removePasscodeIfEmptyAfterStarting(domain, app);
	CHECK(!app.locked);
	CHECK(!app.systemUnlockEnabled);
	CHECK_EQ(app.settingsSaves, 1);
}

TEST_CASE(LastLogoutDuringTheFirstPasscodeSaveLeavesNoPasscode) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-logout-during-first-save"_q;
	const auto passcode = QByteArray("first passcode");
	auto app = Main::MainDomainAppStub();
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		auto workers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		domain.local().setPasscodeAsync(passcode,
										[](Storage::PasscodeChangeResult) {});
		CHECK(!domain.local().hasLocalPasscode());

		CHECK(Main::DomainTestAccess::removePasscodeIfEmpty(domain, app));
		CHECK_EQ(int(workers.size()), 1);
		CHECK(app.locked);

		std::thread(base::take(workers[0])).join();
		CHECK(ProcessEventsUntil([&] { return workers.size() == 2; }));
		if (workers.size() != 2) {
			return;
		}
		std::thread(base::take(workers[1])).join();
		CHECK(ProcessEventsUntil([&] { return !app.locked; }));
		CHECK(!domain.local().hasLocalPasscode());
		CHECK(!app.systemUnlockEnabled);
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK(!restarted.local().hasLocalPasscode());
}

// An account list write scheduled just before the logout removes the passcode
// must not take its snapshot until the removal has been committed.
TEST_CASE(ScheduledAccountsWriteWaitsForThePasscodeRemoval) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-logout-with-scheduled-write"_q;
	auto app = Main::MainDomainAppStub();
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode("old passcode")
			  == Storage::PasscodeChangeResult::Saved);
		auto passcodeWorkers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest([&](Fn<void()> task) {
			passcodeWorkers.push_back(std::move(task));
		});
		auto listWorkers = std::vector<Fn<void()>>();
		Main::DomainTestAccess::scheduleWriteAccounts(
			domain,
			[&](Fn<void()> task) { listWorkers.push_back(std::move(task)); });
		CHECK(Main::DomainTestAccess::removePasscodeIfEmpty(domain, app));
		CHECK_EQ(int(passcodeWorkers.size()), 1);
		if (passcodeWorkers.size() != 1) {
			return;
		}
		// Added after the removal took its snapshot, so only the scheduled
		// write can save it.
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});
		// Queued after the scheduled write's main-thread step, so that step
		// has run once this one has.
		auto reached = false;
		crl::on_main([&] { reached = true; });
		CHECK(ProcessEventsUntil([&] { return reached; }));
		CHECK(listWorkers.empty());

		std::thread(base::take(passcodeWorkers[0])).join();
		CHECK(ProcessEventsUntil(
			[&] { return !domain.local().passcodeChangePending(); }));
		CHECK(!app.locked);
		CHECK(!domain.local().hasLocalPasscode());
		CHECK_EQ(int(listWorkers.size()), 1);
		if (listWorkers.size() != 1) {
			return;
		}
		std::thread(base::take(listWorkers[0])).join();
		QCoreApplication::processEvents();
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK(!restarted.local().hasLocalPasscode());
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

// The held list write must not start between two queued passcode changes: its
// snapshot would supersede the second one.
TEST_CASE(ScheduledAccountsWriteWaitsForAQueuedPasscodeChange) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-queued-with-scheduled-write"_q;
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		auto passcodeWorkers = std::vector<Fn<void()>>();
		domain.local().setAccountsWriteAsyncRunnerForTest([&](Fn<void()> task) {
			passcodeWorkers.push_back(std::move(task));
		});
		auto first = std::optional<Storage::PasscodeChangeResult>();
		auto second = std::optional<Storage::PasscodeChangeResult>();
		domain.local().setPasscodeAsync(
			"first passcode",
			[&](Storage::PasscodeChangeResult result) { first = result; });
		auto listWorkers = std::vector<Fn<void()>>();
		Main::DomainTestAccess::scheduleWriteAccounts(
			domain,
			[&](Fn<void()> task) { listWorkers.push_back(std::move(task)); });
		domain.local().setPasscodeAsync(
			"second passcode",
			[&](Storage::PasscodeChangeResult result) { second = result; });
		auto reached = false;
		crl::on_main([&] { reached = true; });
		CHECK(ProcessEventsUntil([&] { return reached; }));
		CHECK(listWorkers.empty());
		CHECK_EQ(int(passcodeWorkers.size()), 1);
		if (passcodeWorkers.size() != 1) {
			return;
		}

		std::thread(base::take(passcodeWorkers[0])).join();
		CHECK(ProcessEventsUntil([&] { return first.has_value(); }));
		CHECK(first == Storage::PasscodeChangeResult::Saved);
		CHECK(listWorkers.empty());
		CHECK_EQ(int(passcodeWorkers.size()), 2);
		if (passcodeWorkers.size() != 2) {
			return;
		}
		// Added after the second change took its snapshot, so only the held
		// write can save it.
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});

		std::thread(base::take(passcodeWorkers[1])).join();
		CHECK(ProcessEventsUntil([&] { return second.has_value(); }));
		CHECK(second == Storage::PasscodeChangeResult::Saved);
		CHECK_EQ(int(listWorkers.size()), 1);
		if (listWorkers.size() != 1) {
			return;
		}
		std::thread(base::take(listWorkers[0])).join();
		QCoreApplication::processEvents();
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start("second passcode")
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

TEST_CASE(ScheduledAccountsWriteRunsAfterAFailedPasscodeChange) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-failed-with-scheduled-write"_q;
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode("old passcode")
			  == Storage::PasscodeChangeResult::Saved);
		auto passcodeWorker = Fn<void()>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { passcodeWorker = std::move(task); });
		auto changed = std::optional<Storage::PasscodeChangeResult>();
		domain.local().setPasscodeAsync(
			"new passcode",
			[&](Storage::PasscodeChangeResult result) { changed = result; });
		auto listWorkers = std::vector<Fn<void()>>();
		const auto runList
			= [&](Fn<void()> task) { listWorkers.push_back(std::move(task)); };
		Main::DomainTestAccess::scheduleWriteAccounts(domain, runList);
		auto reached = false;
		crl::on_main([&] { reached = true; });
		CHECK(ProcessEventsUntil([&] { return reached; }));
		CHECK(listWorkers.empty());
		CHECK(static_cast<bool>(passcodeWorker));
		if (!passcodeWorker) {
			return;
		}
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});
		// A newer snapshot supersedes the passcode write, which then fails.
		domain.local().supersedeAccountsWrite();

		std::thread(base::take(passcodeWorker)).join();
		CHECK(ProcessEventsUntil([&] { return changed.has_value(); }));
		CHECK(changed == Storage::PasscodeChangeResult::WriteFailed);
		CHECK_EQ(int(listWorkers.size()), 1);
		if (listWorkers.size() != 1) {
			return;
		}
		std::thread(base::take(listWorkers[0])).join();
		QCoreApplication::processEvents();

		// The finished write leaves later ones able to start.
		Main::DomainTestAccess::scheduleWriteAccounts(domain, runList);
		CHECK(ProcessEventsUntil([&] { return listWorkers.size() == 2; }));
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start("old passcode")
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

// The queued removal has not started when the app quits.
TEST_CASE(QuitAfterLastLogoutDuringAPasscodeSaveLeavesNoPasscode) {
	for (const auto committedBeforeQuit : {false, true}) {
		const auto originalPath = QDir::currentPath();
		auto directory = QTemporaryDir();
		if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
			CHECK(false);
			return;
		}
		const auto restoreWorkingDir
			= gsl::finally([&] { QDir::setCurrent(originalPath); });
		const auto dataName = u"passcode-quit-during-first-save"_q;
		auto app = Main::MainDomainAppStub();
		{
			auto domain = Main::Domain(dataName);
			domain.local().startFromScratch();
			auto worker = Fn<void()>();
			domain.local().setAccountsWriteAsyncRunnerForTest(
				[&](Fn<void()> task) { worker = std::move(task); });
			domain.local().setPasscodeAsync(
				"first passcode", [](Storage::PasscodeChangeResult) {});
			CHECK(Main::DomainTestAccess::removePasscodeIfEmpty(domain, app));
			CHECK(static_cast<bool>(worker));
			if (!worker) {
				return;
			}
			if (committedBeforeQuit) {
				std::thread(base::take(worker)).join();
			}
			domain.local().finishPasscodeChange();
			if (!committedBeforeQuit) {
				std::thread(base::take(worker)).join();
			}
			// The first save's completion must not bring the passcode back.
			QCoreApplication::processEvents();
			CHECK(!domain.local().hasLocalPasscode());
			CHECK(domain.local().checkPasscode(QByteArray()));
		}
		Storage::details::Sync();
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(QByteArray())
			  == Storage::StartResult::Success);
		CHECK(!restarted.local().hasLocalPasscode());
	}
}

// Nothing is queued behind the removal, which runs on its worker between the
// shutdown flush's snapshot and its commit.
TEST_CASE(QuitDuringARunningPasscodeRemovalLeavesNoPasscode) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-quit-during-removal"_q;
	auto app = Main::MainDomainAppStub();
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode("old passcode")
			  == Storage::PasscodeChangeResult::Saved);
		auto worker = Fn<void()>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { worker = std::move(task); });
		CHECK(Main::DomainTestAccess::removePasscodeIfEmpty(domain, app));
		CHECK(static_cast<bool>(worker));
		if (!worker) {
			return;
		}

		struct ShutdownStorage {
			Storage::Domain &domain;
			Fn<void()> &worker;
			auto beginWriteOperation() {
				return Storage::Domain::beginWriteOperation();
			}
			bool writeAccounts(bool sync) {
				auto snapshot = domain.prepareAccountsWrite();
				if (worker) {
					std::thread(base::take(worker)).join();
				}
				return domain.writeAccounts(snapshot, sync);
			}
			bool writeAccountsSaveFailureMarker() {
				return domain.writeAccountsSaveFailureMarker();
			}
		};
		domain.local().finishPasscodeChange();
		auto storage = ShutdownStorage{domain.local(), worker};
		CHECK(Main::details::FlushPendingAccountsWriteBeforeFinish(
			true, storage, [](int) {}, [] {}));
		CHECK(!worker);
		QCoreApplication::processEvents();
		CHECK(!domain.local().hasLocalPasscode());
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK(!restarted.local().hasLocalPasscode());
}

// The account list is unsaved, and the passcode worker runs between the
// shutdown flush's snapshot and its commit.
TEST_CASE(QuitDuringAPasscodeSaveKeepsThePasscodeAndUnsavedAccounts) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-quit-with-unsaved-accounts"_q;
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode("old passcode")
			  == Storage::PasscodeChangeResult::Saved);
		auto worker = Fn<void()>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { worker = std::move(task); });
		domain.local().setPasscodeAsync("new passcode",
										[](Storage::PasscodeChangeResult) {});
		CHECK(static_cast<bool>(worker));
		if (!worker) {
			return;
		}
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});

		struct ShutdownStorage {
			Storage::Domain &domain;
			Fn<void()> &worker;
			auto beginWriteOperation() {
				return Storage::Domain::beginWriteOperation();
			}
			bool writeAccounts(bool sync) {
				auto snapshot = domain.prepareAccountsWrite();
				if (worker) {
					std::thread(base::take(worker)).join();
				}
				return domain.writeAccounts(snapshot, sync);
			}
			bool writeAccountsSaveFailureMarker() {
				return domain.writeAccountsSaveFailureMarker();
			}
		};
		domain.local().finishPasscodeChange();
		auto storage = ShutdownStorage{domain.local(), worker};
		CHECK(Main::details::FlushPendingAccountsWriteBeforeFinish(
			true, storage, [](int) {}, [] {}));
		CHECK(!worker);
		domain.local().recordUnsavedPasscodeChange();
		CHECK(!domain.local().consumePasscodeSaveFailureMarker());
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start("new passcode")
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

TEST_CASE(QuitBeforeTheFirstPasscodeCallbackKeepsTheSecondPasscode) {
	for (const auto committedBeforeQuit : {false, true}) {
		const auto originalPath = QDir::currentPath();
		auto directory = QTemporaryDir();
		if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
			CHECK(false);
			return;
		}
		const auto restoreWorkingDir
			= gsl::finally([&] { QDir::setCurrent(originalPath); });
		const auto dataName = u"passcode-quit-with-queued-change"_q;
		{
			auto domain = Main::Domain(dataName);
			domain.local().startFromScratch();
			auto workers = std::vector<Fn<void()>>();
			domain.local().setAccountsWriteAsyncRunnerForTest(
				[&](Fn<void()> task) { workers.push_back(std::move(task)); });
			domain.local().setPasscodeAsync(
				"first passcode", [](Storage::PasscodeChangeResult) {});
			domain.local().setPasscodeAsync(
				"second passcode", [](Storage::PasscodeChangeResult) {});
			CHECK_EQ(int(workers.size()), 1);
			if (workers.size() != 1) {
				return;
			}
			if (committedBeforeQuit) {
				std::thread(base::take(workers[0])).join();
			}
			Main::DomainTestAccess::saveUnsavedStateBeforeFinish(domain);
			if (!committedBeforeQuit) {
				std::thread(base::take(workers[0])).join();
			}
			QCoreApplication::processEvents();
			CHECK(!domain.local().passcodeChangePending());
			CHECK(domain.local().checkPasscode("second passcode"));
			CHECK_EQ(int(workers.size()), 1);
			CHECK(!domain.local().consumePasscodeSaveFailureMarker());
		}
		Storage::details::Sync();
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start("second passcode")
			  == Storage::StartResult::Success);
	}
}

// The key file stops accepting writes, and the worker's completion is never
// delivered before the quit.
TEST_CASE(PasscodeLostAtQuitIsReportedOnTheNextLaunch) {
	for (const auto savedBeforeQuit : {false, true}) {
		const auto originalPath = QDir::currentPath();
		auto directory = QTemporaryDir();
		if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
			CHECK(false);
			return;
		}
		const auto restoreWorkingDir
			= gsl::finally([&] { QDir::setCurrent(originalPath); });
		const auto dataName = u"passcode-write-failed-at-quit"_q;
		const auto keyPath
			= QDir(directory.path()).filePath(u"tdata/key_"_q + dataName);
		const auto block = [&] {
			CHECK(QFile::rename(keyPath + u"s"_q, keyPath + u"1"_q));
			for (const auto &suffix : {u"s"_q, u"0"_q}) {
				CHECK(QDir().mkpath(keyPath + suffix));
			}
		};
		{
			auto domain = Main::Domain(dataName);
			domain.local().startFromScratch();
			CHECK(domain.local().setPasscode("old passcode")
				  == Storage::PasscodeChangeResult::Saved);
			auto worker = Fn<void()>();
			domain.local().setAccountsWriteAsyncRunnerForTest(
				[&](Fn<void()> task) { worker = std::move(task); });
			domain.local().setPasscodeAsync(
				"new passcode", [](Storage::PasscodeChangeResult) {});
			CHECK(static_cast<bool>(worker));
			if (!worker) {
				return;
			}
			if (savedBeforeQuit) {
				std::thread(base::take(worker)).join();
				block();
			} else {
				block();
				std::thread(base::take(worker)).join();
			}
			Main::DomainTestAccess::saveUnsavedStateBeforeFinish(domain);
		}
		Storage::details::Sync();
		for (const auto &suffix : {u"s"_q, u"0"_q}) {
			CHECK(QDir(keyPath + suffix).removeRecursively());
		}
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(savedBeforeQuit ? "new passcode"
													  : "old passcode")
			  == Storage::StartResult::Success);
		CHECK_EQ(restarted.local().consumePasscodeSaveFailureMarker(),
				 !savedBeforeQuit);
		CHECK(!restarted.local().consumePasscodeSaveFailureMarker());
	}
}

// The completion arrives once the quit has begun, so no window can show it.
TEST_CASE(PasscodeFailureDeliveredWhileQuittingIsReported) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-failed-while-quitting"_q;
	const auto keyPath
		= QDir(directory.path()).filePath(u"tdata/key_"_q + dataName);
	auto domain = Main::Domain(dataName);
	domain.local().startFromScratch();
	CHECK(domain.local().setPasscode("old passcode")
		  == Storage::PasscodeChangeResult::Saved);
	CHECK(QFile::rename(keyPath + u"s"_q, keyPath + u"1"_q));
	for (const auto &suffix : {u"s"_q, u"0"_q}) {
		CHECK(QDir().mkpath(keyPath + suffix));
	}
	auto worker = Fn<void()>();
	domain.local().setAccountsWriteAsyncRunnerForTest(
		[&](Fn<void()> task) { worker = std::move(task); });
	auto result = std::optional<Storage::PasscodeChangeResult>();
	domain.local().setPasscodeAsync(
		"new passcode",
		[&](Storage::PasscodeChangeResult value) { result = value; });
	CHECK(static_cast<bool>(worker));
	if (!worker) {
		return;
	}
	std::thread(base::take(worker)).join();
	Local::setAppQuittingForTest(true);
	const auto restoreRunning
		= gsl::finally([] { Local::setAppQuittingForTest(false); });
	CHECK(ProcessEventsUntil([&] { return result.has_value(); }));
	CHECK(result == Storage::PasscodeChangeResult::WriteFailed);
	using Core::MacProtectedPath::Operation;
	auto markerWrites = 0;
	const auto checker = Core::MacProtectedPath::ScopedPathCheckerForTesting(
		[&](Operation operation, const QString &path, const char *) {
			return operation != Operation::Write
				   || !path.endsWith(u"passcode_save_failed"_q)
				   || ++markerWrites > 1;
		});
	Main::DomainTestAccess::saveUnsavedStateBeforeFinish(domain);
	CHECK_EQ(markerWrites, 2);
	CHECK(domain.local().consumePasscodeSaveFailureMarker());
}

// A tray start has no window to show the warning in until it is activated.
TEST_CASE(SaveFailuresWaitForAVisibleWindowAndWarnOnce) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"save-failures-in-tray"_q);
	auto accountsWarnings = 0;
	auto passcodeWarnings = 0;
	const auto show = [&](bool windowVisible) {
		domain.showSaveFailures(
			windowVisible, [&] { ++accountsWarnings; },
			[&] { ++passcodeWarnings; });
	};
	domain.local().startFromScratch();
	CHECK(domain.local().writeAccountsSaveFailureMarker());
	auto marker = QFile(
		QDir(directory.path()).filePath(u"tdata/passcode_save_failed"_q));
	CHECK(marker.open(QIODevice::WriteOnly));
	marker.close();

	show(false);
	CHECK_EQ(accountsWarnings, 0);
	CHECK_EQ(passcodeWarnings, 0);
	CHECK(marker.exists());

	show(true);
	show(true);
	CHECK_EQ(accountsWarnings, 1);
	CHECK_EQ(passcodeWarnings, 1);
	CHECK(!marker.exists());
}

TEST_CASE(LinkedServerEnrollmentPreservesPreferencesWithOneSignedOutAccount) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"linked-server-account-cleanup"_q);
	domain.local().startFromScratch();
	CHECK_EQ(int(domain.accounts().size()), 1);
	if (domain.accounts().size() != 1) {
		return;
	}
	CHECK(!domain.accounts().front().account->sessionExists());

	auto app = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	Main::DomainTestAccess::removeRedundantAccounts(domain, app);
	CHECK_EQ(Local::resetCallCountForTest(), 0);
	CHECK_EQ(app.settingsSaves, 0);
}

TEST_CASE(LastLogoutStillResetsGlobalPreferences) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"last-logout-account-cleanup"_q);
	domain.local().startFromScratch();
	CHECK_EQ(int(domain.accounts().size()), 1);
	if (domain.accounts().size() != 1) {
		return;
	}
	CHECK(!domain.accounts().front().account->sessionExists());

	auto app = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	Main::DomainTestAccess::removeRedundantAccountsAfterLogout(domain, app);
	CHECK_EQ(Local::resetCallCountForTest(), 1);
	CHECK_EQ(app.settingsSaves, 1);
}

TEST_CASE(LinkedServerPinIsReadBeforeItsSignedOutAccountIsPruned) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto selection = u"server.example.com:8443"_q;
	const auto makePin = [&](int dcId) {
		auto result = MTP::CustomServer();
		result.key = std::make_shared<MTP::details::RSAPublicKey>(
			bytes::make_span(kLinkedPinTestKey, sizeof(kLinkedPinTestKey) - 1));
		result.dcId = dcId;
		result.hostname = "server.example.com";
		result.port = 8443;
		result.serverSelection = selection.toStdString();
		return result;
	};
	const auto makeDomainWithTwoSlots = [](const QString &dataName) {
		auto domain = std::make_unique<Main::Domain>(dataName);
		domain->local().startFromScratch();
		auto added = std::make_unique<Main::Account>(domain.get(), dataName, 1);
		domain->accountAddedInStorage(
			{.index = 1, .account = std::move(added)});
		return domain;
	};

	// Only the inactive signed-out account holds the pin.
	auto domain = makeDomainWithTwoSlots(u"linked-pin-only-pruned"_q);
	CHECK_EQ(int(domain->accounts().size()), 2);
	if (domain->accounts().size() != 2) {
		return;
	}
	const auto holder = domain->accounts().back().account.get();
	const auto copied = Main::DomainTestAccess::pruneAndSelectLinkedServerPin(
		*domain, 0, selection, [&](not_null<Main::Account *> account) {
			return (account.get() == holder) ? makePin(2) : MTP::CustomServer();
		});
	CHECK_EQ(int(domain->accounts().size()), 1);
	CHECK(copied.has_value());
	if (copied) {
		CHECK(MTP::SameCustomServerPin(*copied, makePin(2)));
	}

	// A surviving account's pin wins over the pruned account's one.
	auto other = makeDomainWithTwoSlots(u"linked-pin-survivor"_q);
	CHECK_EQ(int(other->accounts().size()), 2);
	if (other->accounts().size() != 2) {
		return;
	}
	const auto pruned = other->accounts().front().account.get();
	const auto kept = Main::DomainTestAccess::pruneAndSelectLinkedServerPin(
		*other, 1, selection, [&](not_null<Main::Account *> account) {
			return makePin((account.get() == pruned) ? 2 : 3);
		});
	CHECK_EQ(int(other->accounts().size()), 1);
	CHECK(kept.has_value());
	if (kept) {
		CHECK_EQ(int(kept->dcId), 3);
	}
}

TEST_CASE(MultipleSignedOutSlotsResetOnlyAfterLogout) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto makeDomainWithTwoSignedOutSlots = [](const QString &dataName) {
		auto domain = std::make_unique<Main::Domain>(dataName);
		domain->local().startFromScratch();
		auto added = std::make_unique<Main::Account>(domain.get(), dataName, 1);
		domain->accountAddedInStorage(
			{.index = 1, .account = std::move(added)});
		return domain;
	};
	using Main::DomainTestAccess;

	auto logoutDomain
		= makeDomainWithTwoSignedOutSlots(u"multi-slot-last-logout"_q);
	CHECK_EQ(int(logoutDomain->accounts().size()), 2);
	if (logoutDomain->accounts().size() != 2) {
		return;
	}
	for (const auto &slot : logoutDomain->accounts()) {
		CHECK(!slot.account->sessionExists());
	}
	auto logoutApp = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	DomainTestAccess::removeRedundantAccountsAfterLogout(*logoutDomain,
														 logoutApp);
	CHECK_EQ(Local::resetCallCountForTest(), 1);
	CHECK_EQ(logoutApp.settingsSaves, 1);

	auto enrollmentDomain
		= makeDomainWithTwoSignedOutSlots(u"multi-slot-linked-enrollment"_q);
	CHECK_EQ(int(enrollmentDomain->accounts().size()), 2);
	if (enrollmentDomain->accounts().size() != 2) {
		return;
	}
	for (const auto &slot : enrollmentDomain->accounts()) {
		CHECK(!slot.account->sessionExists());
	}
	auto enrollmentApp = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	DomainTestAccess::removeRedundantAccounts(*enrollmentDomain, enrollmentApp);
	CHECK_EQ(Local::resetCallCountForTest(), 0);
	CHECK_EQ(enrollmentApp.settingsSaves, 0);

	// The next launch finds the same two slots and no logout.
	DomainTestAccess::removePasscodeIfEmptyAfterStarting(*enrollmentDomain,
														 enrollmentApp);
	CHECK_EQ(Local::resetCallCountForTest(), 0);
	CHECK_EQ(enrollmentApp.settingsSaves, 0);
	CHECK(enrollmentApp.locked);
}

TEST_CASE(LinkedServerEnrollmentPreservesPreferencesAcrossRestart) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto resetsAfterRestart = [](const QString &dataName, bool linked) {
		{
			auto domain = Main::Domain(dataName);
			domain.local().startFromScratch();
			if (linked) {
				CHECK(KeepPreferencesForLinkedServerAndWait(domain));
			}
			CHECK(domain.local().writeAccounts(true));
		}
		Storage::details::Sync();
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(QByteArray())
			  == Storage::StartResult::Success);
		CHECK_EQ(int(restarted.accounts().size()), 1);
		if (restarted.accounts().size() != 1) {
			return -1;
		}
		CHECK(!restarted.accounts().front().account->sessionExists());
		auto app = Main::MainDomainAppStub();
		Local::clearResetCallCountForTest();
		Main::DomainTestAccess::removePasscodeIfEmptyAfterStarting(restarted,
																   app);
		return Local::resetCallCountForTest();
	};

	CHECK_EQ(resetsAfterRestart(u"restart-without-link"_q, false), 1);
	CHECK_EQ(resetsAfterRestart(u"restart-after-link"_q, true), 0);

	// A forgotten passcode starts over, so the marker must not outlive it.
	auto domain = Main::Domain(u"restart-after-link"_q);
	domain.local().startFromScratch();
	CHECK(!domain.local().hasLinkedEnrollmentMarker());
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(!domain.local().hasLinkedEnrollmentMarker());
}

TEST_CASE(UnreadableLinkedEnrollmentMarkerKeepsPreferences) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"unreadable-enrollment-marker"_q);
	domain.local().startFromScratch();
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	auto app = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	{
		using Core::MacProtectedPath::Operation;
		const auto denied = Core::MacProtectedPath::ScopedPathCheckerForTesting(
			[](Operation operation, const QString &path, const char *) {
				return operation != Operation::Stat
					   || !path.endsWith(u"linked_enrollment"_q);
			});
		Main::DomainTestAccess::removePasscodeIfEmptyAfterStarting(domain, app);
		CHECK_EQ(Local::resetCallCountForTest(), 0);
	}
#ifdef Q_OS_UNIX
	// A link to itself makes the lookup fail, unlike a missing file.
	const auto marker = QFile::encodeName(QDir::currentPath()
										  + u"/tdata/linked_enrollment"_q);
	CHECK(QDir().mkpath(u"tdata"_q));
	CHECK_EQ(::symlink(marker.constData(), marker.constData()), 0);
	Main::DomainTestAccess::removePasscodeIfEmptyAfterStarting(domain, app);
	CHECK_EQ(Local::resetCallCountForTest(), 0);
#endif // Q_OS_UNIX
}

TEST_CASE(LinkedEnrollmentWaitsForItsMarkerWithoutBlocking) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"delayed-enrollment-marker"_q);
	domain.local().startFromScratch();
	Storage::Domain::drainLinkedEnrollmentTasksForTest();

	auto delayedWorker = Fn<void()>();
	domain.local().setLinkedEnrollmentWriteRunnerForTest(
		[&](Fn<void()> task) { delayedWorker = std::move(task); });
	auto kept = std::optional<bool>();
	auto loop = QEventLoop();
	Main::DomainTestAccess::keepPreferencesForLinkedServer(domain,
														   [&](bool result) {
															   kept = result;
															   loop.quit();
														   });
	CHECK(bool(delayedWorker));
	CHECK(!kept.has_value());
	CHECK(!domain.local().hasLinkedEnrollmentMarker());
	if (!delayedWorker) {
		return;
	}
	auto worker
		= std::thread([task = std::move(delayedWorker)]() mutable { task(); });
	worker.join();
	if (!kept) {
		QTimer::singleShot(5000, &loop, &QEventLoop::quit);
		loop.exec();
	}
	CHECK(kept == std::optional<bool>(true));
	CHECK(domain.local().hasLinkedEnrollmentMarker());
}

TEST_CASE(LinkedEnrollmentReportsAMarkerItCouldNotWrite) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"failed-enrollment-marker"_q);
	domain.local().startFromScratch();
	CHECK(QDir().mkpath(u"tdata/linked_enrollment"_q));
	CHECK(!KeepPreferencesForLinkedServerAndWait(domain));
}

TEST_CASE(LinkedEnrollmentWithoutAnAccountTakesItsMarkerBack) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	using Start = Main::details::LinkedEnrollmentStart;
	auto domain = Main::Domain(u"enrollment-without-account"_q);
	domain.local().startFromScratch();
	Storage::Domain::drainLinkedEnrollmentTasksForTest();

	CHECK(EnrollLinkedServerAndWait(domain, false) == Start::Ready);
	CHECK(!domain.local().hasLinkedEnrollmentMarker());
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(!domain.local().hasLinkedEnrollmentMarker());

	// The next attempt may start before the disk has caught up.
	QSemaphore release;
	std::atomic<bool> timedOut = false;
	auto first = std::optional<Start>();
	Main::DomainTestAccess::enrollLinkedServer(domain, [&](Start start) {
		first = start;
		domain.local().setLinkedEnrollmentTaskBeforeRunForTest(
			[&] { timedOut = !release.tryAcquire(1, 5000); });
		return false;
	});
	CHECK(ProcessEventsUntil([&] { return first.has_value(); }));
	auto second = std::optional<Start>();
	Main::DomainTestAccess::enrollLinkedServer(domain, [&](Start start) {
		second = start;
		return false;
	});
	release.release();
	CHECK(ProcessEventsUntil([&] { return second.has_value(); }));
	CHECK(!timedOut);
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(!domain.local().hasLinkedEnrollmentMarker());

	// The marker of an account added earlier survives a later failure.
	CHECK(EnrollLinkedServerAndWait(domain, true) == Start::Ready);
	CHECK(EnrollLinkedServerAndWait(domain, false) == Start::Ready);
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(domain.local().hasLinkedEnrollmentMarker());
}

TEST_CASE(LinkedEnrollmentDoesNotLookTheMarkerUpOnTheUiThread) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	using Start = Main::details::LinkedEnrollmentStart;
	auto domain = Main::Domain(u"held-enrollment-lookup"_q);
	domain.local().startFromScratch();
	Storage::Domain::drainLinkedEnrollmentTasksForTest();

	QSemaphore release;
	std::atomic<bool> timedOut = false;
	auto started = std::optional<Start>();
	auto lookedUp = false;
	{
		// The checker only sees lookups made on this thread.
		Core::MacProtectedPath::ScopedPathCheckerForTesting checker(
			[&](Core::MacProtectedPath::Operation, const QString &path,
				const char *) {
				lookedUp |= path.endsWith(u"linked_enrollment"_q);
				return true;
			});
		domain.local().setLinkedEnrollmentTaskBeforeRunForTest(
			[&] { timedOut = !release.tryAcquire(1, 5000); });
		Main::DomainTestAccess::enrollLinkedServer(domain, [&](Start start) {
			started = start;
			return false;
		});
	}
	CHECK(!lookedUp);
	CHECK(!started.has_value());
	CHECK(!timedOut);

	release.release();
	CHECK(ProcessEventsUntil([&] { return started.has_value(); }));
	CHECK(!timedOut);
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(!domain.local().hasLinkedEnrollmentMarker());
}

TEST_CASE(SupersededLinkedEnrollmentLeavesTheMarkerToTheNewerOne) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	using Start = Main::details::LinkedEnrollmentStart;
	const auto run = [](const QString &dataName, bool newerAddsAccount) {
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		Storage::Domain::drainLinkedEnrollmentTasksForTest();
		auto older = std::optional<Start>();
		Main::DomainTestAccess::enrollLinkedServer(domain, [&](Start start) {
			older = start;
			return false;
		});
		CHECK(EnrollLinkedServerAndWait(domain, newerAddsAccount)
			  == Start::Ready);
		CHECK(older == std::optional<Start>(Start::Superseded));
		Storage::Domain::drainLinkedEnrollmentTasksForTest();
		return domain.local().hasLinkedEnrollmentMarker();
	};

	CHECK(run(u"superseded-then-added"_q, true));
	// The older attempt wrote the marker first, and it still goes.
	CHECK(!run(u"superseded-then-failed"_q, false));
}

TEST_CASE(QueuedEnrollmentMarkerRemovalCannotEraseANewerMarker) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"queued-enrollment-removal"_q);
	domain.local().startFromScratch();
	CHECK(KeepPreferencesForLinkedServerAndWait(domain));

	QSemaphore release;
	std::atomic<bool> timedOut = false;
	domain.local().setLinkedEnrollmentTaskBeforeRunForTest(
		[&] { timedOut = !release.tryAcquire(1, 5000); });
	domain.local().clearLinkedEnrollmentMarker();
	// The caller got control back before the disk did anything.
	CHECK(domain.local().hasLinkedEnrollmentMarker());

	auto written = std::optional<bool>();
	domain.local().writeLinkedEnrollmentMarkerAsync(
		[&](bool result) { written = result; });
	auto waited = false;
	QTimer::singleShot(200, QCoreApplication::instance(),
					   [&] { waited = true; });
	CHECK(ProcessEventsUntil([&] { return waited; }));
	CHECK(!written.has_value());
	CHECK(!timedOut);

	release.release();
	CHECK(ProcessEventsUntil([&] { return written.has_value(); }));
	CHECK(written == std::optional<bool>(true));
	CHECK(domain.local().hasLinkedEnrollmentMarker());
}

TEST_CASE(StartingFromScratchDoesNotWaitForQueuedEnrollmentMarkerTasks) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	auto domain = Main::Domain(u"reset-behind-enrollment-marker"_q);
	auto written = 0;
	const auto writeMarker = [&] {
		domain.local().writeLinkedEnrollmentMarkerAsync(
			[&](bool result) { written += result ? 1 : 0; });
	};
	writeMarker();
	CHECK(ProcessEventsUntil([&] { return written == 1; }));

	QSemaphore release;
	std::atomic<bool> timedOut = false;
	domain.local().setLinkedEnrollmentTaskBeforeRunForTest(
		[&] { timedOut = !release.tryAcquire(1, 5000); });
	writeMarker();
	domain.local().startFromScratch();
	CHECK(!timedOut);

	// The removal is still queued, yet the reset already ignores the marker.
	auto app = Main::MainDomainAppStub();
	Local::clearResetCallCountForTest();
	Main::DomainTestAccess::removePasscodeIfEmptyAfterStarting(domain, app);
	CHECK_EQ(Local::resetCallCountForTest(), 1);

	release.release();
	Storage::Domain::drainLinkedEnrollmentTasksForTest();
	CHECK(!QFileInfo::exists(u"tdata/linked_enrollment"_q));
	CHECK(ProcessEventsUntil([&] { return written == 2; }));
}

TEST_CASE(DelayedReenrollmentMarkerReservesClosedAccountSlotAcrossRestart) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"reenrollment-marker-reservation"_q;
	const auto localKey
		= std::make_shared<MTP::AuthKey>(MTP::AuthKey::Data{{gsl::byte{}}});
	auto markerDone = false;
	auto markerWritten = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	{
		auto owner = Main::Domain(dataName);
		auto account = std::make_unique<Main::Account>(&owner, dataName, 0);
		account->local().setLocalKeyForTest(localKey);
		account->local().reserveServerReenrollmentSlot();
		auto delayedWorker = Fn<void()>();
		account->local().setServerReenrollmentTombstoneWriteRunnerForTest(
			[&](Fn<void()> task) { delayedWorker = std::move(task); });
		account->local().writeServerReenrollmentTombstoneAsync(
			{}, [&](bool written) {
				markerDone = true;
				markerWritten = written;
				loop.quit();
			});
		CHECK(bool(delayedWorker));
		CHECK(!markerDone);
		const auto reserved = account->local().serverReenrollmentSlotReserved();
		// Closing the last window leaves a sessionless account eligible for
		// removal unless the pending marker reserves its index.
		CHECK(!Main::details::CanReuseSessionlessAccount(false, true, reserved,
														 false));
		CHECK(!Main::details::CanRemoveRedundantAccount(false, false, false,
														reserved, false));
		CHECK(!Main::details::CanActivateAccount(reserved));
		if (delayedWorker) {
			auto worker = std::thread(
				[task = std::move(delayedWorker)]() mutable { task(); });
			worker.join();
		}
		if (!markerDone) {
			timeout.start(5000);
			loop.exec();
		}
		CHECK(markerDone);
		CHECK(markerWritten);
		CHECK(account->local().serverReenrollmentPending());
	}
	Storage::details::Sync();
	{
		auto reopenedOwner = Main::Domain(dataName);
		auto reopened = Main::Account(&reopenedOwner, dataName, 0);
		CHECK(reopened.local().serverReenrollmentPending());
	}
}

TEST_CASE(FailedAsyncReenrollmentMarkerCachesWorkerObservedFileState) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"reenrollment-marker-failed-async"_q;
	const auto localKey
		= std::make_shared<MTP::AuthKey>(MTP::AuthKey::Data{{gsl::byte{}}});
	auto owner = Main::Domain(dataName);
	auto account = std::make_unique<Main::Account>(&owner, dataName, 0);
	account->local().setLocalKeyForTest(localKey);
	CHECK(account->local().writeServerReenrollmentTombstone());
	account->local().failServerReenrollmentTombstoneWriteForTest();

	auto delayedWorker = Fn<void()>();
	account->local().setServerReenrollmentTombstoneWriteRunnerForTest(
		[&](Fn<void()> task) { delayedWorker = std::move(task); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto done = false;
	auto written = true;
	account->local().writeServerReenrollmentTombstoneAsync({},
														   [&](bool result) {
															   done = true;
															   written = result;
															   loop.quit();
														   });
	CHECK(static_cast<bool>(delayedWorker));
	if (!delayedWorker) {
		return;
	}
	auto worker
		= std::thread([task = std::move(delayedWorker)]() mutable { task(); });
	worker.join();
	const auto markerDirectory = QDir(directory.path() + u"/tdata"_q);
	const auto markers
		= markerDirectory.entryList({u"server_reenrollment_*"_q},
									QDir::Files | QDir::Hidden | QDir::System);
	CHECK(!markers.isEmpty());
	for (const auto &name : markers) {
		QFile::remove(markerDirectory.filePath(name));
	}
	if (!done) {
		timeout.start(5000);
		loop.exec();
	}
	CHECK(done);
	CHECK(!written);
	CHECK(account->local().serverReenrollmentPending());
}

TEST_CASE(ShutdownFlushesLatestAccountsBeforeDelayedWriteAndRestart) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-write-shutdown"_q;
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		auto delayedWorker = std::function<void()>();
		auto delayedCompletion = std::function<void()>();
		auto delayedWorkerSucceeded = false;
		Main::details::WriteAccountsWithRetriesAsync(
			[&](auto task) { delayedWorker = std::move(task); },
			[&](auto task) { delayedCompletion = std::move(task); },
			Main::details::MakeAsyncAccountsWriteSnapshotAdapter(
				domain.local(), domain.local().prepareAccountsWrite()),
			[](int) {},
			[&](bool succeeded) { delayedWorkerSucceeded = succeeded; });
		auto linked = std::make_unique<Main::Account>(&domain, dataName, 1);
		domain.accountAddedInStorage(
			{.index = 1, .account = std::move(linked)});

		CHECK(Main::details::FlushPendingAccountsWriteBeforeFinish(
			true, domain.local(), [](int) {}, [] {}));
		CHECK(bool(delayedWorker));
		delayedWorker();
		CHECK(bool(delayedCompletion));
		delayedCompletion();
		CHECK(delayedWorkerSucceeded);
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(QByteArray())
			  == Storage::StartResult::Success);
		CHECK_EQ(int(restarted.accounts().size()), 2);
	}
}

TEST_CASE(ShutdownAccountsFlushFailurePersistsAMarker) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-write-shutdown-failed"_q;
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(!domain.accounts().empty());

		const auto destination
			= QDir(directory.path())
				  .filePath(u"tdata/key_accounts-write-shutdown-failed"_q);
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			const auto blocked = destination + suffix;
			QFile::remove(blocked);
			CHECK(QDir().mkpath(blocked));
		}
		auto failedAttempts = std::vector<int>();
		auto markerWriteFailed = false;
		CHECK(!Main::details::FlushPendingAccountsWriteBeforeFinish(
			true, domain.local(),
			[&](int attempt) { failedAttempts.push_back(attempt); },
			[&] { markerWriteFailed = true; }));
		CHECK(failedAttempts == (std::vector<int>{1, 2, 3}));
		CHECK(!markerWriteFailed);

		const auto markerPath
			= QDir(directory.path()).filePath(u"tdata/accounts_save_failed"_q);
		CHECK(QFile::exists(markerPath));
		CHECK(domain.local().consumeAccountsSaveFailureMarker());
		CHECK(!domain.local().consumeAccountsSaveFailureMarker());
		CHECK(!QFile::exists(markerPath));
	}
	Storage::details::Sync();
}

TEST_CASE(ShutdownSavesTheAccountAfterAFailedAsyncWrite) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-write-failed-then-quit"_q;
	const auto keyPath
		= QDir(directory.path()).filePath(u"tdata/key_"_q + dataName);
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			QFile::remove(keyPath + suffix);
			CHECK(QDir().mkpath(keyPath + suffix));
		}
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});
		auto workers = std::vector<Fn<void()>>();
		Main::DomainTestAccess::scheduleWriteAccounts(
			domain,
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		CHECK(ProcessEventsUntil([&] { return workers.size() == 1; }));
		if (workers.size() != 1) {
			return;
		}
		std::thread(base::take(workers[0])).join();
		auto completed = false;
		crl::on_main([&] { completed = true; });
		CHECK(ProcessEventsUntil([&] { return completed; }));

		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			CHECK(QDir(keyPath + suffix).removeRecursively());
		}
		Main::DomainTestAccess::saveUnsavedStateBeforeFinish(domain);
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

// A superseded write reports no failure, but it has not saved anything.
TEST_CASE(ShutdownSavesTheAccountAfterASupersededAsyncWrite) {
	const auto originalPath = QDir::currentPath();
	auto directory = QTemporaryDir();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-write-superseded-then-quit"_q;
	const auto listPath
		= QDir(directory.path()).filePath(u"tdata/key_"_q + dataName + u"s"_q);
	const auto readList = [&] {
		auto file = QFile(listPath);
		CHECK(file.open(QIODevice::ReadOnly));
		return file.readAll();
	};
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().writeAccounts(true));
		const auto before = readList();
		CHECK(!before.isEmpty());
		domain.accountAddedInStorage({
			.index = 1,
			.account = std::make_unique<Main::Account>(&domain, dataName, 1),
		});
		auto workers = std::vector<Fn<void()>>();
		Main::DomainTestAccess::scheduleWriteAccounts(
			domain,
			[&](Fn<void()> task) { workers.push_back(std::move(task)); });
		CHECK(ProcessEventsUntil([&] { return workers.size() == 1; }));
		if (workers.size() != 1) {
			return;
		}
		// Stands in for a newer save that has not committed before the quit.
		domain.local().supersedeAccountsWrite();
		std::thread(base::take(workers[0])).join();
		auto completed = false;
		crl::on_main([&] { completed = true; });
		CHECK(ProcessEventsUntil([&] { return completed; }));
		CHECK_EQ(readList(), before);

		Main::DomainTestAccess::saveUnsavedStateBeforeFinish(domain);
	}
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 2);
}

TEST_CASE(FailedPasscodeRemovalAtLastLogoutKeepsTheLockAndLogsWhy) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto keyPath = QDir(directory.path())
							 .filePath(u"tdata/key_passcode-removal-failed"_q);
	auto app = Main::MainDomainAppStub();
	auto domain = Main::Domain(u"passcode-removal-failed"_q);
	domain.local().startFromScratch();
	CHECK(domain.local().setPasscode("old passcode")
		  == Storage::PasscodeChangeResult::Saved);
	CHECK(QFile::rename(keyPath + u"s"_q, keyPath + u"1"_q));
	for (const auto &suffix : {u"s"_q, u"0"_q}) {
		CHECK(QDir().mkpath(keyPath + suffix));
	}
	auto worker = Fn<void()>();
	domain.local().setAccountsWriteAsyncRunnerForTest(
		[&](Fn<void()> task) { worker = std::move(task); });
	Test::Unit::ClearCapturedLogs();
	CHECK(Main::DomainTestAccess::removePasscodeIfEmpty(domain, app));
	CHECK(static_cast<bool>(worker));
	if (!worker) {
		return;
	}
	std::thread(base::take(worker)).join();
	// Taking the logs ends the capture, so wait for the result first.
	CHECK(ProcessEventsUntil(
		[&] { return !domain.local().passcodeChangePending(); }));
	CHECK(Test::Unit::TakeCapturedLogs().contains(
		u"could not remove the passcode at last logout"_q));
	CHECK(app.locked);
	CHECK(domain.local().hasLocalPasscode());
}

TEST_CASE(FailedPasscodeWriteKeepsPreviousPasscodeUntilRetry) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"passcode-write-retry"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	const auto keyPath
		= QDir(directory.path()).filePath(u"tdata/key_passcode-write-retry"_q);
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(!domain.local().hasLocalPasscode());
		CHECK(domain.local().setPasscode(oldPasscode)
			  == Storage::PasscodeChangeResult::Saved);

		auto changeSignals = 0;
		auto lifetime = rpl::lifetime();
		domain.local().localPasscodeChanged()
			| rpl::on_next([&] { ++changeSignals; }, lifetime);

		CHECK(QFile::rename(keyPath + u"s"_q, keyPath + u"1"_q));
		for (const auto &suffix : {u"s"_q, u"0"_q}) {
			const auto blocked = keyPath + suffix;
			CHECK(QDir().mkpath(blocked));
		}
		CHECK(domain.local().setPasscode(newPasscode)
			  == Storage::PasscodeChangeResult::WriteFailed);
		CHECK(domain.local().checkPasscode(oldPasscode));
		CHECK(!domain.local().checkPasscode(newPasscode));
		CHECK(domain.local().hasLocalPasscode());
		CHECK_EQ(changeSignals, 0);

		for (const auto &suffix : {u"s"_q, u"0"_q}) {
			CHECK(QDir(keyPath + suffix).removeRecursively());
		}
	}
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(oldPasscode)
			  == Storage::StartResult::Success);
		CHECK(restarted.local().checkPasscode(oldPasscode));
		CHECK(!restarted.local().checkPasscode(newPasscode));

		auto changeSignals = 0;
		auto lifetime = rpl::lifetime();
		restarted.local().localPasscodeChanged()
			| rpl::on_next([&] { ++changeSignals; }, lifetime);
		CHECK(restarted.local().setPasscode(newPasscode)
			  == Storage::PasscodeChangeResult::Saved);
		CHECK(restarted.local().checkPasscode(newPasscode));
		CHECK(restarted.local().hasLocalPasscode());
		CHECK_EQ(changeSignals, 1);
	}
}

TEST_CASE(AsyncPasscodeFailureRetriesCurrentSnapshotWithCommittedPasscode) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-rejected-generation"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	auto domain = Main::Domain(dataName);
	domain.local().startFromScratch();
	CHECK(domain.local().setPasscode(oldPasscode)
		  == Storage::PasscodeChangeResult::Saved);
	auto workerTask = Fn<void()>();
	domain.local().setAccountsWriteAsyncRunnerForTest(
		[&](Fn<void()> task) { workerTask = std::move(task); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto done = false;
	auto result = Storage::PasscodeChangeResult::Saved;
	domain.local().setPasscodeAsync(newPasscode,
									[&](Storage::PasscodeChangeResult value) {
										done = true;
										result = value;
										loop.quit();
									});
	CHECK(static_cast<bool>(workerTask));
	if (!workerTask) {
		return;
	}
	auto inFlight = domain.local().prepareAccountsWrite();
	auto worker
		= std::thread([task = std::move(workerTask)]() mutable { task(); });
	worker.join();
	if (!done) {
		timeout.start(5000);
		loop.exec();
	}
	CHECK(done);
	CHECK(result == Storage::PasscodeChangeResult::WriteFailed);
	CHECK(domain.local().checkPasscode(oldPasscode));
	CHECK(!domain.local().checkPasscode(newPasscode));
	CHECK(domain.local().writeAccounts(inFlight, true));
	CHECK(inFlight.isLatest());
	const auto afterFailure = domain.local().prepareAccountsWrite();
	CHECK(afterFailure.writeAccountsResult(true)
		  == Storage::AccountsWriteResult::Written);
	Storage::details::Sync();
	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(oldPasscode)
		  == Storage::StartResult::Success);
	CHECK(restarted.local().checkPasscode(oldPasscode));
	CHECK(!restarted.local().checkPasscode(newPasscode));
}

TEST_CASE(ShutdownFlushAfterRejectedPasscodeWriteKeepsNewAccount) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-shutdown-rejected"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().setPasscode(oldPasscode)
			  == Storage::PasscodeChangeResult::Saved);

		auto workerTask = Fn<void()>();
		domain.local().setAccountsWriteAsyncRunnerForTest(
			[&](Fn<void()> task) { workerTask = std::move(task); });
		auto passcodeDone = false;
		domain.local().setPasscodeAsync(
			newPasscode,
			[&](Storage::PasscodeChangeResult) { passcodeDone = true; });
		CHECK(bool(workerTask));
		if (!workerTask) {
			return;
		}

		auto inFlight = domain.local().prepareAccountsWrite();
		auto worker
			= std::thread([task = std::move(workerTask)]() mutable { task(); });
		worker.join();
		CHECK(!passcodeDone);

		auto linked = std::make_unique<Main::Account>(&domain, dataName, 1);
		domain.accountAddedInStorage(
			{.index = 1, .account = std::move(linked)});
		auto supersede = true;
		domain.local().setAccountsWriteBeforePasscodeFallbackForTest([&] {
			if (std::exchange(supersede, false)) {
				auto added
					= std::make_unique<Main::Account>(&domain, dataName, 2);
				domain.accountAddedInStorage(
					{.index = 2, .account = std::move(added)});
				domain.local().supersedeAccountsWrite();
			}
		});
		auto failedAttempts = 0;
		CHECK(Main::details::FlushPendingAccountsWriteBeforeFinish(
			true, domain.local(), [&](int) { ++failedAttempts; }, [] {}));
		CHECK_EQ(failedAttempts, 1);
		CHECK(!passcodeDone);
		CHECK(!domain.local().writeAccounts(inFlight, true));
		CHECK(!inFlight.isLatest());
	}
	Storage::details::Sync();
	{
		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(oldPasscode)
			  == Storage::StartResult::Success);
		CHECK_EQ(int(restarted.accounts().size()), 3);
		CHECK(!restarted.local().checkPasscode(newPasscode));
	}
}

TEST_CASE(AsyncPasscodeWriteGateFailureDoesNotReenterCompletion) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-write-gate-failure"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	auto domain = Main::Domain(dataName);
	domain.local().startFromScratch();
	CHECK(domain.local().setPasscode(oldPasscode)
		  == Storage::PasscodeChangeResult::Saved);

	auto gate = Storage::details::WriteOperationGate();
	gate.stop([] {});
	auto result = Storage::PasscodeChangeResult::Saved;
	auto completionCalls = 0;
	auto inCompletion = false;
	auto reentered = false;
	{
		auto stoppedGate
			= Storage::details::ScopedWriteOperationGateForTest(gate);
		domain.local().setPasscodeAsync(
			newPasscode, [&](Storage::PasscodeChangeResult value) {
				if (inCompletion) {
					reentered = true;
				}
				inCompletion = true;
				++completionCalls;
				result = value;
				inCompletion = false;
			});
	}
	CHECK(result == Storage::PasscodeChangeResult::WriteFailed);
	CHECK_EQ(completionCalls, 1);
	CHECK(!reentered);
	CHECK(domain.local().checkPasscode(oldPasscode));
	CHECK(!domain.local().checkPasscode(newPasscode));
}

TEST_CASE(AsyncPasscodeSaveKeepsUiResponsiveDuringAccountCommit) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });
	const auto dataName = u"accounts-passcode-ui-responsive"_q;
	const auto oldPasscode = QByteArray("old passcode");
	const auto newPasscode = QByteArray("new passcode");
	auto domain = Main::Domain(dataName);
	domain.local().startFromScratch();
	CHECK(domain.local().setPasscode(oldPasscode)
		  == Storage::PasscodeChangeResult::Saved);

	auto delayNextAccountWrite = std::atomic_bool(false);
	auto commitMutex = QMutex();
	auto commitCondition = QWaitCondition();
	auto commitEntered = false;
	auto commitReleased = false;
	domain.local().setAccountsWriteBeforeCommitForTest([&] {
		if (!delayNextAccountWrite.exchange(false)) {
			return;
		}
		QMutexLocker lock(&commitMutex);
		commitEntered = true;
		commitCondition.wakeAll();
		while (!commitReleased) {
			commitCondition.wait(&commitMutex);
		}
	});

	auto lateSnapshotState
		= std::make_shared<std::optional<Storage::AccountsWriteSnapshot>>();
	auto accountWriteResult = Storage::AccountsWriteResult::Failed;
	auto accountWorkerMutex = QMutex();
	auto accountWorker = std::thread();
	domain.local().setAccountsWriteAsyncAfterWriteForTest([&] {
		Expects(lateSnapshotState->has_value());
		auto snapshot = std::move(**lateSnapshotState);
		lateSnapshotState->reset();
		delayNextAccountWrite.store(true);
		{
			QMutexLocker workerLock(&accountWorkerMutex);
			accountWorker = std::thread([snapshot = std::move(snapshot),
										 &accountWriteResult]() mutable {
				accountWriteResult = snapshot.writeAccountsResult(true);
			});
		}
		QMutexLocker lock(&commitMutex);
		while (!commitEntered) {
			commitCondition.wait(&commitMutex);
		}
	});

	auto passcodeTask = Fn<void()>();
	domain.local().setAccountsWriteAsyncRunnerForTest(
		[&](Fn<void()> task) { passcodeTask = std::move(task); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto passcodeDone = false;
	auto passcodeResult = Storage::PasscodeChangeResult::WriteFailed;
	domain.local().setPasscodeAsync(newPasscode,
									[&](Storage::PasscodeChangeResult result) {
										passcodeDone = true;
										passcodeResult = result;
										loop.quit();
									});
	CHECK(static_cast<bool>(passcodeTask));
	if (!passcodeTask) {
		return;
	}
	*lateSnapshotState = domain.local().prepareAccountsWrite();
	auto passcodeWorker
		= std::thread([task = std::move(passcodeTask)]() mutable { task(); });
	{
		QMutexLocker lock(&commitMutex);
		while (!commitEntered) {
			commitCondition.wait(&commitMutex);
		}
	}
	auto watchdog = std::thread([&] {
		QMutexLocker lock(&commitMutex);
		while (!commitReleased) {
			if (!commitCondition.wait(&commitMutex, 5000)) {
				commitReleased = true;
				commitCondition.wakeAll();
			}
		}
	});
	auto responsive = false;
	auto releasedByUi = false;
	auto releaseTimer = QTimer();
	releaseTimer.setSingleShot(true);
	QObject::connect(&releaseTimer, &QTimer::timeout, &loop, [&] {
		QMutexLocker lock(&commitMutex);
		responsive = !commitReleased;
		if (!commitReleased) {
			releasedByUi = true;
			commitReleased = true;
			commitCondition.wakeAll();
		}
	});
	releaseTimer.start(10);
	timeout.start(5000);
	loop.exec();
	{
		QMutexLocker lock(&commitMutex);
		if (!commitReleased) {
			commitReleased = true;
			commitCondition.wakeAll();
		}
	}
	{
		QMutexLocker workerLock(&accountWorkerMutex);
		if (accountWorker.joinable()) {
			accountWorker.join();
		}
	}
	passcodeWorker.join();
	watchdog.join();
	CHECK(passcodeDone);
	CHECK(passcodeResult == Storage::PasscodeChangeResult::Saved);
	CHECK(accountWriteResult == Storage::AccountsWriteResult::Written);
	CHECK(responsive);
	CHECK(releasedByUi);
}

TEST_CASE(LegacyAccountsOrderMigratesOnlyUnambiguousSessionIds) {
	using Main::details::LegacyAccountOrderId;
	using Main::details::MigrateLegacyAccountsOrder;
	const auto oldOrder = std::vector<uint64>{102, 101};
	const auto sessions = std::vector<LegacyAccountOrderId<uint64>>{
		{101, 1001},
		{102, 1002},
	};
	const auto restored = MigrateLegacyAccountsOrder(oldOrder, sessions);
	CHECK(restored == (std::vector<uint64>{1002, 1001}));

	const auto ambiguous = MigrateLegacyAccountsOrder(
		std::vector<uint64>{101}, std::vector<LegacyAccountOrderId<uint64>>{
									  {101, 1001},
									  {101, 1002},
								  });
	CHECK(ambiguous == (std::vector<uint64>{101}));
}

TEST_CASE(LegacyAccountsOrderMigratesTestModeSessionIds) {
	using Main::details::LegacySessionUniqueIdForOrder;
	using Main::details::MigrateLegacyAccountsOrder;
	constexpr auto userId = uint64(101);
	const auto legacyId = LegacySessionUniqueIdForOrder(userId, true);
	const auto currentId = MTP::ComposeSessionUniqueId(userId, 0, true);
	const auto expectedLegacyId = userId | (uint64(1) << 56);
	CHECK_EQ(legacyId, expectedLegacyId);
	CHECK(legacyId != currentId);
	const auto restored = MigrateLegacyAccountsOrder(
		std::vector<uint64>{legacyId},
		std::vector<Main::details::LegacyAccountOrderId<uint64>>{
			{legacyId, currentId},
		});
	CHECK(restored == (std::vector<uint64>{currentId}));
}

TEST_CASE(ClosedAccountsWriteGateIsLogged) {
	struct StoppedStorage {
		bool beginWriteOperation() const { return false; }
		bool writeAccounts(bool) const { return false; }
	};
	auto storage = StoppedStorage();
	Test::Unit::ClearCapturedLogs();
	CHECK(!Main::details::WriteAccountsWithRetries(storage, [](int) {}, [] {}));
	CHECK(Test::Unit::TakeCapturedLogs().contains(u"writes are stopped"_q));
}

TEST_CASE(PendingLinkedServerAccountIsNotOfferedADefaultInvite) {
	using Main::details::SignupInviteSlotBlocked;
	CHECK(!SignupInviteSlotBlocked(false, false, false, true, false));
	CHECK(SignupInviteSlotBlocked(false, true, false, true, false));

	const auto slots = std::vector<Main::details::SignupInviteSlot>{{
		.sameEnvironment = true,
		.defaultServer = true,
		.blocked = SignupInviteSlotBlocked(false, true, false, true, false),
		.hasOpenIntro = true,
	}};
	CHECK(!Main::details::SelectSignupInviteSlot(slots).has_value());
}

TEST_CASE(UnremovableAccountsSaveFailureMarkerIsStillReported) {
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(originalPath); });

	// A non-empty directory at the marker path can't be removed as a file.
	const auto markerPath
		= QDir(directory.path()).filePath(u"tdata/accounts_save_failed"_q);
	CHECK(QDir().mkpath(markerPath + u"/held"_q));

	auto domain = Main::Domain(u"accounts-marker-unremovable"_q);
	Test::Unit::ClearCapturedLogs();
	CHECK(domain.local().consumeAccountsSaveFailureMarker());
	CHECK(Test::Unit::TakeCapturedLogs().contains(
		u"could not remove accounts save failure marker"_q));
	{
		using Core::MacProtectedPath::Operation;
		const auto denied = Core::MacProtectedPath::ScopedPathCheckerForTesting(
			[](Operation operation, const QString &path, const char *) {
				return operation != Operation::Stat
					   || !path.endsWith(u"accounts_save_failed"_q);
			});
		Test::Unit::ClearCapturedLogs();
		CHECK(domain.local().consumeAccountsSaveFailureMarker());
		CHECK(Test::Unit::TakeCapturedLogs().contains(u"whose marker stays"_q));
	}
}
