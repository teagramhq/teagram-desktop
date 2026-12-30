/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "config.h"
#include "core/mac_protected_path_access.h"
#include "crl/crl_on_main.h"
#include "intro/intro_server.h"
#include "intro/intro_server_discovery.h"
#include "main/main_account.h"
#include "main/main_account_persistence.h"
#include "main/main_domain.h"
#include "main/main_domain_policy.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/mtproto_server_discovery.h"
#include "mtproto/session.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/serialize_common.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h"
#include "storage/storage_server_forget_startup.h"
#include "tests/unit/server_endpoint_refresh_test_support.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QSemaphore>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QThread>
#include <QtCore/Qt>
#include <QtGui/QKeyEvent>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif // Q_OS_UNIX

namespace Storage {

struct AccountTestPeer {
	static void ReadPrefs(Account &account, FileKey key) {
		account._prefsKey = key;
		account.readPrefs();
	}

	static void ReadStoredCustomServerPin(Account &account) {
		account.readStoredCustomServerPin();
	}

	static FileKey PrefsKey(const Account &account) {
		return account._prefsKey;
	}

	static bool HasTelegramStickerBotTokenPreference(const Account &account) {
		return account.readPrefGeneric("telegram_sticker_bot_token")
			.has_value();
	}
	static bool TokenClearPending(const Account &account) {
		return account._telegramStickerBotTokenClearPending;
	}
};

} // namespace Storage

namespace {

using namespace MTP;

const char kEnrollmentServerKey[] = "\
-----BEGIN RSA PUBLIC KEY-----\n\
MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n\
5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n\
62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n\
+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n\
t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n\
5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n\
-----END RSA PUBLIC KEY-----";

const char kDifferentEnrollmentServerKey[] = R"(-----BEGIN RSA PUBLIC KEY-----
MIIBCgKCAQEAyMEdY1aR+sCR3ZSJrtztKTKqigvO/vBfqACJLZtS7QMgCGXJ6XIR
yy7mx66W0/sOFa7/1mAZtEoIokDP3ShoqF4fVNb6XeqgQfaUHd8wJpDWHcR2OFwv
plUUI1PLTktZ9uW2WE23b+ixNwJjJGwBDJPQEQFBE+vfmH0JP503wr5INS1poWg/
j25sIWeYPHYeOrFp/eXaqhISP6G+q2IeTaWTXpwZj4LzXq5YOpk4bYEQ6mvRq7D1
aHWfYmlEGepfaYR8Q0YqvvhYtMte3ITnuSJs171+GDqpdKcSwHnd6FudwGO4pcCO
j4WcDuXc2CTHgH8gFTNhp/Y8/SpDOhvn9QIDAQAB
-----END RSA PUBLIC KEY-----)";

[[nodiscard]] std::shared_ptr<details::RSAPublicKey>
MakeEnrollmentServerKey() {
	return std::make_shared<details::RSAPublicKey>(bytes::make_span(
		kEnrollmentServerKey,
		sizeof(kEnrollmentServerKey) - 1));
}

[[nodiscard]] std::shared_ptr<MTP::Config> MakeEnrollmentConfig() {
	auto result = std::make_shared<MTP::Config>(MTP::Environment::Production);
	Expects(result->dcOptions().setCustomServer(CustomServer{
		.dcId = 2,
		.ip = "10.4.1.7",
		.port = 8443,
		.key = MakeEnrollmentServerKey(),
	}));
	return result;
}

void CheckEnrollmentDcPersistenceAndResume(bool copiedPin) {
	const auto originalDc = DcId(2);
	const auto confirmedDc = copiedPin ? DcId(4) : DcId(3);
	auto mainDc = originalDc;
	auto mainDcForced = false;
	auto persistedMainDc = originalDc;
	auto writeKeysRequests = 0;
	auto gate = ServerEnrollmentGate(true);
	auto resumed = false;
	const auto committed = CommitServerEnrollment(
		[&] {
			auto reinitialized = false;
			ReinitializeMainDcAfterServerReplacement(
				{
					.browserOnlyServerRefused = copiedPin,
					.hasAuthenticatedSession = false,
					.currentMainDcId = originalDc,
					.replacementDcId = confirmedDc,
				},
				[&](DcId dcId) {
					reinitialized = SetMainDcIdWhileServerEnrollmentPaused(
						gate.networkAllowed(), mainDcForced, mainDc, dcId,
						[&] { ++writeKeysRequests; });
				});
			return reinitialized;
		},
		[&] {
			CHECK(!gate.networkAllowed());
			CHECK_EQ(mainDc, confirmedDc);
			CHECK(mainDcForced);
			CHECK_EQ(writeKeysRequests, 1);
			persistedMainDc = mainDc;
			return true;
		},
		[&] {
			CHECK_EQ(persistedMainDc, confirmedDc);
			gate.resumeIf(true, [&] { CHECK(gate.start()); }, [] {});
			CHECK(gate.networkAllowed());
			resumed = true;
		});

	CHECK(committed);
	CHECK(resumed);
}

[[nodiscard]] CustomServer MakeEndpointRefreshPin(const char *ip) {
	return CustomServer{
		.dcId = 2,
		.ip = ip,
		.port = 2443,
		.key = MakeEnrollmentServerKey(),
		.serverSelection = "teagram.tailaa4918.ts.net",
		.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps,
		.discoveryOrigin = "https://teagram.tailaa4918.ts.net/"
						   ".well-known/teagramd/client",
	};
}

[[nodiscard]] MTP::AuthKeyPtr MakeEnrollmentStorageKey() {
	return std::make_shared<MTP::AuthKey>(
		MTP::AuthKey::Data{ { gsl::byte{} } });
}

// Waits for the main thread callback of an asynchronous record operation.
template <typename Predicate> void WaitForRecordOperation(Predicate &&done) {
	const auto deadline
		= std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!done() && std::chrono::steady_clock::now() < deadline) {
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	}
	CHECK(done());
}

[[nodiscard]] std::optional<uint64>
AcceptedFingerprint(Storage::Account &account, const std::string &destination) {
	const auto result
		= std::make_shared<std::optional<std::optional<uint64>>>();
	account.acceptedServerFingerprintAsync(
		destination,
		[=](std::optional<uint64> recorded) { *result = recorded; });
	WaitForRecordOperation([&] { return result->has_value(); });
	return result->value_or(std::nullopt);
}

// Removes whatever is recorded for the destination, as pinning its key does.
[[nodiscard]] bool ClearAccepted(Storage::Account &account,
								 const std::string &destination) {
	const auto recorded = AcceptedFingerprint(account, destination).value_or(0);
	const auto result = std::make_shared<std::optional<bool>>();
	account.clearAcceptedServerFingerprintAsync(
		destination, recorded, [=](bool removed) { *result = removed; });
	WaitForRecordOperation([&] { return result->has_value(); });
	return result->value_or(false);
}

[[nodiscard]] bool WriteReenrollmentTombstoneForTest(
	Storage::FileKey dataNameKey, const QString &globalPath,
	const MTP::AuthKeyPtr &localKey, const QString &webviewBots,
	const QString &webviewOther) {
	auto marker = Storage::details::EncryptedDescriptor(
		sizeof(quint32) + Serialize::stringSize(webviewBots)
		+ Serialize::stringSize(webviewOther));
	marker.stream << quint32(2) << webviewBots << webviewOther;
	auto file = Storage::details::FileWriteDescriptor(
		u"server_reenrollment_"_q + Storage::details::ToFilePart(dataNameKey),
		globalPath, true);
	file.writeEncrypted(marker, localKey);
	return file.finish();
}

[[nodiscard]] MTP::AuthKeyPtr MakeEndpointRefreshAuthKey(int value) {
	auto data = MTP::AuthKey::Data();
	std::fill(data.begin(), data.end(), static_cast<gsl::byte>(value));
	return std::make_shared<MTP::AuthKey>(MTP::AuthKey::Type::ReadFromFile,
										  MTP::DcId(2), data);
}

[[nodiscard]] QByteArray
SerializeEndpointRefreshAuthKey(const MTP::AuthKeyPtr &key) {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	key->write(stream);
	return result;
}

[[nodiscard]] MTP::AuthKeyPtr
RestoreEndpointRefreshAuthKey(const QByteArray &serialized) {
	if (serialized.size() != MTP::AuthKey::kSize) {
		return nullptr;
	}
	auto data = MTP::AuthKey::Data();
	auto stream = QDataStream(serialized);
	if (stream.readRawData(reinterpret_cast<char *>(data.data()),
						   int(data.size()))
		!= int(data.size())) {
		return nullptr;
	}
	return std::make_shared<MTP::AuthKey>(MTP::AuthKey::Type::ReadFromFile,
										  MTP::DcId(2), data);
}

[[nodiscard]] bool WriteEnrollmentAccountList(
		const QString &dataName,
		const QString &basePath,
		const MTP::AuthKeyPtr &localKey,
		const std::vector<int> &indices,
		int active) {
	const auto salt = QByteArray(LocalEncryptSaltSize, '\x42');
	const auto passcodeKey = Storage::details::CreateLocalKey(
		QByteArray(),
		salt);
	Storage::details::EncryptedDescriptor localKeyData(MTP::AuthKey::kSize);
	localKey->write(localKeyData.stream);
	const auto localKeyEncrypted = Storage::details::PrepareEncrypted(
		localKeyData,
		passcodeKey);

	Storage::details::EncryptedDescriptor info(
		sizeof(qint32) * (2 + indices.size()));
	info.stream << qint32(indices.size());
	for (const auto index : indices) {
		info.stream << qint32(index);
	}
	info.stream << qint32(active);

	Storage::details::FileWriteDescriptor file(
		u"key_"_q + dataName,
		basePath,
		true);
	file.writeData(salt);
	file.writeData(localKeyEncrypted);
	file.writeEncrypted(info, localKey);
	return file.finish();
}

[[nodiscard]] std::unique_ptr<Storage::Account> MakeEnrollmentStorageAccount(
		const QString &basePath,
		const MTP::AuthKeyPtr &key,
		Fn<QByteArray()> serializeMtpAuthorization = nullptr,
		Fn<void(const QByteArray &)> restoreMtpAuthorization = nullptr,
		Fn<bool()> writeMtpAuthorizationOverride = nullptr,
		const QString &tempPath = {},
		const QString &databasePath = {},
		bool hasStoredCustomServer = false,
		bool mtpAuthorizationWriteFailed = false) {
	return std::make_unique<Storage::Account>(
		basePath,
		key,
		MakeEnrollmentConfig(),
		hasStoredCustomServer,
		std::move(serializeMtpAuthorization),
		std::move(restoreMtpAuthorization),
		std::move(writeMtpAuthorizationOverride),
		tempPath,
		databasePath,
		0,
		mtpAuthorizationWriteFailed);
}

[[nodiscard]] std::optional<Storage::FileKey> ReadEnrollmentPrefsKey(
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	Storage::details::FileReadDescriptor file;
	if (!Storage::details::ReadFile(file, u"map"_q, basePath)) {
		return std::nullopt;
	}

	QByteArray legacySalt, legacyKey, encrypted;
	file.stream >> legacySalt >> legacyKey >> encrypted;
	if (!Storage::details::CheckStreamStatus(file.stream)) {
		return std::nullopt;
	}

	Storage::details::EncryptedDescriptor map;
	if (!Storage::details::DecryptLocal(map, encrypted, key)) {
		return std::nullopt;
	}

	quint32 keyType = 0;
	Storage::FileKey prefsKey = 0;
	map.stream >> keyType >> prefsKey;
	return Storage::details::CheckStreamStatus(map.stream)
		&& keyType == 0x1e
		&& prefsKey != 0
		? std::optional<Storage::FileKey>(prefsKey)
		: std::nullopt;
}

[[nodiscard]] bool HasReadableEnrollmentMap(
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	return ReadEnrollmentPrefsKey(basePath, key).has_value();
}

[[nodiscard]] std::unique_ptr<MTP::Config> ReadEnrollmentConfig(
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	Storage::details::FileReadDescriptor file;
	if (!Storage::details::ReadEncryptedFile(
			file,
			u"config"_q,
			basePath,
			key)) {
		return nullptr;
	}

	QByteArray serialized;
	file.stream >> serialized;
	if (!Storage::details::CheckStreamStatus(file.stream)) {
		return nullptr;
	}
	return MTP::Config::FromSerialized(serialized);
}

[[nodiscard]] bool HasReadableEnrollmentConfig(
		const QString &basePath,
		const MTP::AuthKeyPtr &key) {
	const auto restored = ReadEnrollmentConfig(basePath, key);
	return restored != nullptr && restored->hasCustomServer();
}

void AppendBigEndian(QByteArray &target, quint32 value) {
	target.append(char(value >> 24));
	target.append(char(value >> 16));
	target.append(char(value >> 8));
	target.append(char(value));
}

void AppendBigEndian(QByteArray &target, quint16 value) {
	target.append(char(value >> 8));
	target.append(char(value));
}

[[nodiscard]] QByteArray LocalEndpointRefreshResponse(const QByteArray &nonce) {
	const auto der = MakeEnrollmentServerKey()->getSubjectPublicKeyInfo();
	auto result = QByteArray("telegramd-key-r1", 16) + nonce;
	AppendBigEndian(result, quint32(6 + der.size()));
	AppendBigEndian(result, quint32(2));
	AppendBigEndian(result, quint16(der.size()));
	result += QByteArray(reinterpret_cast<const char *>(der.data()),
						 int(der.size()));
	return result;
}

struct EndpointRefreshDiscoveryFixture {
	MTP::ServerSelectionCheck selection;
	QString origin;
	MTP::ServerDiscoveryResult result;
	bool oldEndpointUnreachable = false;
};

[[nodiscard]] std::optional<EndpointRefreshDiscoveryFixture>
DiscoverMovedEndpoint() {
	QTcpServer listener;
	if (!listener.listen(QHostAddress::LocalHost)) {
		return std::nullopt;
	}
	QTcpServer staleEndpoint;
	if (!staleEndpoint.listen(QHostAddress::LocalHost)) {
		return std::nullopt;
	}
	const auto stalePort = staleEndpoint.serverPort();
	staleEndpoint.close();
	const auto selection = MTP::CheckServerSelection(
		u"127.0.0.1:"_q + QString::number(listener.serverPort()));
	if (!selection.valid()) {
		return std::nullopt;
	}
	const auto origin = u"local:"_q + selection.normalizedSelection;
	Intro::details::ServerEndpointRefreshDiscovery discovery;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto completed = false;
	auto failed = false;
	auto result = std::optional<MTP::ServerDiscoveryResult>();
	QObject::connect(&listener, &QTcpServer::newConnection, &listener, [&] {
		while (listener.hasPendingConnections()) {
			auto socket = listener.nextPendingConnection();
			auto request = std::make_shared<QByteArray>();
			auto responded = std::make_shared<bool>(false);
			const auto respond = [=] {
				*request += socket->readAll();
				if (*responded || request->size() < 48) {
					return;
				}
				*responded = true;
				if (request->left(16) != QByteArray("telegramd-key-v1", 16)) {
					socket->abort();
					return;
				}
				socket->write(
					LocalEndpointRefreshResponse(request->mid(16, 32)));
				socket->disconnectFromHost();
			};
			QObject::connect(socket, &QTcpSocket::readyRead, socket, respond);
			QObject::connect(socket, &QTcpSocket::disconnected, socket,
							 &QObject::deleteLater);
			if (socket->bytesAvailable()) {
				respond();
			}
		}
	});
	const auto started = discovery.start(
		selection, origin, std::nullopt,
		{
			.finished =
				[&](MTP::ServerDiscoveryResult value) {
					result = std::move(value);
					completed = true;
					loop.quit();
				},
			.failed =
				[&](Intro::details::ServerEndpointRefreshFailure) {
					failed = true;
					loop.quit();
				},
		});
	if (!started) {
		return std::nullopt;
	}
	QTcpSocket oldEndpoint;
	oldEndpoint.connectToHost(QHostAddress::LocalHost, stalePort);
	const auto oldEndpointUnreachable = !oldEndpoint.waitForConnected(100);
	if (!completed && !failed) {
		timeout.start(5000);
		loop.exec();
	}
	discovery.cancel();
	if (!completed || failed || !result || !oldEndpointUnreachable) {
		return std::nullopt;
	}
	return EndpointRefreshDiscoveryFixture{
		.selection = selection,
		.origin = origin,
		.result = std::move(*result),
		.oldEndpointUnreachable = oldEndpointUnreachable,
	};
}

TEST_CASE(ServerForgetStartupLoadsPinnedStateWithoutForgetMarker) {
	auto events = std::vector<int>();
	auto skippedMtpData = true;
	const auto result = Storage::details::ProcessServerForgetStartup(
		false,
		[&](bool skipMtpData) {
			events.push_back(1);
			skippedMtpData = skipMtpData;
		},
		[&] { events.push_back(2); },
		[&] {
			events.push_back(3);
			return true;
		},
		[&] { events.push_back(4); },
		[&] { events.push_back(5); });

	CHECK(result == Storage::details::ServerForgetStartupResult::Loaded);
	CHECK(!skippedMtpData);
	CHECK_EQ(int(events.size()), 4);
	CHECK_EQ(events[0], 1);
	CHECK_EQ(events[1], 2);
	CHECK_EQ(events[2], 4);
	CHECK_EQ(events[3], 5);
}

