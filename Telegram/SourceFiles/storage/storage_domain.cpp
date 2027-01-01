/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "storage/storage_domain.h"

#include "core/version.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/serialize_common.h"
#include "storage/storage_account.h"
#include "mtproto/mtproto_config.h"
#include "main/main_domain.h"
#include "main/main_domain_policy.h"
#include "main/main_account.h"
#include "core/mac_protected_path_access.h"
#include "base/random.h"
#include <crl/crl.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMutexLocker>
#include <QtCore/QSaveFile>

namespace Storage {
namespace {

using namespace details;
using Core::MacProtectedPath::Operation;

[[nodiscard]] bool CheckDomainPath(Operation operation, const QString &path,
								   const char *callsite) {
	return Core::MacProtectedPath::CheckPathForUse(operation, path, callsite);
}

[[nodiscard]] QString BaseGlobalPath() {
#ifdef TDESKTOP_UNIT_TESTS
	return QDir::currentPath() + u"/tdata/"_q;
#else
	return cWorkingDir() + u"tdata/"_q;
#endif
}

[[nodiscard]] QString AccountsSaveFailureMarkerPath() {
	return BaseGlobalPath() + u"accounts_save_failed"_q;
}

[[nodiscard]] QString PasscodeSaveFailureMarkerPath() {
	return BaseGlobalPath() + u"passcode_save_failed"_q;
}

[[nodiscard]] QString LinkedEnrollmentMarkerPath() {
	return BaseGlobalPath() + u"linked_enrollment"_q;
}

[[nodiscard]] bool WriteGlobalMarker(const QString &path) {
	const auto directory = BaseGlobalPath();
	if (!CheckDomainPath(Operation::Stat, directory, Q_FUNC_INFO)) {
		return false;
	} else if (!QDir().exists(directory)
			   && (!CheckDomainPath(Operation::Mkdir, directory, Q_FUNC_INFO)
				   || !QDir().mkpath(directory))) {
		return false;
	} else if (!CheckDomainPath(Operation::Write, path, Q_FUNC_INFO)) {
		return false;
	}
	auto marker = QSaveFile(path);
	if (!marker.open(QIODevice::WriteOnly) || marker.write("1") != 1) {
		return false;
	} else if (!CheckDomainPath(Operation::Rename, path, Q_FUNC_INFO)) {
		return false;
	}
	return marker.commit();
}

[[nodiscard]] bool GlobalMarkerExists(const QString &path) {
	return CheckDomainPath(Operation::Stat, path, Q_FUNC_INFO)
		   && QFileInfo::exists(path);
}

// Linked enrollment marker writes and removals run one at a time in the order
// they were asked for, so an older removal cannot erase a newer marker.
[[nodiscard]] crl::queue &LinkedEnrollmentQueue() {
	// Never destroyed: a task may still be queued while statics are.
	static const auto result = new crl::queue();
	return *result;
}

// False only when the marker is confirmed absent, so a lookup that was refused
// or failed never passes for a missing marker.
[[nodiscard]] bool GlobalMarkerMayExist(const QString &path) {
	return !CheckDomainPath(Operation::Stat, path, Q_FUNC_INFO)
		   || !details::ConfirmedAbsent(path);
}

[[nodiscard]] bool RemoveGlobalMarker(const QString &path,
									  const QString &name) {
	if (!GlobalMarkerExists(path)) {
		return false;
	} else if (!CheckDomainPath(Operation::Unlink, path, Q_FUNC_INFO)) {
		LOG(("Storage Error: not allowed to remove %1 marker.").arg(name));
		return false;
	} else if (!QFile::remove(path)) {
		LOG(("Storage Error: could not remove %1 marker.").arg(name));
		return false;
	}
	return true;
}

[[nodiscard]] bool ConsumeGlobalMarker(const QString &path,
									   const QString &name) {
	if (!GlobalMarkerMayExist(path)) {
		return false;
	} else if (!RemoveGlobalMarker(path, name)) {
		// Repeating the warning on the next launch beats losing it.
		LOG(("Storage Error: reporting the %1 whose marker stays.").arg(name));
	}
	return true;
}

[[nodiscard]] QString ComputeKeyName(const QString &dataName) {
	// We dropped old test authorizations when migrated to multi auth.
	// return "key_" + dataName + (cTestMode() ? "[test]" : "");
	return "key_" + dataName;
}

} // namespace

Domain::Domain(not_null<Main::Domain *> owner, const QString &dataName)
	: _owner(owner), _dataName(dataName),
	  _accountsWriteCoordinator(
		  std::make_shared<AccountsWriteSnapshot::Coordinator>()) {}

Domain::~Domain() = default;

bool Domain::writeAccountsSaveFailureMarker() {
	return WriteGlobalMarker(AccountsSaveFailureMarkerPath());
}

bool Domain::consumeAccountsSaveFailureMarker() {
	return ConsumeGlobalMarker(AccountsSaveFailureMarkerPath(),
							   u"accounts save failure"_q);
}

bool Domain::consumePasscodeSaveFailureMarker() {
	return ConsumeGlobalMarker(PasscodeSaveFailureMarkerPath(),
							   u"passcode save failure"_q);
}

void Domain::writeLinkedEnrollmentMarkerAsync(
	Fn<void(bool)> done, std::shared_ptr<std::optional<bool>> existed) {
	auto operation = details::BeginWriteOperation();
	if (!operation) {
		done(false);
		return;
	}
	auto task = [path = LinkedEnrollmentMarkerPath(),
				 operation = std::move(operation), done = std::move(done),
				 existed = std::move(existed)]() mutable {
		const auto before = existed && GlobalMarkerMayExist(path);
		const auto written = WriteGlobalMarker(path);
		crl::on_main([before, written, done = std::move(done),
					  existed = std::move(existed)] {
			if (existed && !existed->has_value()) {
				*existed = before;
			}
			done(written);
		});
	};
#ifdef TDESKTOP_UNIT_TESTS
	if (const auto runner = base::take(_linkedEnrollmentWriteRunnerForTest)) {
		runner(std::move(task));
		return;
	}
#endif
	queueLinkedEnrollmentTask(std::move(task));
}

void Domain::queueLinkedEnrollmentTask(Fn<void()> task) {
#ifdef TDESKTOP_UNIT_TESTS
	if (auto before = base::take(_linkedEnrollmentTaskBeforeRunForTest)) {
		task = [before = std::move(before), task = std::move(task)] {
			before();
			task();
		};
	}
#endif
	LinkedEnrollmentQueue().async(std::move(task));
}

bool Domain::hasLinkedEnrollmentMarker() const {
	return !_pendingMarkerDiscards->load()
		   && GlobalMarkerMayExist(LinkedEnrollmentMarkerPath());
}

void Domain::clearLinkedEnrollmentMarker() {
	queueLinkedEnrollmentMarkerRemoval(nullptr);
}

void Domain::discardLinkedEnrollmentMarker() {
	queueLinkedEnrollmentMarkerRemoval(_pendingMarkerDiscards);
}

void Domain::queueLinkedEnrollmentMarkerRemoval(
	std::shared_ptr<std::atomic<int>> pending) {
	auto operation = details::BeginWriteOperation();
	if (!operation) {
		LOG(("Storage Error: shutting down, linked enrollment marker stays."));
		return;
	}
	if (pending) {
		++*pending;
	}
	queueLinkedEnrollmentTask([path = LinkedEnrollmentMarkerPath(),
							   operation = std::move(operation),
							   pending = std::move(pending)] {
		static_cast<void>(RemoveGlobalMarker(path, u"linked enrollment"_q));
		if (pending) {
			--*pending;
		}
	});
}

#ifdef TDESKTOP_UNIT_TESTS
void Domain::drainLinkedEnrollmentTasksForTest() {
	LinkedEnrollmentQueue().sync([] {});
}
#endif

StartResult Domain::start(const QByteArray &passcode) {
	const auto modern = startModern(passcode);
	if (modern == StartModernResult::Success) {
		if (_oldVersion < AppVersion) {
			_owner->scheduleWriteAccounts();
		}
		return StartResult::Success;
	} else if (modern == StartModernResult::IncorrectPasscode) {
		return StartResult::IncorrectPasscode;
	} else if (modern == StartModernResult::Failed) {
		startFromScratch();
		return StartResult::Success;
	}
	auto legacy = std::make_unique<Main::Account>(_owner, _dataName, 0);
	const auto result = legacy->legacyStart(passcode);
	if (result == StartResult::Success) {
		_oldVersion = legacy->local().oldMapVersion();
		startWithSingleAccount(passcode, std::move(legacy));
	}
	return result;
}

void Domain::startAdded(
		not_null<Main::Account*> account,
		std::unique_ptr<MTP::Config> config) {
	Expects(_localKey != nullptr);

	account->prepareToStartAdded(_localKey);
	account->start(std::move(config));
}

void Domain::startWithSingleAccount(
		const QByteArray &passcode,
		std::unique_ptr<Main::Account> account) {
	Expects(account != nullptr);

	if (auto localKey = account->local().peekLegacyLocalKey()) {
		_localKey = std::move(localKey);
		encryptLocalKey(passcode);
		account->start(nullptr);
	} else {
		generateLocalKey();
		// No record written under an earlier key can be read with this one.
		account->local().clearServerRecordsOfEarlierKey();
		account->start(account->prepareToStart(_localKey));
	}
	_owner->accountAddedInStorage(Main::Domain::AccountWithIndex{
		.account = std::move(account)
	});
	_owner->scheduleWriteAccounts();
}

void Domain::generateLocalKey() {
	Expects(_localKey == nullptr);
	Expects(_passcodeKeySalt.isEmpty());
	Expects(_passcodeKeyEncrypted.isEmpty());

	auto pass = QByteArray(MTP::AuthKey::kSize, Qt::Uninitialized);
	auto salt = QByteArray(LocalEncryptSaltSize, Qt::Uninitialized);
	base::RandomFill(pass.data(), pass.size());
	base::RandomFill(salt.data(), salt.size());
	_localKey = CreateLocalKey(pass, salt);

	encryptLocalKey(QByteArray());
}

void Domain::encryptLocalKey(const QByteArray &passcode) {
	_passcodeKeySalt.resize(LocalEncryptSaltSize);
	base::RandomFill(_passcodeKeySalt.data(), _passcodeKeySalt.size());
	_passcodeKey = CreateLocalKey(passcode, _passcodeKeySalt);

	EncryptedDescriptor passKeyData(MTP::AuthKey::kSize);
	_localKey->write(passKeyData.stream);
	_passcodeKeyEncrypted = PrepareEncrypted(passKeyData, _passcodeKey);
	_hasLocalPasscode = !passcode.isEmpty();
}

Domain::StartModernResult Domain::startModern(
		const QByteArray &passcode) {
	const auto name = ComputeKeyName(_dataName);

	FileReadDescriptor keyData;
	if (!ReadFile(keyData, name, BaseGlobalPath())) {
		return StartModernResult::Empty;
	}
	LOG(("App Info: reading accounts info..."));

	QByteArray salt, keyEncrypted, infoEncrypted;
	keyData.stream >> salt >> keyEncrypted >> infoEncrypted;
	if (!CheckStreamStatus(keyData.stream)) {
		return StartModernResult::Failed;
	}

	if (salt.size() != LocalEncryptSaltSize) {
		LOG(("App Error: bad salt in info file, size: %1").arg(salt.size()));
		return StartModernResult::Failed;
	}
	_passcodeKey = CreateLocalKey(passcode, salt);

	EncryptedDescriptor keyInnerData, info;
	if (!DecryptLocal(keyInnerData, keyEncrypted, _passcodeKey)) {
		LOG(("App Info: could not decrypt pass-protected key from info file, "
			"maybe bad password..."));
		return StartModernResult::IncorrectPasscode;
	}
	auto key = Serialize::read<MTP::AuthKey::Data>(keyInnerData.stream);
	if (keyInnerData.stream.status() != QDataStream::Ok
		|| !keyInnerData.stream.atEnd()) {
		LOG(("App Error: could not read pass-protected key from info file"));
		return StartModernResult::Failed;
	}
	_localKey = std::make_shared<MTP::AuthKey>(key);

	_passcodeKeyEncrypted = keyEncrypted;
	_passcodeKeySalt = salt;
	_hasLocalPasscode = !passcode.isEmpty();

	if (!DecryptLocal(info, infoEncrypted, _localKey)) {
		LOG(("App Error: could not decrypt info."));
		return StartModernResult::Failed;
	}
	LOG(("App Info: reading encrypted info..."));
	const auto accounts = details::ReadAccountList(
		info.stream,
		Main::Domain::kPremiumMaxAccounts);
	if (!accounts) {
		LOG(("App Error: bad accounts list."));
		return StartModernResult::Failed;
	}

	_oldVersion = keyData.version;

	auto selector = details::AccountStartupSelector();
	auto active = 0;
	for (const auto &entry : accounts->entries) {
		auto account = std::make_unique<Main::Account>(
			_owner,
			_dataName,
			entry.index);
		const auto pendingServerReenrollment
			= account->local().readServerReenrollmentPending();
		auto config = account->prepareToStart(_localKey);
		const auto sessionId = account->willHaveSessionUniqueId(
			config.get());
		const auto serverIdentity
			= config ? MTP::CustomServerIdentity(config->customServer())
					 : std::string();
		// A pending wipe deliberately has no session id. Keep it even if
		// another unenrolled slot already contributed the zero sentinel.
		// The same holds after the wipe, until the accepted key is pinned:
		// reusing the slot would forget that key.
		const auto wasEmpty = selector.empty();
		if (selector.keep(sessionId, serverIdentity,
						  pendingServerReenrollment
							  || account->local().hasAcceptedServerKey(),
						  entry.isLast)) {
			if (wasEmpty) {
				active = entry.index;
			}
			account->start(std::move(config));
			_owner->accountAddedInStorage({
				.index = entry.index,
				.account = std::move(account)
			});
		}
	}
	if (selector.empty()) {
		LOG(("App Error: no accounts read."));
		return StartModernResult::Failed;
	}
	if (accounts->hasActive) {
		active = accounts->active;
	}
	_owner->activateFromStorage(active);

	Ensures(!selector.empty());
	return StartModernResult::Success;
}

AccountsWriteSnapshot Domain::prepareAccountsWrite() const {
	const auto &list = _owner->accounts();
	Expects(!list.empty());

	auto result = AccountsWriteSnapshot();
	result._path = BaseGlobalPath();
	result._name = ComputeKeyName(_dataName);
	result._committedPasscodeKeySalt = _passcodeKeySalt;
	result._committedPasscodeKeyEncrypted = _passcodeKeyEncrypted;
	result._committedPasscodeVersion = _passcodeVersion;
	result._passcodeKeySalt
		= _passcodeWriteInProgress ? _pendingPasscodeKeySalt : _passcodeKeySalt;
	result._passcodeKeyEncrypted = _passcodeWriteInProgress
									   ? _pendingPasscodeKeyEncrypted
									   : _passcodeKeyEncrypted;
	result._localKey = _localKey;
	result._activeIndex = _owner->activeForStorage();
	result._coordinator = _accountsWriteCoordinator;
	result._version = _accountsWriteCoordinator->latestVersion.fetch_add(
						  1, std::memory_order_relaxed)
					  + 1;
	result._passcodeVersion
		= _passcodeWriteInProgress ? _pendingPasscodeVersion : _passcodeVersion;
	result._accountIndices.reserve(list.size());
	for (const auto &[index, account] : list) {
		result._accountIndices.push_back(index);
	}
	return result;
}

details::WriteOperation Domain::beginWriteOperation() {
	return details::BeginWriteOperation();
}

bool Domain::writeAccounts(bool sync) {
	auto snapshot = prepareAccountsWrite();
	return writeAccounts(snapshot, sync);
}

bool Domain::writeAccounts(AccountsWriteSnapshot &snapshot, bool sync) {
	Expects(snapshot._coordinator == _accountsWriteCoordinator);
	const auto superseded = [] {
		LOG(("App Warning: accounts write superseded before commit."));
		return false;
	};
	const auto result = snapshot.writeAccountsResult(sync);
	if (result != AccountsWriteResult::Superseded) {
		return result == AccountsWriteResult::Written;
	}
	if (snapshot._passcodeVersion == snapshot._committedPasscodeVersion) {
		return superseded();
	}
	auto committed = snapshot;
	{
		QMutexLocker lock(&snapshot._coordinator->mutex);
		if (snapshot._coordinator->latestVersion.load(std::memory_order_relaxed)
			!= snapshot._version) {
			return superseded();
		}
		if (snapshot._coordinator->rejectedPasscodeVersion.load(
				std::memory_order_acquire)
			!= snapshot._passcodeVersion) {
			return superseded();
		}
#ifdef TDESKTOP_UNIT_TESTS
		if (snapshot._coordinator->beforePasscodeFallbackForTest) {
			snapshot._coordinator->beforePasscodeFallbackForTest();
		}
#endif
		auto expected = snapshot._version;
		const auto replacement = snapshot._version + 1;
		if (!snapshot._coordinator->latestVersion.compare_exchange_strong(
				expected, replacement, std::memory_order_relaxed)) {
			return superseded();
		}
		snapshot._version = replacement;
		committed._version = snapshot._version;
	}
	committed._passcodeKeySalt = snapshot._committedPasscodeKeySalt;
	committed._passcodeKeyEncrypted = snapshot._committedPasscodeKeyEncrypted;
	committed._passcodeVersion = snapshot._committedPasscodeVersion;
	const auto fallback = committed.writeAccountsResult(sync);
	return (fallback == AccountsWriteResult::Superseded)
			   ? superseded()
			   : (fallback == AccountsWriteResult::Written);
}

void Domain::writeAccountsAsync(Fn<void(bool)> done) {
	if (_passcodeWriteInProgress) {
		_queuedAccountsWrite = true;
		if (done) {
			_queuedAccountsWriteCallbacks.push_back(std::move(done));
		}
		return;
	}
	auto snapshot = prepareAccountsWrite();
	writeAccountsAsync(snapshot, [snapshot, done = std::move(done)](
									 AccountsWriteResult result) mutable {
		if (done) {
			done(result == AccountsWriteResult::Written && snapshot.isLatest());
		}
	});
}

void Domain::runAfterPasscodeChange(Fn<void()> write) {
	if (_passcodeWriteInProgress) {
		_writeAfterPasscodeChange = std::move(write);
		return;
	}
	write();
}

void Domain::writeQueuedAccountsAsync() {
	if (_passcodeWriteInProgress) {
		return;
	}
	if (const auto write = base::take(_writeAfterPasscodeChange)) {
		write();
	}
	if (!_queuedAccountsWrite) {
		return;
	}
	_queuedAccountsWrite = false;
	auto callbacks = base::take(_queuedAccountsWriteCallbacks);
	auto snapshot = prepareAccountsWrite();
	writeAccountsAsync(snapshot, [snapshot, callbacks = std::move(callbacks)](
									 AccountsWriteResult result) mutable {
		const auto saved
			= (result == AccountsWriteResult::Written) && snapshot.isLatest();
		for (auto &callback : callbacks) {
			if (callback) {
				callback(saved);
			}
		}
	});
}

#ifdef TDESKTOP_UNIT_TESTS
void Domain::setAccountsWriteAsyncRunnerForTest(Fn<void(Fn<void()>)> runner) {
	_accountsWriteAsyncRunnerForTest = std::move(runner);
}

void Domain::setAccountsWriteBeforeCommitForTest(Fn<void()> callback) {
	_accountsWriteCoordinator->beforeCommitForTest = std::move(callback);
}

void Domain::setAccountsWriteBeforePasscodeFallbackForTest(
	Fn<void()> callback) {
	_accountsWriteCoordinator->beforePasscodeFallbackForTest
		= std::move(callback);
}

void Domain::setAccountsWriteAsyncAfterWriteForTest(Fn<void()> callback) {
	_accountsWriteAsyncAfterWriteForTest = std::move(callback);
}
#endif

void Domain::writeAccountsAsync(AccountsWriteSnapshot snapshot,
								Fn<void(AccountsWriteResult)> done) {
	const auto operation = beginWriteOperation();
	if (!operation) {
		if (done) {
			done(AccountsWriteResult::Failed);
		}
		return;
	}
	const auto weak = base::make_weak(_owner);
	auto afterWriteForTest = Fn<void()>();
#ifdef TDESKTOP_UNIT_TESTS
	afterWriteForTest = base::take(_accountsWriteAsyncAfterWriteForTest);
#endif
	auto task = [weak, snapshot = std::move(snapshot),
				 operation = std::move(operation),
				 afterWriteForTest = std::move(afterWriteForTest),
				 done = std::move(done)]() mutable {
		Expects(operation != nullptr);
		const auto result = snapshot.writeAccountsResult(true);
		if (afterWriteForTest) {
			afterWriteForTest();
		}
		crl::on_main(weak, [result, done = std::move(done)]() mutable {
			if (done) {
				done(result);
			}
		});
	};
#ifdef TDESKTOP_UNIT_TESTS
	if (_accountsWriteAsyncRunnerForTest) {
		_accountsWriteAsyncRunnerForTest(std::move(task));
		return;
	}
#endif
	crl::async(std::move(task));
}

void Domain::writePasscodeAccountsAsync(AccountsWriteSnapshot snapshot,
										quint64 passcodeVersion,
										Fn<void(bool)> done) {
	const auto operation = beginWriteOperation();
	if (!operation) {
		if (done) {
			done(false);
		}
		return;
	}
	const auto weak = base::make_weak(_owner);
	const auto coordinator = _accountsWriteCoordinator;
	auto afterWriteForTest = Fn<void()>();
#ifdef TDESKTOP_UNIT_TESTS
	afterWriteForTest = base::take(_accountsWriteAsyncAfterWriteForTest);
#endif
	auto task = [weak, coordinator, snapshot = std::move(snapshot),
				 passcodeVersion, operation = std::move(operation),
				 afterWriteForTest = std::move(afterWriteForTest),
				 done = std::move(done)]() mutable {
		Expects(operation != nullptr);
		const auto result = snapshot.writeAccountsResult(true);
		if (afterWriteForTest) {
			afterWriteForTest();
		}
		auto saved = false;
		{
			// Decide the passcode transaction on the writer thread. Other
			// account snapshots use this same lock while committing to disk.
			QMutexLocker lock(&coordinator->mutex);
			saved = (result == AccountsWriteResult::Written)
					|| (coordinator->persistedPasscodeVersion.load(
							std::memory_order_acquire)
						== passcodeVersion);
			if (!saved) {
				coordinator->rejectedPasscodeVersion.store(
					passcodeVersion, std::memory_order_release);
			}
		}
		crl::on_main(weak, [saved, done = std::move(done)]() mutable {
			if (done) {
				done(saved);
			}
		});
	};
#ifdef TDESKTOP_UNIT_TESTS
	if (_accountsWriteAsyncRunnerForTest) {
		_accountsWriteAsyncRunnerForTest(std::move(task));
		return;
	}
#endif
	crl::async(std::move(task));
}

bool AccountsWriteSnapshot::isLatest() const {
	Expects(_coordinator != nullptr);
	return _coordinator->latestVersion.load(std::memory_order_relaxed)
		   == _version;
}

AccountsWriteResult
AccountsWriteSnapshot::writeAccountsResult(bool sync) const {
	Expects(_coordinator != nullptr);
	QMutexLocker lock(&_coordinator->mutex);
	const auto rejectedPasscodeVersion
		= _coordinator->rejectedPasscodeVersion.load(std::memory_order_acquire);
	if (rejectedPasscodeVersion
		&& (_passcodeVersion == rejectedPasscodeVersion)) {
		return AccountsWriteResult::Superseded;
	}
	if (_coordinator->latestVersion.load(std::memory_order_relaxed)
		!= _version) {
		return AccountsWriteResult::Superseded;
	}
#ifdef TDESKTOP_UNIT_TESTS
	if (_coordinator->beforeCommitForTest) {
		_coordinator->beforeCommitForTest();
	}
#endif
	const auto &path = _path;
	if (!CheckDomainPath(Operation::Stat, path, Q_FUNC_INFO)) {
		LOG(("App Error: could not stat accounts path: %1").arg(path));
		return AccountsWriteResult::Failed;
	}
	if (!QDir().exists(path)) {
		if (!CheckDomainPath(Operation::Mkdir, path, Q_FUNC_INFO)
			|| !QDir().mkpath(path)) {
			LOG(("App Error: could not create accounts path: %1").arg(path));
			return AccountsWriteResult::Failed;
		}
	}

	FileWriteDescriptor key(_name, path, sync);
	key.writeData(_passcodeKeySalt);
	key.writeData(_passcodeKeyEncrypted);

	auto keySize = sizeof(qint32) + sizeof(qint32) * _accountIndices.size();

	EncryptedDescriptor keyData(keySize);
	keyData.stream << qint32(_accountIndices.size());
	for (const auto index : _accountIndices) {
		keyData.stream << qint32(index);
	}
	keyData.stream << qint32(_activeIndex);
	key.writeEncrypted(keyData, _localKey);
	if (!key.finish()) {
		return AccountsWriteResult::Failed;
	}
	_coordinator->persistedPasscodeVersion.store(_passcodeVersion,
												 std::memory_order_release);
	return AccountsWriteResult::Written;
}

void Domain::startFromScratch() {
	// The marker is read again right after this, on the UI thread.
	discardLinkedEnrollmentMarker();
	startWithSingleAccount(
		QByteArray(),
		std::make_unique<Main::Account>(_owner, _dataName, 0));
}

bool Domain::checkPasscode(const QByteArray &passcode) const {
	Expects(!_passcodeKeySalt.isEmpty());
	Expects(_passcodeKey != nullptr);

	const auto checkKey = CreateLocalKey(passcode, _passcodeKeySalt);
	return checkKey->equals(_passcodeKey);
}

PasscodeChangeResult Domain::setPasscode(const QByteArray &passcode) {
	Expects(!_passcodeKeySalt.isEmpty());
	Expects(_localKey != nullptr);
	if (_passcodeWriteInProgress) {
		return PasscodeChangeResult::WriteFailed;
	}

	const auto oldPasscodeKey = _passcodeKey;
	const auto oldPasscodeKeySalt = _passcodeKeySalt;
	const auto oldPasscodeKeyEncrypted = _passcodeKeyEncrypted;
	const auto oldHasLocalPasscode = _hasLocalPasscode;
	const auto oldPasscodeVersion = _passcodeVersion;
	const auto passcodeVersion = ++_passcodeAttemptVersion;
	encryptLocalKey(passcode);
	const auto passcodeKey = _passcodeKey;
	const auto passcodeKeySalt = _passcodeKeySalt;
	const auto passcodeKeyEncrypted = _passcodeKeyEncrypted;
	const auto hasLocalPasscode = _hasLocalPasscode;
	_passcodeVersion = passcodeVersion;
	const auto snapshot = prepareAccountsWrite();
	_passcodeVersion = oldPasscodeVersion;
	_passcodeKey = oldPasscodeKey;
	_passcodeKeySalt = oldPasscodeKeySalt;
	_passcodeKeyEncrypted = oldPasscodeKeyEncrypted;
	_hasLocalPasscode = oldHasLocalPasscode;
	const auto result = snapshot.writeAccountsResult(true);
	const auto saved
		= (result == AccountsWriteResult::Written)
		  || (_accountsWriteCoordinator->persistedPasscodeVersion.load(
				  std::memory_order_acquire)
			  == passcodeVersion);
	if (!saved) {
		LOG((
			"App Error: could not write accounts list after passcode change."));
		_owner->scheduleWriteAccounts();
		return PasscodeChangeResult::WriteFailed;
	}
	_passcodeKey = passcodeKey;
	_passcodeKeySalt = passcodeKeySalt;
	_passcodeKeyEncrypted = passcodeKeyEncrypted;
	_hasLocalPasscode = hasLocalPasscode;
	_passcodeVersion = passcodeVersion;

	_passcodeKeyChanged.fire({});
	return PasscodeChangeResult::Saved;
}

void Domain::setPasscodeAsync(const QByteArray &passcode,
							  Fn<void(PasscodeChangeResult)> done) {
	Expects(!_passcodeKeySalt.isEmpty());
	Expects(_localKey != nullptr);
	if (_passcodeWriteInProgress) {
		_queuedPasscodeChanges.push_back({
			.passcode = passcode,
			.done = std::move(done),
		});
		return;
	}

	const auto oldPasscodeKey = _passcodeKey;
	const auto oldPasscodeKeySalt = _passcodeKeySalt;
	const auto oldPasscodeKeyEncrypted = _passcodeKeyEncrypted;
	const auto oldHasLocalPasscode = _hasLocalPasscode;
	encryptLocalKey(passcode);
	const auto passcodeKey = _passcodeKey;
	const auto passcodeKeySalt = _passcodeKeySalt;
	const auto passcodeKeyEncrypted = _passcodeKeyEncrypted;
	const auto hasLocalPasscode = _hasLocalPasscode;
	_passcodeKey = oldPasscodeKey;
	_passcodeKeySalt = oldPasscodeKeySalt;
	_passcodeKeyEncrypted = oldPasscodeKeyEncrypted;
	_hasLocalPasscode = oldHasLocalPasscode;
	_pendingPasscodeKeySalt = passcodeKeySalt;
	_pendingPasscodeKeyEncrypted = passcodeKeyEncrypted;
	_pendingPasscodeVersion = ++_passcodeAttemptVersion;
	_pendingPasscode = passcode;
	_passcodeWriteInProgress = true;
	const auto passcodeVersion = _pendingPasscodeVersion;
	const auto snapshot = prepareAccountsWrite();

	const auto weak = base::make_weak(_owner);
	writePasscodeAccountsAsync(
		snapshot, passcodeVersion,
		[=, done = std::move(done)](bool saved) mutable {
			// finishPasscodeChange() may have written a newer one.
			if (!weak || _passcodeVersion > passcodeVersion) {
				return;
			}
			if (saved) {
				_passcodeKey = passcodeKey;
				_passcodeKeySalt = passcodeKeySalt;
				_passcodeKeyEncrypted = passcodeKeyEncrypted;
				_hasLocalPasscode = hasLocalPasscode;
				_passcodeVersion = passcodeVersion;
			}
			_pendingPasscodeKeySalt.clear();
			_pendingPasscodeKeyEncrypted.clear();
			_pendingPasscodeVersion = 0;
			_pendingPasscode.clear();
			_passcodeWriteInProgress = false;
			if (saved) {
				_passcodeKeyChanged.fire({});
				if (!weak) {
					return;
				}
				if (!snapshot.isLatest()) {
					_owner->scheduleWriteAccounts();
				}
			} else {
				LOG(("App Error: could not write accounts list after passcode "
					 "change."));
				// The windows may be gone, so nothing would show this.
				if (_owner->quitting()) {
					_unsavedPasscodeVersion = passcodeVersion;
				}
				_owner->scheduleWriteAccounts();
			}
			startQueuedPasscodeChange();
			if (!weak) {
				return;
			}
			writeQueuedAccountsAsync();
			if (!weak) {
				return;
			}
			if (done) {
				done(saved ? PasscodeChangeResult::Saved
						   : PasscodeChangeResult::WriteFailed);
			}
		});
}

void Domain::startQueuedPasscodeChange() {
	if (_passcodeWriteInProgress || _queuedPasscodeChanges.empty()) {
		return;
	}
	auto change = std::move(_queuedPasscodeChanges.front());
	_queuedPasscodeChanges.erase(_queuedPasscodeChanges.begin());
	setPasscodeAsync(change.passcode, std::move(change.done));
}

bool Domain::passcodeChangePending() const {
	return _passcodeWriteInProgress || !_queuedPasscodeChanges.empty();
}

void Domain::finishPasscodeChange() {
	if (!passcodeChangePending()) {
		return;
	}
	// The newest requested change decides what the passcode should be.
	const auto passcode = _queuedPasscodeChanges.empty()
							  ? _pendingPasscode
							  : _queuedPasscodeChanges.back().passcode;
	// Supersede the worker first: once the lock is free, what it has written
	// is final.
	_accountsWriteCoordinator->latestVersion.fetch_add(
		1, std::memory_order_relaxed);
	auto workerSaved = false;
	{
		QMutexLocker lock(&_accountsWriteCoordinator->mutex);
		workerSaved = (_accountsWriteCoordinator->persistedPasscodeVersion.load(
						   std::memory_order_acquire)
					   == _pendingPasscodeVersion);
	}
	// A save may only be missing its main-thread step, or the newest request
	// may go back to the passcode the disk still holds.
	const auto onDisk = workerSaved ? (passcode == _pendingPasscode)
									: checkPasscode(passcode);
	_queuedPasscodeChanges.clear();
	_pendingPasscode.clear();
	_pendingPasscodeKeySalt.clear();
	_pendingPasscodeKeyEncrypted.clear();
	_pendingPasscodeVersion = 0;
	_passcodeWriteInProgress = false;
	// Committed in memory first, so the shutdown account flush keeps it.
	encryptLocalKey(passcode);
	_passcodeVersion = ++_passcodeAttemptVersion;
	_unsavedPasscodeVersion = onDisk ? 0 : _passcodeVersion;
	static_cast<void>(Main::details::WriteAccountsWithRetries(
		*this,
		[](int attempt) {
			LOG(("App Error: could not save the passcode before shutdown "
				 "(attempt %1).")
					.arg(attempt));
		},
		[] {}));
}

void Domain::recordUnsavedPasscodeChange() {
	const auto version = base::take(_unsavedPasscodeVersion);
	if (!version
		|| _accountsWriteCoordinator->persistedPasscodeVersion.load(
			   std::memory_order_acquire)
			   >= version) {
		return;
	}
	if (!WriteGlobalMarker(PasscodeSaveFailureMarkerPath())) {
		LOG(("App Error: could not persist passcode save failure marker."));
	}
}

int Domain::oldVersion() const {
	return _oldVersion;
}

void Domain::clearOldVersion() {
	_oldVersion = 0;
}

rpl::producer<> Domain::localPasscodeChanged() const {
	return _passcodeKeyChanged.events();
}

bool Domain::hasLocalPasscode() const {
	return _hasLocalPasscode;
}

} // namespace Storage
