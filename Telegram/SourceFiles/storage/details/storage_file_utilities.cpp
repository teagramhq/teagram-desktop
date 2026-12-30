/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "storage/details/storage_file_utilities.h"

#include "core/version.h"
#include "core/mac_protected_path_runtime.h"
#include "mtproto/mtproto_auth_key.h"
#include "base/platform/base_platform_file_utilities.h"
#include "base/openssl_help.h"
#include "base/random.h"

#include <crl/crl_async.h>
#include <crl/crl_object_on_thread.h>
#include <crl/crl_on_main.h>
#include <QtCore/QtEndian>
#include <QtCore/QSaveFile>
#include <QtCore/QFileInfo>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <utility>
#include <vector>

#ifdef Q_OS_WIN
#include <io.h>
#else // Q_OS_WIN
#include <unistd.h>
#endif // Q_OS_WIN

namespace Storage {
namespace details {

namespace {

using Core::MacProtectedPath::Operation;

thread_local std::shared_ptr<WriteBatch> ActiveWriteBatch;
thread_local std::shared_ptr<WriteCancellation> ActiveWriteCancellation;

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
std::mutex WriteBeforeCommitHookMutex;
std::shared_ptr<Fn<void()>> WriteBeforeCommitHook;

void RunWriteBeforeCommitHookForTest() {
	auto hook = std::shared_ptr<Fn<void()>>();
	{
		const auto lock = std::lock_guard(WriteBeforeCommitHookMutex);
		hook = WriteBeforeCommitHook;
	}
	if (hook) {
		(*hook)();
	}
}

std::atomic_bool WriteSyncFailsForTest = false;
#endif

// base::Platform::FlushFileData drops both errors, and on a full disk a
// truncated file would then be renamed over the last good one.
[[nodiscard]] bool FlushAndSync(QFileDevice &file) {
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	if (WriteSyncFailsForTest) {
		return false;
	}
#endif
	if (!file.flush()) {
		return false;
	}
#ifdef Q_OS_WIN
	return _commit(file.handle()) == 0;
#else  // Q_OS_WIN
	return fsync(file.handle()) == 0;
#endif // Q_OS_WIN
}

[[nodiscard]] bool CheckPath(Operation operation, const QString &path) {
	return Core::MacProtectedPath::CheckPath(operation, path,
											 "Storage::details");
}

[[nodiscard]] bool CheckPair(Operation operation, const QString &first,
							 const QString &second) {
	return Core::MacProtectedPath::CheckPair(operation, first, second,
											 "Storage::details");
}

[[nodiscard]] bool RemovePaths(const QStringList &paths) {
	auto result = true;
	for (const auto &path : paths) {
		if (!CheckPath(Operation::Stat, path)) {
			LOG(("Storage Error: Could not inspect '%1' before removal.")
					.arg(path));
			result = false;
		} else if (QFileInfo::exists(path)) {
			if (!CheckPath(Operation::Unlink, path)) {
				LOG(("Storage Error: could not remove %1: unlink denied.")
						.arg(path));
				result = false;
			} else {
				QFile file(path);
				if (!file.remove()) {
					LOG(("Storage Error: could not remove %1: %2")
							.arg(path, file.errorString()));
					result = false;
				}
			}
		}
	}
	return result;
}

constexpr char TdfMagic[] = { 'T', 'D', 'F', '$' };
constexpr auto TdfMagicLen = int(sizeof(TdfMagic));

constexpr auto kStrongIterationsCount = 100'000;

struct WriteEntry {
	QString basePath;
	QString base;
	QByteArray data;
	QByteArray md5;
	QStringList removePaths;
	Fn<bool()> operation;
	Fn<bool()> condition;
	std::shared_ptr<WriteBatch> batch;
	std::shared_ptr<WriteCancellation> cancellation;
};

struct FailedWrite {
	QString basePath;
	QString base;
	QStringList removePaths;
	bool operation = false;
};

class WriteManager final {
public:
	explicit WriteManager(crl::weak_on_thread<WriteManager> weak);

	void write(WriteEntry &&entry);
	[[nodiscard]] bool writeSync(WriteEntry &&entry);
	[[nodiscard]] bool writeSyncAll(const QString &basePath);
	[[nodiscard]] bool hasWriteFailure(const QString &basePath) const;
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	void pauseWriteSchedulingForTest();
	void resumeWriteSchedulingForTest();
	void clearWriteFailuresForTest();
	// clang-format off
#endif

private:
	// clang-format on
	void scheduleWrite();
	void writeScheduled();
	bool writeOneScheduledNow(const QString &basePath = QString(),
							  bool *success = nullptr);
	[[nodiscard]] bool writeNow(WriteEntry &&entry);
	void recordWriteFailure(const WriteEntry &entry);
	void clearWriteFailure(const WriteEntry &entry);

	template <typename File>
	[[nodiscard]] bool open(File &file, const WriteEntry &entry, char postfix);

	[[nodiscard]] QString path(const WriteEntry &entry, char postfix) const;
	[[nodiscard]] bool writeHeader(
		const QString &basePath,
		QFileDevice &file);

