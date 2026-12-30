/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "config.h"
#include "intro/intro_server_discovery.h"
#include "main/main_account.h"
#include "main/main_account_persistence.h"
#include "main/main_domain.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/mtproto_server_discovery.h"
#include "mtproto/session.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h"
#include "storage/storage_server_forget_startup.h"
#include "tests/unit/server_endpoint_refresh_test_support.h"

#include <crl/crl_on_main.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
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
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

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
	static void MarkMapChanged(Account &account) { account._mapChanged = true; }
	static bool MapChanged(const Account &account) {
		return account._mapChanged;
	}
	static bool PrefsChanged(const Account &account) {
		return account._prefsChanged;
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

struct EnrollmentAsyncResult final {
	bool completed = false;
	bool result = false;
};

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
	candidate.serverSelection += "/other-selection";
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
	}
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

TEST_CASE(FailedAuthorizationSlotDoesNotReserveItsUserAfterRestart) {
	for (const auto closedFirst : {true, false}) {
		QTemporaryDir directory;
		CHECK(directory.isValid());

		const auto previousWorkingDir = QDir::currentPath();
		QDir::setCurrent(directory.path());
		const auto restoreWorkingDir
			= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

		const auto dataName = u"failedauthorization"_q;
		const auto tdataPath = directory.path() + u"/tdata/"_q;
		const auto key = MakeEnrollmentStorageKey();
		CHECK(QDir().mkpath(tdataPath));
		QFile sharedUser(tdataPath + u"shared_user_for_test"_q);
		CHECK(sharedUser.open(QIODevice::WriteOnly));
		sharedUser.close();

		auto closed = MakeEnrollmentStorageAccount(
			Main::Account::storageBasePathForTest(dataName, 0), key);
		CHECK(closed->writeMtpAuthorizationFailure());
		closed.reset();

		const auto indices
			= closedFirst ? std::vector<int>{0, 1} : std::vector<int>{1, 0};
		CHECK(WriteEnrollmentAccountList(dataName, tdataPath, key, indices, 1));

		auto restarted = Main::Domain(dataName);
		CHECK(restarted.local().start(QByteArray())
			  == Storage::StartResult::Success);
		const auto &restored = restarted.accounts();
		CHECK_EQ(int(restored.size()), 2);
		for (const auto &[index, account] : restored) {
			CHECK_EQ(account->local().mtpAuthorizationWriteFailed(),
					 (index == 0));
		}
	}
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
		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		auto written = false;
		auto writeCompleted = false;
		account->writeMtpAuthorizationAsync(
			std::make_shared<Storage::details::WriteCancellation>(),
			[&](bool result) {
				written = result;
				writeCompleted = true;
				loop.quit();
			});
		timeout.start(10'000);
		loop.exec();
		CHECK(writeCompleted);
		CHECK(written);
		CHECK(account->mtpAuthorizationWriteFailed());
		auto cleared = false;
		auto clearCompleted = false;
		account->clearMtpAuthorizationFailureAsync([&](bool result) {
			cleared = result;
			clearCompleted = true;
			loop.quit();
		});
		timeout.start(10'000);
		loop.exec();
		CHECK(clearCompleted);
		CHECK(cleared);
		CHECK(!account->mtpAuthorizationWriteFailed());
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

TEST_CASE(MtpAuthorizationSnapshotRejectsEmptyKeyLists) {
	const auto serialized = QByteArray(20, '\0');
	CHECK(Main::details::WithMtpAuthorizationUserId(serialized, 4242, false)
			  .isEmpty());
}

TEST_CASE(MtpAuthorizationSnapshotPersistsUserIdWithKeys) {
	auto serialized = QByteArray();
	{
		auto stream = QDataStream(&serialized, QIODevice::WriteOnly);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << ~uint64(0) << uint64(0) << qint32(2) << qint32(1)
			   << qint32(2);
		MakeEndpointRefreshAuthKey(0x42)->write(stream);
		stream << qint32(0);
	}

	const auto userId = uint64(4242);
	const auto snapshot
		= Main::details::WithMtpAuthorizationUserId(serialized, userId, true);
	CHECK(!snapshot.isEmpty());
	if (!snapshot.isEmpty()) {
		auto stream = QDataStream(snapshot);
		stream.setVersion(QDataStream::Qt_5_1);
		auto tag = quint64(0);
		auto storedUserId = quint64(0);
		auto mainDcId = qint32(0);
		auto keyCount = qint32(0);
		auto keyDcId = qint32(0);
		stream >> tag >> storedUserId >> mainDcId >> keyCount >> keyDcId;
		CHECK_EQ(tag, ~uint64(0));
		CHECK_EQ(storedUserId, userId);
		CHECK_EQ(mainDcId, 2);
		CHECK_EQ(keyCount, 1);
		CHECK_EQ(keyDcId, 2);
		CHECK_EQ(snapshot.mid(2 * sizeof(quint64)),
				 serialized.mid(2 * sizeof(quint64)));
	}
}

TEST_CASE(AccountResetCacheRemovalDoesNotBlockSyncMtpWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.path() + u"/tdata/account/"_q;
	const auto tempPath = directory.path() + u"/tdata/temp_account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto cacheFiles = 16'384;
	const auto cacheFileContents = QByteArray(8 * 1024, 'x');
	for (auto i = 0; i != cacheFiles; ++i) {
		if (!(i % 256)) {
			CHECK(QDir().mkpath(tempPath + u"cache/"_q
								+ QString::number(i / 256) + '/'));
		}
		QFile file(tempPath + u"cache/"_q + QString::number(i / 256) + '/'
				   + QString::number(i));
		CHECK(file.open(QIODevice::WriteOnly));
		CHECK_EQ(file.write(cacheFileContents), cacheFileContents.size());
	}

	QDir().mkpath(basePath);
	const auto orderedFilePath = basePath + u"reset-file"_q;
	{
		QFile file(orderedFilePath);
		CHECK(file.open(QIODevice::WriteOnly));
		CHECK_EQ(file.write("reset"), 5);
	}
	auto account = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray("auth"); });
	struct CleanupState {
		std::mutex mutex;
		std::condition_variable condition;
		bool started = false;
		bool finished = false;
		bool succeeded = false;
		bool released = false;
	};
	auto cleanupState = std::make_shared<CleanupState>();
	const auto cleanupDirectories = [cleanupState, tempPath] {
		auto lock = std::unique_lock(cleanupState->mutex);
		cleanupState->started = true;
		cleanupState->condition.notify_all();
		cleanupState->condition.wait_for(lock, std::chrono::seconds(5), [&] {
			return cleanupState->released;
		});
		lock.unlock();
		const auto result = QDir(tempPath).removeRecursively();
		lock.lock();
		cleanupState->succeeded = result;
		cleanupState->finished = true;
		cleanupState->condition.notify_all();
		return result;
	};
	const auto releaseCleanup = gsl::finally([&] {
		const auto lock = std::lock_guard(cleanupState->mutex);
		cleanupState->released = true;
		cleanupState->condition.notify_all();
	});
	Storage::details::QueueAccountResetWrites(
		basePath, [] { return true; }, [&] { return account->writeMtpData(); },
		[=] { return QFile::remove(orderedFilePath); }, cleanupDirectories,
		[](bool) {});

	auto cleanup = QEventLoop();
	auto poll = QTimer();
	poll.setInterval(10);
	auto cleanupPhase = 0;
	QObject::connect(&poll, &QTimer::timeout, &cleanup, [&] {
		const auto lock = std::lock_guard(cleanupState->mutex);
		if ((cleanupPhase == 0 && cleanupState->started)
			|| (cleanupPhase == 1 && cleanupState->finished)) {
			cleanup.quit();
		}
	});
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &cleanup, [&] {
		const auto lock = std::lock_guard(cleanupState->mutex);
		cleanupState->released = true;
		cleanupState->condition.notify_all();
		cleanup.quit();
	});
	poll.start();
	timeout.start(10'000);
	cleanup.exec();
	timeout.stop();
	{
		const auto lock = std::lock_guard(cleanupState->mutex);
		CHECK(cleanupState->started);
		CHECK(!cleanupState->finished);
	}
	CHECK(!QFileInfo::exists(orderedFilePath));
	const auto written = account->writeMtpData(true);
	CHECK(written);
	auto cleanupPendingWhenSyncWriteReturned = false;
	{
		const auto lock = std::lock_guard(cleanupState->mutex);
		cleanupPendingWhenSyncWriteReturned = !cleanupState->finished;
		cleanupState->released = true;
		cleanupState->condition.notify_all();
	}
	CHECK(cleanupPendingWhenSyncWriteReturned);
	cleanupPhase = 1;
	timeout.start(10'000);
	cleanup.exec();
	poll.stop();
	timeout.stop();
	{
		const auto lock = std::lock_guard(cleanupState->mutex);
		CHECK(cleanupState->finished);
		CHECK(cleanupState->succeeded);
	}
	CHECK(!QDir(tempPath).exists());
}

TEST_CASE(AccountResetDirectoryCleanupCompletesWhenQuitting) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto basePath = directory.filePath(u"account/"_q);
	const auto tempPath = directory.filePath(u"temp/"_q);
	CHECK(QDir().mkpath(tempPath));
	Storage::details::PauseWriteSchedulingForTest();
	Storage::details::QueueAccountResetWrites(
		basePath, [] { return true; }, [] { return true; }, [] { return true; },
		[=] {
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			return QDir(tempPath).removeRecursively();
		},
		nullptr);
	Storage::details::DrainWritesForShutdownForTest();
	CHECK(!QDir(tempPath).exists());
}

TEST_CASE(PostAuthAuthorizationIntentPrecedesSnapshotWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto serializedAuthorization = QByteArray();
	{
		QDataStream stream(&serializedAuthorization, QIODevice::WriteOnly);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << ~uint64(0) << uint64(4242) << qint32(2) << qint32(0)
			   << qint32(0);
	}
	auto restoredAuthorization = QByteArray();
	auto intentWasDurableBeforeSnapshot = false;
	Storage::Account *accountPointer = nullptr;
	auto account = std::make_unique<Storage::Account>(
		basePath, key, std::move(config), false,
		[serializedAuthorization] { return serializedAuthorization; },
		[&](const QByteArray &value) { restoredAuthorization = value; },
		[&] {
			Storage::details::FileReadDescriptor marker;
			intentWasDurableBeforeSnapshot
				= accountPointer->mtpAuthorizationWriteFailed()
				  && Storage::details::ReadEncryptedFile(
					  marker, u"mtp_authorization_write_failed"_q, basePath,
					  key);
			return intentWasDurableBeforeSnapshot
				   && accountPointer->writeMtpConfig(true)
				   && accountPointer->writeMtpData(true);
		});
	accountPointer = account.get();
	auto result = false;
	auto completed = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(result);
	CHECK(intentWasDurableBeforeSnapshot);
	CHECK(account->mtpAuthorizationWriteFailed());
	Storage::details::FileReadDescriptor marker;
	CHECK(Storage::details::ReadEncryptedFile(
		marker, u"mtp_authorization_write_failed"_q, basePath, key));
	CHECK(ReadEnrollmentPrefsKey(basePath, key).has_value());
	auto cleared = false;
	auto clearCompleted = false;
	account->clearMtpAuthorizationFailureAsync([&](bool result) {
		cleared = result;
		clearCompleted = true;
		loop.quit();
	});
	timeout.start(10'000);
	loop.exec();
	CHECK(clearCompleted);
	CHECK(cleared);
	CHECK(!account->mtpAuthorizationWriteFailed());
	CHECK(!Storage::details::ReadEncryptedFile(
		marker, u"mtp_authorization_write_failed"_q, basePath, key));
	account.reset();
	{
		auto fromPrefs = MakeEnrollmentStorageAccount(basePath, key);
		const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
		CHECK(prefsKey.has_value());
		if (prefsKey) {
			Storage::AccountTestPeer::ReadPrefs(*fromPrefs, *prefsKey);
		}
		CHECK(
			!fromPrefs->readPref<bool>("mtp_authorization_write_failed", true));
	}
	auto restarted = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restoredAuthorization = value; });
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(!restarted->mtpAuthorizationWriteFailed());
	const auto restoredConfig = ReadEnrollmentConfig(basePath, key);
	CHECK(restoredConfig != nullptr);
	CHECK(restoredConfig && restoredConfig->dcOptions().isAuthorized(2));
	restarted->readMtpDataForTest();
	auto authorizationStream = QDataStream(restoredAuthorization);
	authorizationStream.setVersion(QDataStream::Qt_5_1);
	auto tag = uint64(0);
	auto userId = uint64(0);
	authorizationStream >> tag >> userId;
	CHECK_EQ(authorizationStream.status(), QDataStream::Ok);
	CHECK_EQ(tag, ~uint64(0));
	CHECK_EQ(userId, uint64(4242));
}

