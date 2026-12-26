/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/weak_ptr.h"
#include "crl/crl_on_main.h"
#include "logs.h"
#include "mtproto/mtproto_dc_options.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Main::details {

struct SignupInviteSlot {
	bool hasSession = false;
	bool sameEnvironment = false;
	bool defaultServer = false;
	bool blocked = false;
	bool hasOpenIntro = false;
};

struct DefaultServerLinkAccountSlot {
	bool hasSession = false;
	bool sameEnvironment = false;
	bool defaultServer = false;
	bool blocked = false;
	bool serverReenrollmentReserved = false;
};

struct AccountActivationSlot {
	int index = 0;
	bool serverReenrollmentReserved = false;
};

template <typename UserIdentity>
[[nodiscard]] bool CanReuseExistingAccount(
	MTP::Environment currentEnvironment, const UserIdentity &currentUser,
	const std::string &currentServerIdentity,
	MTP::Environment existingEnvironment, const UserIdentity &existingUser,
	const std::string &existingServerIdentity) {
	return !currentServerIdentity.empty()
		   && (currentEnvironment == existingEnvironment)
		   && (currentUser == existingUser)
		   && (currentServerIdentity == existingServerIdentity);
}

template <typename UserIdentity, typename IntroData, typename Target>
[[nodiscard]] bool TryReuseExistingAccount(
	MTP::Environment currentEnvironment, const UserIdentity &currentUser,
	const std::string &currentServerIdentity,
	MTP::Environment existingEnvironment, const UserIdentity &existingUser,
	const std::string &existingServerIdentity, IntroData &source,
	Target &target) {
	if (!CanReuseExistingAccount(currentEnvironment, currentUser,
								 currentServerIdentity, existingEnvironment,
								 existingUser, existingServerIdentity)) {
		return false;
	}
	if (auto linked = source.takeLinkedFragmentLink()) {
		target.setPendingConfirmedFragmentLink(std::move(*linked));
	}
	return true;
}

template <typename Selection, typename Candidates, typename MatchesSelection>
[[nodiscard]] auto SelectLinkedServerPin(const Selection &selection,
										 const Candidates &candidates,
										 MatchesSelection &&matchesSelection)
	-> std::optional<typename Candidates::value_type> {
	for (const auto &candidate : candidates) {
		if (matchesSelection(selection, candidate)) {
			return candidate;
		}
	}
	return std::nullopt;
}

template <typename Selection, typename ServerPin, typename MatchesSelection>
[[nodiscard]] bool SameServerDefaultInvite(
	const Selection &linkHost, const Selection &defaultSelection,
	const ServerPin &sourcePin, MatchesSelection &&matchesSelection) {
	return (linkHost.isEmpty() || matchesSelection(linkHost, sourcePin))
		   && matchesSelection(defaultSelection, sourcePin);
}

template <typename Config, typename PinnedServer>
[[nodiscard]] std::optional<int>
ConfigureLinkedServerOptions(Config &config,
							 const std::optional<PinnedServer> &pinnedServer,
							 int notSetMainDcId) {
	config.dcOptions().constructUnenrolled();
	if (pinnedServer) {
		if (!config.dcOptions().setCustomServerFromExistingAccount(
				*pinnedServer)) {
			return std::nullopt;
		}
		return pinnedServer->dcId;
	}
	return notSetMainDcId;
}

// Whether a linked server's enrollment may still create its account.
enum class LinkedEnrollmentStart {
	Ready,
	Superseded,
	NotRecorded,
};

[[nodiscard]] constexpr bool CanAddLinkedServerAccount(std::size_t accountCount,
													   int maximumAccounts) {
	return (maximumAccounts > 0)
		   && (accountCount < static_cast<std::size_t>(maximumAccounts));
}

[[nodiscard]] constexpr bool
CanRemoveRedundantAccount(bool isActive, bool hasWindow, bool hasSession,
						  bool serverReenrollmentReserved,
						  bool hasAcceptedServerKey) {
	return !isActive && !hasWindow && !hasSession && !serverReenrollmentReserved
		   && !hasAcceptedServerKey;
}