	crl::weak_on_thread<WriteManager> _weak;
	std::deque<WriteEntry> _scheduled;
	std::vector<FailedWrite> _failedWrites;
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	bool _writeSchedulingPausedForTest = false;
#endif
};

class AsyncWriteManager final {
public:
	void write(WriteEntry &&entry);
	[[nodiscard]] bool writeSync(WriteEntry &&entry);
	[[nodiscard]] bool sync(const QString &basePath);
	[[nodiscard]] bool hasWriteFailure(const QString &basePath);
	void drain();
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	void syncAsync(Fn<void(bool)> done, const QString &basePath);
#endif
	void stop();
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	void pauseWriteSchedulingForTest();
	void resumeWriteSchedulingForTest();
	void clearWriteFailuresForTest();
	// clang-format off
#endif

private:
	// clang-format on
	std::optional<crl::object_on_thread<WriteManager>> _manager;
	bool _finished = false;

};

WriteManager::WriteManager(crl::weak_on_thread<WriteManager> weak)
: _weak(std::move(weak)) {
}

void WriteManager::write(WriteEntry &&entry) {
	if (entry.batch) {
		_scheduled.push_back(std::move(entry));
		scheduleWrite();
		return;
	}
	auto searchFrom = _scheduled.begin();
	for (auto current = _scheduled.begin(); current != _scheduled.end();
		 ++current) {
		if (current->batch) {
			searchFrom = current;
			++searchFrom;
		}
	}
	const auto i = std::find_if(
		searchFrom, _scheduled.end(), [&](const WriteEntry &scheduled) {
			return !scheduled.batch && scheduled.base == entry.base;
		});
	if (i == end(_scheduled)) {
		_scheduled.push_back(std::move(entry));
	} else {
		*i = std::move(entry);
	}
	scheduleWrite();
}

bool WriteManager::writeSync(WriteEntry &&entry) {
	auto barrier = 0;
	for (auto i = 0; i != int(_scheduled.size()); ++i) {
		if (_scheduled[i].batch && _scheduled[i].base != entry.base) {
			barrier = i + 1;
		}
	}
	for (auto i = 0; i < barrier;) {
		if (_scheduled[i].base == entry.base) {
			++i;
			continue;
		}
		auto queued = std::move(_scheduled[i]);
		_scheduled.erase(_scheduled.begin() + i);
		--barrier;
		const auto batch = queued.batch;
		const auto cancellation = queued.cancellation;
		const auto written = writeNow(std::move(queued));
		if (!written && !(cancellation && cancellation->cancelled())) {
			recordWriteFailure(queued);
		} else if (written) {
			clearWriteFailure(queued);
		}
		if (batch) {
			batch->complete(written);
		}
	}
	for (auto i = _scheduled.begin(); i != _scheduled.end();) {
		if (i->base != entry.base) {
			++i;
			continue;
		}
		if (i->operation) {
			auto queued = std::move(*i);
			i = _scheduled.erase(i);
			const auto batch = queued.batch;
			const auto cancellation = queued.cancellation;
			const auto written = writeNow(std::move(queued));
			if (!written && !(cancellation && cancellation->cancelled())) {
				recordWriteFailure(queued);
			} else if (written) {
				clearWriteFailure(queued);
			}
			if (batch) {
				batch->complete(written);
			}
			continue;
		}
		const auto batch = i->batch;
		const auto kind = !i->removePaths.isEmpty()
							  ? u"batch removal"_q
							  : (batch ? u"batch write"_q : u"plain write"_q);
		LOG(("Storage Error: dropped queued %1 for base '%2', superseded by "
			 "a synchronous write for base '%3'.")
				.arg(kind, i->base, entry.base));
		i = _scheduled.erase(i);
		if (batch) {
			batch->complete(false);
		}
	}
	const auto cancellation = entry.cancellation;
	const auto written = writeNow(std::move(entry));
	if (!written && !(cancellation && cancellation->cancelled())) {
		recordWriteFailure(entry);
	} else if (written) {
		clearWriteFailure(entry);
	}
	return written;
}

bool WriteManager::writeNow(WriteEntry &&entry) {
	if (entry.cancellation && entry.cancellation->cancelled()) {
		return false;
	}
	if (entry.condition && !entry.condition()) {
		return false;
	}
	if (entry.operation) {
		return entry.operation();
	}
	if (!entry.removePaths.isEmpty()) {
		return RemovePaths(entry.removePaths);
	}
	const auto path = [&](char postfix) {
		return this->path(entry, postfix);
	};
	const auto open = [&](auto &file, char postfix) {
		return this->open(file, entry, postfix);
	};
	const auto write = [&](auto &file) {
		return file.write(entry.data) == entry.data.size()
			&& file.write(entry.md5) == entry.md5.size();
	};
	const auto safe = path('s');
	const auto simple = path('0');
	const auto backup = path('1');
	QSaveFile save;
	if (open(save, 's')) {
		if (write(save) && FlushAndSync(save)) {
			if (CheckPath(Operation::Rename, safe)) {
				const auto commit = [&] {
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
					RunWriteBeforeCommitHookForTest();
#endif
					if (entry.cancellation && entry.cancellation->cancelled()) {
						return false;
					}
					if (!save.commit()) {
						return false;
					}
					if (CheckPath(Operation::Unlink, simple)) {
						QFile::remove(simple);
					}
					if (CheckPath(Operation::Unlink, backup)) {
						QFile::remove(backup);
					}
					return true;
				};
				const auto committed = commit();
				if (committed) {
					return true;
				}
				if (entry.cancellation && entry.cancellation->cancelled()) {
					return false;
				}
			}
			LOG(("Storage Error: Could not commit '%1'.").arg(safe));
		} else {
			LOG(("Storage Error: Could not write '%1' for base '%2': %3.")
					.arg(safe, entry.basePath, save.errorString()));
		}
	}
	const auto writeFallback = [&] {
		QFile plain;
		if (!open(plain, '0')) {
			return false;
		}
		if (!write(plain) || !FlushAndSync(plain)) {
			LOG(("Storage Error: Could not write '%1' for base '%2': %3.")
					.arg(simple, entry.basePath, plain.errorString()));
			plain.close();
			if (CheckPath(Operation::Unlink, simple)) {
				QFile::remove(simple);
			}
			return false;
		}
		plain.close();

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
		RunWriteBeforeCommitHookForTest();
#endif
		if (entry.cancellation && entry.cancellation->cancelled()) {
			if (CheckPath(Operation::Unlink, simple)) {
				QFile::remove(simple);
			}
			return false;
		}

		if (CheckPath(Operation::Unlink, backup)) {
			QFile::remove(backup);
		}
		if (CheckPair(Operation::Rename, simple, safe)
			&& base::Platform::RenameWithOverwrite(simple, safe)) {
			return true;
		}
		if (CheckPath(Operation::Unlink, simple)) {
			QFile::remove(simple);
		}
		LOG(("Storage Error: Could not rename '%1' to '%2', removing "
			 "temporary file.")
				.arg(simple, safe));
		return false;
	};
	return writeFallback();
}

bool WriteManager::writeSyncAll(const QString &basePath) {
	auto result = true;
	while (writeOneScheduledNow(basePath, &result)) {
	}
	return result;
}

void WriteManager::recordWriteFailure(const WriteEntry &entry) {
	const auto same = [&](const FailedWrite &failed) {
		return failed.basePath == entry.basePath && failed.base == entry.base
			   && failed.removePaths == entry.removePaths
			   && failed.operation == bool(entry.operation);
	};
	const auto i
		= std::find_if(_failedWrites.begin(), _failedWrites.end(), same);
	if (i == _failedWrites.end()) {
		const auto file = !entry.base.isEmpty()
							  ? entry.base
							  : entry.removePaths.join(u", "_q);
		LOG(("Storage Error: Could not persist '%1' for base '%2', "
			 "marking it unsynced.")
				.arg(file, entry.basePath));
		_failedWrites.push_back({entry.basePath, entry.base, entry.removePaths,
								 bool(entry.operation)});
	}
}

void WriteManager::clearWriteFailure(const WriteEntry &entry) {
	const auto same = [&](const FailedWrite &failed) {
		return failed.basePath == entry.basePath && failed.base == entry.base
			   && failed.removePaths == entry.removePaths
			   && failed.operation == bool(entry.operation);
	};
	_failedWrites.erase(
		std::remove_if(_failedWrites.begin(), _failedWrites.end(), same),
		_failedWrites.end());
}

bool WriteManager::hasWriteFailure(const QString &basePath) const {
	return std::any_of(_failedWrites.begin(), _failedWrites.end(),
					   [&](const FailedWrite &failed) {
						   return basePath.isEmpty()
								  || failed.basePath.isEmpty()
								  || failed.basePath == basePath;
					   });
}

bool WriteManager::writeOneScheduledNow(const QString &basePath,
										bool *success) {
	if (_scheduled.empty()) {
		return false;
	}

	auto entry = std::move(_scheduled.front());
	_scheduled.pop_front();

	const auto batch = entry.batch;
	const auto cancellation = entry.cancellation;
	const auto written = writeNow(std::move(entry));
	if (!written && !(cancellation && cancellation->cancelled())) {
		recordWriteFailure(entry);
		if (success
			&& (basePath.isEmpty() || entry.basePath.isEmpty()
				|| entry.basePath == basePath)) {
			*success = false;
		}
	} else if (written) {
		clearWriteFailure(entry);
	}
	if (batch) {
		batch->complete(written);
	}
	return true;
}

bool WriteManager::writeHeader(const QString &basePath, QFileDevice &file) {
	if (!CheckPath(Operation::Write, file.fileName())) {
		return false;
	}
	if (!file.open(QIODevice::WriteOnly)) {
		if (!CheckPath(Operation::Stat, basePath)) {
			return false;
		}
		const auto dir = QDir(basePath);
		if (dir.exists()) {
			return false;
		} else if (!CheckPath(Operation::Mkdir, dir.absolutePath())
				   || !QDir().mkpath(dir.absolutePath())) {
			return false;
		} else if (!CheckPath(Operation::Write, file.fileName())
				   || !file.open(QIODevice::WriteOnly)) {
			return false;
		}
	}
	if (file.write(TdfMagic, TdfMagicLen) != TdfMagicLen) {
		return false;
	}
	const auto version = qint32(AppVersion);
	return file.write((const char*)&version, sizeof(version)) == sizeof(version);
}

QString WriteManager::path(const WriteEntry &entry, char postfix) const {
	return entry.base + postfix;
}

template <typename File>
bool WriteManager::open(File &file, const WriteEntry &entry, char postfix) {
	const auto name = path(entry, postfix);
	file.setFileName(name);
	if (!writeHeader(entry.basePath, file)) {
		LOG(("Storage Error: Could not open '%1' for writing.").arg(name));
		return false;
	}
	return true;
}

void WriteManager::scheduleWrite() {
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	if (_writeSchedulingPausedForTest) {
		return;
	}
#endif
	_weak.with([](WriteManager &that) {
		that.writeScheduled();
	});
}

void WriteManager::writeScheduled() {
	if (writeOneScheduledNow() && !_scheduled.empty()) {
		scheduleWrite();
	}
}

void AsyncWriteManager::write(WriteEntry &&entry) {
	Expects(!_finished);

	if (!_manager) {
		_manager.emplace();
	}
	_manager->with([entry = std::move(entry)](WriteManager &manager) mutable {
		manager.write(std::move(entry));
	});
}

bool AsyncWriteManager::writeSync(WriteEntry &&entry) {
	Expects(!_finished);

	if (!_manager) {
		_manager.emplace();
	}
	auto result = false;
	_manager->with_sync([&](WriteManager &manager) {
		result = manager.writeSync(std::move(entry));
	});
	return result;
}

bool AsyncWriteManager::sync(const QString &basePath) {
	auto result = true;
	if (_manager) {
		_manager->with_sync([&](WriteManager &manager) {
			result = manager.writeSyncAll(basePath);
		});
	}
	return result;
}

bool AsyncWriteManager::hasWriteFailure(const QString &basePath) {
	auto result = false;
	if (_manager) {
		_manager->with_sync([&](WriteManager &manager) {
			result = manager.hasWriteFailure(basePath);
		});
	}
	return result;
}

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void AsyncWriteManager::syncAsync(Fn<void(bool)> done,
								  const QString &basePath) {
	if (_finished) {
		crl::on_main([done = std::move(done)]() mutable { done(false); });
	} else if (!_manager) {
		crl::on_main([done = std::move(done)]() mutable { done(true); });
	} else {
		_manager->with(
			[basePath, done = std::move(done)](WriteManager &manager) mutable {
				const auto result = manager.writeSyncAll(basePath);
				crl::on_main([done = std::move(done), result]() mutable {
					done(result);
				});
			});
	}
}
#endif

std::mutex WorkersMutex;
std::condition_variable WorkersFinished;
int RunningWorkers = 0;

void AsyncWriteManager::drain() {
	if (_manager) {
		if (!sync(QString())) {
			LOG(("Storage Error: could not flush pending storage writes "
				 "at shutdown."));
		}
		_manager.reset();
	}
	auto lock = std::unique_lock(WorkersMutex);
	WorkersFinished.wait(lock, [] { return !RunningWorkers; });
}

void AsyncWriteManager::stop() {
	drain();
	_finished = true;
}

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void WriteManager::pauseWriteSchedulingForTest() {
	_writeSchedulingPausedForTest = true;
}

void WriteManager::resumeWriteSchedulingForTest() {
	_writeSchedulingPausedForTest = false;
	scheduleWrite();
}

void WriteManager::clearWriteFailuresForTest() { _failedWrites.clear(); }

void AsyncWriteManager::pauseWriteSchedulingForTest() {
	Expects(!_finished);
	if (!_manager) {
		_manager.emplace();
	}
	_manager->with_sync(
		[](WriteManager &manager) { manager.pauseWriteSchedulingForTest(); });
}

void AsyncWriteManager::resumeWriteSchedulingForTest() {
	Expects(!_finished && _manager.has_value());
	_manager->with_sync(
		[](WriteManager &manager) { manager.resumeWriteSchedulingForTest(); });
}

void AsyncWriteManager::clearWriteFailuresForTest() {
	Expects(!_finished);
	if (_manager) {
		_manager->with_sync(
			[](WriteManager &manager) { manager.clearWriteFailuresForTest(); });
	}
}

#endif

AsyncWriteManager Manager;

} // namespace

WriteBatch::~WriteBatch() {
	// Writes can still be queued at shutdown, so this reports and no more.
	if (!_sealed || _pending) {
		LOG(("Storage Error: write batch destroyed without reporting its "
			 "result (sealed: %1, pending writes: %2).")
				.arg(_sealed ? 1 : 0)
				.arg(_pending));
	}
}

bool WriteBatch::succeeded() {
	const auto guard = std::lock_guard(_mutex);
	return _sealed && !_pending && _success;
}

void WriteBatch::add() {
	const auto guard = std::lock_guard(_mutex);
	Expects(!_sealed);
	++_pending;
}

void WriteBatch::complete(bool success) {
	auto done = Fn<void(bool)>();
	auto result = false;
	{
		const auto guard = std::lock_guard(_mutex);
		Expects(_pending > 0);
		--_pending;
		_success = _success && success;
		if (_sealed && !_pending) {
			done = std::move(_done);
			result = _success;
		}
	}
	if (done) {
		crl::on_main(
			[done = std::move(done), result]() mutable { done(result); });
	}
}

void WriteBatch::finish(bool accepted, Fn<void(bool)> done) {
	Expects(bool(done));
	auto callback = Fn<void(bool)>();
	auto result = false;
	{
		const auto guard = std::lock_guard(_mutex);
		Expects(!_sealed);
		_sealed = true;
		_success = _success && accepted;
		if (!_pending) {
			callback = std::move(done);
			result = _success;
		} else {
			_done = std::move(done);
		}
	}
	if (callback) {
		crl::on_main([callback = std::move(callback), result]() mutable {
			callback(result);
		});
	}
}

WriteBatchScope::WriteBatchScope(
	std::shared_ptr<WriteBatch> batch,
	std::shared_ptr<WriteCancellation> cancellation)
	: _previousBatch(std::exchange(ActiveWriteBatch, std::move(batch))),
	  _previousCancellation(
		  std::exchange(ActiveWriteCancellation, std::move(cancellation))) {
	Expects(ActiveWriteBatch != nullptr);
}

WriteBatchScope::~WriteBatchScope() {
	ActiveWriteBatch = std::move(_previousBatch);
	ActiveWriteCancellation = std::move(_previousCancellation);
}

void QueueFileRemovals(const QString &basePath, QStringList paths) {
	Expects(ActiveWriteBatch != nullptr);
	auto entry = WriteEntry{
		.basePath = basePath,
		.removePaths = std::move(paths),
		.batch = ActiveWriteBatch,
		.cancellation = ActiveWriteCancellation,
	};
	entry.batch->add();
	Manager.write(std::move(entry));
}

void QueueFileOperation(const QString &name, const QString &basePath,
						Fn<bool()> operation) {
	Expects(ActiveWriteBatch != nullptr);
	Expects(bool(operation));
	auto entry = WriteEntry{
		.basePath = basePath,
		.base = basePath + name,
		.operation = std::move(operation),
		.batch = ActiveWriteBatch,
		.cancellation = ActiveWriteCancellation,
	};
	entry.batch->add();
	Manager.write(std::move(entry));
}

void QueueWorkerOperation(const QString &name, const QString &basePath,
						  Fn<bool()> operation) {
	Expects(ActiveWriteBatch != nullptr);
	// A canceled launch would never complete the worker's share of the batch.
	Expects(!ActiveWriteCancellation);
	Expects(bool(operation));
	const auto batch = ActiveWriteBatch;
	batch->add();
	QueueFileOperation(name, basePath, [=] {
		{
			const auto guard = std::lock_guard(WorkersMutex);
			++RunningWorkers;
		}
		crl::async([=] {
			batch->complete(operation());
			const auto guard = std::lock_guard(WorkersMutex);
			--RunningWorkers;
			WorkersFinished.notify_all();
		});
		return true;
	});
}

bool HasActiveWriteBatch() { return bool(ActiveWriteBatch); }

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void PauseWriteSchedulingForTest() { Manager.pauseWriteSchedulingForTest(); }

void ResumeWriteSchedulingForTest() { Manager.resumeWriteSchedulingForTest(); }

void ClearWriteFailuresForTest() { Manager.clearWriteFailuresForTest(); }

#endif

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void SetWriteSyncFailsForTest(bool fails) { WriteSyncFailsForTest = fails; }

void SetWriteBeforeCommitForTest(Fn<void()> callback) {
	const auto lock = std::lock_guard(WriteBeforeCommitHookMutex);
	WriteBeforeCommitHook
		= callback ? std::make_shared<Fn<void()>>(std::move(callback))
				   : nullptr;
}
#endif

QString ToFilePart(FileKey val) {
	QString result;
	result.reserve(0x10);
	for (int32 i = 0; i < 0x10; ++i) {
		uchar v = (val & 0x0F);
		result.push_back((v < 0x0A) ? QChar('0' + v) : QChar('A' + (v - 0x0A)));
		val >>= 4;
	}
	return result;
}

bool KeyAlreadyUsed(QString &name) {
	name += '0';
	if (!CheckPath(Operation::Stat, name)) {
		return false;
	}
	if (QFileInfo::exists(name)) {
		return true;
	}
	name[name.size() - 1] = '1';
	if (!CheckPath(Operation::Stat, name)) {
		return false;
	}
	if (QFileInfo::exists(name)) {
		return true;
	}
	name[name.size() - 1] = 's';
	if (!CheckPath(Operation::Stat, name)) {
		return false;
	}
	if (QFileInfo::exists(name)) {
		return true;
	}
	return false;
}

FileKey GenerateKey(const QString &basePath) {
	FileKey result;
	QString path;
	path.reserve(basePath.size() + 0x11);
	path += basePath;
	do {
		result = base::RandomValue<FileKey>();
		path.resize(basePath.size());
		path += ToFilePart(result);
	} while (!result || KeyAlreadyUsed(path));

	return result;
}

void ClearKey(const FileKey &key, const QString &basePath) {
	QString name;
	name.reserve(basePath.size() + 0x11);
	name.append(basePath).append(ToFilePart(key)).append('0');
	if (CheckPath(Operation::Unlink, name)) {
		QFile::remove(name);
	}
	name[name.size() - 1] = '1';
	if (CheckPath(Operation::Unlink, name)) {
		QFile::remove(name);
	}
	name[name.size() - 1] = 's';
	if (CheckPath(Operation::Unlink, name)) {
		QFile::remove(name);
	}
}

bool CheckStreamStatus(QDataStream &stream) {
	if (stream.status() != QDataStream::Ok) {
		LOG(("Bad data stream status: %1").arg(stream.status()));
		return false;
	}
	return true;
}

MTP::AuthKeyPtr CreateLocalKey(
		const QByteArray &passcode,
		const QByteArray &salt) {
	const auto s = bytes::make_span(salt);
	const auto hash = openssl::Sha512(s, bytes::make_span(passcode), s);
	const auto iterationsCount = passcode.isEmpty()
		? 1 // Don't slow down for no password.
		: kStrongIterationsCount;

	auto key = MTP::AuthKey::Data{ { gsl::byte{} } };
	PKCS5_PBKDF2_HMAC(
		reinterpret_cast<const char*>(hash.data()),
		hash.size(),
		reinterpret_cast<const unsigned char*>(s.data()),
		s.size(),
		iterationsCount,
		EVP_sha512(),
		key.size(),
		reinterpret_cast<unsigned char*>(key.data()));
	return std::make_shared<MTP::AuthKey>(key);
}

MTP::AuthKeyPtr CreateLegacyLocalKey(
		const QByteArray &passcode,
		const QByteArray &salt) {
	auto key = MTP::AuthKey::Data{ { gsl::byte{} } };
	const auto iterationsCount = passcode.isEmpty()
		? LocalEncryptNoPwdIterCount // Don't slow down for no password.
		: LocalEncryptIterCount;

	PKCS5_PBKDF2_HMAC_SHA1(
		passcode.constData(),
		passcode.size(),
		(uchar*)salt.data(),
		salt.size(),
		iterationsCount,
		key.size(),
		(uchar*)key.data());

	return std::make_shared<MTP::AuthKey>(key);
}

FileReadDescriptor::~FileReadDescriptor() {
	if (version) {
		stream.setDevice(nullptr);
		if (buffer.isOpen()) {
			buffer.close();
		}
		buffer.setBuffer(nullptr);
	}
}

EncryptedDescriptor::EncryptedDescriptor() {
}

EncryptedDescriptor::EncryptedDescriptor(uint32 size) {
	uint32 fullSize = sizeof(uint32) + size;
	if (fullSize & 0x0F) fullSize += 0x10 - (fullSize & 0x0F);
	data.reserve(fullSize);

	data.resize(sizeof(uint32));
	buffer.setBuffer(&data);
	buffer.open(QIODevice::WriteOnly);
	buffer.seek(sizeof(uint32));
	stream.setDevice(&buffer);
	stream.setVersion(QDataStream::Qt_5_1);
}

EncryptedDescriptor::~EncryptedDescriptor() {
	finish();
}

void EncryptedDescriptor::finish() {
	if (stream.device()) stream.setDevice(nullptr);
	if (buffer.isOpen()) buffer.close();
	buffer.setBuffer(nullptr);
}

FileWriteDescriptor::FileWriteDescriptor(
	const FileKey &key,
	const QString &basePath,
	bool sync)
: FileWriteDescriptor(ToFilePart(key), basePath, sync) {
}

FileWriteDescriptor::FileWriteDescriptor(
	const QString &name,
	const QString &basePath,
	bool sync)
: _basePath(basePath)
, _sync(sync) {
	init(name);
}

FileWriteDescriptor::~FileWriteDescriptor() {
	static_cast<void>(finish());
}

void FileWriteDescriptor::init(const QString &name) {
	_base = _basePath + name;
	_buffer.setBuffer(&_safeData);
	const auto opened = _buffer.open(QIODevice::WriteOnly);
	Assert(opened);
	_stream.setDevice(&_buffer);
}

void FileWriteDescriptor::writeData(const QByteArray &data) {
	if (!_stream.device()) {
		return;
	}
	_stream << data;
	quint32 len = data.isNull() ? 0xffffffff : data.size();
	if (QSysInfo::ByteOrder != QSysInfo::BigEndian) {
		len = qbswap(len);
	}
	_md5.feed(&len, sizeof(len));
	_md5.feed(data.constData(), data.size());
	_fullSize += sizeof(len) + data.size();
}

void FileWriteDescriptor::writeEncrypted(
	EncryptedDescriptor &data,
	const MTP::AuthKeyPtr &key) {
	writeData(PrepareEncrypted(data, key));
}

void FileWriteDescriptor::setCondition(Fn<bool()> condition) {
	Expects(_stream.device() != nullptr);
	Expects(bool(condition));
	_condition = std::move(condition);
}

bool FileWriteDescriptor::finish() {
	if (!_stream.device()) {
		return _success;
	}

	_stream.setDevice(nullptr);
	_md5.feed(&_fullSize, sizeof(_fullSize));
	qint32 version = AppVersion;
	_md5.feed(&version, sizeof(version));
	_md5.feed(TdfMagic, TdfMagicLen);

	_buffer.close();

	auto entry = WriteEntry{
		.basePath = _basePath,
		.base = _base,
		.data = _safeData,
		.md5 = QByteArray((const char *)_md5.result(), 0x10),
		.condition = std::move(_condition),
	};
	entry.batch = ActiveWriteBatch;
	entry.cancellation = ActiveWriteCancellation;
	if (entry.batch) {
		entry.batch->add();
	}
	if (_sync) {
		_success = Manager.writeSync(std::move(entry));
		if (ActiveWriteBatch) {
			ActiveWriteBatch->complete(_success);
		}
	} else {
		Manager.write(std::move(entry));
	}
	return _success;
}

[[nodiscard]] QByteArray PrepareEncrypted(
		EncryptedDescriptor &data,
		const MTP::AuthKeyPtr &key) {
	data.finish();
	QByteArray &toEncrypt(data.data);

	// prepare for encryption
	uint32 size = toEncrypt.size(), fullSize = size;
	if (fullSize & 0x0F) {
		fullSize += 0x10 - (fullSize & 0x0F);
		toEncrypt.resize(fullSize);
		base::RandomFill(toEncrypt.data() + size, fullSize - size);
	}
	*(uint32*)toEncrypt.data() = size;
	QByteArray encrypted(0x10 + fullSize, Qt::Uninitialized); // 128bit of sha1 - key128, sizeof(data), data
	hashSha1(toEncrypt.constData(), toEncrypt.size(), encrypted.data());
	MTP::aesEncryptLocal(toEncrypt.constData(), encrypted.data() + 0x10, fullSize, key, encrypted.constData());

	return encrypted;
}

bool ReadFile(
		FileReadDescriptor &result,
		const QString &name,
		const QString &basePath) {
	const auto base = basePath + name;

	// detect order of read attempts
	QString toTry[2];
	const auto modern = base + 's';
	if (!CheckPath(Operation::Stat, modern)) {
		return false;
	}
	if (QFileInfo::exists(modern)) {
		toTry[0] = modern;
	} else {
		// Legacy way.
		toTry[0] = base + '0';
		if (!CheckPath(Operation::Stat, toTry[0])) {
			return false;
		}
		QFileInfo toTry0(toTry[0]);
		if (toTry0.exists()) {
			toTry[1] = basePath + name + '1';
			if (!CheckPath(Operation::Stat, toTry[1])) {
				return false;
			}
			QFileInfo toTry1(toTry[1]);
			if (toTry1.exists()) {
				if (!CheckPath(Operation::Stat, toTry[0])
					|| !CheckPath(Operation::Stat, toTry[1])) {
					return false;
				}
				QDateTime mod0 = toTry0.lastModified();
				QDateTime mod1 = toTry1.lastModified();
				if (mod0 < mod1) {
					std::swap(toTry[0], toTry[1]);
				}
			} else {
				toTry[1] = QString();
			}
		} else {
			toTry[0][toTry[0].size() - 1] = '1';
		}
	}
	for (int32 i = 0; i < 2; ++i) {
		QString fname(toTry[i]);
		if (fname.isEmpty()) break;

		QFile f(fname);
		if (!CheckPath(Operation::Read, fname)
			|| !f.open(QIODevice::ReadOnly)) {
			DEBUG_LOG(("App Info: failed to open '%1' for reading"
				).arg(name));
			continue;
		}

		// check magic
		char magic[TdfMagicLen];
		if (f.read(magic, TdfMagicLen) != TdfMagicLen) {
			DEBUG_LOG(("App Info: failed to read magic from '%1'"
				).arg(name));
			continue;
		}
		if (memcmp(magic, TdfMagic, TdfMagicLen)) {
			DEBUG_LOG(("App Info: bad magic %1 in '%2'").arg(
				Logs::mb(magic, TdfMagicLen).str(),
				name));
			continue;
		}

		// read app version
		qint32 version;
		if (f.read((char*)&version, sizeof(version)) != sizeof(version)) {
			DEBUG_LOG(("App Info: failed to read version from '%1'"
				).arg(name));
			continue;
		}
		if (version > AppVersion) {
			DEBUG_LOG(("App Info: version too big %1 for '%2', my version %3"
				).arg(version
				).arg(name
				).arg(AppVersion));
			continue;
		}

		// read data
		QByteArray bytes = f.read(f.size());
		int32 dataSize = bytes.size() - 16;
		if (dataSize < 0) {
			DEBUG_LOG(("App Info: bad file '%1', could not read sign part"
				).arg(name));
			continue;
		}

		// check signature
		HashMd5 md5;
		md5.feed(bytes.constData(), dataSize);
		md5.feed(&dataSize, sizeof(dataSize));
		md5.feed(&version, sizeof(version));
		md5.feed(magic, TdfMagicLen);
		if (memcmp(md5.result(), bytes.constData() + dataSize, 16)) {
			DEBUG_LOG(("App Info: bad file '%1', signature did not match"
				).arg(name));
			continue;
		}

		bytes.resize(dataSize);
		result.data = bytes;
		bytes = QByteArray();

		result.version = version;
		result.buffer.setBuffer(&result.data);
		result.buffer.open(QIODevice::ReadOnly);
		result.stream.setDevice(&result.buffer);
		result.stream.setVersion(QDataStream::Qt_5_1);

		if ((i == 0 && !toTry[1].isEmpty()) || i == 1) {
			if (CheckPath(Operation::Unlink, toTry[1 - i])) {
				QFile::remove(toTry[1 - i]);
			}
		}

		return true;
	}
	return false;
}

bool DecryptLocal(
		EncryptedDescriptor &result,
		const QByteArray &encrypted,
		const MTP::AuthKeyPtr &key) {
	if (encrypted.size() <= 16 || (encrypted.size() & 0x0F)) {
		LOG(("App Error: bad encrypted part size: %1").arg(encrypted.size()));
		return false;
	}
	uint32 fullLen = encrypted.size() - 16;

	QByteArray decrypted;
	decrypted.resize(fullLen);
	const char *encryptedKey = encrypted.constData(), *encryptedData = encrypted.constData() + 16;
	aesDecryptLocal(encryptedData, decrypted.data(), fullLen, key, encryptedKey);
	uchar sha1Buffer[20];
	if (memcmp(hashSha1(decrypted.constData(), decrypted.size(), sha1Buffer), encryptedKey, 16)) {
		LOG(("App Info: bad decrypt key, data not decrypted - incorrect password?"));
		return false;
	}

	uint32 dataLen = *(const uint32*)decrypted.constData();
	if (dataLen > uint32(decrypted.size()) || dataLen <= fullLen - 16 || dataLen < sizeof(uint32)) {
		LOG(("App Error: bad decrypted part size: %1, fullLen: %2, decrypted size: %3").arg(dataLen).arg(fullLen).arg(decrypted.size()));
		return false;
	}

	decrypted.resize(dataLen);
	result.data = decrypted;
	decrypted = QByteArray();

	result.buffer.setBuffer(&result.data);
	result.buffer.open(QIODevice::ReadOnly);
	result.buffer.seek(sizeof(uint32)); // skip len
	result.stream.setDevice(&result.buffer);
	result.stream.setVersion(QDataStream::Qt_5_1);

	return true;
}

bool ReadEncryptedFile(
		FileReadDescriptor &result,
		const QString &name,
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	if (!ReadFile(result, name, basePath)) {
		return false;
	}
	QByteArray encrypted;
	result.stream >> encrypted;

	EncryptedDescriptor data;
	if (!DecryptLocal(data, encrypted, key)) {
		result.stream.setDevice(nullptr);
		if (result.buffer.isOpen()) result.buffer.close();
		result.buffer.setBuffer(nullptr);
		result.data = QByteArray();
		result.version = 0;
		return false;
	}

	result.stream.setDevice(0);
	if (result.buffer.isOpen()) {
		result.buffer.close();
	}
	result.buffer.setBuffer(0);
	result.data = data.data;
	result.buffer.setBuffer(&result.data);
	result.buffer.open(QIODevice::ReadOnly);
	result.buffer.seek(data.buffer.pos());
	result.stream.setDevice(&result.buffer);
	result.stream.setVersion(QDataStream::Qt_5_1);

	return true;
}

bool ReadEncryptedFile(
		FileReadDescriptor &result,
		const FileKey &fkey,
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	return ReadEncryptedFile(result, ToFilePart(fkey), basePath, key);
}

bool Sync(const QString &basePath) { return Manager.sync(basePath); }

bool HasWriteFailure(const QString &basePath) {
	return Manager.hasWriteFailure(basePath);
}

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void SyncAsync(Fn<void(bool)> done, const QString &basePath) {
	Manager.syncAsync(std::move(done), basePath);
}

void SettleWritesForTest(const QString &basePath) {
	if (!Sync(basePath)) {
		LOG(("Storage Info: settled writes with a recorded failure."));
	}
}
#endif

#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void DrainWritesForShutdownForTest() { Manager.drain(); }
#endif

void Finish() {
	Manager.stop();
}

} // namespace details
} // namespace Storage