TEST_CASE(PostAuthAuthorizationAsyncFailureBlocksRestart) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr,
												[] { return false; });
	auto result = true;
	auto completed = false;
	auto failure = std::optional<Storage::MtpAuthorizationWriteFailure>();
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		Fn<std::optional<QByteArray>()>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		},
		[&](Storage::MtpAuthorizationWriteFailure stage) { failure = stage; });
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK(failure == Storage::MtpAuthorizationWriteFailure::Snapshot);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restarted = MakeEnrollmentStorageAccount(basePath, key);
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(PostAuthStaleSnapshotIsNotReportedAsAWriteFailure) {
	using Failure = Storage::MtpAuthorizationWriteFailure;

	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto key = MakeEnrollmentStorageKey();
	const auto report = [&](const QString &name,
							std::optional<QByteArray> serialized) {
		const auto basePath = directory.path() + u"/"_q + name + u"/"_q;
		auto account = MakeEnrollmentStorageAccount(basePath, key);
		auto completed = false;
		auto result = true;
		auto failure = std::optional<Failure>();
		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		account->writeMtpAuthorizationAsync(
			std::make_shared<Storage::details::WriteCancellation>(),
			[=] { return serialized; },
			[&](bool written) {
				result = written;
				completed = true;
				loop.quit();
			},
			[&](Failure stage) { failure = stage; });
		timeout.start(10'000);
		loop.exec();
		CHECK(completed);
		CHECK(!result);
		CHECK(account->mtpAuthorizationWriteFailed());
		return failure;
	};
	CHECK(report(u"stale"_q, std::nullopt) == Failure::Stale);
	CHECK(report(u"empty"_q, QByteArray()) == Failure::Snapshot);
	CHECK(report(u"no-keys"_q, Main::details::WithMtpAuthorizationUserId(
								   QByteArray(20, '\0'), 4242, false))
		  == Failure::Snapshot);

	auto restarted
		= MakeEnrollmentStorageAccount(directory.path() + u"/no-keys/"_q, key);
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(PostAuthIntentFailureReportsIntentStage) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto blockerPath = directory.filePath(u"not-a-directory"_q);
	QFile blocker(blockerPath);
	CHECK(blocker.open(QIODevice::WriteOnly));
	blocker.close();

	const auto basePath = blockerPath + u"/account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	auto result = true;
	auto completed = false;
	auto failure = std::optional<Storage::MtpAuthorizationWriteFailure>();
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		Fn<std::optional<QByteArray>()>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		},
		[&](Storage::MtpAuthorizationWriteFailure stage) { failure = stage; });
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK(failure == Storage::MtpAuthorizationWriteFailure::Intent);
}

TEST_CASE(ClearCanceledBeforeRemovalKeepsMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->writeMtpAuthorizationFailure());
	CHECK(account->mtpAuthorizationFailureMarkerPresent());

	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto completed = false;
	auto cleared = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	Storage::details::SettleWritesForTest();
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWrites = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	account->clearMtpAuthorizationFailureAsync(cancellation, [&](bool result) {
		cleared = result;
		completed = true;
		loop.quit();
	});
	auto commits = std::atomic_int(0);
	Storage::details::SetWriteBeforeCommitForTest([&] { ++commits; });
	const auto resetHook = gsl::finally(
		[] { Storage::details::SetWriteBeforeCommitForTest({}); });
	// The whole cancel: stop the clear and queue the marker restore.
	cancellation->cancel();
	const auto markerObserved = account->mtpAuthorizationFailureMarkerPresent();
	account->writeMtpAuthorizationFailureAsync([](bool) {});
	CHECK_EQ(commits.load(), 0);
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	timeout.start(10'000);
	loop.exec();
	Storage::details::SettleWritesForTest();

	CHECK(markerObserved);
	CHECK(completed);
	CHECK(!cleared);
	CHECK(account->mtpAuthorizationFailureMarkerPresent());
}

TEST_CASE(ClearCompletedBeforeCancelObservesMarkerAbsent) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->writeMtpAuthorizationFailure());

	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto completed = false;
	auto cleared = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->clearMtpAuthorizationFailureAsync(cancellation, [&](bool result) {
		cleared = result;
		completed = true;
		loop.quit();
	});
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(cleared);
	cancellation->cancel();
	CHECK(!account->mtpAuthorizationFailureMarkerPresent());
}

TEST_CASE(PostAuthAuthorizationSerializationFailureBlocksRestart) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	CHECK(config->dcOptions().markAuthorized(2));
	auto account = std::make_unique<Storage::Account>(basePath, key,
													  std::move(config), false);
	auto result = true;
	auto completed = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		[] { return std::optional<QByteArray>(); },
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK(!account->hasStoredCustomServer());
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restarted = MakeEnrollmentStorageAccount(basePath, key);
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(PostAuthCanceledSnapshotRetriesPinOnConfigWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account"_q) + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto account = MakeEnrollmentStorageAccount(basePath, key, [&] {
		cancellation->cancel();
		return QByteArray("authorization");
	});
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWrites = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });
	auto result = std::optional<bool>();
	account->writeMtpAuthorizationAsync(
		cancellation, [&](bool written) { result = written; });
	CHECK(Storage::details::Sync());
	QCoreApplication::processEvents();
	CHECK(cancellation->cancelled());
	CHECK(Storage::details::Sync());
	QCoreApplication::processEvents();
	CHECK(result == false);
	CHECK(!account->hasStoredCustomServer());

	auto retry = std::optional<bool>();
	account->writeMtpConfigAsync([&](bool written) { retry = written; });
	CHECK(!account->hasStoredCustomServer());
	CHECK(Storage::details::Sync());
	QCoreApplication::processEvents();
	CHECK(retry == true);
	CHECK(account->hasStoredCustomServer());
	const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
	CHECK(prefsKey.has_value());
	if (prefsKey) {
		auto restarted = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
		Storage::AccountTestPeer::ReadStoredCustomServerPin(*restarted);
		CHECK(restarted->hasStoredCustomServer());
	}
}

TEST_CASE(ConfigOnlyRetryRestoresPinAfterFirstMapCommitFails) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto basePath = directory.filePath(u"account"_q) + QDir::separator();
	const auto mapPath = basePath + u"maps"_q;
	CHECK(QDir().mkpath(mapPath));
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWrites = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	auto first = std::optional<bool>();
	account->writeMtpConfigAsync([&](bool written) { first = written; });
	CHECK(!Storage::details::Sync(basePath));
	QCoreApplication::processEvents();
	CHECK(first == false);
	CHECK(!account->hasStoredCustomServer());
	CHECK(HasReadableEnrollmentConfig(basePath, key));
	CHECK(QDir().rmdir(mapPath));
	CHECK(!HasReadableEnrollmentMap(basePath, key));

	auto retry = std::optional<bool>();
	account->writeMtpConfigAsync([&](bool written) { retry = written; });
	CHECK(Storage::details::Sync(basePath));
	QCoreApplication::processEvents();
	CHECK(retry == true);
	CHECK(account->hasStoredCustomServer());
	CHECK(!Storage::details::HasWriteFailure(basePath));
	account.reset();

	const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
	CHECK(prefsKey.has_value());
	if (prefsKey) {
		auto restarted = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
		Storage::AccountTestPeer::ReadStoredCustomServerPin(*restarted);
		CHECK(restarted->hasStoredCustomServer());
	}
}