enum class AccountCleanupReason {
	RedundantSlotPruning,
	LastLogout,
};

enum class AccountCleanupRoute {
	RedundantAccountPruning,
	LastLogout,
};

[[nodiscard]] constexpr AccountCleanupReason
AccountCleanupReasonFor(AccountCleanupRoute route) {
	return (route == AccountCleanupRoute::LastLogout)
			   ? AccountCleanupReason::LastLogout
			   : AccountCleanupReason::RedundantSlotPruning;
}

template <typename PruneRedundantAccounts, typename ResetAfterLogout>
void RunAccountCleanup(AccountCleanupReason reason,
					   PruneRedundantAccounts &&pruneRedundantAccounts,
					   ResetAfterLogout &&resetAfterLogout) {
	std::forward<PruneRedundantAccounts>(pruneRedundantAccounts)();
	if (reason == AccountCleanupReason::LastLogout) {
		std::forward<ResetAfterLogout>(resetAfterLogout)();
	}
}

struct OtherWindowState {
	bool primary = false;
	bool closing = false;
	bool hasSession = false;
};

// Whether another window is a reason not to quit when one is closed. With
// nobody signed in, a signed-out window counts too, such as a linked server's.
// The count covers every account, since one may have no window of its own.
[[nodiscard]] inline bool
OtherWindowKeepsAppRunning(const std::vector<OtherWindowState> &others,
						   int accountsWithSession) {
	return std::any_of(others.begin(), others.end(), [&](const auto &other) {
		return other.primary && !other.closing
			   && (other.hasSession || !accountsWithSession);
	});
}

[[nodiscard]] constexpr bool
CanActivateAccount(bool serverReenrollmentReserved) {
	return !serverReenrollmentReserved;
}

[[nodiscard]] inline std::optional<std::size_t> SelectDefaultServerLinkAccount(
	const std::vector<DefaultServerLinkAccountSlot> &slots) {
	auto sessionless = std::optional<std::size_t>();
	for (auto i = std::size_t(0); i != slots.size(); ++i) {
		const auto &slot = slots[i];
		if (!slot.sameEnvironment || !slot.defaultServer || slot.blocked
			|| !CanActivateAccount(slot.serverReenrollmentReserved)) {
			continue;
		} else if (slot.hasSession) {
			return i;
		} else if (!sessionless) {
			sessionless = i;
		}
	}
	return sessionless;
}

template <typename EnsureWindow, typename SetPendingLink, typename OpenLink>
[[nodiscard]] bool
OpenConfirmedFragmentLinkInWindow(EnsureWindow &&ensureWindow,
								  SetPendingLink &&setPendingLink,
								  OpenLink &&openLink) {
	auto window = std::forward<EnsureWindow>(ensureWindow)();
	if (!window) {
		return false;
	}
	std::forward<SetPendingLink>(setPendingLink)();
	std::forward<OpenLink>(openLink)(window);
	return true;
}

inline constexpr auto kAccountsWriteAttempts = 3;

[[nodiscard]] constexpr bool ShouldRetryAccountsWrite(int failedAttempts) {
	return failedAttempts < kAccountsWriteAttempts;
}

template <typename Storage, typename Snapshot>
class AsyncAccountsWriteSnapshotAdapter final {
  public:
	AsyncAccountsWriteSnapshotAdapter(Storage &storage, Snapshot snapshot)
		: _storage(&storage), _snapshot(std::move(snapshot)) {}

	[[nodiscard]] auto beginWriteOperation() const {
		return Storage::beginWriteOperation();
	}

	[[nodiscard]] bool writeAccounts(bool sync) {
		return _storage->writeAccounts(_snapshot, sync)
			   || !_snapshot.isLatest();
	}

  private:
	Storage *_storage = nullptr;
	Snapshot _snapshot;
};

