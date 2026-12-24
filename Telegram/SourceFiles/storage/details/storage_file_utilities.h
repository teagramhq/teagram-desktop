/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/utils.h"
#include "storage/storage_account.h"

#include <memory>

#include <QtCore/QBuffer>

namespace Storage {
namespace details {

class WriteOperationGate final {
	struct State;

  public:
	class Lease final {
	  public:
		~Lease();
		Lease(const Lease &) = delete;
		Lease &operator=(const Lease &) = delete;

	  private:
		friend class WriteOperationGate;
		explicit Lease(std::shared_ptr<State> state);

		std::shared_ptr<State> _state;
	};

	using Operation = std::shared_ptr<Lease>;

	WriteOperationGate();
	WriteOperationGate(const WriteOperationGate &) = delete;
	WriteOperationGate &operator=(const WriteOperationGate &) = delete;

	[[nodiscard]] Operation begin();
	void stop(Fn<void()> stopAction);

  private:
	std::shared_ptr<State> _state;
};

using WriteOperation = WriteOperationGate::Operation;

#ifdef TDESKTOP_UNIT_TESTS
inline WriteOperationGate *&WriteOperationGateForTest() {
	static thread_local auto gate = static_cast<WriteOperationGate *>(nullptr);
	return gate;
}

class ScopedWriteOperationGateForTest final {
  public:
	explicit ScopedWriteOperationGateForTest(WriteOperationGate &gate)
		: _previous(WriteOperationGateForTest()) {
		WriteOperationGateForTest() = &gate;
	}

	~ScopedWriteOperationGateForTest() {
		WriteOperationGateForTest() = _previous;
	}

	ScopedWriteOperationGateForTest(const ScopedWriteOperationGateForTest &)
		= delete;
	ScopedWriteOperationGateForTest &
	operator=(const ScopedWriteOperationGateForTest &) = delete;

  private:
	WriteOperationGate *_previous = nullptr;
};
#endif // TDESKTOP_UNIT_TESTS

[[nodiscard]] WriteOperation BeginWriteOperation();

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
	[[nodiscard]] bool finish();

private:
	void init(const QString &name);

	const QString _basePath;
	QBuffer _buffer;
	QDataStream _stream;
	QByteArray _safeData;
	QString _destination;
	HashMd5 _md5;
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

// True only when the file system reports that nothing is there. A lookup that
// failed is not that.
[[nodiscard]] bool ConfirmedAbsent(const QString &path);

void Sync();
void Finish();
#ifdef TDESKTOP_UNIT_TESTS
void PauseWritesForTest(bool pause);
#endif

} // namespace details
} // namespace Storage
