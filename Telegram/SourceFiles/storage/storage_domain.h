/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_map.h"
#include "storage/details/storage_file_utilities.h"

#include <QtCore/QDataStream>
#include <QtCore/QMutex>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace MTP {
class Config;
class AuthKey;
using AuthKeyPtr = std::shared_ptr<AuthKey>;
} // namespace MTP

namespace Main {
class Account;
class Domain;
} // namespace Main

namespace Storage {

enum class StartResult : uchar {
	Success,
	IncorrectPasscode,
	IncorrectPasscodeLegacy,
};

enum class PasscodeChangeResult : uchar {
	Saved,
	WriteFailed,
};

enum class AccountsWriteResult : uchar {
	Written,
	Superseded,
	Failed,
};

class Domain;

class AccountsWriteSnapshot final {
  public:
	[[nodiscard]] AccountsWriteResult writeAccountsResult(bool sync) const;
	[[nodiscard]] bool isLatest() const;

  private:
	AccountsWriteSnapshot() = default;
	friend class Domain;
	struct Coordinator final {
		QMutex mutex;
		std::atomic<quint64> latestVersion = 0;
		std::atomic<quint64> persistedPasscodeVersion = 0;
		std::atomic<quint64> rejectedPasscodeVersion = 0;
#ifdef TDESKTOP_UNIT_TESTS
		Fn<void()> beforeCommitForTest;
		Fn<void()> beforePasscodeFallbackForTest;
#endif
	};

	QString _path;
	QString _name;
	QByteArray _passcodeKeySalt;
	QByteArray _passcodeKeyEncrypted;
	QByteArray _committedPasscodeKeySalt;
	QByteArray _committedPasscodeKeyEncrypted;
	MTP::AuthKeyPtr _localKey;
	std::vector<int> _accountIndices;
	int _activeIndex = 0;
	std::shared_ptr<Coordinator> _coordinator;
	quint64 _version = 0;
	quint64 _passcodeVersion = 0;
	quint64 _committedPasscodeVersion = 0;
};

namespace details {

struct AccountListEntry final {
	int index = 0;
	bool isLast = false;
};

struct AccountList final {
	std::vector<AccountListEntry> entries;
	int active = 0;
	bool hasActive = false;
};

[[nodiscard]] inline std::optional<AccountList> ReadAccountList(
		QDataStream &stream,
		int maxAccounts) {
	auto result = AccountList();
	auto count = qint32();
	stream >> count;
	if (stream.status() != QDataStream::Ok
		|| count <= 0
		|| count > maxAccounts) {
		return std::nullopt;
	}

	auto tried = base::flat_set<int>();
	result.entries.reserve(count);
	for (auto i = 0; i != count; ++i) {
		auto index = qint32();
		stream >> index;
		if (stream.status() != QDataStream::Ok) {
			return std::nullopt;
		}
		if (index >= 0
			&& index < maxAccounts
			&& tried.emplace(index).second) {
			result.entries.push_back({
				.index = index,
				.isLast = (i + 1 == count),
			});
		}
	}
	if (!stream.atEnd()) {
		stream >> result.active;
		if (stream.status() != QDataStream::Ok) {
			return std::nullopt;
		}
		result.hasActive = true;
	}
	return result;
}

[[nodiscard]] inline bool ShouldKeepAccountOnStartup(
		uint64 sessionId,
		bool pendingServerReenrollment,
		bool noSessionRestored,
		bool isLastAccount) {
	return sessionId != 0
		|| pendingServerReenrollment
		|| (noSessionRestored && isLastAccount);
}

class AccountStartupSelector final {
public:
  [[nodiscard]] bool keep(uint64 sessionId, const std::string &serverIdentity,
						  bool pendingServerReenrollment, bool isLastAccount) {
	  if (!ShouldKeepAccountOnStartup(sessionId, pendingServerReenrollment,
									  _sessions.empty(), isLastAccount)) {
		  return false;
	  }
	  const auto added = _sessions.emplace(sessionId, serverIdentity).second;
	  // Unknown servers cannot be told apart; Account::start() blocks them.
	  return added || pendingServerReenrollment || serverIdentity.empty();
  }

	[[nodiscard]] bool empty() const {
		return _sessions.empty();
	}

private:
  base::flat_set<std::pair<uint64, std::string>> _sessions;
};

} // namespace details

class Domain final {
public:
	Domain(not_null<Main::Domain*> owner, const QString &dataName);
	~Domain();

	[[nodiscard]] StartResult start(const QByteArray &passcode);
	void startAdded(
		not_null<Main::Account*> account,
		std::unique_ptr<MTP::Config> config);
	[[nodiscard]] static details::WriteOperation beginWriteOperation();
	[[nodiscard]] AccountsWriteSnapshot prepareAccountsWrite() const;
	[[nodiscard]] bool writeAccounts(bool sync = false);
	[[nodiscard]] bool writeAccounts(AccountsWriteSnapshot &snapshot,
									 bool sync);
	void writeAccountsAsync(Fn<void(bool)> done);
	// Runs write() now, or once no passcode change is on its worker: a newer
	// snapshot taken before then would make the worker reject the change.
	void runAfterPasscodeChange(Fn<void()> write);
	[[nodiscard]] bool writeAccountsSaveFailureMarker();
	[[nodiscard]] bool consumeAccountsSaveFailureMarker();
	[[nodiscard]] bool consumePasscodeSaveFailureMarker();
	// done() runs on the main thread. An unset |existed| first gets whether
	// a marker was there before this write.
	void writeLinkedEnrollmentMarkerAsync(
		Fn<void(bool)> done,
		std::shared_ptr<std::optional<bool>> existed = nullptr);
	[[nodiscard]] bool hasLinkedEnrollmentMarker() const;
	// Queued behind earlier marker writes and ahead of later ones.
	void clearLinkedEnrollmentMarker();
	// The same, with the marker counting as gone before the disk catches up.
	void discardLinkedEnrollmentMarker();
	// Never waits for queued marker tasks.
	void startFromScratch();