TEST_CASE(EndpointRefreshDiscoveryReportsNamedRefusal) {
	Intro::details::ServerEndpointRefreshDiscovery discovery;
	auto failure
		= std::optional<Intro::details::ServerEndpointRefreshFailure>();
	const auto started = discovery.start(
		MTP::CheckServerSelection(QString()), QString(), std::nullopt,
		{
			.failed =
				[&](Intro::details::ServerEndpointRefreshFailure value) {
					failure = value;
				},
		});
	CHECK(!started);
	CHECK(failure.has_value());
	if (failure) {
		CHECK(failure->status
			  == Intro::details::ServerEndpointRefreshFailureStatus::
				  InvalidSelection);
		CHECK_EQ(QString::fromLatin1(
					 Intro::details::ServerEndpointRefreshFailureName(
						 failure->status)),
				 u"invalid selection"_q);
	}
}

TEST_CASE(ServerForgetStartupCompletesTombstoneBeforeLoadingConfig) {
	auto events = std::vector<int>();
	auto skippedMtpData = false;
	const auto result = Storage::details::ProcessServerForgetStartup(
		true,
		[&](bool skipMtpData) {
			events.push_back(1);
			skippedMtpData = skipMtpData;
		},
		[&] { events.push_back(2); },
		[&] {
			events.push_back(3);
			return true;
		},
		[&] { events.push_back(4); },
		[&] { events.push_back(5); });

	CHECK(result == Storage::details::ServerForgetStartupResult::Forgotten);
	CHECK(skippedMtpData);
	CHECK_EQ(int(events.size()), 3);
	CHECK_EQ(events[0], 1);
	CHECK_EQ(events[1], 2);
	CHECK_EQ(events[2], 3);
}

TEST_CASE(ServerForgetStartupBlocksWhenTombstoneCannotComplete) {
	auto events = std::vector<int>();
	auto skippedMtpData = false;
	const auto result = Storage::details::ProcessServerForgetStartup(
		true,
		[&](bool skipMtpData) {
			events.push_back(1);
			skippedMtpData = skipMtpData;
		},
		[&] { events.push_back(2); },
		[&] {
			events.push_back(3);
			return false;
		},
		[&] { events.push_back(4); },
		[&] { events.push_back(5); });

	CHECK(result == Storage::details::ServerForgetStartupResult::Blocked);
	CHECK(skippedMtpData);
	CHECK_EQ(int(events.size()), 3);
	CHECK_EQ(events[0], 1);
	CHECK_EQ(events[1], 2);
	CHECK_EQ(events[2], 3);
}

TEST_CASE(ReplaceInvalidatesQueuedStopFromPreviousEnrollment) {
	ServerEnrollmentGate gate;
	CHECK(gate.start());
	CHECK(gate.pause());
	CHECK(!gate.networkAllowed());

	const auto staleStop = gate.stopToken();
	const auto resumed = gate.resume();
	CHECK(resumed.resumed);
	CHECK(resumed.wasStarted);
	CHECK(gate.networkAllowed());
	CHECK(!gate.stopTokenIsCurrent(staleStop));

	auto stopApplied = false;
	if (gate.stopTokenIsCurrent(staleStop)) {
		stopApplied = true;
	}
	CHECK(!stopApplied);
}

TEST_CASE(UnconfirmedEnrollmentDoesNotAllowNetwork) {
	ServerEnrollmentGate gate(true);
	CHECK(!gate.networkAllowed());
	CHECK(!gate.start());
	CHECK(!gate.pause());

	const auto resumed = gate.resume();
	CHECK(resumed.resumed);
	CHECK(!resumed.wasStarted);
	// Clearing the pause does not create a session. The owning instance
	// starts it only after the confirmed pin has been persisted.
	CHECK(!gate.networkAllowed());
}

TEST_CASE(ConfirmedEnrollmentStartsNetworkAfterPinPersistence) {
	ServerEnrollmentGate gate(true);
	auto persisted = false;
	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[&] {
			persisted = true;
			return true;
		},
		[&] {
			const auto resumed = gate.resume();
			CHECK(resumed.resumed);
			CHECK(!resumed.wasStarted);
			CHECK(persisted);
			CHECK(gate.start());
		});

	CHECK(committed);
	CHECK(persisted);
	CHECK(gate.networkAllowed());
}

TEST_CASE(CurrentStopRemainsEffectiveUntilTheNextReplacement) {
	ServerEnrollmentGate gate;
	CHECK(gate.start());
	CHECK(gate.pause());
	CHECK(!gate.networkAllowed());

	const auto currentStop = gate.stopToken();
	CHECK(gate.stopTokenIsCurrent(currentStop));

	const auto resumed = gate.resume();
	CHECK(resumed.resumed);
	CHECK(!gate.stopTokenIsCurrent(currentStop));

	CHECK(gate.pause());
	CHECK(!gate.networkAllowed());
	const auto replacementStop = gate.stopToken();
	CHECK(gate.stopTokenIsCurrent(replacementStop));
	CHECK(!gate.stopTokenIsCurrent(currentStop));

	auto stopApplied = false;
	if (gate.stopTokenIsCurrent(currentStop)) {
		stopApplied = true;
	}
	CHECK(!stopApplied);
	if (gate.stopTokenIsCurrent(replacementStop)) {
		stopApplied = true;
	}
	CHECK(stopApplied);
}

// A selected endpoint failure can leave a response or timer callback queued
// after the enrollment attempt is cancelled. That callback must not reopen
// the gate or introduce a fallback endpoint in the next attempt.
TEST_CASE(LateSelectedEndpointCallbackCannotReopenTheGate) {
	ServerEnrollmentGate gate;
	CHECK(gate.start());
	const auto failedAttempt = gate.stopToken();
	CHECK(gate.pause());

	auto callbackReopenedGate = false;
	if (gate.stopTokenIsCurrent(failedAttempt)) {
		callbackReopenedGate = true;
		static_cast<void>(gate.resume());
	}

	CHECK(!callbackReopenedGate);
	CHECK(!gate.networkAllowed());
}

TEST_CASE(RejectedEnrollmentDoesNotReachNetworkOrAuth) {
	auto networkCalls = 0;
	auto authCalls = 0;
	const auto committed = CommitServerEnrollment(
		[] { return false; },
		[&] {
			++networkCalls;
			return true;
		},
		[&] { ++authCalls; });

	CHECK(!committed);
	CHECK_EQ(networkCalls, 0);
	CHECK_EQ(authCalls, 0);
}

TEST_CASE(PinPersistencePrecedesTheFirstConnection) {
	auto events = std::vector<int>();
	const auto committed = CommitServerEnrollment(
		[&] {
			events.push_back(1); // set the verified endpoint and key
			return true;
		},
		[&] {
			events.push_back(2); // persist the pin
			return true;
		},
		[&] { events.push_back(3); }); // start network and auth

	CHECK(committed);
	CHECK_EQ(int(events.size()), 3);
	CHECK_EQ(events[0], 1);
	CHECK_EQ(events[1], 2);
	CHECK_EQ(events[2], 3);
}

TEST_CASE(EndpointRefreshNeedsProofAndPersistsBeforeReleasingRequests) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	auto staged = false;
	auto persisted = false;
	auto requestsReleased = false;
	const auto attempt = [&](bool authenticated) {
		return CommitServerEndpointRefresh(
			original, candidate, authenticated,
			[&] {
				staged = true;
				return true;
			},
			[&] {
				CHECK(staged);
				CHECK(!requestsReleased);
				persisted = true;
				return true;
			},
			[&] {
				CHECK(persisted);
				requestsReleased = true;
			},
			[&] { staged = false; });
	};

	CHECK(!attempt(false));
	CHECK(!staged);
	CHECK(!persisted);
	CHECK(!requestsReleased);

	CHECK(attempt(true));
	CHECK(staged);
	CHECK(persisted);
	CHECK(requestsReleased);
}

TEST_CASE(EndpointRefreshRollsBackWhenPersistenceFails) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	auto staged = false;
	auto rolledBack = false;
	auto requestsReleased = false;
	const auto committed = CommitServerEndpointRefresh(
		original, candidate, true,
		[&] {
			staged = true;
			return true;
		},
		[] { return false; }, [&] { requestsReleased = true; },
		[&] {
			staged = false;
			rolledBack = true;
		});

	CHECK(!committed);
	CHECK(rolledBack);
	CHECK(!staged);
	CHECK(!requestsReleased);
}

TEST_CASE(EndpointRefreshRejectsAChangedServerIdentity) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.dcId = 3;
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	CHECK(
		ClassifyCustomServerEndpointRefreshIdentityFailure(original, candidate)
		== CustomServerEndpointRefreshIdentityFailure::DcIdMismatch);
	auto changed = false;
	const auto committed = CommitServerEndpointRefresh(
		original, candidate, true,
		[&] {
			changed = true;
			return true;
		},
		[] { return true; }, [] {}, [] {});

	CHECK(!committed);
	CHECK(!changed);
	CHECK(SameCustomServerPin(options.customServer(), original));
	auto eligibility = ServerEndpointRefreshEligibility{
		.restoredSession = true,
		.pinAuthorized = true,
		.canResume = true,
		.hasStoredAuthKey = true,
	};
	auto transaction = ServerEndpointRefreshTransaction();
	CHECK(transaction.begin(eligibility, original));
	CHECK(transaction.setCandidate(candidate)
		  == CustomServerEndpointRefreshIdentityFailure::DcIdMismatch);
	CHECK(!transaction.hasCandidate());
	eligibility.identityFailure = true;
	CHECK(!CanRefreshServerEndpoint(eligibility, original));
	CHECK(!ShouldScheduleServerEndpointRefreshRetry(
		CanRefreshServerEndpoint(eligibility, original), false));
}

TEST_CASE(EndpointRefreshRejectsKeyMismatchBeforeStaging) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.key = std::make_shared<details::RSAPublicKey>(
		bytes::make_span(kDifferentEnrollmentServerKey,
						 sizeof(kDifferentEnrollmentServerKey) - 1));
	auto staged = false;
	const auto committed = CommitServerEndpointRefresh(
		original, candidate, true,
		[&] {
			staged = true;
			return true;
		},
		[] { return true; }, [] {}, [] {});

	CHECK(!committed);
	CHECK(!staged);
	CHECK(
		ClassifyCustomServerEndpointRefreshIdentityFailure(original, candidate)
		== CustomServerEndpointRefreshIdentityFailure::KeyMismatch);
}

TEST_CASE(EndpointRefreshIdentityAllowsEndpointChangesOnly) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	CHECK(SameCustomServerEndpointRefreshIdentity(original, candidate));
	CHECK(!SameCustomServerPin(original, candidate));
	candidate.port += 1;
	CHECK(SameCustomServerEndpointRefreshIdentity(original, candidate));

	candidate.dcId = original.dcId + 1;
	CHECK(!SameCustomServerEndpointRefreshIdentity(original, candidate));
	candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.serverSelection += "/different";
	CHECK(!SameCustomServerEndpointRefreshIdentity(original, candidate));
	candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.discoveryOrigin += "/different";
	CHECK(!SameCustomServerEndpointRefreshIdentity(original, candidate));
	candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.discoveryPolicy = ServerDiscoveryPolicy::LocalDirect;
	CHECK(!SameCustomServerEndpointRefreshIdentity(original, candidate));
	candidate = MakeEndpointRefreshPin("100.112.103.90");
	candidate.key = std::make_shared<details::RSAPublicKey>(
		bytes::make_span(kDifferentEnrollmentServerKey,
						 sizeof(kDifferentEnrollmentServerKey) - 1));
	CHECK(!SameCustomServerEndpointRefreshIdentity(original, candidate));
}

TEST_CASE(EndpointRefreshDetectsAnUnchangedEndpoint) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto candidate = original;
	candidate.serverSelection = " " + candidate.serverSelection + " ";
	CHECK(SameCustomServerEndpoint(original, candidate));

	candidate = original;
	candidate.port += 1;
	CHECK(!SameCustomServerEndpoint(original, candidate));
	candidate = original;
	candidate.webSocketEndpoint = "wss://transport.example.com/apiws";
	CHECK(!SameCustomServerEndpoint(original, candidate));
	candidate = original;
	candidate.webSocketOnly = true;
	CHECK(!SameCustomServerEndpoint(original, candidate));
}

TEST_CASE(DistinctSelectionsSharingAnEndpointAreDistinctServers) {
	auto original = MakeEndpointRefreshPin("100.124.236.66");
	original.serverSelection = "alpha.tailaa4918.ts.net";
	auto candidate = original;
	candidate.serverSelection = "beta.tailaa4918.ts.net";
	CHECK(!SameCustomServerEndpoint(original, candidate));
	CHECK(!SameCustomServerEndpoint(candidate, original));
	CHECK(!SameCustomServerPin(original, candidate));
	CHECK(CustomServerIdentity(original) != CustomServerIdentity(candidate));
}

TEST_CASE(SessionTagSeparatesServersSharingAKeyAndUserId) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto other = original;
	other.serverSelection = "other.tailaa4918.ts.net";
	auto sameAddress = original;
	sameAddress.serverSelection = "alias.tailaa4918.ts.net";
	CHECK(CustomServerSessionTag(CustomServer()) == 0);
	CHECK(CustomServerSessionTag(original) != 0);
	CHECK(CustomServerSessionTag(original) < kSessionUniqueIdTestModeBit);
	CHECK(CustomServerSessionTag(original) == CustomServerSessionTag(original));
	CHECK(CustomServerSessionTag(original) != CustomServerSessionTag(other));
	CHECK(CustomServerSessionTag(original)
		  != CustomServerSessionTag(sameAddress));
}

TEST_CASE(SessionTagSurvivesAnEndpointRefreshOfTheSameHost) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	auto refreshed = MakeEndpointRefreshPin("100.112.103.90");
	refreshed.port = 2444;
	CHECK(CustomServerSessionTag(original) != 0);
	CHECK(CustomServerSessionTag(original)
		  == CustomServerSessionTag(refreshed));
	CHECK(CustomServerIdentity(original) == CustomServerIdentity(refreshed));

	const auto sessionId
		= ComposeSessionUniqueId(123, CustomServerSessionTag(original), false);
	auto selector = Storage::details::AccountStartupSelector();
	CHECK(
		selector.keep(sessionId, CustomServerIdentity(original), false, false));
	CHECK(!selector.keep(sessionId, CustomServerIdentity(refreshed), false,
						 false));

	auto otherHost = refreshed;
	otherHost.serverSelection = "other.tailaa4918.ts.net";
	CHECK(CustomServerSessionTag(original)
		  != CustomServerSessionTag(otherHost));
}

TEST_CASE(SessionTagKeepsUserBitsFreeForSameServerUsers) {
	const auto server = MakeEndpointRefreshPin("100.124.236.66");
	const auto tag = CustomServerSessionTag(server);
	const auto userBits = (uint64(1) << kSessionUniqueIdServerShift) - 1;
	CHECK(tag != 0);
	CHECK((tag & userBits) == 0);
	CHECK((tag & kSessionUniqueIdTestModeBit) == 0);
	CHECK((uint64(1) | tag) != ((uint64(1) << 40) | uint64(1)));
}

TEST_CASE(SessionUniqueIdDropsServerSuppliedBitsAboveTheUserField) {
	const auto victimTag = uint64(0x0101) << kSessionUniqueIdServerShift;
	const auto attackerTag = uint64(0x0001) << kSessionUniqueIdServerShift;
	const auto forged = uint64(123) | (uint64(1) << 56);
	CHECK(ComposeSessionUniqueId(forged, attackerTag, false)
		  != ComposeSessionUniqueId(123, victimTag, false));
	CHECK(ComposeSessionUniqueId(forged, attackerTag, false)
		  == ComposeSessionUniqueId(123, attackerTag, false));
	CHECK(ComposeSessionUniqueId(123 | kSessionUniqueIdTestModeBit, attackerTag,
								 false)
		  == ComposeSessionUniqueId(123, attackerTag, false));
}

TEST_CASE(SessionTagIsUniqueAcrossManyServerIdentities) {
	const auto base = MakeEndpointRefreshPin("100.124.236.66");
	auto seen = std::set<uint64>();
	for (auto i = 0; i < 4000; ++i) {
		auto server = base;
		server.serverSelection
			= "host" + std::to_string(i) + ".tailaa4918.ts.net";
		const auto tag = CustomServerSessionTag(server);
		CHECK(tag != 0);
		CHECK(tag < kSessionUniqueIdTestModeBit);
		CHECK(seen.insert(tag).second);
		CHECK(CustomServerSessionTag(server) == tag);
	}
}

TEST_CASE(EndpointIdentityIncludesHostnameOnTheSameAddress) {
	auto original = MakeEndpointRefreshPin("100.124.236.66");
	original.hostname = "teagram.tailaa4918.ts.net";
	auto candidate = original;
	candidate.hostname = "other.tailaa4918.ts.net";
	CHECK(!SameCustomServerEndpoint(original, candidate));
	CHECK(!SameCustomServerEndpoint(candidate, original));
}

TEST_CASE(EndpointRefreshPreservesAuthorizationForSameServerIdentity) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	CHECK(!options.setCustomServer(candidate));

	CHECK(options.refreshCustomServerEndpoint(original, candidate));
	CHECK(SameCustomServerEndpointRefreshIdentity(options.customServer(),
												  candidate));
	CHECK(options.isAuthorized(original.dcId));
	CHECK(!SameCustomServerPin(options.customServer(), original));
	CHECK_EQ(options.customServer().serverSelection, original.serverSelection);
	CHECK_EQ(options.customServer().discoveryOrigin, original.discoveryOrigin);
	CHECK(options.customServer().discoveryPolicy == original.discoveryPolicy);
}