TEST_CASE(StandaloneConfigWriteWaitsForThePinMarker) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto basePath = directory.filePath(u"account"_q) + QDir::separator();
	const auto mapPath = basePath + u"maps"_q;
	CHECK(QDir().mkpath(mapPath));
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWrites = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	CHECK(account->writeMtpConfig());
	CHECK(!Storage::details::Sync(basePath));
	QCoreApplication::processEvents();
	CHECK(!account->hasStoredCustomServer());
	CHECK(!HasReadableEnrollmentConfig(basePath, key));
	CHECK(QDir().rmdir(mapPath));

	CHECK(account->writeMtpConfig());
	CHECK(Storage::details::Sync(basePath));
	QCoreApplication::processEvents();
	CHECK(account->hasStoredCustomServer());
	CHECK(HasReadableEnrollmentConfig(basePath, key));

	const auto overtakenPath
		= directory.filePath(u"overtaken"_q) + QDir::separator();
	auto overtaken = MakeEnrollmentStorageAccount(overtakenPath, key);
	CHECK(overtaken->writeMtpConfig());
	const auto unrelated = std::make_shared<Storage::details::WriteBatch>();
	{
		Storage::details::WriteBatchScope scope(unrelated, nullptr);
		Storage::details::FileWriteDescriptor file(u"unrelated"_q,
												   overtakenPath);
		file.writeData(QByteArray("unrelated"));
		CHECK(file.finish());
	}
	unrelated->finish(true, [](bool) {});
	const auto prefsPath = overtakenPath
						   + Storage::details::ToFilePart(
							   Storage::AccountTestPeer::PrefsKey(*overtaken));
	CHECK(QDir().mkpath(prefsPath + u"s"_q));
	CHECK(QDir().mkpath(prefsPath + u"0"_q));

	CHECK(!overtaken->writeMtpConfig(true));
	CHECK(!HasReadableEnrollmentConfig(overtakenPath, key));
	CHECK(!overtaken->hasStoredCustomServer());
	Storage::details::ClearWriteFailuresForTest();
}

TEST_CASE(LatePinConfirmationRespectsNewerConfig) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto basePath = directory.filePath(u"account"_q) + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	auto config = MakeEnrollmentConfig();
	Storage::Account account(basePath, key, config, false);
	auto result = std::optional<bool>();
	account.writeMtpConfigAsync([&](bool written) { result = written; });
	CHECK(Storage::details::Sync());
	CHECK(!result.has_value());
	CHECK(!account.hasStoredCustomServer());

	config->dcOptions().constructUnenrolled();
	CHECK(account.writeMtpConfig(true));
	QCoreApplication::processEvents();
	CHECK(result == true);
	CHECK(!account.hasStoredCustomServer());
	const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
	CHECK(prefsKey.has_value());
	if (prefsKey) {
		auto restarted = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
		Storage::AccountTestPeer::ReadStoredCustomServerPin(*restarted);
		CHECK(!restarted->hasStoredCustomServer());
	}
}

TEST_CASE(PostAuthIntentFailureRetriesPrefsAndMapBeforeSnapshot) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto snapshotWrites = 0;
	auto durableIntentSeenAtSnapshot = false;
	const auto intentIsDurable = [&] {
		const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
		if (!prefsKey) {
			return false;
		}
		auto restarted = MakeEnrollmentStorageAccount(basePath, key);
		Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
		return restarted->readPref<bool>("mtp_authorization_write_failed");
	};
	auto account
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, [&] {
			  ++snapshotWrites;
			  durableIntentSeenAtSnapshot = intentIsDurable();
			  return true;
		  });
	const auto firstCancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto firstCompleted = false;
	auto firstResult = true;
	auto secondCompleted = false;
	auto secondResult = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWrites = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	account->writeMtpAuthorizationAsync(firstCancellation, [&](bool written) {
		firstResult = written;
		firstCompleted = true;
	});
	firstCancellation->cancel();
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool retried) {
			secondResult = retried;
			secondCompleted = true;
			loop.quit();
		});
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	timeout.start(10'000);
	loop.exec();

	CHECK(firstCompleted);
	CHECK(!firstResult);
	CHECK(secondCompleted);
	CHECK(secondResult);
	CHECK_EQ(snapshotWrites, 1);
	CHECK(durableIntentSeenAtSnapshot);
}

TEST_CASE(ExistingServerCacheBindingAcceptsUnknownIdentity) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->ensureServerCacheBinding(binding));

	CHECK(account->ensureServerCacheBinding(Storage::ServerCacheBinding()));
	CHECK(account->checkServerCacheBinding(binding.fingerprint, binding.userId)
		  == Storage::ServerCacheBindingStatus::Match);
}

TEST_CASE(QueuedLoginDoesNotReplacePreservedServerCacheBinding) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto preserved = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	const auto staleRollback = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 303,
		.userIdKnown = true,
		.userId = 404,
	};
	const auto queuedLogin = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 505,
		.userIdKnown = true,
		.userId = 606,
	};
	auto original = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(original->ensureServerCacheBinding(preserved));

	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	original->rollbackServerCacheBindingAsync(staleRollback);
	auto reused = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(reused->serverCacheBindingRollbackBlocked());

	auto completed = false;
	auto result = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	reused->ensureServerCacheBindingAsync(
		queuedLogin, std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK(
		reused->checkServerCacheBinding(preserved.fingerprint, preserved.userId)
		== Storage::ServerCacheBindingStatus::Match);
	CHECK(reused->checkServerCacheBinding(queuedLogin.fingerprint,
										  queuedLogin.userId)
		  == Storage::ServerCacheBindingStatus::Mismatch);
}

TEST_CASE(FailedServerCacheBindingRollbackBlocksQueuedLogin) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto original = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(original->ensureServerCacheBinding(binding));
	QFile corrupt(basePath + u"server_cache_bindings"_q);
	CHECK(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
	CHECK(corrupt.write("bad", 3) == 3);
	corrupt.close();

	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	original->rollbackServerCacheBindingAsync(binding);
	auto reused = MakeEnrollmentStorageAccount(basePath, key);
	auto completed = false;
	auto result = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	reused->ensureServerCacheBindingAsync(
		binding, std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK(reused->serverCacheBindingRollbackBlocked());
}

TEST_CASE(CorruptServerCacheBindingMarkerRefusesWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	const auto other = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 303,
		.userIdKnown = true,
		.userId = 404,
	};
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->ensureServerCacheBinding(binding));
	const auto marker = basePath + u"server_cache_binding"_q;
	auto corruptedFiles = 0;
	for (const auto suffix : {'s', '0', '1'}) {
		const auto path = marker + suffix;
		if (!QFileInfo::exists(path)) {
			continue;
		}
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		CHECK(file.write("bad", 3) == 3);
		file.close();
		++corruptedFiles;
	}
	CHECK(corruptedFiles > 0);
	CHECK(account->checkServerCacheBinding(binding.fingerprint, binding.userId)
		  == Storage::ServerCacheBindingStatus::Unreadable);

	auto completed = false;
	auto result = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->ensureServerCacheBindingAsync(
		other, std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	if (!completed) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(completed);
	CHECK(!result);
	for (const auto suffix : {'s', '0', '1'}) {
		const auto path = marker + suffix;
		if (!QFileInfo::exists(path)) {
			continue;
		}
		QFile file(path);
		CHECK(file.open(QIODevice::ReadOnly));
		CHECK(file.readAll() == "bad");
	}
}

[[nodiscard]] bool RunServerCacheBindingRollbackRetry(int rollbackFailures,
													  bool expectSuccess) {
	QTemporaryDir directory;
	if (!directory.isValid()) {
		return false;
	}
	const auto basePath = directory.filePath(u"account/"_q);
	const auto account
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey());
	const auto stale = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	if (!account->ensureServerCacheBinding(stale)) {
		return false;
	}

	Storage::SetServerCacheBindingRollbackFailuresForTest(rollbackFailures);
	const auto resetRollbackFailures = gsl::finally(
		[] { Storage::SetServerCacheBindingRollbackFailuresForTest(0); });
	const auto loop = std::make_shared<QEventLoop>();
	const auto timeout = std::make_shared<QTimer>();
	timeout->setSingleShot(true);
	QObject::connect(timeout.get(), &QTimer::timeout, loop.get(),
					 &QEventLoop::quit);
	const auto wait =
		[loop, timeout](const std::shared_ptr<EnrollmentAsyncResult> &result) {
			if (!result->completed) {
				timeout->start(10'000);
				loop->exec();
			}
			return result->completed;
		};
	const auto first = std::make_shared<EnrollmentAsyncResult>();
	account->rollbackServerCacheBindingAsync(stale,
											 [first, loop](bool removed) {
												 first->result = removed;
												 first->completed = true;
												 loop->quit();
											 });
	if (!wait(first) || first->result
		|| !account->serverCacheBindingRollbackBlocked()) {
		return false;
	}
	const auto rollback = account->serverCacheBindingRollbackBinding();
	if (!rollback || rollback->binding.fingerprint != stale.fingerprint
		|| rollback->binding.userId != stale.userId) {
		return false;
	}
	const auto retry = std::make_shared<EnrollmentAsyncResult>();
	account->rollbackServerCacheBindingAsync(
		rollback->binding,
		[retry, loop](bool removed) {
			retry->result = removed;
			retry->completed = true;
			loop->quit();
		},
		rollback->created);
	if (!wait(retry)) {
		return false;
	}
	if (expectSuccess) {
		const auto replacement = Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = stale.fingerprint,
			.userIdKnown = true,
			.userId = 404,
		};
		if (!retry->result || account->serverCacheBindingRollbackBlocked()
			|| account->checkServerCacheBinding(stale.fingerprint, stale.userId)
				   != Storage::ServerCacheBindingStatus::None) {
			return false;
		}
		const auto login = std::make_shared<EnrollmentAsyncResult>();
		account->ensureServerCacheBindingAsync(
			replacement,
			std::make_shared<Storage::details::WriteCancellation>(),
			[login, loop](bool written) {
				login->result = written;
				login->completed = true;
				loop->quit();
			});
		return wait(login) && login->result
			   && account->checkServerCacheBinding(replacement.fingerprint,
												   replacement.userId)
					  == Storage::ServerCacheBindingStatus::Match;
	}
	const auto failedBinding = account->serverCacheBindingRollbackBinding();
	if (retry->result || !account->serverCacheBindingRollbackBlocked()
		|| account->checkServerCacheBinding(stale.fingerprint, stale.userId)
			   != Storage::ServerCacheBindingStatus::Match
		|| !failedBinding
		|| failedBinding->binding.fingerprint != stale.fingerprint
		|| failedBinding->binding.userId != stale.userId) {
		return false;
	}
	Storage::SetServerCacheBindingRollbackFailuresForTest(0);
	const auto cleanup = std::make_shared<EnrollmentAsyncResult>();
	account->rollbackServerCacheBindingAsync(stale,
											 [cleanup, loop](bool removed) {
												 cleanup->result = removed;
												 cleanup->completed = true;
												 loop->quit();
											 });
	return wait(cleanup) && cleanup->result
		   && !account->serverCacheBindingRollbackBlocked();
}

