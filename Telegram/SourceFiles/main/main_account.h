/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/weak_ptr.h"
#include "core/fragment_link_v1.h"
#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/mtp_instance.h"

#include <optional>
#include <variant>
#include <utility>

class QTimer;

namespace Storage {
class Account;
class Domain;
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
} // namespace details

class Domain;
class Session;
class SessionSettings;
class AppConfig;

struct PendingSignupInvite {
	QString secret;
	QString discoveryOrigin;
};

class PendingLinkedServer final {
  public:
	using Opening = std::variant<Core::FragmentLinkV1::Link, QString>;

	[[nodiscard]] static PendingLinkedServer
	ForLink(const MTP::ServerSelectionCheck &selection,
			Core::FragmentLinkV1::Link link) {
		return PendingLinkedServer(selection, {}, false,
								   Opening(std::move(link)));
	}

	[[nodiscard]] static PendingLinkedServer
	ForInviteSecret(const MTP::ServerSelectionCheck &selection, QString secret,
					bool sameServerInvite, QString displayHost = {}) {
		Expects(!secret.isEmpty());
		return PendingLinkedServer(selection, std::move(displayHost),
								   sameServerInvite,
								   Opening(std::move(secret)));
	}

	[[nodiscard]] static std::optional<PendingLinkedServer>
	ForCrossServerLink(const Core::FragmentLinkV1::Link &link,
					   bool sameServerInvite = false) {
		const auto selection = MTP::CheckServerSelection(link.host);
		if (!selection.valid()) {
			return std::nullopt;
		}
		if (link.type == Core::FragmentLinkV1::Type::SignUpInvite) {
			return ForInviteSecret(selection,
								   QString::fromLatin1(link.secret.toHex()),
								   sameServerInvite, link.host);
		}
		return PendingLinkedServer(selection, link.host, false, Opening(link));
	}

	[[nodiscard]] const QString &selection() const { return _selection; }
	[[nodiscard]] const QString &displayHost() const { return _displayHost; }
	[[nodiscard]] bool sameServerInvite() const { return _sameServerInvite; }
	[[nodiscard]] const Opening &opening() const { return _opening; }

  private:
	PendingLinkedServer(const MTP::ServerSelectionCheck &selection,
						QString displayHost, bool sameServerInvite,
						Opening opening)
		: _selection(selection.normalizedSelection),
		  _displayHost(displayHost.isEmpty() ? _selection
											 : std::move(displayHost)),
		  _sameServerInvite(sameServerInvite), _opening(std::move(opening)) {
		Expects(selection.valid());
		Expects(!_selection.isEmpty());
	}

	QString _selection;
	QString _displayHost;
	bool _sameServerInvite = false;
	Opening _opening;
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
	bool createSession(
		const MTPUser &user,
		std::unique_ptr<SessionSettings> settings = nullptr);
	bool createSession(
		UserId id,
		QByteArray serialized,
		int streamVersion,
		std::unique_ptr<SessionSettings> settings);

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
	void setMtpAuthorization(const QByteArray &serialized);
	// A nonzero fingerprint is the server key the user accepted.
	void beginServerReenrollment(details::ServerReenrollmentPrompt prompt,
								 bool accepted, Fn<void(bool)> done,
								 uint64 acceptedFingerprint = 0);
	void completeServerReenrollmentInPlace(Fn<void()> beforeMtpDestroy,
										   Fn<void(bool)> done);

	void suggestMainDcId(MTP::DcId mainDcId);
	void destroyStaleAuthorizationKeys();

	void setHandleLoginCode(Fn<void(QString)> callback);
	void handleLoginCode(const QString &code) const;
	void setPendingSignupInvite(PendingSignupInvite invite);
	[[nodiscard]] PendingSignupInvite takePendingSignupInvite();
	void setPendingLinkedServer(PendingLinkedServer linkedServer);
	[[nodiscard]] std::optional<PendingLinkedServer> takePendingLinkedServer();
	void setPendingConfirmedFragmentLink(Core::FragmentLinkV1::Link link);
	[[nodiscard]] std::optional<Core::FragmentLinkV1::Link>
	takePendingConfirmedFragmentLink();
	[[nodiscard]] bool hasPendingLinkedServer() const {
		return _pendingLinkedServer.has_value();
	}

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
	static void setSignedOutSlotForTest(std::optional<int> index);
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
	void watchProxyChanges();
	void watchSessionChanges();
	bool checkForUpdates(const MTP::Response &message);
	bool checkForNewSession(const MTP::Response &message);

	void destroyMtpKeys(MTP::AuthKeysList &&keys);
	void discardStaleAuthorizationState();
	[[nodiscard]] bool authorizationStateMatchesCurrentPin(
		const std::optional<MTP::CustomServer> &pin) const;
	void resetAuthorizationKeys();
	[[nodiscard]] MTP::ServerEndpointRefreshEligibility
	serverEndpointRefreshEligibility(const MTP::CustomServer &pin) const;
	[[nodiscard]] bool canRefreshServerEndpoint() const;
	void requestServerEndpointRefresh(MTP::ShiftedDcId shiftedDcId);
	void serverEndpointRefreshDiscovered(MTP::ServerDiscoveryResult result);
	void serverEndpointVerificationFinished(
		MTP::EndpointVerificationConfigResult verification);
	void scheduleServerEndpointRefreshRetry();
	void cancelServerEndpointRefresh();

	void loggedOut();
	void destroySession(DestroyReason reason);

	const not_null<Domain*> _domain;
	const std::unique_ptr<Storage::Account> _local;

	std::unique_ptr<MTP::Instance> _mtp;
	rpl::variable<std::pair<MTP::Instance *, uint64>> _mtpValue;
	uint64 _mtpValueGeneration = 0;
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
	rpl::variable<Session*> _sessionValue;
	bool _destroyingSession = false;

	Fn<void(QString)> _handleLoginCode = nullptr;
	PendingSignupInvite _pendingSignupInvite;
	std::optional<PendingLinkedServer> _pendingLinkedServer;
	std::optional<Core::FragmentLinkV1::Link> _pendingConfirmedFragmentLink;

	UserId _sessionUserId = 0;
	QByteArray _sessionUserSerialized;
	int32 _sessionUserStreamVersion = 0;
	Owned<SessionSettings> _storedSessionSettings;
	MTP::Instance::Fields _mtpFields;
	MTP::AuthKeysList _mtpKeysToDestroy;
	std::optional<MTP::CustomServer> _mtpKeysToDestroyPin;
	std::optional<MTP::CustomServer> _mtpForKeysDestroyPin;
	MTP::ServerEndpointRefreshTransaction _endpointRefresh;
	bool _loggingOut = false;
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