TEST_CASE(RestoredSessionRefreshesMovedEndpointAfterAuthenticatedProof) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	CHECK(CanRefreshServerEndpoint(
		{
			.restoredSession = true,
			.pinAuthorized = true,
			.canResume = true,
			.hasStoredAuthKey = true,
		},
		original));
	auto requestsPaused = true;
	const auto committed = CommitServerEndpointRefresh(
		original, candidate, true,
		[&] {
			return options.refreshCustomServerEndpoint(original, candidate);
		},
		[] { return true; }, [&] { requestsPaused = false; });

	CHECK(committed);
	CHECK_EQ(options.customServer().ip, std::string("100.112.103.90"));
	CHECK(options.isAuthorized(original.dcId));
	CHECK(SameCustomServerEndpointRefreshIdentity(options.customServer(),
												  original));
	CHECK(!requestsPaused);
}

TEST_CASE(RestoredSessionRefreshDiscoversEndpointAndWaitsForStoredKeyProof) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto discovery = DiscoverMovedEndpoint();
	CHECK(discovery.has_value());
	if (!discovery) {
		return;
	}
	CHECK(discovery->oldEndpointUnreachable);

	const auto basePath = directory.path() + QDir::separator();
	const auto localKey = MakeEnrollmentStorageKey();
	const auto storedAuthKey = MakeEndpointRefreshAuthKey(0x3A);
	const auto differentAuthKey = MakeEndpointRefreshAuthKey(0x4B);
	const auto serializedAuthKey
		= SerializeEndpointRefreshAuthKey(storedAuthKey);
	auto config = std::make_shared<MTP::Config>(MTP::Environment::Production);
	const auto original = MTP::CustomServer{
		.dcId = 2,
		.ip = "127.0.0.2",
		.port = discovery->selection.operationalPort,
		.key = MakeEnrollmentServerKey(),
		.serverSelection
		= discovery->selection.normalizedSelection.toStdString(),
		.discoveryPolicy = discovery->selection.policy,
		.discoveryOrigin = discovery->origin.toStdString(),
	};
	CHECK(config->dcOptions().setCustomServer(original));
	CHECK(config->dcOptions().markAuthorized(original.dcId));
	{
		auto initial = Storage::Account(basePath, localKey, config, true,
										[&] { return serializedAuthKey; });
		CHECK(initial.writeMtpConfig(true));
		CHECK(initial.writeMtpData(true));
	}

	auto restoredConfig = ReadEnrollmentConfig(basePath, localKey);
	CHECK(restoredConfig != nullptr);
	if (!restoredConfig) {
		return;
	}
	const auto restoredPin = restoredConfig->dcOptions().customServer();
	CHECK_EQ(restoredPin.ip, "127.0.0.2");
	CHECK(restoredConfig->dcOptions().isAuthorized(restoredPin.dcId));
	auto restoredConfigShared
		= std::shared_ptr<MTP::Config>(restoredConfig.release());
	auto restoredAuthData = QByteArray();
	auto restored = Storage::Account(
		basePath, localKey, restoredConfigShared, true,
		[&] { return serializedAuthKey; },
		[&](const QByteArray &value) { restoredAuthData = value; });
	restored.readMtpDataForTest();
	CHECK_EQ(restoredAuthData, serializedAuthKey);
	const auto restoredAuthKey
		= RestoreEndpointRefreshAuthKey(restoredAuthData);
	CHECK(restoredAuthKey != nullptr);
	if (!restoredAuthKey) {
		return;
	}
	CHECK(restoredAuthKey->equals(storedAuthKey));

	const auto selection = MTP::CheckServerSelection(
		QString::fromStdString(restoredPin.serverSelection));
	const auto eligibility = MTP::ServerEndpointRefreshEligibility{
		.restoredSession
		= Main::details::ShouldRestoreStoredSession(true, true),
		.pinAuthorized
		= restoredConfigShared->dcOptions().isAuthorized(restoredPin.dcId),
		.canResume
		= MTP::CanResumeServerEnrollment(restoredConfigShared->dcOptions()),
		.hasStoredAuthKey
		= restoredAuthKey->type() == MTP::AuthKey::Type::ReadFromFile
		  && restoredAuthKey->dcId() == restoredPin.dcId,
	};
	auto transaction = MTP::ServerEndpointRefreshTransaction();
	CHECK(transaction.begin(eligibility, restoredPin));

	const auto candidate = MTP::BuildCustomServerFromDiscovery(
		discovery->selection, discovery->result, discovery->origin);
	CHECK(candidate.has_value());
	if (!candidate) {
		return;
	}
	CHECK(transaction.setCandidate(*candidate)
		  == MTP::CustomServerEndpointRefreshIdentityFailure::None);
	CHECK_EQ(candidate->ip, "127.0.0.1");
	CHECK(
		MTP::SameCustomServerEndpointRefreshIdentity(restoredPin, *candidate));

	auto gate = MTP::ServerEnrollmentGate();
	CHECK(gate.start());
	CHECK(gate.pause());
	CHECK(!gate.networkAllowed());
	auto pinChanged = false;
	auto configPersisted = false;
	auto requestsResumed = false;
	const auto verifyAndCommit = [&](const MTP::AuthKeyPtr &responseKey) {
		return MTP::UnitVerifyEndpointAndResumeRequestsForTest(
			restoredAuthKey, responseKey,
			[&](bool authenticatedProof,
				const std::function<void()> &resumeQueuedRequests) {
				return transaction.commit(
					authenticatedProof,
					[&] {
						pinChanged = restoredConfigShared->dcOptions()
										 .refreshCustomServerEndpoint(
											 transaction.original(),
											 transaction.candidate());
						return pinChanged;
					},
					[&] {
						configPersisted = restored.writeMtpConfig(true);
						return configPersisted;
					},
					[&] {
						CHECK(!gate.networkAllowed());
						CHECK(configPersisted);
						requestsResumed = gate.resume().resumed;
						resumeQueuedRequests();
					},
					[&] {
						static_cast<void>(restoredConfigShared->dcOptions()
											  .refreshCustomServerEndpoint(
												  transaction.candidate(),
												  transaction.original()));
					});
			});
	};
	const auto rejected = verifyAndCommit(differentAuthKey);
	CHECK(rejected.requestWasPausedBeforeProof);
	CHECK(!rejected.proofAccepted);
	CHECK(!rejected.requestResumed);
	CHECK(!rejected.refreshCommitted);
	CHECK(!pinChanged);
	CHECK(!configPersisted);
	CHECK(!requestsResumed);
	CHECK(!gate.networkAllowed());
	CHECK(MTP::SameCustomServerPin(
		restoredConfigShared->dcOptions().customServer(), restoredPin));

	const auto committed = verifyAndCommit(restoredAuthKey);
	CHECK(committed.requestWasPausedBeforeProof);
	CHECK(committed.proofAccepted);
	CHECK(committed.requestResumed);
	CHECK(committed.requestCompleted);
	CHECK(committed.refreshCommitted);
	CHECK(pinChanged);
	CHECK(configPersisted);
	CHECK(requestsResumed);
	CHECK(gate.networkAllowed());
	CHECK(restoredConfigShared->dcOptions().isAuthorized(restoredPin.dcId));

	const auto persisted = ReadEnrollmentConfig(basePath, localKey);
	CHECK(persisted != nullptr);
	if (persisted) {
		CHECK_EQ(persisted->dcOptions().customServer().ip, "127.0.0.1");
		CHECK(persisted->dcOptions().isAuthorized(restoredPin.dcId));
	}
}

TEST_CASE(EndpointWithoutAuthKeyProofKeepsOriginalPin) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	auto staged = false;
	auto persisted = false;
	const auto committed = CommitServerEndpointRefresh(
		original, candidate, false,
		[&] {
			staged = true;
			return options.refreshCustomServerEndpoint(original, candidate);
		},
		[&] {
			persisted = true;
			return true;
		},
		[] {});

	CHECK(!committed);
	CHECK(!staged);
	CHECK(!persisted);
	CHECK(SameCustomServerPin(options.customServer(), original));
	CHECK(options.isAuthorized(original.dcId));
}

TEST_CASE(EndpointRefreshRequiresRestoredAuthorizedBoundSession) {
	const auto ready = ServerEndpointRefreshEligibility{
		.restoredSession = true,
		.pinAuthorized = true,
		.canResume = true,
		.hasStoredAuthKey = true,
	};
	auto pin = MakeEndpointRefreshPin("100.124.236.66");
	CHECK(CanRefreshServerEndpoint(ready, pin));

	auto state = ready;
	state.restoredSession = false;
	CHECK(!CanRefreshServerEndpoint(state, pin));
	state = ready;
	const auto unpinned = CustomServer{};
	CHECK(!CanRefreshServerEndpoint(state, unpinned));
	state = ready;
	state.pinAuthorized = false;
	CHECK(!CanRefreshServerEndpoint(state, pin));
	state = ready;
	state.canResume = false;
	CHECK(!CanRefreshServerEndpoint(state, pin));
	state = ready;
	state.cacheBindingMismatch = true;
	CHECK(!CanRefreshServerEndpoint(state, pin));
	state = ready;
	auto badOrigin = pin;
	badOrigin.discoveryOrigin
		= "https://attacker.example/.well-known/teagramd/client";
	CHECK(!CanRefreshServerEndpoint(state, badOrigin));
	state = ready;
	state.hasStoredAuthKey = false;
	CHECK(!CanRefreshServerEndpoint(state, pin));
}

TEST_CASE(EndpointRefreshRetryUsesBoundedBackoff) {
	CHECK_EQ(ServerEndpointRefreshRetryDelayMs(0), 1000);
	CHECK_EQ(ServerEndpointRefreshRetryDelayMs(1), 2000);
	CHECK_EQ(ServerEndpointRefreshRetryDelayMs(2), 4000);
	CHECK_EQ(ServerEndpointRefreshRetryDelayMs(8), 256000);
	CHECK_EQ(ServerEndpointRefreshRetryDelayMs(12), 256000);
	CHECK(ShouldScheduleServerEndpointRefreshRetry(true, false));
	CHECK(!ShouldScheduleServerEndpointRefreshRetry(true, true));
	CHECK(!ShouldScheduleServerEndpointRefreshRetry(false, false));
}

TEST_CASE(EndpointRefreshKeepsRequestsPausedOnConnectedStateUntilProof) {
	const auto original = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidate = MakeEndpointRefreshPin("100.112.103.90");
	auto transaction = ServerEndpointRefreshTransaction();
	CHECK(transaction.begin(
		{
			.restoredSession = true,
			.pinAuthorized = true,
			.canResume = true,
			.hasStoredAuthKey = true,
		},
		original));
	CHECK(transaction.setCandidate(candidate)
		  == CustomServerEndpointRefreshIdentityFailure::None);
	auto gate = ServerEnrollmentGate();
	CHECK(gate.start());
	CHECK(gate.pause());
	auto resumedBeforeProof = false;
	HandleServerEndpointRefreshConnectedState(
		true, MTP::ConnectedState, MTP::ConnectedState,
		transaction.hasCandidate(),
		[&] { resumedBeforeProof = gate.resume().resumed; });
	CHECK(!resumedBeforeProof);
	CHECK(!gate.networkAllowed());
	auto resumedAfterProof = false;
	CHECK(!transaction.commit(
		false, [] { return true; }, [] { return true; },
		[&] { resumedAfterProof = gate.resume().resumed; }));
	CHECK(!resumedAfterProof);
	CHECK(!gate.networkAllowed());
	CHECK(transaction.commit(
		true, [] { return true; }, [] { return true; },
		[&] { resumedAfterProof = gate.resume().resumed; }));
	CHECK(resumedAfterProof);
	CHECK(gate.networkAllowed());
}

TEST_CASE(EndpointVerifierRefusesConfigThatDoesNotConfirmPinnedDc) {
	auto options = DcOptions(Environment::Production);
	const auto pin = MakeEndpointRefreshPin("100.124.236.66");
	CHECK(options.setCustomServer(pin));
	const auto changedDc = CheckEndpointVerificationConfig(
		false, false, true, pin.dcId + 1, {pin.dcId + 1}, pin);
	CHECK(!changedDc.authenticated);
	CHECK(changedDc.failure
		  && *changedDc.failure == PinnedServerFailure::DcIdMismatch);
	CHECK(changedDc.reason
		  == EndpointVerificationFailureReason::PinnedServerConfigMismatch);
	CHECK(SameCustomServerPin(options.customServer(), pin));

	const auto missingAdvertisement = CheckEndpointVerificationConfig(
		false, false, true, pin.dcId, {pin.dcId + 1}, pin);
	CHECK(!missingAdvertisement.authenticated);
	CHECK(missingAdvertisement.failure
		  && *missingAdvertisement.failure
				 == PinnedServerFailure::DcIdMismatch);
	CHECK(SameCustomServerPin(options.customServer(), pin));

	const auto missingMainDc = CheckEndpointVerificationConfig(
		false, false, false, pin.dcId, {pin.dcId}, pin);
	CHECK(!missingMainDc.authenticated);
	CHECK(missingMainDc.reason
		  == EndpointVerificationFailureReason::MissingMainDcId);

	const auto wrongMode = CheckEndpointVerificationConfig(
		true, false, true, pin.dcId, {pin.dcId}, pin);
	CHECK(!wrongMode.authenticated);
	CHECK(wrongMode.reason
		  == EndpointVerificationFailureReason::TestModeMismatch);
	CHECK_EQ(QString::fromLatin1(
				 EndpointVerificationFailureReasonName(wrongMode.reason)),
			 u"test-mode mismatch"_q);
}

TEST_CASE(RefusedServerReplacementPersistsAdvertisedDcBeforeResume) {
	const auto originalDc = DcId(2);
	const auto replacementDc = DcId(3);
	auto mainDc = originalDc;
	auto sessionDcs = std::vector<DcId>{originalDc};
	auto browserOnlyRefused = true;
	auto pinPersisted = false;
	auto mainDcPersisted = false;
	auto resumed = false;
	const auto committed = CommitServerEnrollment(
		[&] {
			ReinitializeMainDcAfterServerReplacement(
				{
					.browserOnlyServerRefused = browserOnlyRefused,
					.currentMainDcId = mainDc,
					.replacementDcId = replacementDc,
				},
				[&](DcId dcId) {
					mainDc = dcId;
					sessionDcs = {dcId};
					browserOnlyRefused = false;
				});
			return true;
		},
		[&] {
			CHECK_EQ(mainDc, replacementDc);
			pinPersisted = true;
			mainDcPersisted = true;
			return true;
		},
		[&] {
			CHECK(pinPersisted);
			CHECK(mainDcPersisted);
			CHECK_EQ(mainDc, replacementDc);
			CHECK_EQ(int(sessionDcs.size()), 1);
			CHECK_EQ(sessionDcs.front(), replacementDc);
			CHECK(!browserOnlyRefused);
			resumed = true;
		});

	CHECK(committed);
	CHECK(resumed);
}

TEST_CASE(FreshEnrollmentPersistsConfirmedMainDcBeforeResume) {
	CheckEnrollmentDcPersistenceAndResume(false);
}

TEST_CASE(CopiedPinReenrollmentPersistsConfirmedMainDcBeforeResume) {
	CheckEnrollmentDcPersistenceAndResume(true);
}

TEST_CASE(ServerEnrollmentDoesNotChangeMainDcWhileNetworkAllowed) {
	auto mainDc = DcId(2);
	auto mainDcForced = false;
	auto writeKeysRequests = 0;
	const auto changed = SetMainDcIdWhileServerEnrollmentPaused(
		true, mainDcForced, mainDc, DcId(3), [&] { ++writeKeysRequests; });

	CHECK(!changed);
	CHECK(!mainDcForced);
	CHECK_EQ(mainDc, DcId(2));
	CHECK_EQ(writeKeysRequests, 0);
}

TEST_CASE(ServerEnrollmentRestoresMainDcFromPinnedServerAfterCrash) {
	const auto originalDc = DcId(2);
	const auto replacementDc = DcId(3);
	const auto newPinWithOldMain = ServerEnrollmentMainDcId({
		.hasAuthenticatedSession = false,
		.storedMainDcId = originalDc,
		.pinnedServerDcId = replacementDc,
	});
	const auto oldPinWithNewMain = ServerEnrollmentMainDcId({
		.hasAuthenticatedSession = false,
		.storedMainDcId = replacementDc,
		.pinnedServerDcId = originalDc,
	});
	const auto authenticated = ServerEnrollmentMainDcId({
		.hasAuthenticatedSession = true,
		.storedMainDcId = originalDc,
		.pinnedServerDcId = replacementDc,
	});

	CHECK_EQ(newPinWithOldMain, replacementDc);
	CHECK_EQ(oldPinWithNewMain, originalDc);
	CHECK_EQ(authenticated, originalDc);
}

TEST_CASE(FailedRefusedServerReplacementRestoresPreviousDc) {
	const auto originalDc = DcId(2);
	const auto replacementDc = DcId(3);
	auto mainDc = originalDc;
	const auto setPin = [&] {
		ReinitializeMainDcAfterServerReplacement(
			{
				.browserOnlyServerRefused = true,
				.currentMainDcId = mainDc,
				.replacementDcId = replacementDc,
			},
			[&](DcId dcId) { mainDc = dcId; });
		return true;
	};
	const auto persistPin = [] { return false; };
	const auto resume = [] {};
	const auto rollbackPin = [&] { mainDc = originalDc; };
	const auto committed
		= CommitServerEnrollment(setPin, persistPin, resume, rollbackPin);

	CHECK(!committed);
	CHECK_EQ(mainDc, originalDc);
}

