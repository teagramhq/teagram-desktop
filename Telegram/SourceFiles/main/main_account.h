/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/mtp_instance.h"
#include "base/weak_ptr.h"
#include "rpl/event_stream.h"
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
#include "storage/storage_account.h"
#endif

#include <atomic>
#include <optional>

class QTimer;

namespace Storage {
class Account;
class Domain;
namespace details {
class WriteCancellation;
} // namespace details
enum class StartResult : uchar;
} // namespace Storage

namespace MTP {
class AuthKey;
class Config;
} // namespace MTP

namespace Intro::details {
class ServerEndpointRefreshDiscovery;
} // namespace Intro::details

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
namespace Tests {
class AccountLifecycleRegressionAccess;
} // namespace Tests
#endif

namespace Main {

namespace details {
enum class ServerReenrollmentPrompt;
struct PendingSessionCreation;
} // namespace details

class Domain;
class Session;
class SessionSettings;
class AppConfig;

struct PendingSignupInvite {
	QString secret;
	QString discoveryOrigin;
};

class Account final : public base::has_weak_ptr {
public:
	Account(not_null<Domain*> domain, const QString &dataName, int index);
	~Account();

	[[nodiscard]] Domain &domain() const {
		return *_domain;
	}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	friend class ::Tests::AccountLifecycleRegressionAccess;
#endif

	[[nodiscard]] Storage::Domain &domainLocal() const;

	[[nodiscard]] Storage::StartResult legacyStart(
		const QByteArray &passcode);
	[[nodiscard]] std::unique_ptr<MTP::Config> prepareToStart(
		std::shared_ptr<MTP::AuthKey> localKey);
	void prepareToStartAdded(
		std::shared_ptr<MTP::AuthKey> localKey);
	void start(std::unique_ptr<MTP::Config> config);

	[[nodiscard]] uint64 willHaveSessionUniqueId(MTP::Config *config) const;
	[[nodiscard]] bool storedSessionRestorePending() const {
		return _storedSessionRestorePending;
	}
	[[nodiscard]] bool authorizationResetPending() const {
		return _authorizationResetWritesPending != 0;
	}
	[[nodiscard]] bool sessionCreationPending() const {
		return bool(_pendingSessionCreation);
	}
	[[nodiscard]] bool sessionPending() const {
		return sessionCreationPending() || storedSessionRestorePending();
	}
	// The user a session is being created or restored for, if any.
	[[nodiscard]] UserId pendingSessionUserId() const;
	// The user of a failed attempt or a blocked start that may still be
	// stored in this slot without a durable failure marker.
	[[nodiscard]] UserId unclosedUserId() const { return _unclosedUserId; }
	// Fires while the attempt is still unwinding, so react on_main.
	[[nodiscard]] rpl::producer<> pendingSessionCleared() const {
		return _pendingSessionCleared.events();
	}
	[[nodiscard]] bool serverReenrollmentQueued() const {
		return _serverReenrollmentsQueued != 0;
	}
	// A server wipe, queued or still awaiting confirmation, ends in a
	// restart that drops whatever was handed to this slot.
	[[nodiscard]] bool serverWipeExpected() const {
		return serverReenrollmentQueued() || _serverCacheBindingMismatchPending;
	}
	bool createSession(
		const MTPUser &user,
		std::unique_ptr<SessionSettings> settings = nullptr);
	bool createSession(
		UserId id,
		QByteArray serialized,
		int streamVersion,
		std::unique_ptr<SessionSettings> settings);
	void createSessionAsync(const MTPUser &user,
							std::unique_ptr<SessionSettings> settings,
							Fn<void(bool)> done);
	void cancelPendingSessionCreation();

	void logOut();
	void forcedLogOut();
	[[nodiscard]] bool loggingOut() const;

	[[nodiscard]] AppConfig &appConfig() const {
		Expects(_appConfig != nullptr);

		return *_appConfig;
	}

	[[nodiscard]] Storage::Account &local() const {
		return *_local;
	}

