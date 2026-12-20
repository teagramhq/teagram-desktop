/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "main/main_account_persistence.h"

#include "logs.h"
#include "storage/storage_account.h"

#include <QtCore/QDataStream>
#include <QtCore/QIODevice>

namespace Main::details {
std::optional<QByteArray>
WithMtpAuthorizationUserId(QByteArray serialized, uint64 userId, bool hasKeys) {
	if (!hasKeys) {
		LOG(("MTP Error: authorization snapshot has an empty key set."));
		return std::nullopt;
	}
	auto stream = QDataStream(&serialized, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	if (stream.skipRawData(sizeof(quint64)) != sizeof(quint64)) {
		LOG(("MTP Error: authorization snapshot is too short to carry the "
			 "user id."));
		return std::nullopt;
	}
	stream << quint64(userId);
	if (stream.status() != QDataStream::Ok) {
		LOG(("MTP Error: authorization snapshot stream failed with status %1.")
				.arg(int(stream.status())));
		return std::nullopt;
	}
	return std::optional<QByteArray>(std::move(serialized));
}

bool CommitServerReenrollment(
		ServerReenrollmentPrompt prompt,
		bool accepted,
		Fn<bool()> commit) {
	if (prompt != ServerReenrollmentPrompt::DestructiveConfirmation
		|| !accepted) {
		return false;
	}
	return commit();
}

bool ShouldBlockRestoredSessionWithoutServerPin(
		bool hasRestoredUserId,
		bool hasReadableServerPin) {
	return hasRestoredUserId && !hasReadableServerPin;
}

bool ShouldRestoreStoredSession(bool hasStoredUserId,
								bool hasSerializedSelfUser) {
	return hasStoredUserId && hasSerializedSelfUser;
}

bool CommitServerForget(
		not_null<Storage::Account*> local,
		Storage::ServerCacheBinding binding,
		Fn<void()> restart) {
	if (!local->beginServerForget(std::move(binding))) {
		return false;
	}
	restart();
	return true;
}

bool CommitPostAuthMtpAuthorization(
		not_null<Storage::Account*> local,
		Fn<void()> committed,
		Fn<void()> failed) {
	if (!local->writeMtpAuthorization()) {
		failed();
		return false;
	}
	committed();
	return true;
}

bool CommitTeardownMtpAuthorization(
		not_null<Storage::Account*> local,
		Fn<void()> committed,
		Fn<void()> failed) {
	if (!local->writeMtpAuthorization()) {
		failed();
		return false;
	}
	committed();
	return true;
}

} // namespace Main::details