TEST_CASE(EnrollmentPersistenceFailureRollsBackBeforeReturning) {
	auto rolledBack = false;
	auto resumed = false;
	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[] { return false; },
		[&] { resumed = true; },
		[&] { rolledBack = true; });

	CHECK(!committed);
	CHECK(!resumed);
	CHECK(rolledBack);
}

TEST_CASE(EnrollmentPersistsReadableMapBeforeConfig) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);

	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[&] { return account->writeMtpConfig(true); },
		[] {});

	CHECK(committed);
	CHECK(HasReadableEnrollmentMap(basePath, key));
	CHECK(HasReadableEnrollmentConfig(basePath, key));
}

TEST_CASE(EnrollmentRestartRestoresBoundServerStep) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	auto resumed = false;

	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[&] { return account->writeMtpConfig(true); },
		[&] { resumed = true; });

	CHECK(committed);
	CHECK(resumed);
	account.reset();

	const auto restored = ReadEnrollmentConfig(basePath, key);
	CHECK(restored != nullptr);
	if (!restored) {
		return;
	}
	CHECK(restored->hasCustomServer());
	const auto server = restored->customServer();
	CHECK_EQ(server.ip, "10.4.1.7");
	CHECK_EQ(server.port, 8443);
	CHECK(server.key != nullptr);
	CHECK(MTP::ShouldOpenServerEnrollment(
		restored->hasCustomServer(),
		false));
	CHECK(!MTP::ShouldOpenServerEnrollment(false, false));
	CHECK(MTP::ShouldOpenServerEnrollment(false, true));
}

TEST_CASE(ServerReenrollmentConfirmationLeavesBlockedPinUnchanged) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto account = std::make_unique<Storage::Account>(
		basePath,
		key,
		std::move(config),
		false,
		[] { return QByteArray("old-server-auth-key"); });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));

	MTP::ServerEnrollmentGate gate;
	CHECK(gate.start());
	CHECK(gate.pause());
	auto wipeCalls = 0;
	const auto wipe = [&] {
		++wipeCalls;
		const auto written = account->writeServerReenrollmentTombstone();
		if (written) {
			static_cast<void>(gate.resume());
		}
		return written;
	};

	// Canceling the identity warning and declining the final prompt must not
	// reach the destructive callback, even though the first prompt was seen.
	CHECK(!Main::details::CommitServerReenrollment(
		Main::details::ServerReenrollmentPrompt::IdentityChange,
		false,
		wipe));
	CHECK(!Main::details::CommitServerReenrollment(
		Main::details::ServerReenrollmentPrompt::IdentityChange,
		true,
		wipe));
	CHECK(!Main::details::CommitServerReenrollment(
		Main::details::ServerReenrollmentPrompt::DestructiveConfirmation,
		false,
		wipe));

	CHECK_EQ(wipeCalls, 0);
	CHECK(!account->serverReenrollmentPending());
	CHECK(!gate.networkAllowed());
	const auto restored = ReadEnrollmentConfig(basePath, key);
	CHECK(restored != nullptr);
	if (restored) {
		CHECK(restored->hasCustomServer());
		CHECK(restored->dcOptions().isAuthorized(2));
	}
}

TEST_CASE(InheritedPinTrustAllowsReenrollmentWithoutSessionAuthorization) {
	CHECK(Main::details::CanReenrollServerPin(true, false, true));
	CHECK(Main::details::CanReenrollServerPin(true, true, false));
	CHECK(!Main::details::CanReenrollServerPin(true, false, false));
	CHECK(!Main::details::CanReenrollServerPin(false, false, true));
}

TEST_CASE(InPlaceReenrollmentWithoutInheritedTrustKeepsTheTombstone) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(!config->dcOptions().hasInheritedPinTrust());
	auto account = std::make_unique<Storage::Account>(
		basePath, key, std::move(config), false,
		[] { return QByteArray("old-server-auth-key"); });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeServerReenrollmentTombstone());

	auto done = true;
	auto cleanup = false;
	const auto allowed = Main::details::CanCompleteServerReenrollmentInPlace(
		true, false, false, account->serverReenrollmentPending(),
		[&](bool completed) { done = completed; });
	if (allowed) {
		cleanup = account->completeServerReenrollment();
	}

	CHECK(!allowed);
	CHECK(!done);
	CHECK(!cleanup);
	CHECK(account->serverReenrollmentPending());
	CHECK(QDir().exists(basePath));
}

TEST_CASE(AcceptedServerKeySurvivesRestartUntilItIsCleared) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto fingerprint = MakeEnrollmentServerKey()->fingerprint();
	const auto open = [&](const MTP::AuthKeyPtr &localKey) {
		auto result = std::make_unique<Storage::Account>(
			tdataPath + u"account/"_q, localKey, MakeEnrollmentConfig(), false,
			nullptr, nullptr, nullptr, tdataPath + u"temp/"_q,
			tdataPath + u"database/"_q, quint64(41));
		return result;
	};

	const auto pinB = MakeEndpointRefreshPin("100.124.236.66");
	auto pinC = pinB;
	pinC.serverSelection = "gamma.tailaa4918.ts.net";
	const auto serverB = CustomServerDestination(pinB);
	const auto serverC = CustomServerDestination(pinC);

	auto account = open(key);
	CHECK(AcceptedFingerprint(*account, serverB) == std::optional<uint64>(0));
	CHECK(account->writeServerReenrollmentTombstone({serverB, fingerprint}));
	account.reset();

	// The process stops before the cleanup: the next launch wipes the account.
	auto restarted = open(key);
	CHECK(restarted->readServerReenrollmentPending());
	CHECK(restarted->completeServerReenrollment());
	CHECK(!restarted->serverReenrollmentPending());
	restarted.reset();

	// It stops again before any pin is committed.
	auto again = open(key);
	CHECK(AcceptedFingerprint(*again, serverB)
		  == std::optional<uint64>(fingerprint));

	const auto otherKey = MakeEndpointRefreshAuthKey(7);
	CHECK(!AcceptedFingerprint(*open(otherKey), serverB).has_value());

	// Another server typed into the same slot: B's key is not its pin, and
	// pinning it must not forget what was accepted for B.
	CHECK(AcceptedFingerprint(*again, serverC) == std::optional<uint64>(0));
	CHECK(ClearAccepted(*again, serverC));
	again.reset();
	auto last = open(key);
	CHECK(last->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*last, serverB)
		  == std::optional<uint64>(fingerprint));

	CHECK(ClearAccepted(*last, serverB));
	CHECK(!last->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*last, serverB) == std::optional<uint64>(0));
}

TEST_CASE(AcceptedServerKeyIsKeptForEachServerUntilItIsPinned) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto open = [&] {
		return std::make_unique<Storage::Account>(
			tdataPath + u"account/"_q, key, MakeEnrollmentConfig(), false,
			nullptr, nullptr, nullptr, tdataPath + u"temp/"_q,
			tdataPath + u"database/"_q, quint64(61));
	};
	const auto serverB = std::string("beta.tailaa4918.ts.net|443");
	const auto serverC = std::string("gamma.tailaa4918.ts.net|443");
	const auto keyB = MakeEnrollmentServerKey()->fingerprint();
	const auto keyC = keyB + 1;

	auto account = open();
	CHECK(account->writeServerReenrollmentTombstone({serverB, keyB}));
	CHECK(account->completeServerReenrollment());

	// The process stops before B is pinned. C is then signed in to in the
	// same slot, replaces its key and is pinned.
	account.reset();
	account = open();
	CHECK(account->writeServerReenrollmentTombstone({serverC, keyC}));
	CHECK(account->completeServerReenrollment());
	CHECK(AcceptedFingerprint(*account, serverB)
		  == std::optional<uint64>(keyB));
	CHECK(AcceptedFingerprint(*account, serverC)
		  == std::optional<uint64>(keyC));
	CHECK(ClearAccepted(*account, serverC));

	account.reset();
	account = open();
	CHECK(account->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*account, serverB)
		  == std::optional<uint64>(keyB));
	CHECK(AcceptedFingerprint(*account, serverC) == std::optional<uint64>(0));

	// A later acceptance for the same server replaces the earlier one.
	CHECK(account->writeServerReenrollmentTombstone({serverB, keyC}));
	CHECK(AcceptedFingerprint(*account, serverB)
		  == std::optional<uint64>(keyC));
	CHECK(ClearAccepted(*account, serverB));
	CHECK(!account->hasAcceptedServerKey());
}

TEST_CASE(DelayedAcceptedServerKeyLookupIsCheckedAgainstTheAttempt) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, quint64(67));
	const auto server = std::string("beta.tailaa4918.ts.net|443");
	const auto fingerprint = MakeEnrollmentServerKey()->fingerprint();
	CHECK(account->writeServerReenrollmentTombstone({server, fingerprint}));

	struct Attempt {
		bool active = true;
		uint64 current = 7;
	};
	const auto lookup = [&](Attempt atArrival) {
		auto attempt = Attempt();
		auto task = Fn<void()>();
		auto arrived = false;
		auto continued = std::optional<uint64>();
		account->setAcceptedServerKeyRunnerForTest(
			[&](Fn<void()> value) { task = std::move(value); });
		Intro::details::LookupAcceptedServerKey(
			*account, server,
			[&] {
				arrived = true;
				return Intro::details::CanConfirmServerFingerprint(
					attempt.active, attempt.current, 7);
			},
			[&](std::optional<uint64> recorded) { continued = recorded; });
		// The caller got control back while storage is still busy.
		CHECK(static_cast<bool>(task));
		CHECK(!arrived);
		attempt = atArrival;
		if (task) {
			std::thread(std::move(task)).join();
		}
		WaitForRecordOperation([&] { return arrived; });
		return continued;
	};

	CHECK(lookup({true, 7}) == std::optional<uint64>(fingerprint));
	CHECK(!lookup({true, 8}).has_value());
	CHECK(!lookup({false, 7}).has_value());
}

TEST_CASE(DelayedAcceptedServerKeyCleanupKeepsALaterAcceptance) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, quint64(71));
	const auto server = std::string("beta.tailaa4918.ts.net|443");
	const auto pinned = MakeEnrollmentServerKey()->fingerprint();
	const auto later = pinned + 1;
	CHECK(account->writeServerReenrollmentTombstone({server, pinned}));

	auto task = Fn<void()>();
	auto removed = std::optional<bool>();
	account->setAcceptedServerKeyRunnerForTest(
		[&](Fn<void()> value) { task = std::move(value); });
	account->clearAcceptedServerFingerprintAsync(
		server, pinned, [&](bool result) { removed = result; });
	CHECK(static_cast<bool>(task));
	CHECK(!removed.has_value());
	if (!task) {
		return;
	}
	CHECK(account->writeServerReenrollmentTombstone({server, later}));
	std::thread(std::move(task)).join();
	WaitForRecordOperation([&] { return removed.has_value(); });

	CHECK(removed == std::optional<bool>(true));
	CHECK(account->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*account, server)
		  == std::optional<uint64>(later));
}

// The cleanup found no record, and its result arrives only after a later
// acceptance has been stored.
TEST_CASE(StaleAcceptedServerKeyCleanupResultKeepsALaterAcceptance) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, quint64(73));
	const auto server = std::string("beta.tailaa4918.ts.net|443");
	const auto pinned = MakeEnrollmentServerKey()->fingerprint();
	const auto later = pinned + 1;
	CHECK(account->writeServerReenrollmentTombstone({server, pinned}));

	auto task = Fn<void()>();
	auto removed = std::optional<bool>();
	account->setAcceptedServerKeyRunnerForTest(
		[&](Fn<void()> value) { task = std::move(value); });
	account->clearAcceptedServerFingerprintAsync(
		server, pinned, [&](bool result) { removed = result; });
	CHECK(static_cast<bool>(task));
	if (!task) {
		return;
	}
	std::thread(std::move(task)).join();
	CHECK(!removed.has_value());
	CHECK(account->writeServerReenrollmentTombstone({server, later}));
	WaitForRecordOperation([&] { return removed.has_value(); });

	CHECK(removed == std::optional<bool>(true));
	CHECK(account->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*account, server)
		  == std::optional<uint64>(later));
}

TEST_CASE(ServerDestinationIsTheNormalizedHostAndPort) {
	auto legacy = MakeEndpointRefreshPin("100.124.236.66");
	legacy.serverSelection.clear();
	legacy.hostname = "Alpha.Tailaa4918.ts.net";
	legacy.port = 8443;
	auto typed = legacy;
	typed.hostname.clear();
	typed.serverSelection = "alpha.tailaa4918.ts.net:8443";
	CHECK(CustomServerDestination(legacy) == CustomServerDestination(typed));

	auto otherPort = typed;
	otherPort.serverSelection = "alpha.tailaa4918.ts.net:8444";
	CHECK(CustomServerDestination(otherPort) != CustomServerDestination(typed));
	auto otherHost = typed;
	otherHost.serverSelection = "beta.tailaa4918.ts.net:8443";
	CHECK(CustomServerDestination(otherHost) != CustomServerDestination(typed));
}

#ifdef Q_OS_UNIX
TEST_CASE(FailedAcceptedServerKeyLookupIsNotReadAsAbsent) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = QDir::currentPath() + u"/tdata/"_q;
	const auto dataNameKey = quint64(53);
	// A link to itself makes the lookup fail, unlike a missing file.
	const auto record = QFile::encodeName(
		tdataPath + u"server_accepted_key_"_q
		+ Storage::details::ToFilePart(dataNameKey) + u"s"_q);
	CHECK(QDir().mkpath(tdataPath));
	CHECK_EQ(::symlink(record.constData(), record.constData()), 0);

	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, dataNameKey);
	const auto server
		= CustomServerDestination(MakeEndpointRefreshPin("100.124.236.66"));
	CHECK(account->hasAcceptedServerKey());
	CHECK(!AcceptedFingerprint(*account, server).has_value());
	CHECK(!ClearAccepted(*account, server));
	CHECK(account->hasAcceptedServerKey());
	// Another server's key may be in there: it is not written over.
	CHECK(!account->writeServerReenrollmentTombstone(
		{server, MakeEnrollmentServerKey()->fingerprint()}));
	CHECK(!account->readServerReenrollmentPending());

	CHECK(account->clearAcceptedServerFingerprint());
	CHECK(!account->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*account, server) == std::optional<uint64>(0));
}
#endif // Q_OS_UNIX

TEST_CASE(NewAccountSlotDoesNotWaitForADelayedAcceptedKeyWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = QDir::currentPath() + u"/tdata/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto open = [&](quint64 dataNameKey) {
		return std::make_unique<Storage::Account>(
			tdataPath + u"account%1/"_q.arg(dataNameKey), key,
			MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
			tdataPath + u"temp/"_q, tdataPath + u"database/"_q, dataNameKey);
	};
	const auto server = std::string("beta.tailaa4918.ts.net|443");
	const auto fingerprint = MakeEnrollmentServerKey()->fingerprint();

	// Left by a removed account that used the new slot's data name.
	CHECK(open(79)->writeServerReenrollmentTombstone({server, fingerprint}));
	auto slot = open(79);
	CHECK(slot->hasAcceptedServerKey());
	auto other = open(83);

	QSemaphore entered;
	QSemaphore release;
	std::atomic<bool> timedOut = false;
	auto written = false;
	auto write = std::thread([&] {
		const auto record
			= u"server_accepted_key_"_q + Storage::details::ToFilePart(83);
		auto held = false;
		// The first lookup of the record happens under its lock.
		Core::MacProtectedPath::ScopedPathCheckerForTesting checker(
			[&](Core::MacProtectedPath::Operation, const QString &path,
				const char *) {
				if (!held && path.contains(record)) {
					held = true;
					entered.release();
					timedOut = !release.tryAcquire(1, 5000);
				}
				return true;
			});
		written
			= other->writeServerReenrollmentTombstone({server, fingerprint});
	});
	CHECK(entered.tryAcquire(1, 5000));

	slot->discardStaleServerRecords();
	CHECK(!slot->hasAcceptedServerKey());
	auto recorded = std::optional<std::optional<uint64>>();
	slot->acceptedServerFingerprintAsync(
		server, [&](std::optional<uint64> value) { recorded = value; });
	auto ticked = false;
	QTimer::singleShot(0, QCoreApplication::instance(), [&] { ticked = true; });
	WaitForRecordOperation([&] { return ticked; });
	CHECK(!recorded.has_value());
	CHECK(!timedOut);

	release.release();
	write.join();
	CHECK(written);
	// The lookup was queued behind the removal, so it cannot see the old key.
	WaitForRecordOperation([&] { return recorded.has_value(); });
	CHECK(recorded
		  == std::optional<std::optional<uint64>>(std::optional<uint64>(0)));
	CHECK(!slot->hasAcceptedServerKey());
}