TEST_CASE(FailedServerCacheBindingRollbackRetriesOriginalBinding) {
	CHECK(RunServerCacheBindingRollbackRetry(1, true));
}

TEST_CASE(FailedServerCacheBindingRollbackRetryRemainsBlocked) {
	CHECK(RunServerCacheBindingRollbackRetry(2, false));
}

TEST_CASE(ProvisionalServerCacheBindingRollbackPrecedesSlotReuse) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto oldBinding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	const auto replacement = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 303,
		.userIdKnown = true,
		.userId = 404,
	};
	auto original = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(original->ensureServerCacheBinding(oldBinding));

	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	original->rollbackServerCacheBindingAsync(oldBinding);
	auto reused = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(reused->serverCacheBindingRollbackBlocked());
	auto completed = false;
	auto result = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	reused->ensureServerCacheBindingAsync(
		replacement, std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(result);
	CHECK(reused->checkServerCacheBinding(303, 404)
		  == Storage::ServerCacheBindingStatus::Match);
}

[[nodiscard]] bool
RunServerCacheBindingRemoval(const Fn<void(Fn<void(bool)>)> &removal) {
	auto completed = false;
	auto result = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	removal([&](bool removed) {
		result = removed;
		completed = true;
		loop.quit();
	});
	timeout.start(10'000);
	loop.exec();
	return completed && result;
}

TEST_CASE(HeldServerCacheBindingRemovalKeepsLoginInReusedSlot) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto original = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(original->ensureServerCacheBinding(binding));
	// Logout holds the removal until the caches are cleared.
	const auto removal = original->serverCacheBindingRemoval();
	original = nullptr;
	auto reused = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(reused->ensureServerCacheBinding(binding));

	CHECK(RunServerCacheBindingRemoval(removal));
	CHECK(reused->checkServerCacheBinding(101, 202)
		  == Storage::ServerCacheBindingStatus::Match);
}

TEST_CASE(ServerCacheBindingRemovalReadsBindingAfterQueuedWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto account = MakeEnrollmentStorageAccount(
		directory.filePath(u"account/"_q), MakeEnrollmentStorageKey());

	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	account->ensureServerCacheBindingAsync(
		binding, std::make_shared<Storage::details::WriteCancellation>(),
		[](bool) {});
	const auto removal = account->serverCacheBindingRemoval();
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;

	CHECK(RunServerCacheBindingRemoval(removal));
	CHECK(account->checkServerCacheBinding(101, 202)
		  == Storage::ServerCacheBindingStatus::None);
}

TEST_CASE(ServerCacheBindingWriteDoesNotWaitForRunningRemoval) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto account = MakeEnrollmentStorageAccount(
		directory.filePath(u"account/"_q), MakeEnrollmentStorageKey());
	CHECK(account->ensureServerCacheBinding(binding));
	const auto removal = account->serverCacheBindingRemoval();

	auto entered = std::promise<void>();
	auto release = std::promise<void>();
	auto released = release.get_future();
	auto releasedByCaller = false;
	Storage::SetServerCacheBindingRemovalHookForTest([&] {
		entered.set_value();
		releasedByCaller = (released.wait_for(std::chrono::seconds(5))
							== std::future_status::ready);
	});
	const auto resetHook = gsl::finally(
		[] { Storage::SetServerCacheBindingRemovalHookForTest(nullptr); });

	auto left = 2;
	auto succeeded = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	const auto done = [&](bool success) {
		succeeded = succeeded && success;
		if (!--left) {
			loop.quit();
		}
	};
	removal(done);
	const auto held = (entered.get_future().wait_for(std::chrono::seconds(5))
					   == std::future_status::ready);
	account->ensureServerCacheBindingAsync(
		binding, std::make_shared<Storage::details::WriteCancellation>(), done);
	release.set_value();
	timeout.start(10'000);
	loop.exec();

	CHECK(held);
	CHECK(releasedByCaller);
	CHECK(!left && succeeded);
	CHECK(account->checkServerCacheBinding(101, 202)
		  == Storage::ServerCacheBindingStatus::Match);
}

TEST_CASE(LoginDuringRunningServerCacheBindingRemovalKeepsBinding) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto account = MakeEnrollmentStorageAccount(
		directory.filePath(u"account/"_q), MakeEnrollmentStorageKey());
	CHECK(account->ensureServerCacheBinding(binding));
	const auto removal = account->serverCacheBindingRemoval();

	auto entered = std::promise<void>();
	auto release = std::promise<void>();
	auto released = release.get_future();
	Storage::SetServerCacheBindingRemovalHookForTest([&] {
		entered.set_value();
		released.wait();
	});
	const auto resetHook = gsl::finally(
		[] { Storage::SetServerCacheBindingRemovalHookForTest(nullptr); });

	auto completed = false;
	auto removed = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	removal([&](bool success) {
		completed = true;
		removed = success;
		loop.quit();
	});
	const auto held = (entered.get_future().wait_for(std::chrono::seconds(5))
					   == std::future_status::ready);
	// The synchronous write waits for the writer, so release from outside.
	auto releaser = std::thread([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		release.set_value();
	});
	const auto ensured = account->ensureServerCacheBinding(binding);
	releaser.join();
	timeout.start(10'000);
	loop.exec();

	CHECK(held);
	CHECK(ensured);
	CHECK(completed && removed);
	CHECK(account->checkServerCacheBinding(101, 202)
		  == Storage::ServerCacheBindingStatus::Match);
}

TEST_CASE(PostAuthAuthorizationCancellationStopsSnapshot) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	auto snapshotWrites = 0;
	auto account = MakeEnrollmentStorageAccount(
		directory.filePath(u"account/"_q), MakeEnrollmentStorageKey(), nullptr,
		nullptr, [&] {
			++snapshotWrites;
			return true;
		});
	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto result = true;
	auto completed = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	cancellation->cancel();
	account->writeMtpAuthorizationAsync(cancellation, [&](bool written) {
		result = written;
		completed = true;
		loop.quit();
	});
	timeout.start(10'000);
	loop.exec();

	CHECK(completed);
	CHECK(!result);
	CHECK_EQ(snapshotWrites, 0);
}

TEST_CASE(PostAuthAuthorizationCancellationKeepsRestartBlocked) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto previous = QByteArray("previous-authorization");
	auto config = std::shared_ptr<MTP::Config>(MakeEnrollmentConfig());
	auto account = std::make_unique<Storage::Account>(
		basePath, key, config, false, [=] { return previous; });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));
	CHECK(config->dcOptions().markAuthorized(2));

	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	auto snapshotQueued = std::atomic_bool(false);
	auto snapshotCommits = std::atomic_int(0);
	Storage::details::SetWriteBeforeCommitForTest([&] {
		if (snapshotQueued) {
			++snapshotCommits;
			cancellation->cancel();
		}
	});
	const auto resetHook = gsl::finally(
		[] { Storage::details::SetWriteBeforeCommitForTest({}); });
	auto result = true;
	auto completed = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		cancellation,
		[&]() -> std::optional<QByteArray> {
			snapshotQueued = true;
			return QByteArray("canceled-authorization");
		},
		[&](bool written) {
			result = written;
			completed = true;
			loop.quit();
		});
	timeout.start(10'000);
	loop.exec();
	Storage::details::SettleWritesForTest();
	Storage::details::SetWriteBeforeCommitForTest({});

	CHECK(completed);
	CHECK(!result);
	CHECK(snapshotCommits.load() > 0);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; });
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
	const auto restoredConfig = ReadEnrollmentConfig(basePath, key);
	CHECK(restoredConfig != nullptr);
	CHECK(restoredConfig && !restoredConfig->dcOptions().isAuthorized(2));
	restarted->readMtpDataForTest();
	CHECK_EQ(restored, previous);
}

TEST_CASE(PostAuthAuthorizationTeardownBeforeCompletionKeepsRestartBlocked) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto snapshotWrites = 0;
	auto account = std::unique_ptr<Storage::Account>();
	auto destroyed = false;
	auto completed = std::make_shared<bool>(false);
	account
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, [&] {
			  ++snapshotWrites;
			  crl::on_main([&] {
				  account.reset();
				  destroyed = true;
				  loop.quit();
			  });
			  return false;
		  });
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		crl::guard(account.get(), [completed](bool) { *completed = true; }));
	timeout.start(10'000);
	loop.exec();

	CHECK(destroyed);
	CHECK(!account);
	CHECK_EQ(snapshotWrites, 1);
	auto barrierReached = false;
	crl::on_main([&] {
		barrierReached = true;
		loop.quit();
	});
	if (!barrierReached) {
		timeout.start(10'000);
		loop.exec();
	}

	CHECK(barrierReached);
	CHECK(!*completed);
	auto restarted = MakeEnrollmentStorageAccount(basePath, key);
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

[[nodiscard]] bool RunAuthorizationWrite(
	Storage::Account &account,
	std::shared_ptr<Storage::details::WriteCancellation> cancellation) {
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto completed = false;
	auto result = false;
	account.writeMtpAuthorizationAsync(std::move(cancellation),
									   [&](bool written) {
										   result = written;
										   completed = true;
										   loop.quit();
									   });
	if (!completed) {
		timeout.start(10'000);
		loop.exec();
	}
	return completed && result;
}

[[nodiscard]] bool RunAuthorizationClear(Storage::Account &account) {
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto completed = false;
	auto result = false;
	account.clearMtpAuthorizationFailureAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		[&](bool cleared) {
			result = cleared;
			completed = true;
			loop.quit();
		});
	if (!completed) {
		timeout.start(10'000);
		loop.exec();
	}
	return completed && result;
}

[[nodiscard]] bool WriteMapSentinel(const QString &basePath) {
	Storage::details::FileWriteDescriptor file(u"map"_q, basePath, true);
	file.writeData(QByteArray("sentinel"));
	return file.finish();
}

[[nodiscard]] bool MapIsSentinel(const QString &basePath) {
	Storage::details::FileReadDescriptor stored;
	if (!Storage::details::ReadFile(stored, u"map"_q, basePath)) {
		return false;
	}
	auto persisted = QByteArray();
	stored.stream >> persisted;
	return persisted == QByteArray("sentinel");
}

TEST_CASE(WritePrefsAndMapDelayedMarksBothChanged) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto basePath = directory.filePath(u"account/"_q);
	auto account
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey());

	account->writePrefsAndMapDelayed();

	CHECK(Storage::AccountTestPeer::PrefsChanged(*account));
	CHECK(Storage::AccountTestPeer::MapChanged(*account));
}

TEST_CASE(PostAuthCurrentMapIsNotRewrittenByIntentOrClear) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	auto account
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey(),
									   nullptr, nullptr, [] { return true; });

	Storage::AccountTestPeer::MarkMapChanged(*account);
	CHECK(RunAuthorizationWrite(
		*account, std::make_shared<Storage::details::WriteCancellation>()));
	CHECK(!Storage::AccountTestPeer::MapChanged(*account));

	CHECK(WriteMapSentinel(basePath));
	CHECK(RunAuthorizationWrite(
		*account, std::make_shared<Storage::details::WriteCancellation>()));
	CHECK(MapIsSentinel(basePath));
	CHECK(RunAuthorizationClear(*account));
	CHECK(MapIsSentinel(basePath));
}

