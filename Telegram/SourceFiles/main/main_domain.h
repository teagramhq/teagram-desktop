/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "main/main_domain_policy.h"

#include <functional>

namespace Storage {
class Domain;
enum class StartResult : uchar;
} // namespace Storage

namespace MTP {
class Config;
enum class Environment : uchar;
} // namespace MTP

namespace Main {

class Account;
class Session;
class PendingLinkedServer;

class Domain final : public base::has_weak_ptr {
public:
	struct AccountWithIndex {
		int index = 0;
		std::unique_ptr<Account> account;
	};

	static constexpr auto kMaxAccounts = 3;
	static constexpr auto kPremiumMaxAccounts = 6;

	explicit Domain(const QString &dataName);
	~Domain();

	[[nodiscard]] bool started() const { return !_accounts.empty(); }
	[[nodiscard]] Storage::StartResult start(const QByteArray &passcode);
	void resetWithForgottenPasscode();
	void finish();

	[[nodiscard]] int maxAccounts() const;
	[[nodiscard]] rpl::producer<int> maxAccountsChanges() const;

	[[nodiscard]] Storage::Domain &local() const {
		return *_local;
	}

	[[nodiscard]] auto accounts() const
		-> const std::vector<AccountWithIndex> &;
	[[nodiscard]] std::vector<not_null<Account*>> orderedAccounts() const;
	[[nodiscard]] rpl::producer<Account*> activeValue() const;
	[[nodiscard]] rpl::producer<> accountsChanges() const;
	[[nodiscard]] Account *maybeLastOrSomeAuthedAccount();
	[[nodiscard]] int accountsAuthedCount() const;

	// Expects(started());
	[[nodiscard]] Account &active() const;
	[[nodiscard]] rpl::producer<not_null<Account*>> activeChanges() const;

	[[nodiscard]] rpl::producer<Session*> activeSessionValue() const;
	[[nodiscard]] rpl::producer<Session*> activeSessionChanges() const;

	[[nodiscard]] int unreadBadge() const;
	[[nodiscard]] bool unreadBadgeMuted() const;
	[[nodiscard]] rpl::producer<> unreadBadgeChanges() const;
	void notifyUnreadBadgeChanged();

	[[nodiscard]] not_null<Main::Account*> add(MTP::Environment environment);
	void addLinkedServerActivated(MTP::Environment environment,
								  PendingLinkedServer linkedServer);
	void maybeActivate(not_null<Main::Account*> account);
	void activate(not_null<Main::Account*> account);
	bool addActivated(MTP::Environment environment, bool newWindow = false,
					  QString signupInviteSecret = {},
					  QString signupInviteOrigin = {});

	// A warning shown in a hidden or minimized window expires unseen, so the
	// markers stay until a window can show it.
	void showSaveFailures(bool windowVisible, Fn<void()> accountsFailed,
						  Fn<void()> passcodeFailed);

	// Drops session-less accounts that have no window open for them,
	// except for the active account.
	void removeRedundantAccounts();
	void scheduleWriteAccounts();

	// Interface for Storage::Domain.
	void accountAddedInStorage(AccountWithIndex accountWithIndex);
	void activateFromStorage(int index);
	[[nodiscard]] int activeForStorage() const;

private:
  friend class Storage::Domain;
#ifdef TDESKTOP_UNIT_TESTS
  friend struct DomainTestAccess;
#endif
  [[nodiscard]] not_null<Main::Account *>
  addWithConfig(std::unique_ptr<MTP::Config> config, int mainDcId);
  void activateAfterStarting();
  void closeAccountWindows(not_null<Main::Account *> account);
  using AccountWindowCheck = std::function<bool(not_null<Account *>)>;
  using PasscodeCleanup = std::function<bool()>;
  template <typename ApplyCleanup>
  void removeRedundantAccounts(ApplyCleanup &&applyCleanup) {
	  applyCleanup(details::AccountCleanupReasonFor(
		  details::AccountCleanupRoute::RedundantAccountPruning));
  }
  void removeRedundantAccountsAfterLogout();
  template <typename ApplyCleanup>
  void removeRedundantAccountsAfterLogout(ApplyCleanup &&applyCleanup) {
	  applyCleanup(details::AccountCleanupReasonFor(
		  details::AccountCleanupRoute::LastLogout));
  }
  void cleanupRedundantAccounts(details::AccountCleanupReason reason,
								const AccountWindowCheck &hasSeparateWindow,
								const PasscodeCleanup &removePasscodeIfEmpty);
  template <typename Application> bool removePasscodeIfEmpty(Application &app);
  // Pruning can drop a signed-out account that alone holds the linked
  // server's pin, so pins are read first. A surviving account's pin wins.
  template <typename ReadPin, typename Prune>
  [[nodiscard]] auto pruneAndSelectLinkedServerPin(const QString &selection,
												   ReadPin &&readPin,
												   Prune &&prune) {
	  const auto select = [&] {
		  auto candidates = std::vector<MTP::CustomServer>();
		  candidates.reserve(_accounts.size());
		  for (const auto &[index, account] : _accounts) {
			  candidates.push_back(readPin(not_null(account.get())));
		  }
		  return details::SelectLinkedServerPin(
			  selection, candidates, MTP::CustomServerMatchesSelection);
	  };
	  const auto before = select();
	  prune();
	  const auto after = select();
	  return after ? after : before;
  }
  void keepPreferencesForLinkedServer(
	  Fn<void(bool)> done,
	  std::shared_ptr<std::optional<bool>> markerExisted = nullptr);
  // enroll() returns whether it created the account.
  void enrollLinkedServer(Fn<bool(details::LinkedEnrollmentStart)> enroll);
  [[nodiscard]] bool addKeptLinkedServer(MTP::Environment environment,
										 PendingLinkedServer linkedServer);
  template <typename Application>
  void removePasscodeIfEmptyAfterStarting(Application &app);
  static void showPasscodeSaveFailure();
  [[nodiscard]] static bool quitting();
  // The body of scheduleWriteAccounts(), in a header for the unit target.
  template <typename RunAsync> void scheduleWriteAccountsOn(RunAsync runAsync);
  void saveUnsavedStateBeforeFinish();
  void flushUnsavedAccounts();
  static void showAccountsSaveFailure();
  void watchSession(not_null<Account *> account);
  void checkForLastProductionConfig(not_null<Main::Account *> account);
  void updateUnreadBadge();
  void scheduleUpdateUnreadBadge();
  void suggestExportIfNeeded();

  const QString _dataName;
  const std::unique_ptr<Storage::Domain> _local;

  std::vector<AccountWithIndex> _accounts;
  rpl::event_stream<> _accountsChanges;
  rpl::variable<Account *> _active = nullptr;
  int _accountToActivate = -1;
  int _lastActiveIndex = -1;
  int _linkedEnrollmentAttempt = 0;
  // Set while an attempt is pending. The first marker write of those attempts
  // fills it with whether a marker was there before them.
  std::shared_ptr<std::optional<bool>> _linkedMarkerExisted;
  bool _writeAccountsScheduled = false;
  bool _writeAccountsAgain = false;
  // Only a write that reached the disk clears this.
  bool _accountsUnsaved = false;

  rpl::event_stream<Session *> _activeSessions;

  rpl::event_stream<> _unreadBadgeChanges;
  int _unreadBadge = 0;
  bool _unreadBadgeMuted = true;
  bool _unreadBadgeUpdateScheduled = false;

  rpl::variable<int> _lastMaxAccounts;

  rpl::lifetime _activeLifetime;
  rpl::lifetime _lifetime;
};

} // namespace Main