TEST_CASE(NewAccountSlotDropsALeftoverReenrollmentMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = QDir::currentPath() + u"/tdata/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto open = [&](quint64 dataNameKey) {
		return std::make_unique<Storage::Account>(
			tdataPath + u"account%1/"_q.arg(dataNameKey), key,
			MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
			tdataPath + u"temp/"_q, tdataPath + u"database/"_q, dataNameKey);
	};
	const auto discard = [](Storage::Account &slot) {
		slot.discardStaleServerRecords();
		// Record tasks run in order, so the removal is done once this answers.
		auto done = false;
		slot.acceptedServerFingerprintAsync(
			"beta|443", [&](std::optional<uint64>) { done = true; });
		WaitForRecordOperation([&] { return done; });
		CHECK(done);
	};

	const auto watch
		= [](Storage::Account &slot, bool &stuck, rpl::lifetime &lifetime) {
			  slot.staleServerMarkerStuckValue()
				  | rpl::on_next([&](bool value) { stuck = value; }, lifetime);
		  };

	auto slot = open(89);
	auto slotStuck = false;
	auto lifetime = rpl::lifetime();
	watch(*slot, slotStuck, lifetime);
	CHECK(open(89)->writeServerReenrollmentTombstone());
	discard(*slot);
	CHECK(!slot->serverReenrollmentPending());
	CHECK(!slotStuck);
	CHECK(!slot->readServerReenrollmentPending());

	// A marker that cannot be removed keeps the slot pending.
	auto blocked = open(97);
	const auto marker = tdataPath + u"server_reenrollment_"_q
						+ Storage::details::ToFilePart(97);
	CHECK(QDir().mkpath(marker + u"s"_q));
	auto blockedStuck = false;
	watch(*blocked, blockedStuck, lifetime);
	CHECK(!blockedStuck);

	// A copied pin must not resume the account while the removal is queued,
	// nor after it has failed.
	auto removal = Fn<void()>();
	blocked->setAcceptedServerKeyRunnerForTest(
		[&](Fn<void()> task) { removal = std::move(task); });
	blocked->discardStaleServerRecords();
	auto resumed = 0;
	const auto submit = [&](Storage::Account &account) {
		Intro::details::SubmitAfterServerCleanup(account, [&] {
			Intro::details::SubmitSavedServer(
				Intro::details::ServerStepMode::SavedCustomServer, [] {},
				[&] { ++resumed; });
		});
	};
	submit(*blocked);
	CHECK_EQ(resumed, 0);
	CHECK(removal != nullptr);
	if (removal) {
		base::take(removal)();
	}
	WaitForRecordOperation([&] { return blockedStuck; });
	CHECK(blocked->serverReenrollmentPending());
	submit(*blocked);
	CHECK_EQ(resumed, 0);
	// The slot whose records were removed is released.
	submit(*slot);
	CHECK_EQ(resumed, 1);

	// An intro built after the failure still hears about it.
	auto lateStuck = false;
	watch(*blocked, lateStuck, lifetime);
	CHECK(lateStuck);
}

// A forgotten passcode reset makes a new local key, which cannot read a wipe
// marker written under the old one.
TEST_CASE(StartFromScratchDropsAnEarlierReenrollmentMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto dataName = u"reset-reenrollment"_q;
	auto earlier = std::make_unique<Storage::Account>(
		Main::Account::storageBasePathForTest(dataName, 0),
		MakeEnrollmentStorageKey(), MakeEnrollmentConfig(), false,
		[] { return QByteArray(); }, nullptr, nullptr,
		Main::Account::storageTempPathForTest(dataName, 0),
		Main::Account::storageDatabasePathForTest(dataName, 0),
		Storage::FileKey(1));
	CHECK(earlier->writeServerReenrollmentTombstone());
	earlier = nullptr;

	{
		auto domain = Main::Domain(dataName);
		domain.local().startFromScratch();
		CHECK(domain.local().writeAccounts(true));
		Storage::details::Sync();
	}

	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		  == Storage::StartResult::Success);
	CHECK_EQ(int(restarted.accounts().size()), 1);
	if (restarted.accounts().size() == 1) {
		auto &local = restarted.accounts().front().account->local();
		CHECK(!local.serverReenrollmentPending());
		CHECK(!local.serverReenrollmentSlotReserved());
	}
}

TEST_CASE(RedundantSlotPruningReadsTheAcceptedServerKeyFromMemory) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = QDir::currentPath() + u"/tdata/"_q;
	const auto dataNameKey = quint64(59);
	const auto record = tdataPath + u"server_accepted_key_"_q
						+ Storage::details::ToFilePart(dataNameKey);
	const auto key = MakeEnrollmentStorageKey();
	const auto open = [&] {
		return std::make_unique<Storage::Account>(
			tdataPath + u"account/"_q, key, MakeEnrollmentConfig(), false,
			nullptr, nullptr, nullptr, tdataPath + u"temp/"_q,
			tdataPath + u"database/"_q, dataNameKey);
	};

	auto account = open();
	CHECK(!account->hasAcceptedServerKey());
	CHECK(account->writeServerReenrollmentTombstone(
		{CustomServerDestination(MakeEndpointRefreshPin("100.124.236.66")),
		 MakeEnrollmentServerKey()->fingerprint()}));
	CHECK(account->hasAcceptedServerKey());
	account = open();

	auto lookups = 0;
	{
		Core::MacProtectedPath::ScopedPathCheckerForTesting checker(
			[&](Core::MacProtectedPath::Operation, const QString &path,
				const char *) {
				if (path.startsWith(record)) {
					++lookups;
				}
				return true;
			});
		// Removed behind its back: only a lookup could notice.
		for (const auto &suffix : {u"s"_q, u"0"_q, u"1"_q}) {
			QFile::remove(record + suffix);
		}
		CHECK(!Main::details::CanRemoveRedundantAccount(
			false, false, false, false, account->hasAcceptedServerKey()));
	}
	CHECK_EQ(lookups, 0);

	// A removal that fails leaves the key counted as present.
	CHECK(QDir().mkpath(record + u"0"_q));
	CHECK(!account->clearAcceptedServerFingerprint());
	CHECK(account->hasAcceptedServerKey());
	CHECK(QDir(record + u"0"_q).removeRecursively());
	CHECK(account->clearAcceptedServerFingerprint());
	CHECK(!account->hasAcceptedServerKey());
}

TEST_CASE(EarlierKeyRecordsThatCannotBeRemovedKeepTheSlotBlocked) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = QDir::currentPath() + u"/tdata/"_q;
	const auto dataNameKey = quint64(61);
	const auto record = tdataPath + u"server_accepted_key_"_q
						+ Storage::details::ToFilePart(dataNameKey) + u"0"_q;
	const auto marker = tdataPath + u"server_reenrollment_"_q
						+ Storage::details::ToFilePart(dataNameKey) + u"0"_q;
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, dataNameKey);
	// Directories in place of record files cannot be removed.
	CHECK(QDir().mkpath(record));
	CHECK(QDir().mkpath(marker));
	CHECK(!account->hasAcceptedServerKey());
	CHECK(!account->serverReenrollmentPending());

	account->clearServerRecordsOfEarlierKey();

	CHECK(account->hasAcceptedServerKey());
	CHECK(account->serverReenrollmentPending());
	CHECK(QDir(record).exists());
	CHECK(QDir(marker).exists());
}

TEST_CASE(UnwritableAcceptedServerKeyStopsTheReenrollmentMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto dataNameKey = quint64(43);
	// Directories in place of both record file names make storing the key fail.
	const auto record = tdataPath + u"server_accepted_key_"_q
						+ Storage::details::ToFilePart(dataNameKey);
	CHECK(QDir().mkpath(record + u"s"_q));
	CHECK(QDir().mkpath(record + u"0"_q));
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q, dataNameKey);

	CHECK(!account->writeServerReenrollmentTombstone(
		{"alpha|443", MakeEnrollmentServerKey()->fingerprint()}));
	CHECK(!account->readServerReenrollmentPending());
}

// An earlier marker must not stand in for the key the user accepts now: the
// wipe may go ahead only once that fingerprint is stored.
TEST_CASE(EarlierReenrollmentMarkerDoesNotCoverAnUnstoredAcceptedKey) {
	auto directory = QTemporaryDir();
	const auto previous = QDir::currentPath();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restore = gsl::finally([&] { QDir::setCurrent(previous); });
	const auto dataName = u"reenrollment-unstored-accepted-key"_q;
	auto domain = Main::Domain(dataName);
	auto owner = Main::Account(&domain, dataName, 0);
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto dataNameKey = quint64(47);
	auto account = std::make_unique<Storage::Account>(
		tdataPath + u"account/"_q, MakeEnrollmentStorageKey(),
		MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tdataPath + u"temp/"_q, tdataPath + u"database/"_q,
		Storage::FileKey(dataNameKey), false, &owner);
	const auto write = [&](uint64 acceptedFingerprint) {
		account->setServerReenrollmentTombstoneWriteRunnerForTest(
			[](Fn<void()> task) {
				auto worker = std::thread(
					[task = std::move(task)]() mutable { task(); });
				worker.join();
			});
		auto result = std::optional<bool>();
		auto loop = QEventLoop();
		Main::details::WriteServerReenrollmentMarker(
			account.get(), {"alpha|443", acceptedFingerprint}, [&](bool ready) {
				result = ready;
				loop.quit();
			});
		if (!result) {
			QTimer::singleShot(5000, &loop, &QEventLoop::quit);
			loop.exec();
		}
		return result;
	};
	const auto fingerprint = MakeEnrollmentServerKey()->fingerprint();
	CHECK(account->writeServerReenrollmentTombstone());

	// With no key accepted the earlier marker is enough.
	account->failServerReenrollmentTombstoneWriteForTest();
	CHECK(write(0) == std::optional<bool>(true));

	// Directories in place of both record file names make storing the key fail.
	const auto record = tdataPath + u"server_accepted_key_"_q
						+ Storage::details::ToFilePart(dataNameKey);
	CHECK(QDir().mkpath(record + u"s"_q));
	CHECK(QDir().mkpath(record + u"0"_q));
	CHECK(write(fingerprint) == std::optional<bool>(false));

	CHECK(QDir(record + u"s"_q).removeRecursively());
	CHECK(QDir(record + u"0"_q).removeRecursively());
	CHECK(write(fingerprint) == std::optional<bool>(true));
	CHECK(account->hasAcceptedServerKey());
	CHECK(AcceptedFingerprint(*account, "alpha|443")
		  == std::optional<uint64>(fingerprint));
}

// Confirming a copied pin's identity change runs the account-local operations
// the confirm box runs: the destructive gate, the durable tombstone and the
// in-place completion. The presented key is then enrolled on the new account
// only. Nothing is signed in under it yet, so a second key change has to reach
// the same confirmation. Both accounts are read back from disk, so the source
// account's pin, authorization and trust must survive the replacements.
TEST_CASE(ConfirmedCopiedPinReplacementStoresOnlyTheNewAccountPin) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto sourcePath = tdataPath + u"source/"_q;
	const auto linkedPath = tdataPath + u"linked/"_q;
	const auto sourceTempPath = tdataPath + u"temp_source/"_q;
	const auto linkedTempPath = tdataPath + u"temp_linked/"_q;
	const auto sourceDatabasePath = tdataPath + u"user_source/"_q;
	const auto linkedDatabasePath = tdataPath + u"user_linked/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto sourcePin = MakeEndpointRefreshPin("100.124.236.66");
	auto replacementPin = sourcePin;
	replacementPin.key = std::make_shared<details::RSAPublicKey>(
		bytes::make_span(kDifferentEnrollmentServerKey,
						 sizeof(kDifferentEnrollmentServerKey) - 1));

	auto sourceConfig
		= std::make_shared<MTP::Config>(MTP::Environment::Production);
	CHECK(sourceConfig->dcOptions().setCustomServer(sourcePin));
	CHECK(sourceConfig->dcOptions().markAuthorized(2));
	auto source = std::make_unique<Storage::Account>(
		sourcePath, key, std::move(sourceConfig), false,
		[] { return QByteArray("source-server-auth-key"); }, nullptr, nullptr,
		sourceTempPath, sourceDatabasePath, quint64(1));
	CHECK(source->writeMtpConfig(true));
	CHECK(source->writeMtpData(true));

	auto linkedConfig
		= std::make_shared<MTP::Config>(MTP::Environment::Production);
	linkedConfig->dcOptions().constructUnenrolled();
	CHECK(linkedConfig->dcOptions().setCustomServerFromExistingAccount(
		sourcePin));
	CHECK(linkedConfig->dcOptions().hasInheritedPinTrust());
	auto linked = std::make_unique<Storage::Account>(
		linkedPath, key, std::move(linkedConfig), false,
		[] { return QByteArray("linked-server-auth-key"); }, nullptr, nullptr,
		linkedTempPath, linkedDatabasePath, quint64(2));
	CHECK(linked->writeMtpConfig(true));

	const auto destination = CustomServerDestination(sourcePin);
	const auto confirmAndCommit = [&](const MTP::CustomServer &pin) {
		const auto fingerprint = pin.key->fingerprint();
		const auto stored = ReadEnrollmentConfig(linkedPath, key);
		CHECK(stored != nullptr);
		if (!stored) {
			return;
		}
		const auto trusted = stored->dcOptions().hasInheritedPinTrust();
		CHECK(MTP::ShouldShowPinnedServerIdentityChange(
			{2, MTP::PinnedServerFailure::KeyMismatch}, true, false, trusted));
		CHECK(Main::details::CanReenrollServerPin(true, false, trusted));
		CHECK(Main::details::CommitServerReenrollment(
			Main::details::ServerReenrollmentPrompt::DestructiveConfirmation,
			true, [&] {
				return linked->writeServerReenrollmentTombstone(
					{destination, fingerprint});
			}));
		CHECK(linked->serverReenrollmentPending());
		CHECK(linked->completeServerReenrollment());
		CHECK(!linked->serverReenrollmentPending());
		linked.reset();

		auto config
			= std::make_shared<MTP::Config>(MTP::Environment::Production);
		config->dcOptions().constructUnenrolled();
		const auto options = &config->dcOptions();
		linked = std::make_unique<Storage::Account>(
			linkedPath, key, std::move(config), false,
			[] { return QByteArray("linked-server-auth-key"); }, nullptr,
			nullptr, linkedTempPath, linkedDatabasePath, quint64(2));
		const auto recorded = AcceptedFingerprint(*linked, destination);
		CHECK(recorded == std::optional<uint64>(fingerprint));
		CHECK(Intro::details::CommitSelectedServer(*options, pin, nullptr,
												   recorded));
		CHECK(linked->writeMtpConfig(true));
	};
	confirmAndCommit(replacementPin);
	confirmAndCommit(sourcePin);
	confirmAndCommit(replacementPin);

	const auto storedSource = ReadEnrollmentConfig(sourcePath, key);
	const auto storedLinked = ReadEnrollmentConfig(linkedPath, key);
	CHECK(storedSource != nullptr);
	CHECK(storedLinked != nullptr);
	if (storedSource) {
		CHECK(MTP::SameCustomServerPin(storedSource->dcOptions().customServer(),
									   sourcePin));
		CHECK(storedSource->dcOptions().isAuthorized(2));
		CHECK(!storedSource->dcOptions().hasInheritedPinTrust());
	}
	if (storedLinked) {
		CHECK(MTP::SameCustomServerPin(storedLinked->dcOptions().customServer(),
									   replacementPin));
		const auto storedKey = storedLinked->dcOptions().customServer().key;
		CHECK(storedKey != nullptr);
		if (storedKey) {
			CHECK(storedKey->fingerprint()
				  == replacementPin.key->fingerprint());
		}
		CHECK(storedLinked->dcOptions().hasInheritedPinTrust());
	}
}

// A key confirmed on the server step is as unproven as a recorded one. A server
// enrolled on first use keeps the plain mismatch error.
TEST_CASE(OnlyAConfirmedServerKeyCommitKeepsMismatchesConfirmable) {
	const auto pin = MakeEndpointRefreshPin("100.124.236.66");

	auto firstUse = MTP::DcOptions(MTP::Environment::Production);
	firstUse.constructUnenrolled();
	CHECK(Intro::details::CommitSelectedServer(firstUse, pin, nullptr,
											   uint64(0)));
	CHECK(!firstUse.hasInheritedPinTrust());

	auto confirmed = MTP::DcOptions(MTP::Environment::Production);
	confirmed.constructUnenrolled();
	CHECK(Intro::details::CommitSelectedServer(confirmed, pin, pin.key.get(),
											   uint64(0)));
	CHECK(confirmed.hasInheritedPinTrust());
}

TEST_CASE(AccountReuseRequiresMatchingEnvironmentUserAndServerPin) {
	const auto pin = MakeEndpointRefreshPin("100.124.236.66");
	auto changedPin = pin;
	changedPin.key = std::make_shared<details::RSAPublicKey>(
		bytes::make_span(kDifferentEnrollmentServerKey,
						 sizeof(kDifferentEnrollmentServerKey) - 1));
	const auto pinIdentity = MTP::CustomServerIdentity(pin);
	const auto changedPinIdentity = MTP::CustomServerIdentity(changedPin);
	CHECK(pinIdentity != changedPinIdentity);

	const auto same = Main::details::CanReuseExistingAccount(
		MTP::Environment::Production, uint64(42), pinIdentity,
		MTP::Environment::Production, uint64(42), pinIdentity);
	CHECK(same);
	CHECK(!Main::details::CanReuseExistingAccount(
		MTP::Environment::Production, uint64(42), pinIdentity,
		MTP::Environment::Test, uint64(42), pinIdentity));
	CHECK(!Main::details::CanReuseExistingAccount(
		MTP::Environment::Production, uint64(42), pinIdentity,
		MTP::Environment::Production, uint64(43), pinIdentity));
	CHECK(!Main::details::CanReuseExistingAccount(
		MTP::Environment::Production, uint64(42), pinIdentity,
		MTP::Environment::Production, uint64(42), changedPinIdentity));
	auto mineKeyless = MTP::CustomServer();
	mineKeyless.serverSelection = "first.example";
	auto theirsKeyless = MTP::CustomServer();
	theirsKeyless.serverSelection = "second.example";
	const auto mineKeylessIdentity = MTP::CustomServerIdentity(mineKeyless);
	const auto theirsKeylessIdentity = MTP::CustomServerIdentity(theirsKeyless);
	CHECK(mineKeylessIdentity.empty());
	CHECK(theirsKeylessIdentity.empty());
	CHECK(!Main::details::CanReuseExistingAccount(
		MTP::Environment::Production, uint64(42), mineKeylessIdentity,
		MTP::Environment::Production, uint64(42), theirsKeylessIdentity));
}