	[[nodiscard]] bool checkPasscode(const QByteArray &passcode) const;
	[[nodiscard]] PasscodeChangeResult setPasscode(const QByteArray &passcode);
	void setPasscodeAsync(const QByteArray &passcode,
						  Fn<void(PasscodeChangeResult)> done);

	// True until every started or queued change has finished.
	[[nodiscard]] bool passcodeChangePending() const;
	// Shutdown cannot wait for a change that is queued or still on its worker.
	void finishPasscodeChange();
	// Call after the last shutdown write. Leaves a warning for the next launch
	// if a passcode change that nothing reported never reached the disk.
	void recordUnsavedPasscodeChange();

	[[nodiscard]] int oldVersion() const;
	void clearOldVersion();

	[[nodiscard]] rpl::producer<> localPasscodeChanged() const;
	[[nodiscard]] bool hasLocalPasscode() const;

#ifdef TDESKTOP_UNIT_TESTS
	void setAccountsWriteAsyncRunnerForTest(Fn<void(Fn<void()>)> runner);
	void setAccountsWriteBeforeCommitForTest(Fn<void()> callback);
	void setAccountsWriteBeforePasscodeFallbackForTest(Fn<void()> callback);
	void setAccountsWriteAsyncAfterWriteForTest(Fn<void()> callback);
	void setLinkedEnrollmentWriteRunnerForTest(Fn<void(Fn<void()>)> runner) {
		_linkedEnrollmentWriteRunnerForTest = std::move(runner);
	}
	// Runs on the worker, before the next queued marker task.
	void setLinkedEnrollmentTaskBeforeRunForTest(Fn<void()> callback) {
		_linkedEnrollmentTaskBeforeRunForTest = std::move(callback);
	}
	// Blocks until every queued marker task has finished.
	static void drainLinkedEnrollmentTasksForTest();
#endif

  private:
	struct QueuedPasscodeChange final {
		QByteArray passcode;
		Fn<void(PasscodeChangeResult)> done;
	};

	enum class StartModernResult {
		Success,
		IncorrectPasscode,
		Failed,
		Empty,
	};

	[[nodiscard]] StartModernResult startModern(const QByteArray &passcode);
	void startWithSingleAccount(
		const QByteArray &passcode,
		std::unique_ptr<Main::Account> account);
	void generateLocalKey();
	void encryptLocalKey(const QByteArray &passcode);
	void writeAccountsAsync(AccountsWriteSnapshot snapshot,
							Fn<void(AccountsWriteResult)> done);
	void writePasscodeAccountsAsync(AccountsWriteSnapshot snapshot,
									quint64 passcodeVersion,
									Fn<void(bool)> done);
	void writeQueuedAccountsAsync();
	void startQueuedPasscodeChange();
	void queueLinkedEnrollmentTask(Fn<void()> task);
	void queueLinkedEnrollmentMarkerRemoval(
		std::shared_ptr<std::atomic<int>> pending);

	const not_null<Main::Domain*> _owner;
	const QString _dataName;
	const std::shared_ptr<AccountsWriteSnapshot::Coordinator>
		_accountsWriteCoordinator;
	// Queued removals after which the marker already counts as gone. Shared,
	// because a removal may outlive this object.
	const std::shared_ptr<std::atomic<int>> _pendingMarkerDiscards
		= std::make_shared<std::atomic<int>>(0);

	MTP::AuthKeyPtr _localKey;
	MTP::AuthKeyPtr _passcodeKey;
	QByteArray _passcodeKeySalt;
	QByteArray _passcodeKeyEncrypted;
	QByteArray _pendingPasscodeKeySalt;
	QByteArray _pendingPasscodeKeyEncrypted;
	int _oldVersion = 0;
	quint64 _passcodeVersion = 0;
	quint64 _pendingPasscodeVersion = 0;
	quint64 _passcodeAttemptVersion = 0;
	quint64 _unsavedPasscodeVersion = 0;
	QByteArray _pendingPasscode;

	bool _hasLocalPasscode = false;
	rpl::event_stream<> _passcodeKeyChanged;
	bool _passcodeWriteInProgress = false;
	bool _queuedAccountsWrite = false;
	std::vector<Fn<void(bool)>> _queuedAccountsWriteCallbacks;
	Fn<void()> _writeAfterPasscodeChange;
	std::vector<QueuedPasscodeChange> _queuedPasscodeChanges;
#ifdef TDESKTOP_UNIT_TESTS
	Fn<void(Fn<void()>)> _accountsWriteAsyncRunnerForTest;
	Fn<void()> _accountsWriteAsyncAfterWriteForTest;
	Fn<void(Fn<void()>)> _linkedEnrollmentWriteRunnerForTest;
	Fn<void()> _linkedEnrollmentTaskBeforeRunForTest;
#endif
};

} // namespace Storage