TEST_CASE(PostAuthCanceledEarlierMapWriteIsIncludedInNextIntent) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	auto account
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey(),
									   nullptr, nullptr, [] { return true; });
	Storage::AccountTestPeer::MarkMapChanged(*account);

	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWrites = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	const auto canceled
		= std::make_shared<Storage::details::WriteCancellation>();
	auto canceledCompleted = false;
	auto canceledResult = true;
	account->writeMtpAuthorizationAsync(canceled, [&](bool written) {
		canceledResult = written;
		canceledCompleted = true;
		loop.quit();
	});
	canceled->cancel();
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	timeout.start(10'000);
	loop.exec();
	timeout.stop();

	CHECK(canceledCompleted);
	CHECK(!canceledResult);
	Storage::details::SettleWritesForTest();

	CHECK(WriteMapSentinel(basePath));
	CHECK(MapIsSentinel(basePath));
	CHECK(RunAuthorizationWrite(
		*account, std::make_shared<Storage::details::WriteCancellation>()));
	CHECK(!MapIsSentinel(basePath));
}

TEST_CASE(PostAuthFailedEarlierMapWriteIsIncludedInNextIntent) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	CHECK(QDir().mkpath(basePath + u"maps"_q));
	auto account
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey(),
									   nullptr, nullptr, [] { return true; });
	Storage::AccountTestPeer::MarkMapChanged(*account);

	CHECK(!RunAuthorizationWrite(
		*account, std::make_shared<Storage::details::WriteCancellation>()));
	Storage::details::SettleWritesForTest();
	CHECK(QDir(basePath + u"maps"_q).removeRecursively());

	CHECK(WriteMapSentinel(basePath));
	CHECK(MapIsSentinel(basePath));
	CHECK(RunAuthorizationWrite(
		*account, std::make_shared<Storage::details::WriteCancellation>()));
	CHECK(!MapIsSentinel(basePath));
}