TEST_CASE(LinkedServerPinSelectionRequiresMatchingHostAndValidKey) {
	const auto selection = u"teagram.tailaa4918.ts.net"_q;
	auto matching = MakeEndpointRefreshPin("100.124.236.66");
	auto other = MakeEndpointRefreshPin("100.112.103.90");
	other.serverSelection = "other.teagram.tailaa4918.ts.net";
	auto invalid = matching;
	invalid.key.reset();
	const auto candidates = std::vector<MTP::CustomServer>{
		invalid,
		other,
		matching,
	};
	const auto matches
		= [](const QString &requested, const MTP::CustomServer &candidate) {
			  return MTP::CustomServerMatchesSelection(requested, candidate);
		  };
	const auto selected
		= Main::details::SelectLinkedServerPin(selection, candidates, matches);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(MTP::SameCustomServerPin(*selected, matching));
	}
	CHECK(!Main::details::SelectLinkedServerPin(
		selection, std::vector<MTP::CustomServer>{other}, matches));
	CHECK(!Main::details::SelectLinkedServerPin(
		selection, std::vector<MTP::CustomServer>{invalid}, matches));
}

TEST_CASE(ServerReenrollmentWipeRemovesFutureStores) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto dataName = u"reenrollment"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto basePath = tdataPath + u"account/"_q;
	const auto tempPath = tdataPath + u"temp_"_q + dataName + u"/"_q;
	const auto databasePath = tdataPath + u"user_"_q + dataName + u"/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto serialized = QByteArray("old-server-auth-key");
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto account = std::make_unique<Storage::Account>(
		basePath,
		key,
		std::move(config),
		false,
		[serialized] { return serialized; },
		nullptr,
		nullptr,
		tempPath,
		databasePath);
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));

	CHECK(QDir().mkpath(basePath + u"future/nested"_q));
	CHECK(QDir().mkpath(databasePath + u"future"_q));
	CHECK(QDir().mkpath(tempPath + u"future"_q));
	QFile futureStore(basePath + u"future/nested/messages"_q);
	CHECK(futureStore.open(QIODevice::WriteOnly));
	futureStore.write("server-scoped");
	futureStore.close();

	CHECK(account->writeServerReenrollmentTombstone());
	CHECK(account->serverReenrollmentPending());
	CHECK(account->completeServerReenrollment());
	CHECK(!account->serverReenrollmentPending());
	CHECK(ReadEnrollmentConfig(basePath, key) == nullptr);
	CHECK(!QFile::exists(basePath + u"future/nested/messages"_q));
	CHECK(!QDir(databasePath).exists());
	CHECK(!QDir(tempPath).exists());

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; },
		nullptr,
		tempPath,
		databasePath);
	restarted->readMtpDataForTest();
	CHECK(restored.isEmpty());
}

TEST_CASE(ServerReenrollmentMarkerStatDenialKeepsPending) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}

	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto dataName = u"reenrollment-marker-stat-denial"_q;
	auto owner = Main::Domain(dataName);
	auto account = std::make_unique<Main::Account>(&owner, dataName, 0);
	const auto markerPrefix
		= QDir::currentPath() + u"/tdata/server_reenrollment_"_q;
	auto deniedChecks = 0;
	{
		Core::MacProtectedPath::ScopedPathCheckerForTesting checker(
			[&](Core::MacProtectedPath::Operation operation,
				const QString &path, const char *) {
				if (operation == Core::MacProtectedPath::Operation::Stat
					&& path.startsWith(markerPrefix)) {
					++deniedChecks;
					return false;
				}
				return true;
			});
		CHECK(account->local().readServerReenrollmentPending());
	}
	CHECK_EQ(deniedChecks, 1);
	CHECK(account->local().serverReenrollmentPending());
}

TEST_CASE(AsyncServerReenrollmentSuccessFailureAndRetryCompleteOnce) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto dataName = u"async-reenrollment"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto basePath = tdataPath + u"account/"_q;
	const auto tempPath = tdataPath + u"temp/"_q;
	const auto databasePath = tdataPath + u"database/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto domain = std::make_unique<Main::Domain>(dataName);
	auto owner = std::make_unique<Main::Account>(domain.get(), dataName, 0);
	auto account = std::make_unique<Storage::Account>(
		basePath, key, MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tempPath, databasePath, quint64(31), false, owner.get());
	CHECK(account->writeServerReenrollmentTombstone());
	CHECK(account->serverReenrollmentPending());

	auto totalCalls = 0;
	const auto complete = [&](bool expected) {
		auto loop = QEventLoop();
		auto timedOut = false;
		auto calls = 0;
		auto result = !expected;
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
			timedOut = true;
			loop.quit();
		});
		account->completeServerReenrollmentAsync([&](bool completed) {
			++calls;
			++totalCalls;
			result = completed;
			loop.quit();
		});
		timeout.start(5000);
		loop.exec();
		CHECK(!timedOut);
		CHECK_EQ(calls, 1);
		CHECK_EQ(result, expected);
	};

	complete(true);
	CHECK_EQ(totalCalls, 1);
	CHECK(!account->serverReenrollmentCleanupInProgress());
	CHECK(!account->readServerReenrollmentPending());

	CHECK(account->writeServerReenrollmentTombstone());
	account->failServerReenrollmentCleanupForRegressionTest();
	complete(false);
	CHECK_EQ(totalCalls, 2);
	CHECK(!account->serverReenrollmentCleanupInProgress());
	CHECK(account->readServerReenrollmentPending());

	complete(true);
	CHECK_EQ(totalCalls, 3);
	CHECK(!account->serverReenrollmentCleanupInProgress());
	CHECK(!account->readServerReenrollmentPending());
}

TEST_CASE(AsyncReenrollmentDropsRepliesAfterStorageDestruction) {
	auto directory = QTemporaryDir();
	const auto previous = QDir::currentPath();
	if (!directory.isValid() || !QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restore = gsl::finally([&] { QDir::setCurrent(previous); });
	const auto dataName = u"async-reenrollment-lifetime"_q;
	auto domain = Main::Domain(dataName);
	auto owner = Main::Account(&domain, dataName, 0);
	const auto key = MakeEnrollmentStorageKey();
	const auto open = [&] {
		return std::make_unique<Storage::Account>(
			directory.path() + u"/tdata/account/"_q, key,
			MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr, QString(),
			QString(), Storage::FileKey(31), false, &owner);
	};
	const auto run = [](Fn<void()> task) {
		auto worker
			= std::thread([task = std::move(task)]() mutable { task(); });
		worker.join();
	};
	{
		const auto account = open();
		account->setServerReenrollmentTombstoneWriteRunnerForTest(run);
		account->writeServerReenrollmentTombstoneAsync(
			{}, [](bool) { CHECK(false); });
	}
	{
		const auto account = open();
		CHECK(account->serverReenrollmentPending());
		account->setServerReenrollmentCleanupRunnerForTest(run);
		account->completeServerReenrollmentAsync([](bool) { CHECK(false); });
	}
	CHECK(!open()->serverReenrollmentPending());

	// Drain both replies with their owner alive but their storage gone.
	auto loop = QEventLoop();
	auto drained = false;
	crl::on_main(&loop, [&] {
		drained = true;
		loop.quit();
	});
	QTimer::singleShot(5000, &loop, &QEventLoop::quit);
	loop.exec();
	CHECK(drained);
}

TEST_CASE(AsyncServerReenrollmentRejectsOutOfTreeWebviewPath) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}

	const auto previousWorkingDir = QDir::currentPath();
	if (!QDir::setCurrent(directory.path())) {
		CHECK(false);
		return;
	}
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto dataName = u"async-reenrollment-outside-webview"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto basePath = tdataPath + u"account/"_q;
	const auto tempPath = tdataPath + u"temp/"_q;
	const auto databasePath = tdataPath + u"database/"_q;
	const auto dataNameKey = Storage::FileKey(31);
	const auto key = MakeEnrollmentStorageKey();
	auto domain = std::make_unique<Main::Domain>(dataName);
	auto owner = std::make_unique<Main::Account>(domain.get(), dataName, 0);
	auto account = std::make_unique<Storage::Account>(
		basePath, key, MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tempPath, databasePath, dataNameKey, false, owner.get());
	const auto outsideWebview = directory.path() + u"/outside-webview"_q;
	CHECK(QDir().mkpath(outsideWebview));
	auto sentinel = QFile(outsideWebview + u"/keep"_q);
	CHECK(sentinel.open(QIODevice::WriteOnly));
	sentinel.write("server data");
	sentinel.close();

	CHECK(WriteReenrollmentTombstoneForTest(dataNameKey, tdataPath, key,
											outsideWebview, QString()));
	CHECK(account->readServerReenrollmentPending());

	auto cleanup = Fn<void()>();
	account->setServerReenrollmentCleanupRunnerForTest(
		[&](Fn<void()> task) { cleanup = std::move(task); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto done = false;
	auto completed = true;
	account->completeServerReenrollmentAsync([&](bool result) {
		done = true;
		completed = result;
		loop.quit();
	});
	CHECK(static_cast<bool>(cleanup));
	if (!cleanup) {
		return;
	}
	cleanup();
	if (!done) {
		timeout.start(5000);
		loop.exec();
	}
	CHECK(done);
	CHECK(!completed);
	CHECK(QFile::exists(sentinel.fileName()));
	CHECK(account->serverReenrollmentPending());
	CHECK(
		!account->completeServerReenrollmentFilesForTest([] { return false; }));
	CHECK(QFile::exists(sentinel.fileName()));
}

TEST_CASE(AsyncServerReenrollmentReadsTombstoneOnWorker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto dataName = u"async-reenrollment-worker-read"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto basePath = tdataPath + u"account/"_q;
	const auto tempPath = tdataPath + u"temp/"_q;
	const auto databasePath = tdataPath + u"database/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto domain = std::make_unique<Main::Domain>(dataName);
	auto owner = std::make_unique<Main::Account>(domain.get(), dataName, 0);
	auto account = std::make_unique<Storage::Account>(
		basePath, key, MakeEnrollmentConfig(), false, nullptr, nullptr, nullptr,
		tempPath, databasePath, quint64(31), false, owner.get());
	CHECK(account->writeServerReenrollmentTombstone());

	auto delayedWorker = Fn<void()>();
	account->setServerReenrollmentCleanupRunnerForTest(
		[&](Fn<void()> task) { delayedWorker = std::move(task); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto done = false;
	auto completed = true;
	account->completeServerReenrollmentAsync([&](bool result) {
		done = true;
		completed = result;
		loop.quit();
	});
	CHECK(static_cast<bool>(delayedWorker));
	if (!delayedWorker) {
		return;
	}
	const auto markerDirectory = QDir(tdataPath);
	const auto markers
		= markerDirectory.entryList({u"server_reenrollment_*"_q},
									QDir::Files | QDir::Hidden | QDir::System);
	CHECK(!markers.isEmpty());
	for (const auto &name : markers) {
		QFile::remove(markerDirectory.filePath(name));
	}
	auto worker
		= std::thread([task = std::move(delayedWorker)]() mutable { task(); });
	worker.join();
	if (!done) {
		timeout.start(5000);
		loop.exec();
	}
	CHECK(done);
	CHECK(!completed);
	CHECK(!account->serverReenrollmentCleanupInProgress());
}

TEST_CASE(StorageWriteOperationGateRejectsAndWaitsForStop) {
	auto gate = Storage::details::WriteOperationGate();
	auto lease = gate.begin();
	CHECK(lease != nullptr);
	auto started = QSemaphore();
	auto finished = QSemaphore();
	auto stopCalls = std::atomic_int(0);
	auto stopping = std::thread([&] {
		started.release();
		gate.stop([&] { stopCalls.fetch_add(1); });
		finished.release();
	});
	const auto threadStarted = started.tryAcquire(1, 1'000);
	auto rejectedDuringStop = false;
	const auto deadline
		= std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!rejectedDuringStop && std::chrono::steady_clock::now() < deadline) {
		auto probe = gate.begin();
		if (!probe) {
			rejectedDuringStop = true;
		} else {
			probe.reset();
			std::this_thread::yield();
		}
	}
	const auto waitedForLease
		= !finished.tryAcquire(1, 0) && (stopCalls.load() == 0);
	lease.reset();
	const auto finishedAfterRelease = finished.tryAcquire(1, 5'000);
	stopping.join();
	CHECK(threadStarted);
	CHECK(rejectedDuringStop);
	CHECK(waitedForLease);
	CHECK(finishedAfterRelease);
	CHECK_EQ(stopCalls.load(), 1);
}

TEST_CASE(StorageWriteOperationGateStopsWriterOnlyOnce) {
	auto gate = Storage::details::WriteOperationGate();
	auto stopCalls = 0;
	gate.stop([&] { ++stopCalls; });
	CHECK(gate.begin() == nullptr);
	gate.stop([&] { ++stopCalls; });
	CHECK_EQ(stopCalls, 1);
}

TEST_CASE(StorageMapWriteCoalescingUsesFullDestination) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::PauseWritesForTest(true);
	const auto resumeWrites
		= gsl::finally([] { Storage::details::PauseWritesForTest(false); });

	const auto signedInPath = QDir(directory.path()).filePath(u"signed-in/"_q);
	const auto reenrollmentPath
		= QDir(directory.path()).filePath(u"reenrollment/"_q);
	auto queued
		= Storage::details::FileWriteDescriptor(u"map"_q, signedInPath, false);
	queued.writeData(QByteArray("signed-in-account-map"));
	CHECK(queued.finish());

	auto synchronous = Storage::details::FileWriteDescriptor(
		u"map"_q, reenrollmentPath, true);
	synchronous.writeData(QByteArray("reenrollment-account-map"));
	CHECK(synchronous.finish());
	Storage::details::PauseWritesForTest(false);
	Storage::details::Sync();

	auto signedIn = Storage::details::FileReadDescriptor();
	CHECK(Storage::details::ReadFile(signedIn, u"map"_q, signedInPath));
	QByteArray signedInMap;
	signedIn.stream >> signedInMap;
	CHECK(Storage::details::CheckStreamStatus(signedIn.stream));
	CHECK_EQ(signedInMap, QByteArray("signed-in-account-map"));

	auto reenrollment = Storage::details::FileReadDescriptor();
	CHECK(Storage::details::ReadFile(reenrollment, u"map"_q, reenrollmentPath));
	QByteArray reenrollmentMap;
	reenrollment.stream >> reenrollmentMap;
	CHECK(Storage::details::CheckStreamStatus(reenrollment.stream));
	CHECK_EQ(reenrollmentMap, QByteArray("reenrollment-account-map"));
}

TEST_CASE(ServerReenrollmentWipePreservesOtherAccountsLegacyStore) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto accountAPath = tdataPath + u"account_a/"_q;
	const auto tempAPath = tdataPath + u"temp_account_a/"_q;
	const auto databaseAPath = tdataPath + u"user_account_a/"_q;
	const auto accountBPath = tdataPath + u"account_b/"_q;
	const auto tempBPath = tdataPath + u"temp_account_b/"_q;
	const auto databaseBPath = tdataPath + u"user_account_b/"_q;
	const auto legacyStorePath = tdataPath
		+ u"tdld/account_b/future/messages"_q;
	CHECK(QDir().mkpath(tdataPath + u"tdld/account_b/future"_q));
	QFile legacyStore(legacyStorePath);
	CHECK(legacyStore.open(QIODevice::WriteOnly));
	legacyStore.write("account-b-server-scoped");
	legacyStore.close();

	const auto key = MakeEnrollmentStorageKey();
	auto accountB = MakeEnrollmentStorageAccount(
		accountBPath,
		key,
		nullptr,
		nullptr,
		nullptr,
		tempBPath,
		databaseBPath);
	CHECK(accountB != nullptr);
	CHECK(QDir().mkpath(databaseBPath + u"future"_q));

	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto accountA = std::make_unique<Storage::Account>(
		accountAPath,
		key,
		std::move(config),
		false,
		[] { return QByteArray("account-a-server-auth-key"); },
		nullptr,
		nullptr,
		tempAPath,
		databaseAPath);
	CHECK(accountA->writeMtpConfig(true));
	CHECK(accountA->writeMtpData(true));
	CHECK(accountA->writeServerReenrollmentTombstone());
	CHECK(accountA->completeServerReenrollment());

	CHECK(QFile::exists(legacyStorePath));
	QFile preservedLegacyStore(legacyStorePath);
	CHECK(preservedLegacyStore.open(QIODevice::ReadOnly));
	CHECK_EQ(
		preservedLegacyStore.readAll(),
		QByteArray("account-b-server-scoped"));
	CHECK(QDir(databaseBPath).exists());
}

TEST_CASE(ServerReenrollmentStartupEntersEnrollment) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"/account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	{
		auto account = std::make_unique<Storage::Account>(
			basePath,
			key,
			std::move(config),
			false,
			[] { return QByteArray("old-server-auth-key"); });
		CHECK(account->writeMtpConfig(true));
		CHECK(account->writeMtpData(true));
		CHECK(account->writeServerReenrollmentTombstone());
		CHECK(account->serverReenrollmentPending());
	}

	auto restarted = MakeEnrollmentStorageAccount(basePath, nullptr);
	const auto enrollment = restarted->startServerReenrollmentForTest(key);
	CHECK(enrollment != nullptr);
	if (enrollment) {
		CHECK(enrollment->dcOptions().unenrolled());
		CHECK(!enrollment->hasCustomServer());
		CHECK(!enrollment->dcOptions().isAuthorized(2));
	}
}