	[[nodiscard]] bool sessionExists() const;
	[[nodiscard]] Session &session() const;
	[[nodiscard]] Session *maybeSession() const;
	[[nodiscard]] bool destroyingSession() const;
	[[nodiscard]] rpl::producer<Session*> sessionValue() const;
	[[nodiscard]] rpl::producer<Session*> sessionChanges() const;
	[[nodiscard]] rpl::producer<> sessionRestored() const;
	[[nodiscard]] rpl::producer<> sessionRestoreFailed() const;

	[[nodiscard]] MTP::Instance &mtp() const {
		return *_mtp;
	}
	[[nodiscard]] rpl::producer<not_null<MTP::Instance*>> mtpValue() const;

	// Each time the main session changes a new copy of the pointer is fired.
	// This allows to resend the requests that were not requiring auth, and
	// which could be forgotten without calling .done() or .fail() because
	// of the main dc changing.
	[[nodiscard]] auto mtpMainSessionValue() const
		-> rpl::producer<not_null<MTP::Instance*>>;

	// Set from legacy storage.
	void setLegacyMtpKey(std::shared_ptr<MTP::AuthKey> key);

	void setMtpMainDcId(MTP::DcId mainDcId);
	void setSessionUserId(UserId userId);
	[[nodiscard]] UserId takeSessionUserId();
	void setSessionFromStorage(
		std::unique_ptr<SessionSettings> data,
		QByteArray &&selfSerialized,
		int32 selfStreamVersion);
	[[nodiscard]] SessionSettings *getSessionSettings();
	[[nodiscard]] rpl::producer<> mtpNewSessionCreated() const;
	[[nodiscard]] rpl::producer<MTPUpdates> mtpUpdates() const;
	[[nodiscard]] rpl::producer<> serverCacheBindingMismatch() const;
	[[nodiscard]] bool serverCacheBindingMismatchPending() const {
		return _serverCacheBindingMismatchPending;
	}

	// Serialization.
	[[nodiscard]] QByteArray serializeMtpAuthorization() const;
	[[nodiscard]] QByteArray serializeMtpAuthorization(UserId userId) const;
	void setMtpAuthorization(const QByteArray &serialized);
	// Write the wipe intent before stopping the pinned account. The next
	// launch owns the destructive cleanup and only then returns to enrollment.
	[[nodiscard]] bool
	beginServerReenrollment(details::ServerReenrollmentPrompt prompt,
							bool accepted, Fn<void(bool)> done);

	void suggestMainDcId(MTP::DcId mainDcId);
	void destroyStaleAuthorizationKeys();

	void setHandleLoginCode(Fn<void(QString)> callback);
	void handleLoginCode(const QString &code) const;
	void setPendingSignupInvite(PendingSignupInvite invite);
	[[nodiscard]] PendingSignupInvite takePendingSignupInvite();

#ifdef TDESKTOP_UNIT_TESTS
	[[nodiscard]] static QString storageBasePathForTest(
		const QString &dataName,
		int index);
	[[nodiscard]] static QString storageTempPathForTest(
		const QString &dataName,
		int index);
	[[nodiscard]] static QString storageDatabasePathForTest(
		const QString &dataName,
		int index);
	[[nodiscard]] bool startedUnenrolledForTest() const;
#endif

	[[nodiscard]] rpl::lifetime &lifetime() {
		return _lifetime;
	}

private:
	static constexpr auto kDefaultSaveDelay = crl::time(1000);
	enum class DestroyReason {
		Quitting,
		LoggedOut,
	};

#ifdef TDESKTOP_UNIT_TESTS
	template <typename Type>
	struct UnitTestNoopDeleter {
		void operator()(Type *) const noexcept {
		}
	};
	template <typename Type>
	using Owned = std::unique_ptr<Type, UnitTestNoopDeleter<Type>>;
#else
	template <typename Type>
	using Owned = std::unique_ptr<Type>;
#endif