TEST_CASE(WriteBatchFailureDoesNotLeakIntoLaterSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::ClearWriteFailuresForTest();
	Storage::details::SettleWritesForTest();
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	const auto blockerPath = directory.filePath(u"not-a-directory"_q);
	const auto basePath = blockerPath + QDir::separator();
	QFile blocker(blockerPath);
	CHECK(blocker.open(QIODevice::WriteOnly));
	blocker.close();
	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	auto accepted = true;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	{
		Storage::details::WriteBatchScope scope(batch, cancellation);
		Storage::details::FileWriteDescriptor file(u"authorization"_q, basePath,
												   false);
		file.writeData(QByteArray("authorization"));
		accepted = file.finish();
	}
	auto batchDone = false;
	auto batchResult = true;
	auto batchSyncDone = false;
	auto batchSyncResult = true;
	const auto maybeQuit = [&] {
		if (batchDone && batchSyncDone) {
			loop.quit();
		}
	};
	batch->finish(accepted, [&](bool written) {
		batchResult = written;
		batchDone = true;
		maybeQuit();
	});
	Storage::details::SyncAsync(
		[&](bool written) {
			batchSyncResult = written;
			batchSyncDone = true;
			maybeQuit();
		},
		basePath);
	if (!batchDone || !batchSyncDone) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(batchDone);
	CHECK(batchSyncDone);
	CHECK(!batchResult);
	CHECK(!batchSyncResult);
	CHECK(Storage::details::HasWriteFailure(basePath));
	CHECK(Storage::details::Sync(basePath));
	CHECK(blocker.remove());

	const auto laterBatch = std::make_shared<Storage::details::WriteBatch>();
	{
		Storage::details::WriteBatchScope scope(laterBatch, nullptr);
		Storage::details::FileWriteDescriptor file(u"later-authorization"_q,
												   basePath, false);
		file.writeData(QByteArray("later-authorization"));
		CHECK(file.finish());
	}
	auto laterBatchDone = false;
	auto laterBatchResult = false;
	auto afterFailureAcknowledged = false;
	auto afterFailureResult = false;
	const auto maybeQuitAfterFailure = [&] {
		if (laterBatchDone && afterFailureAcknowledged) {
			loop.quit();
		}
	};
	laterBatch->finish(true, [&](bool written) {
		laterBatchResult = written;
		laterBatchDone = true;
		maybeQuitAfterFailure();
	});
	Storage::details::SyncAsync([&](bool written) {
		afterFailureResult = written;
		afterFailureAcknowledged = true;
		maybeQuitAfterFailure();
	});
	if (!laterBatchDone || !afterFailureAcknowledged) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(laterBatchDone);
	CHECK(laterBatchResult);
	CHECK(afterFailureAcknowledged);
	CHECK(afterFailureResult);
	CHECK(Storage::details::HasWriteFailure(basePath));
	CHECK(Storage::details::Sync());
	CHECK(Storage::details::Sync(basePath));

	Storage::details::FileWriteDescriptor retry(
		u"authorization"_q, blockerPath + QDir::separator(), false);
	retry.writeData(QByteArray("authorization-retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync());
	CHECK(Storage::details::Sync());
	CHECK(Storage::details::Sync(basePath));
	CHECK(!Storage::details::HasWriteFailure(basePath));
	CHECK(!batchResult);
}

TEST_CASE(CanceledBatchWriteDoesNotPoisonSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();
	Storage::details::ClearWriteFailuresForTest();
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	const auto basePath = directory.path() + QDir::separator();
	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	{
		Storage::details::WriteBatchScope scope(batch, cancellation);
		Storage::details::FileWriteDescriptor file(u"canceled-write"_q,
												   basePath, false);
		file.writeData(QByteArray("canceled"));
		CHECK(file.finish());
	}
	cancellation->cancel();

	CHECK(Storage::details::Sync(basePath));
	Storage::details::ClearWriteFailuresForTest();
}

TEST_CASE(BatchWriteFailureDrainedByBarrierDoesNotLeakIntoSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();
	Storage::details::ClearWriteFailuresForTest();
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	const auto blockerPath = directory.filePath(u"not-a-directory"_q);
	const auto baseA = blockerPath + QDir::separator();
	QFile blocker(blockerPath);
	CHECK(blocker.open(QIODevice::WriteOnly));
	blocker.close();
	const auto baseB = directory.filePath(u"other"_q) + QDir::separator();
	CHECK(QDir().mkpath(baseB));

	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	{
		Storage::details::WriteBatchScope scope(batch, nullptr);
		Storage::details::FileWriteDescriptor queued(u"authorization"_q, baseA,
													 false);
		queued.writeData(QByteArray("authorization"));
		CHECK(queued.finish());
	}

	Test::Unit::ClearCapturedLogs();
	Storage::details::FileWriteDescriptor barrier(u"barrier"_q, baseB, true);
	barrier.writeData(QByteArray("barrier"));
	CHECK(barrier.finish());
	const auto logs = Test::Unit::TakeCapturedLogs();
	CHECK(logs.contains(u"marking it unsynced"_q));
	CHECK(logs.contains(baseA));
	CHECK(logs.contains(u"authorization"_q));
	CHECK(Storage::details::Sync(baseA));
	CHECK(Storage::details::HasWriteFailure(baseA));
	Storage::details::ClearWriteFailuresForTest();
}

TEST_CASE(OperationFailureDrainedBySameBaseWriteDoesNotLeakIntoSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();
	Storage::details::ClearWriteFailuresForTest();
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });

	const auto basePath = directory.path() + QDir::separator();
	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	{
		Storage::details::WriteBatchScope scope(batch, nullptr);
		Storage::details::QueueFileOperation(u"failing-operation"_q, basePath,
											 [] { return false; });
	}

	Storage::details::FileWriteDescriptor barrier(u"barrier"_q, basePath, true);
	barrier.writeData(QByteArray("barrier"));
	CHECK(barrier.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(Storage::details::HasWriteFailure(basePath));
	Storage::details::ClearWriteFailuresForTest();
}

TEST_CASE(PlainWriteFailureDoesNotLeakIntoLaterSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	Storage::details::SettleWritesForTest(basePath);

	auto failed = QSemaphore();
	Storage::details::FileWriteDescriptor file(u"plain-failure"_q, basePath);
	file.setCondition([&] {
		failed.release();
		return false;
	});
	file.writeData(QByteArray("queued-write"));
	CHECK(file.finish());
	CHECK(failed.tryAcquire(1, 10'000));
	CHECK(Storage::details::Sync(basePath));
	CHECK(Storage::details::HasWriteFailure(basePath));

	Storage::details::FileWriteDescriptor retry(u"plain-failure"_q, basePath);
	retry.writeData(QByteArray("retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(!Storage::details::HasWriteFailure(basePath));
}

TEST_CASE(SynchronousWriteFailureDoesNotLeakIntoLaterSync) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	Storage::details::SettleWritesForTest(basePath);

	Storage::details::FileWriteDescriptor file(u"sync-failure"_q, basePath,
											   true);
	file.setCondition([] { return false; });
	file.writeData(QByteArray("failed-write"));
	CHECK(!file.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(Storage::details::HasWriteFailure(basePath));

	Storage::details::FileWriteDescriptor retry(u"sync-failure"_q, basePath,
												true);
	retry.writeData(QByteArray("retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(!Storage::details::HasWriteFailure(basePath));
}

TEST_CASE(NonBatchWriteDoesNotMoveAheadOfBatchForSameBase) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();

	const auto basePath = directory.path() + u"/"_q;
	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	const auto writeValue = [&](const QByteArray &value) {
		Storage::details::FileWriteDescriptor file(u"map"_q, basePath, false);
		file.writeData(value);
		return file.finish();
	};
	CHECK(writeValue(QByteArray("first")));

	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	auto accepted = true;
	{
		Storage::details::WriteBatchScope scope(batch, nullptr);
		accepted = writeValue(QByteArray("batch"));
	}
	auto batchDone = false;
	auto batchResult = false;
	batch->finish(accepted, [&](bool written) {
		batchResult = written;
		batchDone = true;
	});
	CHECK(writeValue(QByteArray("latest")));
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;

	auto syncDone = false;
	auto syncResult = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	const auto maybeQuit = [&] {
		if (batchDone && syncDone) {
			loop.quit();
		}
	};
	Storage::details::SyncAsync([&](bool written) {
		syncResult = written;
		syncDone = true;
		maybeQuit();
	});
	if (!batchDone || !syncDone) {
		timeout.start(10'000);
		loop.exec();
	}

	CHECK(batchDone);
	CHECK(batchResult);
	CHECK(syncDone);
	CHECK(syncResult);
	Storage::details::FileReadDescriptor stored;
	CHECK(Storage::details::ReadFile(stored, u"map"_q, basePath));
	auto persisted = QByteArray();
	stored.stream >> persisted;
	CHECK_EQ(persisted, QByteArray("latest"));
}

TEST_CASE(SyncWriteRemovesInterleavedQueuedWritesForSameBase) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();

	const auto basePath = directory.path() + u"/"_q;
	Storage::details::PauseWriteSchedulingForTest();
	auto paused = true;
	const auto resume = gsl::finally([&] {
		if (paused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	const auto writeValue = [&](const QByteArray &value, bool sync = false) {
		Storage::details::FileWriteDescriptor file(u"map"_q, basePath, sync);
		file.writeData(value);
		return file.finish();
	};
	CHECK(writeValue(QByteArray("first")));

	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	auto accepted = true;
	{
		Storage::details::WriteBatchScope scope(batch, nullptr);
		accepted = writeValue(QByteArray("batch"));
	}
	auto batchDone = false;
	auto batchResult = true;
	auto syncDone = false;
	auto syncResult = false;
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	const auto maybeQuit = [&] {
		if (batchDone && syncDone) {
			loop.quit();
		}
	};
	batch->finish(accepted, [&](bool written) {
		batchResult = written;
		batchDone = true;
		maybeQuit();
	});
	CHECK(writeValue(QByteArray("later")));
	CHECK(writeValue(QByteArray("synchronous"), true));
	Storage::details::ResumeWriteSchedulingForTest();
	paused = false;

	Storage::details::SyncAsync([&](bool written) {
		syncResult = written;
		syncDone = true;
		maybeQuit();
	});
	if (!batchDone || !syncDone) {
		timeout.start(10'000);
		loop.exec();
	}

	CHECK(batchDone);
	CHECK(!batchResult);
	CHECK(syncDone);
	CHECK(syncResult);
	Storage::details::FileReadDescriptor stored;
	CHECK(Storage::details::ReadFile(stored, u"map"_q, basePath));
	auto persisted = QByteArray();
	stored.stream >> persisted;
	CHECK_EQ(persisted, QByteArray("synchronous"));
}

TEST_CASE(CancelDuringCommitDoesNotBlockAndSkipsWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::SettleWritesForTest();

	const auto basePath = directory.path() + u"/"_q;
	const auto cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
	const auto batch = std::make_shared<Storage::details::WriteBatch>();
	auto hookMutex = std::mutex();
	auto hookCondition = std::condition_variable();
	auto beforeCommit = false;
	auto allowCommit = false;
	Storage::details::SetWriteBeforeCommitForTest([&] {
		auto lock = std::unique_lock(hookMutex);
		beforeCommit = true;
		hookCondition.notify_all();
		hookCondition.wait(lock, [&] { return allowCommit; });
	});
	auto resetHook = gsl::finally(
		[] { Storage::details::SetWriteBeforeCommitForTest({}); });
	auto accepted = true;
	{
		Storage::details::WriteBatchScope scope(batch, cancellation);
		Storage::details::FileWriteDescriptor file(u"map"_q, basePath, false);
		file.writeData(QByteArray("stale"));
		accepted = file.finish();
	}
	auto batchDone = false;
	auto batchWritten = true;
	batch->finish(accepted, [&](bool written) {
		batchWritten = written;
		batchDone = true;
	});
	{
		auto lock = std::unique_lock(hookMutex);
		const auto reached = hookCondition.wait_for(
			lock, std::chrono::seconds(10), [&] { return beforeCommit; });
		CHECK(reached);
	}
	auto cancelReturned = false;
	auto cancelThread = std::thread([&] {
		cancellation->cancel();
		const auto lock = std::lock_guard(hookMutex);
		cancelReturned = true;
		hookCondition.notify_all();
	});
	{
		auto lock = std::unique_lock(hookMutex);
		const auto returned = hookCondition.wait_for(
			lock, std::chrono::seconds(1), [&] { return cancelReturned; });
		CHECK(returned);
	}
	Storage::details::FileWriteDescriptor replacement(u"map"_q, basePath,
													  false);
	replacement.writeData(QByteArray("replacement"));
	CHECK(replacement.finish());
	{
		const auto lock = std::lock_guard(hookMutex);
		allowCommit = true;
		hookCondition.notify_all();
	}
	cancelThread.join();
	Storage::details::SettleWritesForTest();
	Storage::details::SetWriteBeforeCommitForTest({});
	QCoreApplication::processEvents();
	CHECK(batchDone);
	CHECK(!batchWritten);
	Storage::details::FileReadDescriptor stored;
	CHECK(Storage::details::ReadFile(stored, u"map"_q, basePath));
	auto persisted = QByteArray();
	stored.stream >> persisted;
	CHECK_EQ(persisted, QByteArray("replacement"));
}

TEST_CASE(PostAuthAuthorizationCommitFailureKeepsSessionClosed) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.path() + u"account/"_q;
	auto writes = 0;
	auto account = MakeEnrollmentStorageAccount(
		basePath, MakeEnrollmentStorageKey(), nullptr, nullptr, [&] {
			++writes;
			return false;
		});
	auto published = false;
	auto failed = false;
	const auto result = Main::details::CommitPostAuthMtpAuthorization(
		account.get(), [&] { published = true; },
		[&] { failed = account->writeMtpAuthorizationFailure(); });

	CHECK(!result);
	CHECK_EQ(writes, 1);
	CHECK(!published);
	CHECK(failed);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restarted
		= MakeEnrollmentStorageAccount(basePath, MakeEnrollmentStorageKey());
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(PostAuthAuthorizationSyncFailureKeepsSessionClosed) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto previous = QByteArray("previous-authorization");
	auto account
		= MakeEnrollmentStorageAccount(basePath, key, [=] { return previous; });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));

	const auto resetFailures = gsl::finally([] {
		Storage::details::SetWriteSyncFailsForTest(false);
		Storage::details::ClearWriteFailuresForTest();
	});
	auto published = false;
	auto completed = false;
	auto failure = std::optional<Storage::MtpAuthorizationWriteFailure>();
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	account->writeMtpAuthorizationAsync(
		std::make_shared<Storage::details::WriteCancellation>(),
		[]() -> std::optional<QByteArray> {
			// The intent is durable by now, the disk fills up after it.
			Storage::details::SetWriteSyncFailsForTest(true);
			return QByteArray("unsynced-authorization");
		},
		[&](bool written) {
			published = written;
			completed = true;
			loop.quit();
		},
		[&](Storage::MtpAuthorizationWriteFailure stage) { failure = stage; });
	timeout.start(10'000);
	loop.exec();
	Storage::details::SettleWritesForTest();
	Storage::details::SetWriteSyncFailsForTest(false);

	CHECK(completed);
	CHECK(!published);
	CHECK(failure == Storage::MtpAuthorizationWriteFailure::Snapshot);
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restored = QByteArray();
	auto restarted = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; });
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
	restarted->readMtpDataForTest();
	CHECK_EQ(restored, previous);
}

TEST_CASE(CleanTeardownAuthorizationCommitFailureKeepsLastState) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.path() + u"account/"_q;
	const auto key = MakeEnrollmentStorageKey();
	const auto serialized = QByteArray("last-durable-auth-key");
	auto account = MakeEnrollmentStorageAccount(
		basePath, key, [serialized] { return serialized; }, nullptr,
		[] { return false; });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));

	auto published = false;
	auto blocked = false;
	const auto result = Main::details::CommitTeardownMtpAuthorization(
		account.get(), [&] { published = true; },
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
		basePath, key, [] { return QByteArray(); },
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
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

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
			basePath, key, std::move(config), false,
			[serialized] { return serialized; }, nullptr, nullptr, QString(),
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
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; }, nullptr, QString(),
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
		[&] { cleanupCompleted = QFile::remove(cleanupCanaryPath); },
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
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; }, nullptr, QString(),
		databasePath, true, true);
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
		[&] { cleanupCompleted = QFile::remove(cleanupCanaryPath); },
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
	const auto authorization
		= directory.path() + u"/tdata/"_q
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

	restored.clear();
	auto finalRestart = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); },
		[&](const QByteArray &value) { restored = value; }, nullptr, QString(),
		databasePath, true, true);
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
		[] {}, [] { return true; },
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

TEST_CASE(ForgetServerCompletesWithMismatchedCacheBinding) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	CHECK(QDir().mkpath(basePath));
	const auto key = MakeEnrollmentStorageKey();
	const auto pinFingerprint
		= MakeEnrollmentConfig()->dcOptions().customServer().key->fingerprint();
	const auto pinBinding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = pinFingerprint,
		.userIdKnown = true,
		.userId = 4242,
	};
	const auto cachedBinding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = pinFingerprint ^ 1,
		.userIdKnown = true,
		.userId = 5252,
	};
	auto account = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray("old-server-auth-key"); });
	CHECK(account->writeMtpConfig(true));
	CHECK(account->writeMtpData(true));
	CHECK(account->ensureServerCacheBinding(cachedBinding));

	CHECK(account->beginServerForget(pinBinding));
	CHECK(!account->serverForgetPending());
	CHECK(account->checkServerCacheBinding(cachedBinding.fingerprint,
										   cachedBinding.userId)
		  == Storage::ServerCacheBindingStatus::Match);
	CHECK(ReadEnrollmentConfig(basePath, key) == nullptr);
}