TEST_CASE(ServerReenrollmentPendingStateIsCachedAfterLoad) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.path() + u"/account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	{
		auto account = MakeEnrollmentStorageAccount(basePath, key);
		CHECK(!account->serverReenrollmentPending());
		CHECK(account->writeServerReenrollmentTombstone());
		CHECK(account->serverReenrollmentPending());
	}

	auto restarted = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(restarted->serverReenrollmentPending());
	const auto markerFiles
		= QDir(directory.path() + u"/tdata"_q)
			  .entryList({u"server_reenrollment_*"_q}, QDir::Files);
	CHECK(!markerFiles.isEmpty());
	for (const auto &name : markerFiles) {
		CHECK(QFile::remove(directory.path() + u"/tdata/"_q + name));
	}
	CHECK(restarted->serverReenrollmentPending());
	CHECK(!restarted->readServerReenrollmentPending());
	CHECK(!restarted->serverReenrollmentPending());
}

TEST_CASE(ServerReenrollmentFailedWriteCachesLeftoverMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	auto account = MakeEnrollmentStorageAccount(
		directory.path() + u"/account/"_q, MakeEnrollmentStorageKey());
	account->failServerReenrollmentTombstoneWriteForTest();
	CHECK(!account->writeServerReenrollmentTombstone());
	CHECK(account->serverReenrollmentPending());
	CHECK(account->completeServerReenrollment());
	CHECK(!account->serverReenrollmentPending());
}

TEST_CASE(ServerReenrollmentFailedFileStepKeepsMarkerAndSlotReserved) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto key = MakeEnrollmentStorageKey();
	auto account
		= MakeEnrollmentStorageAccount(directory.path() + u"/account/"_q, key);
	CHECK(account->writeServerReenrollmentTombstone());
	CHECK(account->serverReenrollmentPending());
	CHECK(
		!account->completeServerReenrollmentFilesForTest([] { return true; }));
	CHECK(account->readServerReenrollmentPending());
	CHECK(account->serverReenrollmentPending());
	CHECK(!Main::details::CanReuseSessionlessAccount(
		false, true, account->serverReenrollmentSlotReserved(), false));
}

TEST_CASE(LinkedServerAccountLimitRejectsAtMaximum) {
	auto accounts = std::vector<int>(Main::Domain::kMaxAccounts);
	const auto before = accounts.size();
	const auto allowed = Main::details::CanAddLinkedServerAccount(
		accounts.size(), Main::Domain::kMaxAccounts);
	if (allowed) {
		accounts.push_back(1);
	}
	CHECK(!allowed);
	CHECK(accounts.size() == before);
}

TEST_CASE(LinkedServerConfigInheritsOnlyTheMatchingPin) {
	const auto pin = MakeEndpointRefreshPin("100.124.236.66");
	const auto candidates = std::vector<MTP::CustomServer>{pin};
	const auto selected = Main::details::SelectLinkedServerPin(
		QString::fromStdString(pin.serverSelection), candidates,
		[](const QString &selection, const MTP::CustomServer &candidate) {
			return MTP::CustomServerMatchesSelection(selection, candidate);
		});
	CHECK(selected.has_value());
	if (!selected) {
		return;
	}
	auto linked = MTP::Config(MTP::Environment::Production);
	const auto linkedMainDcId = Main::details::ConfigureLinkedServerOptions(
		linked, selected, MTP::Instance::Fields::kNotSetMainDc);
	CHECK(linkedMainDcId.has_value());
	if (!linkedMainDcId) {
		return;
	}
	CHECK_EQ(*linkedMainDcId, pin.dcId);
	CHECK(MTP::SameCustomServerPin(linked.dcOptions().customServer(), pin));
	CHECK(!linked.dcOptions().unenrolled());
	CHECK(linked.dcOptions().hasInheritedPinTrust());
	CHECK(!linked.dcOptions().isAuthorized(pin.dcId));

	auto invalid = MTP::Config(MTP::Environment::Production);
	const auto failedMainDcId = Main::details::ConfigureLinkedServerOptions(
		invalid, std::optional<MTP::CustomServer>(MTP::CustomServer()),
		MTP::Instance::Fields::kNotSetMainDc);
	CHECK(!failedMainDcId.has_value());

	auto unpinned = MTP::Config(MTP::Environment::Production);
	const auto unpinnedMainDcId = Main::details::ConfigureLinkedServerOptions(
		unpinned, std::optional<MTP::CustomServer>(),
		MTP::Instance::Fields::kNotSetMainDc);
	CHECK(unpinnedMainDcId.has_value());
	if (unpinnedMainDcId) {
		CHECK_EQ(*unpinnedMainDcId, MTP::Instance::Fields::kNotSetMainDc);
	}
	CHECK(unpinned.dcOptions().unenrolled());
	CHECK(!unpinned.dcOptions().hasCustomServer());
}

TEST_CASE(ServerReenrollmentMultiAccountStartupRestoresEncryptedAccountList) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto dataName = u"reenrollment"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto activeDatabasePath = Main::Account::storageDatabasePathForTest(
		dataName,
		0);
	const auto pendingBasePath = Main::Account::storageBasePathForTest(
		dataName,
		1);
	const auto pendingTempPath = Main::Account::storageTempPathForTest(
		dataName,
		1);
	const auto pendingDatabasePath
		= Main::Account::storageDatabasePathForTest(dataName, 1);
	const auto key = MakeEnrollmentStorageKey();

	CHECK(QDir().mkpath(activeDatabasePath + u"future"_q));

	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto pending = std::make_unique<Storage::Account>(
		pendingBasePath,
		key,
		std::move(config),
		false,
		[] { return QByteArray("pending-server-auth-key"); },
		nullptr,
		nullptr,
		pendingTempPath,
		pendingDatabasePath,
		Storage::FileKey(2));
	CHECK(pending->writeMtpConfig(true));
	CHECK(pending->writeMtpData(true));
	CHECK(pending->writeServerReenrollmentTombstone());
	CHECK(pending->serverReenrollmentPending());
	pending->setServerReenrollmentInterruptionForTest(1);
	CHECK(!pending->completeServerReenrollment());
	CHECK(pending->serverReenrollmentPending());

	const auto indices = std::vector<int>{ 0, 1 };
	CHECK(WriteEnrollmentAccountList(
		dataName,
		tdataPath,
		key,
		indices,
		0));

	auto restarted = Main::Domain(dataName);
	CHECK(restarted.local().start(QByteArray())
		== Storage::StartResult::Success);
	const auto &restored = restarted.accounts();
	CHECK_EQ(int(restored.size()), 2);
	auto restoredIndices = base::flat_set<int>();
	for (const auto &[index, account] : restored) {
		CHECK(account != nullptr);
		restoredIndices.emplace(index);
		if (index == 1) {
			CHECK(account->startedUnenrolledForTest());
			CHECK(!account->local().serverReenrollmentPending());
		}
	}

	CHECK(restoredIndices.contains(0));
	CHECK(restoredIndices.contains(1));
	CHECK_EQ(int(restoredIndices.size()), 2);
	CHECK(QDir(activeDatabasePath).exists());
}

TEST_CASE(StartupKeepsAnAcceptedServerKeySlotUntilItIsPinned) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
		Main::Account::setSignedOutSlotForTest(std::nullopt);
	});
	// Slot 0 stays signed in, slot 1 has no session.
	Main::Account::setSignedOutSlotForTest(1);

	const auto dataName = u"accepted-key-slot"_q;
	const auto tdataPath = directory.path() + u"/tdata/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto fingerprint = uint64(0x1122334455667788ULL);
	const auto server = std::string("alpha.tailaa4918.ts.net|443");
	auto pending = std::make_unique<Storage::Account>(
		Main::Account::storageBasePathForTest(dataName, 1), key,
		MakeEnrollmentConfig(), false, [] { return QByteArray(); }, nullptr,
		nullptr, Main::Account::storageTempPathForTest(dataName, 1),
		Main::Account::storageDatabasePathForTest(dataName, 1),
		Storage::FileKey(2));
	CHECK(pending->writeServerReenrollmentTombstone({server, fingerprint}));
	pending = nullptr;
	CHECK(WriteEnrollmentAccountList(dataName, tdataPath, key,
									 std::vector<int>{0, 1}, 0));

	const auto restart = [&](Fn<void(Storage::Account &)> check) {
		auto domain = Main::Domain(dataName);
		CHECK(domain.local().start(QByteArray())
			  == Storage::StartResult::Success);
		CHECK_EQ(int(domain.accounts().size()), 2);
		if (domain.accounts().size() == 2) {
			auto &local = domain.accounts().back().account->local();
			check(local);
		}
		CHECK(domain.local().writeAccounts(true));
		Storage::details::Sync();
	};
	const auto removable = [](Storage::Account &local) {
		return Main::details::CanRemoveRedundantAccount(
			false, false, false, local.serverReenrollmentSlotReserved(),
			local.hasAcceptedServerKey());
	};
	const auto awaitingPin = [&](Storage::Account &local) {
		CHECK(!local.serverReenrollmentPending());
		CHECK(AcceptedFingerprint(local, server)
			  == std::optional<uint64>(fingerprint));
		CHECK(!removable(local));
	};
	// The first launch finishes the wipe, the second finds no wipe marker.
	restart(awaitingPin);
	restart(awaitingPin);
	restart([&](Storage::Account &local) {
		// The pin commit drops the record, which frees the slot.
		CHECK(ClearAccepted(local, server));
		CHECK(removable(local));
	});

	auto pinned = Main::Domain(dataName);
	CHECK(pinned.local().start(QByteArray()) == Storage::StartResult::Success);
	CHECK_EQ(int(pinned.accounts().size()), 1);
}

TEST_CASE(ServerReenrollmentTombstoneReplaysAfterInterruption) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto prepare = [&] {
		auto config = MakeEnrollmentConfig();
		CHECK(config->dcOptions().markAuthorized(2));
		auto account = std::make_unique<Storage::Account>(
			basePath,
			key,
			std::move(config),
			false,
			[] { return QByteArray("old-server-auth-key"); });
		CHECK(account->writeMtpConfig(true));
		CHECK(account->writeMtpData(true));
		CHECK(QDir().mkpath(basePath + u"future"_q));
		QFile futureStore(basePath + u"future/messages"_q);
		CHECK(futureStore.open(QIODevice::WriteOnly));
		futureStore.write("server-scoped");
		futureStore.close();
		CHECK(account->writeServerReenrollmentTombstone());
		return account;
	};

	for (const auto interruption : { 1, 2 }) {
		auto account = prepare();
		// The injected stop models a process kill at two different durable
		// boundaries. The next account instance is the next launch.
		account->setServerReenrollmentInterruptionForTest(interruption);
		CHECK(!account->completeServerReenrollment());
		CHECK(account->serverReenrollmentPending());
		account.reset();

		auto restored = QByteArray();
		auto restarted = MakeEnrollmentStorageAccount(
			basePath,
			key,
			[] { return QByteArray(); },
			[&](const QByteArray &value) { restored = value; });
		CHECK(restarted->serverReenrollmentPending());
		CHECK(restarted->completeServerReenrollment());
		CHECK(!restarted->serverReenrollmentPending());
		restarted->readMtpDataForTest();
		CHECK(restored.isEmpty());
	}
}

TEST_CASE(MtpAuthorizationLifecycleWriteSurvivesCleanAccountRestart) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto serialized = QByteArray("persisted-auth-key");
	{
		auto config = MakeEnrollmentConfig();
		CHECK(config->dcOptions().markAuthorized(2));
		auto account = std::make_unique<Storage::Account>(
			basePath,
			key,
			std::move(config),
			false,
			[serialized] { return serialized; });
		// This is the mandatory synchronous seam used by Main::Account's
		// post-auth and clean-teardown paths.
		auto published = false;
		CHECK(Main::details::CommitPostAuthMtpAuthorization(
			account.get(),
			[&] { published = true; },
			[] {}));
		CHECK(published);
	}

	const auto restoredConfig = ReadEnrollmentConfig(basePath, key);
	CHECK(restoredConfig != nullptr);
	if (restoredConfig) {
		CHECK(restoredConfig->dcOptions().isAuthorized(2));
	}

	auto restored = QByteArray();
	{
		auto account = MakeEnrollmentStorageAccount(
			basePath,
			key,
			[] { return QByteArray(); },
			[&](const QByteArray &value) { restored = value; });
		account->readMtpDataForTest();
	}

	CHECK_EQ(restored, serialized);
}

TEST_CASE(PostAuthAuthorizationCommitFailureKeepsSessionClosed) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	auto writes = 0;
	auto account = MakeEnrollmentStorageAccount(
		basePath,
		MakeEnrollmentStorageKey(),
		nullptr,
		nullptr,
		[&] {
			++writes;
			return false;
		});
	auto published = false;
	auto failed = false;
	const auto result = Main::details::CommitPostAuthMtpAuthorization(
		account.get(),
		[&] { published = true; },
		[&] {
			failed = account->writeMtpAuthorizationFailure();
		});

	CHECK(!result);
	CHECK_EQ(writes, 1);
	CHECK(!published);
	CHECK(failed);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restarted = MakeEnrollmentStorageAccount(
		basePath,
		MakeEnrollmentStorageKey());
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(CleanTeardownAuthorizationCommitFailureKeepsLastState) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto serialized = QByteArray("last-durable-auth-key");
	auto account = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[serialized] { return serialized; },
		nullptr,
		[] { return false; });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));

	auto published = false;
	auto blocked = false;
	const auto result = Main::details::CommitTeardownMtpAuthorization(
		account.get(),
		[&] { published = true; },
		[&] {
			blocked = account->writeMtpAuthorizationFailure();
			published = false;
		});

	CHECK(!result);
	CHECK(!published);
	CHECK(blocked);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; });
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
	restarted->readMtpDataForTest();
	const auto config = ReadEnrollmentConfig(basePath, key);
	CHECK(config != nullptr);
	CHECK(config && config->hasCustomServer());
	CHECK_EQ(restored, serialized);
}