	bool startMtp(
		std::unique_ptr<MTP::Config> config,
		bool startPaused = false);
	bool createSession(
		const MTPUser &user,
		QByteArray serialized,
		int streamVersion,
		std::unique_ptr<SessionSettings> settings);
	bool createSession(
		const MTPUser &user, QByteArray serialized, int streamVersion,
		std::unique_ptr<SessionSettings> settings, Fn<void(bool)> done,
		bool retryCacheBindingRollback = true,
		std::shared_ptr<details::PendingSessionCreation> replacingPending
		= nullptr);
	void watchProxyChanges();
	void watchSessionChanges();
	bool checkForUpdates(const MTP::Response &message);
	bool checkForNewSession(const MTP::Response &message);

	void destroyMtpKeys(MTP::AuthKeysList &&keys);
	void discardStaleAuthorizationState();
	[[nodiscard]] bool isCurrent(
		const std::shared_ptr<details::PendingSessionCreation> &pending) const;
	[[nodiscard]] bool isCurrentAuthorizationSnapshot(
		const std::shared_ptr<details::PendingSessionCreation> &pending) const;
	[[nodiscard]] bool pendingAuthorizationFailureApplies(
		const std::shared_ptr<details::PendingSessionCreation> &pending) const;
	void applyPendingAuthorizationFailure(
		const std::shared_ptr<details::PendingSessionCreation> &pending);
	[[nodiscard]] bool handlePendingAuthorizationFailure(
		const std::shared_ptr<details::PendingSessionCreation> &pending);
	void rollbackPendingServerCacheBinding(
		const std::shared_ptr<details::PendingSessionCreation> &pending);
	[[nodiscard]] bool authorizationStateMatchesCurrentPin(
		const std::optional<MTP::CustomServer> &pin) const;
	[[nodiscard]] bool
	isCurrentAuthorizationReset(uint64 generation,
								const MTP::Instance *instance,
								const MTP::CustomServer &pin) const;
	void resetAuthorizationKeys(UserId sessionUserId = UserId());
	[[nodiscard]] MTP::ServerEndpointRefreshEligibility
	serverEndpointRefreshEligibility(const MTP::CustomServer &pin) const;
	[[nodiscard]] bool canRefreshServerEndpoint() const;
	void requestServerEndpointRefresh(MTP::ShiftedDcId shiftedDcId);
	void serverEndpointRefreshDiscovered(MTP::ServerDiscoveryResult result);
	void serverEndpointVerificationFinished(
		MTP::EndpointVerificationConfigResult verification);
	void scheduleServerEndpointRefreshRetry();
	void cancelServerEndpointRefresh();

	[[nodiscard]] UserId loggedOutUserId();
	void loggedOut(UserId sessionUserId, bool storedSessionRestoreWasPending);
	void destroySession(DestroyReason reason);
	void finishPendingSessionCreation(
		const std::shared_ptr<details::PendingSessionCreation> &pending,
		bool committed, bool cacheBindingFailed = false);
	void clearPendingSessionCreationIntent(
		const std::shared_ptr<details::PendingSessionCreation> &pending,
		int retriesLeft);
	void setPendingSessionCreation(
		std::shared_ptr<details::PendingSessionCreation> pending,
		std::shared_ptr<details::PendingSessionCreation> replacing = nullptr);
	void clearPendingSessionCreation(
		const std::shared_ptr<details::PendingSessionCreation> &pending);
	[[nodiscard]] QByteArray serializeMtpAuthorization(bool *hasKeys) const;
	void finishPendingSessionCreationAfterFailureMarker(
		const std::shared_ptr<details::PendingSessionCreation> &pending,
		bool written);
	void writePendingSessionCreationFailureMarker(
		const std::shared_ptr<details::PendingSessionCreation> &pending);
	void finishAuthorizationResetWrite(uint64 generation,
									   MTP::Instance *instance,
									   MTP::CustomServer pin, bool written);
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	void recordPendingAuthorizationFailureForRegressionTest();
	[[nodiscard]] bool
	pendingAuthorizationFailureObservedForRegressionTest() const;
	[[nodiscard]] bool
	pendingAuthorizationWriteStartedForRegressionTest() const;
	[[nodiscard]] bool
	pendingAuthorizationIntentClearingForRegressionTest() const;
#endif