TEST_CASE(CorruptServerCacheBindingMarkerRefusesForget) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto key = MakeEnrollmentStorageKey();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 101,
		.userIdKnown = true,
		.userId = 202,
	};
	auto account = MakeEnrollmentStorageAccount(basePath, key);
	CHECK(account->ensureServerCacheBinding(binding));
	const auto marker = basePath + u"server_cache_binding"_q;
	auto corruptedFiles = 0;
	for (const auto suffix : {'s', '0', '1'}) {
		const auto path = marker + suffix;
		if (!QFileInfo::exists(path)) {
			continue;
		}
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
		CHECK(file.write("bad", 3) == 3);
		file.close();
		++corruptedFiles;
	}
	CHECK(corruptedFiles > 0);

	CHECK(!account->beginServerForget(binding));
	CHECK(account->serverForgetPending());
	CHECK(!account->completeServerForgetForTest(key));
	CHECK(account->serverForgetPending());
}

TEST_CASE(ForgetServerKeepsTombstoneAfterEarlierFailedWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto databasePath = directory.filePath(u"database/"_q);
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(databasePath));

	const auto key = MakeEnrollmentStorageKey();
	const auto fingerprint
		= MakeEnrollmentConfig()->dcOptions().customServer().key->fingerprint();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = fingerprint,
		.userIdKnown = true,
		.userId = 4242,
	};
	auto account
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, nullptr,
									   QString(), databasePath, true);
	account->setServerForgetInterruptionForTest(1);
	CHECK(!account->beginServerForget(binding));
	CHECK(account->serverForgetPending());
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });
	{
		auto failing = Storage::details::FileWriteDescriptor(u"forget-probe"_q,
															 basePath);
		failing.setCondition([] { return false; });
		failing.writeData(QByteArray("queued-write"));
	}
	const auto tombstone = directory.path() + u"/tdata/server_forget_"_q
						   + Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(QFile::exists(tombstone + 's'));
	{
		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		auto reported = false;
		auto reportedResult = true;
		Storage::details::SyncAsync(
			[&](bool written) {
				reportedResult = written;
				reported = true;
				loop.quit();
			},
			basePath);
		if (!reported) {
			timeout.start(10'000);
			loop.exec();
		}
		CHECK(reported);
		CHECK(!reportedResult);
		CHECK(!account->completeServerForgetForTest(key));
		CHECK(account->serverForgetPending());
		CHECK(QFile::exists(tombstone + 's'));
		CHECK(Storage::details::HasWriteFailure(basePath));
	}
	account.reset();

	auto restarted
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, nullptr,
									   QString(), databasePath, true);
	CHECK(restarted->serverForgetPending());
	CHECK(Storage::details::Sync(basePath));
	CHECK(Storage::details::HasWriteFailure(basePath));
	Storage::details::FileWriteDescriptor retry(u"forget-probe"_q, basePath);
	retry.writeData(QByteArray("forget-probe-retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(!Storage::details::HasWriteFailure(basePath));
}

TEST_CASE(ServerReenrollmentKeepsTombstoneAfterEarlierFailedWrite) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto databasePath = directory.filePath(u"database/"_q);
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(databasePath));

	const auto key = MakeEnrollmentStorageKey();
	auto account
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, nullptr,
									   QString(), databasePath, true);
	CHECK(account->writeServerReenrollmentTombstone());
	CHECK(account->serverReenrollmentPending());
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWriteScheduling = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	{
		auto failing = Storage::details::FileWriteDescriptor(
			u"reenrollment-probe"_q, basePath);
		failing.setCondition([] { return false; });
		failing.writeData(QByteArray("queued-write"));
	}
	CHECK(!Storage::details::Sync(basePath));
	CHECK(Storage::details::Sync(basePath));
	CHECK(Storage::details::HasWriteFailure(basePath));
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;

	const auto enrollment = account->startServerReenrollmentForTest(key);
	CHECK(enrollment != nullptr);
	if (enrollment) {
		CHECK(enrollment->dcOptions().blocked());
		CHECK(!enrollment->hasCustomServer());
	}
	CHECK(account->serverReenrollmentPending());
	const auto tombstone = directory.path() + u"/tdata/server_reenrollment_"_q
						   + Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(QFile::exists(tombstone + 's'));
	account.reset();
	Storage::details::FileWriteDescriptor retry(u"reenrollment-probe"_q,
												basePath);
	retry.writeData(QByteArray("reenrollment-probe-retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync(basePath));
	CHECK(!Storage::details::HasWriteFailure(basePath));

	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto reported = false;
	auto reportedResult = true;
	Storage::details::SyncAsync(
		[&](bool written) {
			reportedResult = written;
			reported = true;
			loop.quit();
		},
		basePath);
	if (!reported) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(reported);
	CHECK(reportedResult);
	CHECK(Storage::details::Sync(basePath));
}

TEST_CASE(ServerCleanupKeepsTombstonesWhenQueuedWriteFails) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto key = MakeEnrollmentStorageKey();
	const auto reenrollmentBasePath = directory.filePath(u"reenrollment/"_q);
	const auto reenrollmentDatabasePath
		= directory.filePath(u"reenrollment-database/"_q);
	CHECK(QDir().mkpath(reenrollmentBasePath));
	CHECK(QDir().mkpath(reenrollmentDatabasePath));
	auto reenrollment = MakeEnrollmentStorageAccount(
		reenrollmentBasePath, key, nullptr, nullptr, nullptr, QString(),
		reenrollmentDatabasePath, true);
	CHECK(reenrollment->writeServerReenrollmentTombstone());
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWriteScheduling = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	{
		auto failing = Storage::details::FileWriteDescriptor(
			u"reenrollment-probe"_q, reenrollmentBasePath);
		failing.setCondition([] { return false; });
		failing.writeData(QByteArray("queued-write"));
	}
	CHECK(!reenrollment->completeServerReenrollment());
	CHECK(reenrollment->serverReenrollmentPending());
	const auto reenrollmentTombstone
		= directory.path() + u"/tdata/server_reenrollment_"_q
		  + Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(QFile::exists(reenrollmentTombstone + 's'));

	const auto forgetBasePath = directory.filePath(u"forget/"_q);
	const auto forgetDatabasePath = directory.filePath(u"forget-database/"_q);
	CHECK(QDir().mkpath(forgetBasePath));
	CHECK(QDir().mkpath(forgetDatabasePath));
	auto forget = MakeEnrollmentStorageAccount(forgetBasePath, key, nullptr,
											   nullptr, nullptr, QString(),
											   forgetDatabasePath, true);
	const auto fingerprint
		= MakeEnrollmentConfig()->dcOptions().customServer().key->fingerprint();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = fingerprint,
		.userIdKnown = true,
		.userId = 4242,
	};
	forget->setServerForgetInterruptionForTest(1);
	CHECK(!forget->beginServerForget(binding));
	{
		auto failing = Storage::details::FileWriteDescriptor(u"forget-probe"_q,
															 forgetBasePath);
		failing.setCondition([] { return false; });
		failing.writeData(QByteArray("queued-write"));
	}
	CHECK(!forget->completeServerForgetForTest(key));
	CHECK(forget->serverForgetPending());
	const auto forgetTombstone
		= directory.path() + u"/tdata/server_forget_"_q
		  + Storage::details::ToFilePart(Storage::FileKey(0));
	CHECK(QFile::exists(forgetTombstone + 's'));

	const auto syncReportsSuccess = [](const QString &basePath) {
		auto loop = QEventLoop();
		auto timeout = QTimer();
		timeout.setSingleShot(true);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		auto reported = false;
		auto result = true;
		Storage::details::SyncAsync(
			[&](bool written) {
				result = written;
				reported = true;
				loop.quit();
			},
			basePath);
		if (!reported) {
			timeout.start(10'000);
			loop.exec();
		}
		return reported && result;
	};
	CHECK(syncReportsSuccess(reenrollmentBasePath));
	CHECK(Storage::details::Sync(reenrollmentBasePath));
	CHECK(Storage::details::HasWriteFailure(reenrollmentBasePath));
	CHECK(syncReportsSuccess(forgetBasePath));
	CHECK(Storage::details::Sync(forgetBasePath));
	CHECK(Storage::details::HasWriteFailure(forgetBasePath));
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	Storage::details::FileWriteDescriptor reenrollmentRetry(
		u"reenrollment-probe"_q, reenrollmentBasePath);
	reenrollmentRetry.writeData(QByteArray("reenrollment-probe-retry"));
	CHECK(reenrollmentRetry.finish());
	CHECK(Storage::details::Sync(reenrollmentBasePath));
	CHECK(!Storage::details::HasWriteFailure(reenrollmentBasePath));
	Storage::details::FileWriteDescriptor forgetRetry(u"forget-probe"_q,
													  forgetBasePath);
	forgetRetry.writeData(QByteArray("forget-probe-retry"));
	CHECK(forgetRetry.finish());
	CHECK(Storage::details::Sync(forgetBasePath));
	CHECK(!Storage::details::HasWriteFailure(forgetBasePath));
}