template <typename Storage, typename Snapshot>
[[nodiscard]] auto MakeAsyncAccountsWriteSnapshotAdapter(Storage &storage,
														 Snapshot snapshot) {
	return AsyncAccountsWriteSnapshotAdapter<Storage, Snapshot>(
		storage, std::move(snapshot));
}

template <typename AccountStorage, typename OnAttemptFailed,
		  typename ShowFailureToast>
[[nodiscard]] bool
WriteAccountsWithRetries(AccountStorage &storage,
						 OnAttemptFailed &&onAttemptFailed,
						 ShowFailureToast &&showFailureToast) {
	auto failedAttempts = 0;
	while (true) {
		auto succeeded = false;
		{
			const auto operation = storage.beginWriteOperation();
			if (!operation) {
				LOG(("App Error: accounts list not written, local storage "
					 "writes are stopped."));
				return false;
			}
			succeeded = storage.writeAccounts(true);
		}
		if (succeeded) {
			return true;
		}
		onAttemptFailed(++failedAttempts);
		if (!ShouldRetryAccountsWrite(failedAttempts)) {
			showFailureToast();
			return false;
		}
	}
}

template <typename Id> struct LegacyAccountOrderId final {
	Id legacyId = 0;
	Id currentId = 0;
};

inline constexpr auto kLegacySessionUniqueIdTestModeBit = uint64(1) << 56;

[[nodiscard]] inline uint64 LegacySessionUniqueIdForOrder(uint64 userBare,
														  bool testMode) {
	return userBare
		   | (testMode ? kLegacySessionUniqueIdTestModeBit : uint64(0));
}

template <typename Id>
[[nodiscard]] inline std::vector<Id> MigrateLegacyAccountsOrder(
	const std::vector<Id> &order,
	const std::vector<LegacyAccountOrderId<Id>> &sessions) {
	auto candidates = std::map<Id, std::set<Id>>();
	for (const auto &session : sessions) {
		candidates[session.legacyId].insert(session.currentId);
	}
	auto migration = std::map<Id, Id>();
	for (const auto &[legacyId, currentIds] : candidates) {
		if (currentIds.size() == 1 && *currentIds.begin() != legacyId) {
			migration.emplace(legacyId, *currentIds.begin());
		}
	}
	auto result = order;
	for (auto &id : result) {
		if (const auto i = migration.find(id); i != migration.end()) {
			id = i->second;
		}
	}
	return result;
}

template <typename Storage, typename OnAttemptFailed,
		  typename OnFailureMarkerWriteFailed>
[[nodiscard]] bool FlushPendingAccountsWriteBeforeFinish(
	bool pending, Storage &storage, OnAttemptFailed &&onAttemptFailed,
	OnFailureMarkerWriteFailed &&onFailureMarkerWriteFailed) {
	if (!pending) {
		return true;
	}
	const auto flushed = WriteAccountsWithRetries(
		storage, std::forward<OnAttemptFailed>(onAttemptFailed), [] {});
	if (!flushed && !storage.writeAccountsSaveFailureMarker()) {
		std::forward<OnFailureMarkerWriteFailed>(onFailureMarkerWriteFailed)();
	}
	return flushed;
}

template <typename RunAsync, typename RunOnMain, typename AccountStorage,
		  typename OnAttemptFailed, typename OnComplete>
void WriteAccountsWithRetriesAsync(RunAsync &&runAsync, RunOnMain &&runOnMain,
								   AccountStorage storage,
								   OnAttemptFailed &&onAttemptFailed,
								   OnComplete &&onComplete) {
	std::forward<RunAsync>(runAsync)(
		[storage = std::move(storage),
		 runOnMain = std::forward<RunOnMain>(runOnMain),
		 onAttemptFailed = std::forward<OnAttemptFailed>(onAttemptFailed),
		 onComplete = std::forward<OnComplete>(onComplete)]() mutable {
			const auto succeeded
				= WriteAccountsWithRetries(storage, onAttemptFailed, [] {});
			runOnMain(
				[succeeded, onComplete = std::move(onComplete)]() mutable {
					onComplete(succeeded);
				});
		});
}