TEST_CASE(ForgetServerDropsSavedIdentityAndAuthorizationButKeepsCache) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto databasePath = directory.path() + u"database/"_q;
	const auto cachePath = databasePath + u"cache"_q;
	const auto cleanupCanaryPath = basePath + u"startup-cleanup-canary"_q;
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(databasePath));
	QFile cache(cachePath);
	CHECK(cache.open(QIODevice::WriteOnly));
	cache.write("cached-messages");
	cache.close();
	QFile cleanupCanary(cleanupCanaryPath);
	CHECK(cleanupCanary.open(QIODevice::WriteOnly));
	cleanupCanary.write("wait-for-startup-cleanup");
	cleanupCanary.close();

	const auto key = MakeEnrollmentStorageKey();
	const auto serialized = QByteArray("old-server-auth-key");
	auto fingerprint = uint64(0);
	{
		auto config = MakeEnrollmentConfig();
		CHECK(config->dcOptions().markAuthorized(2));
		fingerprint = config->dcOptions().customServer().key->fingerprint();
		auto account = std::make_unique<Storage::Account>(
			basePath,
			key,
			std::move(config),
			false,
			[serialized] { return serialized; },
			nullptr,
			nullptr,
			QString(),
			databasePath);
		CHECK(account->writeMtpConfig(true));
		CHECK(account->writeMtpData(true));
		CHECK(account->writeMtpAuthorizationFailure());
		CHECK(account->ensureServerCacheBinding(Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = fingerprint,
			.userIdKnown = true,
			.userId = 4242,
		}));
	}

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; },
		nullptr,
		QString(),
		databasePath);
	auto cleanupCompleted = false;
	auto skippedMtpData = true;
	auto loadedConfig = std::unique_ptr<MTP::Config>();
	const auto initialResult = Storage::details::ProcessServerForgetStartup(
		false,
		[&](bool skipMtpData) {
			skippedMtpData = skipMtpData;
			const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
			CHECK(prefsKey.has_value());
			if (prefsKey) {
				Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
			}
			if (!skipMtpData) {
				restarted->readMtpDataForTest();
			}
		},
		[&] {
			cleanupCompleted = QFile::remove(cleanupCanaryPath);
		},
		[] { return true; },
		[&] {
			Storage::AccountTestPeer::ReadStoredCustomServerPin(*restarted);
		},
		[&] { loadedConfig = ReadEnrollmentConfig(basePath, key); });
	CHECK(initialResult
		== Storage::details::ServerForgetStartupResult::Loaded);
	CHECK(cleanupCompleted);
	CHECK(!skippedMtpData);
	CHECK(loadedConfig != nullptr);
	CHECK(loadedConfig && loadedConfig->hasCustomServer());
	CHECK(restarted->hasStoredCustomServer());
	CHECK(restarted->mtpAuthorizationWriteFailed());
	CHECK(!QFileInfo::exists(cleanupCanaryPath));
	CHECK(restarted->checkServerCacheBinding(fingerprint, 4242)
		== Storage::ServerCacheBindingStatus::Match);
	CHECK_EQ(restored, serialized);
	restarted->setServerForgetInterruptionForTest(1);
	CHECK(!restarted->beginServerForget(Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = fingerprint,
		.userIdKnown = true,
		.userId = 4242,
	}));
	CHECK(restarted->serverForgetPending());
	restarted.reset();

	QFile nextCleanupCanary(cleanupCanaryPath);
	CHECK(nextCleanupCanary.open(QIODevice::WriteOnly));
	nextCleanupCanary.write("wait-for-post-forget-cleanup");
	nextCleanupCanary.close();
	restored.clear();
	auto afterForget = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; },
		nullptr,
		QString(),
		databasePath,
		true,
		true);
	cleanupCompleted = false;
	skippedMtpData = false;
	auto pinRead = false;
	auto configRead = false;
	const auto forgetResult = Storage::details::ProcessServerForgetStartup(
		afterForget->serverForgetPending(),
		[&](bool skipMtpData) {
			skippedMtpData = skipMtpData;
			const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
			CHECK(prefsKey.has_value());
			if (prefsKey) {
				Storage::AccountTestPeer::ReadPrefs(*afterForget, *prefsKey);
			}
			if (!skipMtpData) {
				afterForget->readMtpDataForTest();
			}
		},
		[&] {
			cleanupCompleted = QFile::remove(cleanupCanaryPath);
		},
		[&] {
			CHECK(cleanupCompleted);
			return afterForget->completeServerForgetForTest(key);
		},
		[&] {
			pinRead = true;
			Storage::AccountTestPeer::ReadStoredCustomServerPin(*afterForget);
		},
		[&] {
			configRead = true;
			loadedConfig = ReadEnrollmentConfig(basePath, key);
		});
	CHECK(forgetResult
		== Storage::details::ServerForgetStartupResult::Forgotten);
	CHECK(cleanupCompleted);
	CHECK(skippedMtpData);
	CHECK(!pinRead);
	CHECK(!configRead);
	CHECK(!QFileInfo::exists(cleanupCanaryPath));

	CHECK(ReadEnrollmentConfig(basePath, key) == nullptr);
	CHECK(!afterForget->hasStoredCustomServer());
	CHECK(!afterForget->mtpAuthorizationWriteFailed());
	CHECK(restored.isEmpty());
	CHECK(QFile::exists(cachePath));
	const auto authorization = directory.path()
		+ u"/tdata/"_q
		+ Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(!QFileInfo::exists(authorization + 's'));
	CHECK(!QFileInfo::exists(authorization + '0'));
	CHECK(!QFileInfo::exists(authorization + '1'));
	CHECK(afterForget->checkServerCacheBinding(fingerprint, 4242)
		== Storage::ServerCacheBindingStatus::Match);
	CHECK(afterForget->checkServerCacheBinding(fingerprint, 5252)
		== Storage::ServerCacheBindingStatus::Mismatch);
	CHECK(afterForget->checkServerCacheBinding(fingerprint ^ 1, 4242)
		== Storage::ServerCacheBindingStatus::Mismatch);
	afterForget.reset();

	// A second storage restart must get its unpinned decision from the
	// rewritten map and preferences, even when constructor defaults say pinned.
	restored.clear();
	auto finalRestart = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; },
		nullptr,
		QString(),
		databasePath,
		true,
		true);
	loadedConfig.reset();
	const auto finalResult = Storage::details::ProcessServerForgetStartup(
		finalRestart->serverForgetPending(),
		[&](bool skipMtpData) {
			CHECK(!skipMtpData);
			if (const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key)) {
				Storage::AccountTestPeer::ReadPrefs(*finalRestart, *prefsKey);
			}
			if (!skipMtpData) {
				finalRestart->readMtpDataForTest();
			}
		},
		[] {},
		[] { return true; },
		[&] {
			Storage::AccountTestPeer::ReadStoredCustomServerPin(*finalRestart);
		},
		[&] { loadedConfig = ReadEnrollmentConfig(basePath, key); });
	CHECK(finalResult == Storage::details::ServerForgetStartupResult::Loaded);
	CHECK(!finalRestart->hasStoredCustomServer());
	CHECK(!finalRestart->mtpAuthorizationWriteFailed());
	CHECK(loadedConfig == nullptr);
	CHECK(restored.isEmpty());
	CHECK(finalRestart->checkServerCacheBinding(fingerprint, 4242)
		== Storage::ServerCacheBindingStatus::Match);
}

TEST_CASE(ForgetServerTransitionReplaysAfterInterruption) {
	for (const auto interruption : { 1, 2, 3, 4, 5, 6 }) {
		QTemporaryDir directory;
		CHECK(directory.isValid());

		const auto previousWorkingDir = QDir::currentPath();
		QDir::setCurrent(directory.path());
		const auto restoreWorkingDir = gsl::finally([&] {
			QDir::setCurrent(previousWorkingDir);
		});

		const auto basePath = directory.path() + u"account/"_q;
		const auto databasePath = directory.path() + u"database/"_q;
		const auto cachePath = databasePath + u"cache"_q;
		CHECK(QDir().mkpath(databasePath));
		QFile cache(cachePath);
		CHECK(cache.open(QIODevice::WriteOnly));
		cache.write("cached-messages");
		cache.close();

		const auto key = MakeEnrollmentStorageKey();
		auto config = MakeEnrollmentConfig();
		CHECK(config->dcOptions().markAuthorized(2));
		const auto fingerprint
			= config->dcOptions().customServer().key->fingerprint();
		auto account = std::make_unique<Storage::Account>(
			basePath,
			key,
			std::move(config),
			false,
			[] { return QByteArray("old-server-auth-key"); },
			nullptr,
			nullptr,
			QString(),
			databasePath);
		CHECK(account->writeMtpConfig(true));
		CHECK(account->writeMtpData(true));
		CHECK(account->writeMtpAuthorizationFailure());
		account->setServerForgetInterruptionForTest(interruption);
		CHECK(!account->beginServerForget(Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = fingerprint,
			.userIdKnown = true,
			.userId = 4242,
		}));
		CHECK(account->serverForgetPending());
		account.reset();

		auto restored = QByteArray();
		auto restarted = MakeEnrollmentStorageAccount(
			basePath,
			key,
			[] { return QByteArray(); },
			[&](const QByteArray &value) { restored = value; },
			nullptr,
			QString(),
			databasePath);
		CHECK(restarted->completeServerForgetForTest(key));

		CHECK(!restarted->serverForgetBlocked());
		CHECK(!restarted->serverForgetPending());
		CHECK(!restarted->hasStoredCustomServer());
		CHECK(!restarted->mtpAuthorizationWriteFailed());
		CHECK(restored.isEmpty());
		CHECK(QFile::exists(cachePath));
		CHECK(restarted->checkServerCacheBinding(fingerprint, 4242)
			== Storage::ServerCacheBindingStatus::Match);
	}
}

TEST_CASE(EnrollmentDoesNotResumeWhenProductionMapStorageFails) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	CHECK(QDir().mkpath(basePath + u"maps"_q));
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	auto resumed = false;

	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[&] { return account->writeMtpConfig(true); },
		[&] { resumed = true; });

	CHECK(!committed);
	CHECK(!resumed);
	CHECK(QDir(basePath + u"maps"_q).exists());
	CHECK(!QFile::exists(basePath + u"configs"_q));
}

TEST_CASE(EnrollmentDoesNotResumeWhenProductionConfigStorageFails) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	CHECK(QDir().mkpath(basePath + u"configs"_q));
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	auto resumed = false;

	const auto committed = CommitServerEnrollment(
		[] { return true; },
		[&] { return account->writeMtpConfig(true); },
		[&] { resumed = true; });

	CHECK(!committed);
	CHECK(!resumed);
	CHECK(QDir(basePath + u"configs"_q).exists());
	CHECK(HasReadableEnrollmentMap(basePath, key));
}

TEST_CASE(EnrollmentDoesNotResumeWhileProductionPersistenceStalls) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	QSemaphore entered;
	QSemaphore release;
	auto resumed = std::atomic_bool(false);
	auto committed = std::atomic_bool(false);

	std::thread enrollment([&] {
		const auto result = CommitServerEnrollment(
			[] { return true; },
			[&] {
				entered.release();
				release.acquire();
				auto account = MakeEnrollmentStorageAccount(basePath, key);
				return account->writeMtpConfig(true);
			},
			[&] { resumed.store(true); });
		committed.store(result);
	});

	CHECK(entered.tryAcquire(1, 1000));
	CHECK(!resumed.load());
	CHECK(!committed.load());

	release.release();
	enrollment.join();
	CHECK(committed.load());
	CHECK(resumed.load());
}

TEST_CASE(EnrollmentStepConsumesSpaceOutsideConfirm) {
	// Exercise the same QKeyEvent gate used by ServerKeyWidget::keyPressEvent.
	auto enter = QKeyEvent(
		QEvent::KeyPress,
		Qt::Key_Enter,
		Qt::NoModifier);
	CHECK(ConsumeServerEnrollmentActivationKey(enter));
	CHECK(enter.isAccepted());

	auto returnKey = QKeyEvent(
		QEvent::KeyPress,
		Qt::Key_Return,
		Qt::NoModifier);
	CHECK(ConsumeServerEnrollmentActivationKey(returnKey));
	CHECK(returnKey.isAccepted());

	auto space = QKeyEvent(
		QEvent::KeyPress,
		Qt::Key_Space,
		Qt::NoModifier);
	CHECK(ConsumeServerEnrollmentActivationKey(space));
	CHECK(space.isAccepted());

	auto tab = QKeyEvent(
		QEvent::KeyPress,
		Qt::Key_Tab,
		Qt::NoModifier);
	tab.ignore();
	CHECK(!ConsumeServerEnrollmentActivationKey(tab));
	CHECK(!tab.isAccepted());
}

TEST_CASE(RestoredSessionWithoutReadablePinMustBeBlocked) {
	CHECK(Main::details::ShouldBlockRestoredSessionWithoutServerPin(
		true,
		false));
	CHECK(!Main::details::ShouldBlockRestoredSessionWithoutServerPin(
		true,
		true));
	CHECK(!Main::details::ShouldBlockRestoredSessionWithoutServerPin(
		false,
		false));
}

TEST_CASE(SessionRestorationRequiresStoredSelfUser) {
	CHECK(!Main::details::ShouldRestoreStoredSession(true, false));
	CHECK(Main::details::ShouldRestoreStoredSession(true, true));
	CHECK(!Main::details::ShouldRestoreStoredSession(false, true));
}

TEST_CASE(ForgetServerStorageFailureDoesNotRestartAndStaysBlocked) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir = gsl::finally([&] {
		QDir::setCurrent(previousWorkingDir);
	});

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto account = std::make_unique<Storage::Account>(
		basePath,
		key,
		config,
		false,
		[] { return QByteArray("old-server-auth-key"); });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));
	CHECK(account->writeMtpAuthorizationFailure());
	config->dcOptions().constructBlocked();

	const auto tombstone = directory.path()
		+ u"/tdata/server_forget_"_q
		+ Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(QDir().mkpath(tombstone + u"s"_q));
	CHECK(QDir().mkpath(tombstone + u"0"_q));

	auto restarts = 0;
	CHECK(!Main::details::CommitServerForget(
		account.get(),
		Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = MakeEnrollmentServerKey()->fingerprint(),
			.userIdKnown = true,
			.userId = 4242,
		},
		[&] { ++restarts; }));
	CHECK_EQ(restarts, 0);
	CHECK(config->dcOptions().blocked());

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath,
		key,
		[] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; });
	CHECK(!restarted->completeServerForgetForTest(key));
	CHECK(restarted->serverForgetBlocked());
	CHECK(restarted->serverForgetPending());
	CHECK(restored.isEmpty());
}

TEST_CASE(QueuedStopRunsOnlyForTheCurrentEnrollment) {
	// Session::stopUntilPinChange() uses this production queue to cross into
	// the session thread after taking the account-side generation token.
	QThread sessionThread;
	sessionThread.start();
	auto target = std::make_unique<QObject>();
	target->moveToThread(&sessionThread);

	auto currentToken = uint64(7);
	auto stopped = std::atomic_int(0);
	QSemaphore callbackDone;

	QueueServerEnrollmentStop(
		target.get(),
		uint64(6),
		[&](uint64 token) { return token == currentToken; },
		[&] {
			stopped.fetch_add(1);
			callbackDone.release();
		});
	CHECK(!callbackDone.tryAcquire(1, 50));
	CHECK_EQ(stopped.load(), 0);

	QueueServerEnrollmentStop(
		target.get(),
		currentToken,
		[&](uint64 token) { return token == currentToken; },
		[&] {
			stopped.fetch_add(1);
			callbackDone.release();
		});
	CHECK(callbackDone.tryAcquire(1, 1000));
	CHECK_EQ(stopped.load(), 1);

	const auto mainThread = QCoreApplication::instance()->thread();
	QMetaObject::invokeMethod(
		target.get(),
		[targetPtr = target.get(), mainThread] {
			targetPtr->moveToThread(mainThread);
		},
		Qt::BlockingQueuedConnection);
	sessionThread.quit();
	sessionThread.wait();
}

TEST_CASE(TelegramStickerBotTokenUsesEncryptedAccountPreferences) {
	const auto directory = QTemporaryDir();
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto basePath = directory.path() + u"/account"_q;
	CHECK(QDir().mkpath(basePath));
	const auto key = MakeEnrollmentStorageKey();
	const auto token = u"12345:AbCdEf0123456789012345678901234567890"_q;
	const auto tokenValue = Core::TelegramBotToken::Create(token);
	CHECK(tokenValue.has_value());
	if (!tokenValue) {
		return;
	}
	const auto expectedUrl = tokenValue->apiUrl(u"getStickerSet"_q);
	auto prefsKey = Storage::FileKey(0);
	{
		auto account = MakeEnrollmentStorageAccount(basePath, key);
		CHECK(account->writeTelegramStickerBotToken(*tokenValue));
		const auto saved = account->telegramStickerBotToken();
		CHECK(saved && saved->apiUrl(u"getStickerSet"_q) == expectedUrl);
		prefsKey = Storage::AccountTestPeer::PrefsKey(*account);
	}
	CHECK(prefsKey != 0);
	{
		auto restarted = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*restarted, prefsKey);
		const auto saved = restarted->telegramStickerBotToken();
		CHECK(saved && saved->apiUrl(u"getStickerSet"_q) == expectedUrl);
		CHECK(Storage::AccountTestPeer::HasTelegramStickerBotTokenPreference(
			*restarted));
		CHECK(restarted->clearTelegramStickerBotToken());
		CHECK(!restarted->telegramStickerBotToken().has_value());
		CHECK(!Storage::AccountTestPeer::HasTelegramStickerBotTokenPreference(
			*restarted));
	}
	{
		auto reopened = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*reopened, prefsKey);
		CHECK(!reopened->telegramStickerBotToken().has_value());
		CHECK(!Storage::AccountTestPeer::HasTelegramStickerBotTokenPreference(
			*reopened));
	}
	auto iterator
		= QDirIterator(basePath, QDir::Files | QDir::Hidden | QDir::System,
					   QDirIterator::Subdirectories);
	while (iterator.hasNext()) {
		auto file = QFile(iterator.next());
		if (file.open(QIODevice::ReadOnly)) {
			CHECK(!file.readAll().contains(token.toUtf8()));
		}
	}
}

TEST_CASE(TelegramStickerBotTokenRetriesFailedPreferenceWrites) {
	const auto directory = QTemporaryDir();
	CHECK(directory.isValid());
	if (!directory.isValid()) {
		return;
	}
	const auto basePath = directory.filePath(u"account"_q);
	const auto movedPath = directory.filePath(u"saved-account"_q);
	CHECK(QDir().mkpath(basePath));
	const auto key = MakeEnrollmentStorageKey();
	const auto oldToken = Core::TelegramBotToken::Create(
		u"12345:AbCdEf0123456789012345678901234567890"_q);
	const auto newToken = Core::TelegramBotToken::Create(
		u"45678:AbCdEf0123456789012345678901234567890"_q);
	CHECK(oldToken.has_value());
	CHECK(newToken.has_value());
	if (!oldToken || !newToken) {
		return;
	}
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->writeTelegramStickerBotToken(*oldToken));
	CHECK(QDir().rename(basePath, movedPath));
	auto blocker = QFile(basePath);
	CHECK(blocker.open(QIODevice::WriteOnly));
	blocker.close();
	CHECK(!account->writeTelegramStickerBotToken(*newToken));
	const auto restored = account->telegramStickerBotToken();
	CHECK(restored
		  && restored->apiUrl(u"getStickerSet"_q)
				 == oldToken->apiUrl(u"getStickerSet"_q));
	CHECK(!account->clearTelegramStickerBotToken());
	CHECK(!account->telegramStickerBotToken().has_value());
	CHECK(Storage::AccountTestPeer::TokenClearPending(*account));
	CHECK(blocker.remove());
	CHECK(QDir().rename(movedPath, basePath));
	CHECK(account->clearTelegramStickerBotToken());
	CHECK(!Storage::AccountTestPeer::TokenClearPending(*account));
	CHECK(!account->telegramStickerBotToken().has_value());

	const auto freshPath = directory.filePath(u"fresh"_q);
	auto freshBlocker = QFile(freshPath);
	CHECK(freshBlocker.open(QIODevice::WriteOnly));
	freshBlocker.close();
	auto fresh = MakeEnrollmentStorageAccount(freshPath, key);
	CHECK(!fresh->writeTelegramStickerBotToken(*newToken));
	CHECK(!fresh->telegramStickerBotToken().has_value());
	CHECK(Storage::AccountTestPeer::TokenClearPending(*fresh));
	CHECK(freshBlocker.remove());
	CHECK(QDir().mkpath(freshPath));
	CHECK(fresh->clearTelegramStickerBotToken());
	CHECK(!Storage::AccountTestPeer::TokenClearPending(*fresh));
}

} // namespace