TEST_CASE(ForgetServerIgnoresFailedWriteOfAnotherAccount) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto failingBasePath = directory.filePath(u"failing/"_q);
	const auto basePath = directory.filePath(u"account/"_q);
	const auto databasePath = directory.filePath(u"database/"_q);
	CHECK(QDir().mkpath(failingBasePath));
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(databasePath));

	const auto key = MakeEnrollmentStorageKey();
	const auto fingerprint
		= MakeEnrollmentConfig()->dcOptions().customServer().key->fingerprint();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = fingerprint,
		.userIdKnown = true,
		.userId = 4242,
	};
	Storage::details::PauseWriteSchedulingForTest();
	const auto resumeWriteScheduling = gsl::finally(
		[] { Storage::details::ResumeWriteSchedulingForTest(); });
	{
		auto failing = Storage::details::FileWriteDescriptor(u"forget-probe"_q,
															 failingBasePath);
		failing.setCondition([] { return false; });
		failing.writeData(QByteArray("queued-write"));
	}
	CHECK(!Storage::details::Sync());
	CHECK(Storage::details::HasWriteFailure(failingBasePath));

	auto account
		= MakeEnrollmentStorageAccount(basePath, key, nullptr, nullptr, nullptr,
									   QString(), databasePath, true);
	CHECK(account->beginServerForget(binding));
	CHECK(!account->serverForgetPending());
	account.reset();

	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto reported = false;
	auto reportedResult = true;
	Storage::details::SyncAsync(
		[&](bool written) {
			reportedResult = written;
			reported = true;
			loop.quit();
		},
		failingBasePath);
	if (!reported) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(reported);
	CHECK(reportedResult);
	CHECK(Storage::details::Sync(failingBasePath));
	CHECK(Storage::details::HasWriteFailure(failingBasePath));
	Storage::details::FileWriteDescriptor retry(u"forget-probe"_q,
												failingBasePath);
	retry.writeData(QByteArray("forget-probe-retry"));
	CHECK(retry.finish());
	CHECK(Storage::details::Sync(failingBasePath));
	CHECK(!Storage::details::HasWriteFailure(failingBasePath));
}

TEST_CASE(AuthorizationFailureMarkerRemovalIsAccountScoped) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	Storage::details::ClearWriteFailuresForTest();

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto accountABasePath = directory.filePath(u"account-a/"_q);
	const auto accountBBasePath = directory.filePath(u"account-b/"_q);
	CHECK(QDir().mkpath(accountABasePath));
	CHECK(QDir().mkpath(accountBBasePath));

	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	const auto syncAsync = [&](const QString &basePath) {
		auto completed = false;
		auto result = false;
		Storage::details::SyncAsync(
			[&](bool written) {
				result = written;
				completed = true;
				loop.quit();
			},
			basePath);
		if (!completed) {
			timeout.start(10'000);
			loop.exec();
		}
		CHECK(completed);
		return completed && result;
	};
	syncAsync(QString());

	auto accountB = MakeEnrollmentStorageAccount(accountBBasePath,
												 MakeEnrollmentStorageKey());
	CHECK(accountB->writeMtpAuthorizationFailure());
	const auto markerPath
		= accountBBasePath + u"mtp_authorization_write_faileds"_q;
	CHECK(QFile::remove(markerPath));
	CHECK(QDir().mkpath(markerPath));

	auto clearCompleted = false;
	auto clearResult = true;
	accountB->clearMtpAuthorizationFailureAsync([&](bool cleared) {
		clearResult = cleared;
		clearCompleted = true;
		loop.quit();
	});
	if (!clearCompleted) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(clearCompleted);
	CHECK(!clearResult);

	CHECK(syncAsync(accountABasePath));
	CHECK(syncAsync(accountBBasePath));
	CHECK(!Storage::details::HasWriteFailure(accountABasePath));
	CHECK(Storage::details::HasWriteFailure(accountBBasePath));
	Storage::details::ClearWriteFailuresForTest();
}

TEST_CASE(LogoutConfigWriteFailureKeepsAccountClosedAfterRestart) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	CHECK(QDir().mkpath(basePath));
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(basePath, key);

	Storage::SetMtpConfigWriteFailuresForTest(1);
	const auto restoreConfigFailures
		= gsl::finally([] { Storage::SetMtpConfigWriteFailuresForTest(0); });

	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto reported = false;
	auto reportedResult = true;
	account->writeMtpConfigAsync([&](bool written) {
		reportedResult = written;
		reported = true;
		loop.quit();
	});
	if (!reported) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(reported);
	CHECK(!reportedResult);
	CHECK(account->writeMtpAuthorizationFailure());
	CHECK(account->mtpAuthorizationWriteFailed());
	account.reset();

	auto restarted = MakeEnrollmentStorageAccount(basePath, key);
	restarted->readMtpAuthorizationFailureMarkerForTest();
	CHECK(restarted->mtpAuthorizationWriteFailed());
}

TEST_CASE(MtpConfigAndDataAsyncReportsCommitFailure) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account"_q) + QDir::separator();
	const auto dataPath = directory.filePath(u"tdata"_q) + QDir::separator();
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(dataPath));
	auto account = MakeEnrollmentStorageAccount(
		basePath, MakeEnrollmentStorageKey(),
		[] { return QByteArray("authorization"); });

	Storage::details::ClearWriteFailuresForTest();
	Storage::details::SettleWritesForTest();
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWrites = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	const auto clearWriteFailures = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
			writesPaused = false;
		}
		Storage::details::SettleWritesForTest();
		Storage::details::ClearWriteFailuresForTest();
	});
	Storage::SetMtpDataCommitFailuresForTest(1);
	const auto restoreDataFailures
		= gsl::finally([] { Storage::SetMtpDataCommitFailuresForTest(0); });
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto completed = false;
	auto result = true;
	account->writeMtpConfigAndDataAsync([&](bool written) {
		result = written;
		completed = true;
		loop.quit();
	});
	CHECK(!completed);

	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	if (!completed) {
		timeout.start(10'000);
		loop.exec();
	}
	CHECK(completed);
	CHECK(!result);
	CHECK(!account->hasStoredCustomServer());
	CHECK(Storage::details::Sync(dataPath));
	CHECK(Storage::details::HasWriteFailure(dataPath));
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

TEST_CASE(ForgetServerPreservesCacheBindingWhenConfigIsMissing) {
	QTemporaryDir directory;
	CHECK(directory.isValid());

	const auto previousWorkingDir = QDir::currentPath();
	QDir::setCurrent(directory.path());
	const auto restoreWorkingDir
		= gsl::finally([&] { QDir::setCurrent(previousWorkingDir); });

	const auto basePath = directory.filePath(u"account/"_q);
	const auto databasePath = directory.filePath(u"database/"_q);
	CHECK(QDir().mkpath(basePath));
	CHECK(QDir().mkpath(databasePath));
	const auto key = MakeEnrollmentStorageKey();
	auto fingerprint = uint64(0);
	{
		auto config = MakeEnrollmentConfig();
		CHECK(config->dcOptions().markAuthorized(2));
		fingerprint = config->dcOptions().customServer().key->fingerprint();
		auto account = std::make_unique<Storage::Account>(
			basePath, key, std::move(config), false,
			[] { return QByteArray("old-server-auth-key"); }, nullptr, nullptr,
			QString(), databasePath);
		CHECK(account->writeMtpConfig(true));
		CHECK(account->writeMtpData(true));
		CHECK(account->ensureServerCacheBinding(Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = fingerprint,
			.userIdKnown = true,
			.userId = 4242,
		}));
	}
	for (const auto postfix : {'s', '0', '1'}) {
		QFile::remove(basePath + u"config"_q + QChar(postfix));
	}

	auto restarted = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); }, {}, nullptr, QString(),
		databasePath);
	const auto prefsKey = ReadEnrollmentPrefsKey(basePath, key);
	CHECK(prefsKey.has_value());
	if (prefsKey) {
		Storage::AccountTestPeer::ReadPrefs(*restarted, *prefsKey);
	}
	Storage::AccountTestPeer::ReadStoredCustomServerPin(*restarted);
	CHECK(restarted->hasStoredCustomServer());
	CHECK(ReadEnrollmentConfig(basePath, key) == nullptr);
	CHECK(restarted->checkServerCacheBinding(fingerprint, 4242)
		  == Storage::ServerCacheBindingStatus::Match);

	CHECK(restarted->beginServerForget(Storage::ServerCacheBinding{
		.fingerprintKnown = false,
		.fingerprint = 0,
		.userIdKnown = true,
		.userId = 4242,
	}));
	CHECK(!restarted->serverForgetPending());
	CHECK(!restarted->hasStoredCustomServer());
	CHECK(restarted->checkServerCacheBinding(fingerprint, 4242)
		  == Storage::ServerCacheBindingStatus::Match);
	restarted.reset();

	auto nextRestart = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray(); }, {}, nullptr, QString(),
		databasePath);
	CHECK(!nextRestart->serverForgetPending());
	CHECK(nextRestart->checkServerCacheBinding(fingerprint, 4242)
		  == Storage::ServerCacheBindingStatus::Match);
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

TEST_CASE(QueuedMarkerRestoreIsNotCoalescedWithLaterReplacement) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	auto order = std::vector<int>();
	const auto record = [&](int step) {
		return [&order, step] {
			order.push_back(step);
			return true;
		};
	};

	Storage::details::PauseWriteSchedulingForTest();
	Storage::details::FileWriteDescriptor older(u"replacement"_q, basePath,
												false);
	older.setCondition(record(1));
	older.writeData(QByteArray("older"));
	CHECK(older.finish());

	auto batch = std::make_shared<Storage::details::WriteBatch>();
	auto cancellation = std::make_shared<Storage::details::WriteCancellation>();
	{
		Storage::details::WriteBatchScope scope(batch, cancellation);
		Storage::details::QueueFileOperation(u"marker"_q, basePath, record(2));
	}
	batch->finish(true, [](bool) {});

	Storage::details::FileWriteDescriptor newer(u"replacement"_q, basePath,
												false);
	newer.setCondition(record(3));
	newer.writeData(QByteArray("newer"));
	CHECK(newer.finish());

	Storage::details::ResumeWriteSchedulingForTest();
	Storage::details::SettleWritesForTest();
	const auto expected = std::vector<int>{1, 2, 3};
	CHECK(order == expected);
}

TEST_CASE(ReplacementSyncWriteLandsAfterQueuedMarkerRestore) {
	QTemporaryDir directory;
	CHECK(directory.isValid());
	const auto basePath = directory.path() + QDir::separator();
	const auto key = MakeEnrollmentStorageKey();
	auto account = MakeEnrollmentStorageAccount(
		basePath, key, [] { return QByteArray("replacement-authorization"); });
	CHECK(!account->mtpAuthorizationFailureMarkerPresent());

	Storage::details::PauseWriteSchedulingForTest();
	account->writeMtpAuthorizationFailureAsync([](bool) {});
	CHECK(account->writeMtpData(true));
	CHECK(account->mtpAuthorizationFailureMarkerPresent());
	Storage::details::ResumeWriteSchedulingForTest();
	Storage::details::SettleWritesForTest();
}

} // namespace