template <typename Domain, typename RunAsync, typename AccountStorage,
		  typename OnAttemptFailed, typename OnComplete>
void ScheduleDomainAccountsWrite(Domain *domain, RunAsync &&runAsync,
								 AccountStorage storage,
								 OnAttemptFailed &&onAttemptFailed,
								 OnComplete &&onComplete) {
	WriteAccountsWithRetriesAsync(
		std::forward<RunAsync>(runAsync),
		[weak = base::make_weak(domain)](auto task) {
			crl::on_main(weak, std::move(task));
		},
		std::move(storage), std::forward<OnAttemptFailed>(onAttemptFailed),
		std::forward<OnComplete>(onComplete));
}

template <typename ScheduleLatest>
void RetryAccountsWriteAfterFailure(bool succeeded,
									ScheduleLatest &&scheduleLatest) {
	if (!succeeded) {
		std::forward<ScheduleLatest>(scheduleLatest)();
	}
}

[[nodiscard]] inline std::optional<int>
SelectAccountForActivation(int preferred,
						   const std::vector<AccountActivationSlot> &slots) {
	for (const auto &slot : slots) {
		if (slot.index == preferred
			&& CanActivateAccount(slot.serverReenrollmentReserved)) {
			return slot.index;
		}
	}
	for (const auto &slot : slots) {
		if (CanActivateAccount(slot.serverReenrollmentReserved)) {
			return slot.index;
		}
	}
	return std::nullopt;
}

// An account waiting for a linked server belongs to that server, even while
// it still looks like an unused default one.
[[nodiscard]] constexpr bool
CanReuseSessionlessAccount(bool hasSession, bool sameEnvironment,
						   bool serverReenrollmentReserved,
						   bool pendingLinkedServer) {
	return !hasSession && sameEnvironment && !serverReenrollmentReserved
		   && !pendingLinkedServer;
}

[[nodiscard]] constexpr bool
SignupInviteSlotBlocked(bool configBlocked, bool pendingLinkedServer,
						bool hasSession, bool sameEnvironment,
						bool serverReenrollmentReserved) {
	return configBlocked
		   || !CanReuseSessionlessAccount(hasSession, sameEnvironment,
										  serverReenrollmentReserved,
										  pendingLinkedServer);
}

template <typename ApplyToOpenIntro, typename QueueForIntro>
void DeliverSignupInviteToIntro(bool newWindow, bool hasOpenIntro,
								ApplyToOpenIntro &&applyToOpenIntro,
								QueueForIntro &&queueForIntro) {
	if (newWindow || !hasOpenIntro || !applyToOpenIntro()) {
		queueForIntro();
	}
}

template <typename Window, typename ActivePrimaryWindow>
[[nodiscard]] Window *
SelectSignupInviteWindow(Window *separateWindow, bool isActiveAccount,
						 ActivePrimaryWindow &&activePrimaryWindow) {
	if (separateWindow) {
		return separateWindow;
	}
	return isActiveAccount ? activePrimaryWindow() : nullptr;
}

[[nodiscard]] inline std::optional<std::size_t>
SelectSignupInviteSlot(const std::vector<SignupInviteSlot> &slots) {
	auto sessionless = std::optional<std::size_t>();
	for (auto i = std::size_t(0); i != slots.size(); ++i) {
		const auto &slot = slots[i];
		if (slot.hasSession || !slot.sameEnvironment || !slot.defaultServer
			|| slot.blocked) {
			continue;
		} else if (slot.hasOpenIntro) {
			return i;
		} else if (!sessionless) {
			sessionless = i;
		}
	}
	return sessionless;
}

[[nodiscard]] constexpr bool
CanOpenPendingConfirmedLink(bool hasMainWindow, bool passcodeLocked,
							bool setupEmailLocked) {
	return hasMainWindow && !passcodeLocked && !setupEmailLocked;
}

} // namespace Main::details