	const not_null<Domain*> _domain;
	const std::unique_ptr<Storage::Account> _local;

	std::unique_ptr<MTP::Instance> _mtp;
	uint64 _mtpGeneration = 0;
	std::atomic<uint64> _sessionCreationAttemptGeneration = 0;
	rpl::variable<MTP::Instance*> _mtpValue;
	std::unique_ptr<MTP::Instance> _mtpForKeysDestroy;
	std::unique_ptr<MTP::Instance> _mtpForEndpointVerification;
	MTP::AuthKeyPtr _endpointRefreshProofKey;
	std::unique_ptr<Intro::details::ServerEndpointRefreshDiscovery>
		_serverEndpointRefreshDiscovery;
	std::unique_ptr<QTimer> _serverEndpointRefreshRetryTimer;
	std::unique_ptr<QTimer> _serverEndpointVerificationTimer;
	rpl::event_stream<MTPUpdates> _mtpUpdates;
	rpl::event_stream<> _mtpNewSessionCreated;
	rpl::event_stream<> _serverCacheBindingMismatch;

	Owned<AppConfig> _appConfig;

	Owned<Session> _session;
	std::shared_ptr<details::PendingSessionCreation> _pendingSessionCreation;
	std::shared_ptr<details::PendingSessionCreation>
		_pendingSessionCreationFailureTarget;
	uint64 _authorizationResetWritesPending = 0;
	int _serverReenrollmentsQueued = 0;
	uint64 _authorizationResetBlockedGeneration = 0;
	MTP::CustomServer _authorizationResetBlockedPin;
	uint64 _authorizationResetSucceededGeneration = 0;
	MTP::Instance *_authorizationResetSucceededMtp = nullptr;
	MTP::CustomServer _authorizationResetSucceededPin;
	rpl::variable<Session*> _sessionValue;
	rpl::event_stream<> _sessionRestored;
	rpl::event_stream<> _sessionRestoreFailed;
	rpl::event_stream<> _pendingSessionCleared;
	bool _destroyingSession = false;

	Fn<void(QString)> _handleLoginCode = nullptr;
	PendingSignupInvite _pendingSignupInvite;

	UserId _sessionUserId = 0;
	UserId _unclosedUserId = 0;
	QByteArray _sessionUserSerialized;
	int32 _sessionUserStreamVersion = 0;
	Owned<SessionSettings> _storedSessionSettings;
	bool _storedSessionRestorePending = false;
	bool _storedSessionRestoreCancelled = false;
	MTP::Instance::Fields _mtpFields;
	MTP::AuthKeysList _mtpKeysToDestroy;
	std::optional<MTP::CustomServer> _mtpKeysToDestroyPin;
	std::optional<MTP::CustomServer> _mtpForKeysDestroyPin;
	MTP::ServerEndpointRefreshTransaction _endpointRefresh;
	bool _loggingOut = false;
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	std::optional<Storage::ServerCacheBinding> _forgetBindingForRegressionTest;
	Fn<void()> _beforePendingSessionPublicationForRegressionTest;
	Fn<void()> _beforePendingSessionRollbackResumeForRegressionTest;
	Fn<void(Fn<void()>)> _holdPendingSessionCompletionForRegressionTest;
	bool _interceptLogoutForRegressionTest = false;
	Fn<void()> _logoutDoneForRegressionTest;
#endif
	bool _restoredSession = false;
	bool _serverCacheBindingMismatchPending = false;
	bool _serverEndpointRefreshIdentityFailure = false;
	int _serverEndpointRefreshFailures = 0;
	MTP::ShiftedDcId _serverEndpointRefreshDcId = 0;

#ifdef TDESKTOP_UNIT_TESTS
	int _testIndex = 0;
	bool _testStartedUnenrolled = false;
#endif

	rpl::lifetime _lifetime;

};

} // namespace Main
