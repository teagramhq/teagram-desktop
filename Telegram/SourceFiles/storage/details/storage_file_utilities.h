/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/utils.h"
#include "storage/storage_account.h"

#include <QtCore/QBuffer>
#include <QtCore/QStringList>

#include <atomic>
#include <memory>
#include <mutex>

namespace Storage {
namespace details {

class WriteCancellation final {
  public:
	void cancel() noexcept {
		_cancelled.store(true, std::memory_order_release);
	}
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
	template <typename Observe>
	[[nodiscard]] auto cancelAndObserve(Observe &&observe) {
		const auto lock = std::unique_lock(_mutex);
		_cancelled.store(true, std::memory_order_release);
		return observe();
	}
#endif
	template <typename Remove>
	[[nodiscard]] bool removeUnlessCancelled(Remove &&remove) {
		const auto lock = std::unique_lock(_mutex);
		return !cancelled() && remove();
	}
	[[nodiscard]] bool cancelled() const noexcept {
		return _cancelled.load(std::memory_order_acquire);
	}

  private:
	std::mutex _mutex;
	std::atomic_bool _cancelled = false;
};

class WriteBatch final {
  public:
	void add();
	void complete(bool success);
	void finish(bool accepted, Fn<void(bool)> done);

  private:
	std::mutex _mutex;
	int _pending = 0;
	bool _sealed = false;
	bool _success = true;
	Fn<void(bool)> _done;
};

class WriteBatchScope final {
  public:
	WriteBatchScope(std::shared_ptr<WriteBatch> batch,
					std::shared_ptr<WriteCancellation> cancellation);
	~WriteBatchScope();

	WriteBatchScope(const WriteBatchScope &) = delete;
	WriteBatchScope &operator=(const WriteBatchScope &) = delete;

  private:
	std::shared_ptr<WriteBatch> _previousBatch;
	std::shared_ptr<WriteCancellation> _previousCancellation;
};

void QueueFileRemovals(const QString &basePath, QStringList paths);
void QueueFileOperation(const QString &name, const QString &basePath,
						Fn<bool()> operation);
// The ordered writer only starts the operation, on a separate worker, so
// later writes do not wait for it. The batch completes after it does, and
// Finish() waits for it.
void QueueWorkerOperation(const QString &name, const QString &basePath,
						  Fn<bool()> operation);
[[nodiscard]] bool HasActiveWriteBatch();
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void PauseWriteSchedulingForTest();
void ResumeWriteSchedulingForTest();
void ClearWriteFailuresForTest();
// What Finish() does, without closing the writer for later tests.
void DrainWritesForShutdownForTest();
#endif
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void SetWriteBeforeCommitForTest(Fn<void()> callback);
#endif

[[nodiscard]] QString ToFilePart(FileKey val);
[[nodiscard]] bool KeyAlreadyUsed(QString &name);
[[nodiscard]] FileKey GenerateKey(const QString &basePath);
void ClearKey(const FileKey &key, const QString &basePath);

[[nodiscard]] bool CheckStreamStatus(QDataStream &stream);
[[nodiscard]] MTP::AuthKeyPtr CreateLocalKey(
	const QByteArray &passcode,
	const QByteArray &salt);
[[nodiscard]] MTP::AuthKeyPtr CreateLegacyLocalKey(
	const QByteArray &passcode,
	const QByteArray &salt);

struct FileReadDescriptor final {
	~FileReadDescriptor();

	int32 version = 0;
	QByteArray data;
	QBuffer buffer;
	QDataStream stream;
};

struct EncryptedDescriptor final {
	EncryptedDescriptor();
	explicit EncryptedDescriptor(uint32 size);
	~EncryptedDescriptor();

	void finish();

	QByteArray data;
	QBuffer buffer;
	QDataStream stream;
};

[[nodiscard]] QByteArray PrepareEncrypted(
	EncryptedDescriptor &data,
	const MTP::AuthKeyPtr &key);

class FileWriteDescriptor final {
public:
	FileWriteDescriptor(
		const FileKey &key,
		const QString &basePath,
		bool sync = false);
	FileWriteDescriptor(
		const QString &name,
		const QString &basePath,
		bool sync = false);
	~FileWriteDescriptor();

	void writeData(const QByteArray &data);
	void writeEncrypted(
		EncryptedDescriptor &data,
		const MTP::AuthKeyPtr &key);
	void setCondition(Fn<bool()> condition);
	[[nodiscard]] bool finish();

private:
	void init(const QString &name);

	const QString _basePath;
	QBuffer _buffer;
	QDataStream _stream;
	QByteArray _safeData;
	QString _base;
	HashMd5 _md5;
	Fn<bool()> _condition;
	int _fullSize = 0;
	bool _sync = false;
	bool _success = true;

};

bool ReadFile(
	FileReadDescriptor &result,
	const QString &name,
	const QString &basePath);

bool DecryptLocal(
	EncryptedDescriptor &result,
	const QByteArray &encrypted,
	const MTP::AuthKeyPtr &key);

bool ReadEncryptedFile(
	FileReadDescriptor &result,
	const QString &name,
	const QString &basePath,
	const MTP::AuthKeyPtr &key);

bool ReadEncryptedFile(
	FileReadDescriptor &result,
	const FileKey &fkey,
	const QString &basePath,
	const MTP::AuthKeyPtr &key);

[[nodiscard]] bool Sync(const QString &basePath = QString());
[[nodiscard]] bool HasWriteFailure(const QString &basePath);
#if defined(TDESKTOP_UNIT_TESTS) || defined(TDESKTOP_LIFECYCLE_REGRESSION)
void SyncAsync(Fn<void(bool)> done, const QString &basePath = QString());
#endif
void Finish();

} // namespace details
} // namespace Storage
