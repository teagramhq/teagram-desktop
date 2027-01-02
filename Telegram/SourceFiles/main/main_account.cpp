/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "main/main_account.h"

#include "base/platform/base_platform_info.h"
#include "core/application.h"
#include "intro/intro_server_discovery.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h" // Storage::StartResult.
#include "storage/serialize_common.h"
#include "storage/serialize_peer.h"
#include "storage/localstorage.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_changes.h"
#include "data/data_download_manager.h"
#include "window/window_controller.h"
#include "media/audio/media_audio.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mainwidget.h"
#include "api/api_updates.h"
#include "ui/ui_utility.h"
#include "boxes/abstract_box.h"
#include "ui/layers/generic_box.h"
#include "ui/boxes/confirm_box.h"
#include "lang/lang_hardcoded.h"
#include "ui/widgets/labels.h"
#include "styles/style_layers.h"
#include "main/main_app_config.h"
#include "main/main_account_persistence.h"
#include "main/main_session.h"
#include "main/main_domain.h"
#include "main/main_session_settings.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <QtCore/QTimer>

namespace Main {
namespace {

constexpr auto kWideIdsTag = ~uint64(0);

// Why an account that must be pinned to a custom server could not
// start on it. All end in the same blocked state — no endpoint,
// no key, no connection — and differ only in what the user is told.
enum class PinFailure {
	None,
	AuthorizationWriteFailed, // A prior auth snapshot did not reach disk.
	ForgetTransitionFailed,
	CacheBindingWriteFailed,
	CacheBindingUnreadable,
	ConfigUnreadable, // Marker set, config blob missing or corrupt.
	PinMissing,		  // Marker set, config parses but carries no pin.
	MarkerUnreadable, // Prefs unreadable, so pinned-unknown.
};

[[nodiscard]] const char *PinFailureLog(PinFailure failure) {
	switch (failure) {
	case PinFailure::AuthorizationWriteFailed:
		return "previous authorization snapshot was not durable";
	case PinFailure::ForgetTransitionFailed:
		return "server forget transition could not be completed";
	case PinFailure::CacheBindingWriteFailed:
		return "cached message identity could not be recorded";
	case PinFailure::CacheBindingUnreadable:
		return "server cache binding could not be read";
	case PinFailure::ConfigUnreadable: return "config could not be read";
	case PinFailure::PinMissing: return "config carries no pin";
	case PinFailure::MarkerUnreadable: return "prefs could not be read";
	case PinFailure::None: break;
	}
	Unexpected("PinFailure value in PinFailureLog.");
}

[[nodiscard]] QString PinFailureText(PinFailure failure) {
	// A user who never pinned a server must not be told they did, so
	// the unreadable-prefs case gets its own cause. Not knowing which
	// server this account uses is the state that case is reporting, so
	// the rest of the text must not imply the app knows either.
	const auto cause = (failure == PinFailure::AuthorizationWriteFailed)
		? u"The last authorization save did not complete, so this account "
			u"stays blocked rather than risk using a stale key."_q
		: (failure == PinFailure::ForgetTransitionFailed)
		? u"The server reset could not be completed, so this account stays "
			u"blocked until its local state can be cleared safely."_q
		: (failure == PinFailure::CacheBindingWriteFailed)
		? u"This account's cached messages could not be bound to a server "
			u"identity, so it stays blocked until that state can be recorded."_q
		: (failure == PinFailure::MarkerUnreadable)
		? u"This account's local data could not be read, so there is "
			u"no way to tell which server it belongs to."_q
		: u"The saved server settings for this account could not be "
			u"loaded. The account is pinned to a custom server, so it "
			u"will not connect to Telegram's servers instead."_q;
	return cause + u"\n\n"
		u"Until you decide, it connects to nothing.\n\n"
		u"Forgetting the server clears that setting on this device and "
		u"restarts the app. Nothing else is removed — your messages and "
		u"local data stay. If this account used a private server, its "
		u"address and key have to be entered again; until they are, "
		u"this app connects to no server.\n\n"
		u"See 'log.txt' for details."_q;
}

[[nodiscard]] object_ptr<Ui::GenericBox> MakePinFailureBox(
		PinFailure failure,
		Fn<bool()> forget) {
	// Deliberately not MakeConfirmBox. That binds Enter and Return to
	// the confirm button unconditionally, and this modal appears
	// unbidden at startup, where Enter is the ordinary reflex for
	// dismissing one — on a genuinely pinned account that reflex would
	// forget the server and land on a Telegram login screen with
	// nothing saying what changed.
	//
	// So every reflex dismissal leaves the account blocked: no key is
	// bound, and Escape, clicking outside and the close button all
	// just close. Forgetting the server has to be aimed at, and it is
	// the left attention button rather than the primary one.
	return Box([=](not_null<Ui::GenericBox*> box) {
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box.get(),
				PinFailureText(failure),
				st::boxLabel),
			st::boxPadding);
		box->addButton(
			rpl::single(u"Keep it blocked"_q),
			[=] { box->closeBox(); });
		box->addLeftButton(
			rpl::single(u"Forget server"_q),
			[=] {
				if (!forget()) {
					box->uiShow()->showToast(
						u"Could not safely forget this server. The account remains blocked."_q);
				}
			},
			st::attentionBoxButton);
	});
}

[[nodiscard]] QString ComposeDataString(const QString &dataName, int index) {
	auto result = dataName;
	result.replace('#', QString());
	if (index > 0) {
		result += '#' + QString::number(index + 1);
	}
	return result;
}

[[nodiscard]] MTPUser MakeStoredSessionUser(UserId userId,
											const QByteArray &serialized,
											int streamVersion) {
	QDataStream peekStream(serialized);
	const auto phone = Serialize::peekUserPhone(streamVersion, peekStream);
	const auto flags
		= MTPDuser::Flag::f_self
		  | (phone.isEmpty() ? MTPDuser::Flag() : MTPDuser::Flag::f_phone);
	return MTP_user(MTP_flags(flags), MTP_long(userId.bare), MTPlong(),
					MTPstring(), MTPstring(), MTPstring(), MTP_string(phone),
					MTPUserProfilePhoto(), MTPUserStatus(), MTPint(),
					MTPVector<MTPRestrictionReason>(), MTPstring(), MTPstring(),
					MTPEmojiStatus(), MTPVector<MTPUsername>(),
					MTPRecentStory(), MTPPeerColor(), MTPPeerColor(), MTPint(),
					MTPlong(), MTPlong(), MTPlong());
}

[[nodiscard]] bool SameAuthorizationPin(const MTP::CustomServer &left,
										const MTP::CustomServer &right) {
	return (!left.key && !right.key) || MTP::SameCustomServerPin(left, right);
}

[[nodiscard]] MTP::AuthKeyPtr
FindMainDcAuthorizationKey(MTP::DcId mainDcId, const MTP::AuthKeysList &keys) {
	for (const auto &key : keys) {
		if (key && key->dcId() == mainDcId) {
			return key;
		}
	}
	return nullptr;
}

} // namespace

struct details::PendingSessionCreation final {
	struct AuthorizationFailure final {
		std::mutex mutex;
		std::atomic_bool observed = false;
	};

	struct Params {
		uint64 mtpGeneration = 0;
		MTP::CustomServer pin;
		MTP::DcId authorizationMainDcId = 0;
		MTP::AuthKeyPtr authorizationMainDcKey;
		QByteArray previousOptions;
		bool markedAuthorized = false;
		UserId userId;
		std::optional<Storage::ServerCacheBinding> provisionalCacheBinding;
		std::shared_ptr<std::atomic_bool> cacheBindingCreated
			= std::make_shared<std::atomic_bool>(false);
		MTPUser user;
		QByteArray serialized;
		int streamVersion = 0;
		std::unique_ptr<SessionSettings> settings;
		Fn<void(bool)> done;
		std::shared_ptr<AuthorizationFailure> authorizationFailure;
	};

	enum class State {
		Pending,
		ResumingAfterRollback,
		Writing,
		ClearingIntent,
		RestoringIntent,
		Published,
		CompletedSuccessfully,
		CompletedUnsuccessfully,
	};

	explicit PendingSessionCreation(Params params)
		: _mtpGeneration(params.mtpGeneration), _pin(std::move(params.pin)),
		  _authorizationMainDcId(params.authorizationMainDcId),
		  _authorizationMainDcKey(std::move(params.authorizationMainDcKey)),
		  _previousOptions(std::move(params.previousOptions)),
		  _markedAuthorized(params.markedAuthorized), _userId(params.userId),
		  _provisionalCacheBinding(std::move(params.provisionalCacheBinding)),
		  _cacheBindingCreated(std::move(params.cacheBindingCreated)),
		  _user(std::move(params.user)),
		  _serialized(std::move(params.serialized)),
		  _streamVersion(params.streamVersion),
		  _settings(std::move(params.settings)), _done(std::move(params.done)),
		  _authorizationFailure(
			  params.authorizationFailure
				  ? std::move(params.authorizationFailure)
				  : std::make_shared<AuthorizationFailure>()) {
		Expects(_settings != nullptr);
		Expects(!_authorizationMainDcKey
				|| _authorizationMainDcKey->dcId() == _authorizationMainDcId);
	}

	[[nodiscard]] uint64 mtpGeneration() const { return _mtpGeneration; }
	[[nodiscard]] const MTP::CustomServer &pin() const { return _pin; }
	[[nodiscard]] MTP::DcId authorizationMainDcId() const {
		return _authorizationMainDcId;
	}
	[[nodiscard]] const MTP::AuthKeyPtr &authorizationMainDcKey() const {
		return _authorizationMainDcKey;
	}
	[[nodiscard]] const QByteArray &previousOptions() const {
		return _previousOptions;
	}
	[[nodiscard]] bool markedAuthorized() const { return _markedAuthorized; }
	[[nodiscard]] UserId userId() const { return _userId; }
	[[nodiscard]] bool
	authorizationSnapshotMainDcKeyMatches(MTP::DcId mainDcId,
										  const MTP::AuthKeysList &keys) const {
		if (!_authorizationMainDcKey || _authorizationMainDcId != mainDcId) {
			return false;
		}
		for (const auto &key : keys) {
			if (key && key->dcId() == mainDcId) {
				return key->equals(_authorizationMainDcKey);
			}
		}
		return false;
	}
	[[nodiscard]] const Storage::ServerCacheBinding &
	provisionalCacheBinding() const {
		Expects(_provisionalCacheBinding.has_value());
		return *_provisionalCacheBinding;
	}
	[[nodiscard]] const std::shared_ptr<std::atomic_bool> &
	cacheBindingCreated() const {
		return _cacheBindingCreated;
	}
	[[nodiscard]] bool queueCacheBindingRollback() {
		if (!_provisionalCacheBinding || _cacheBindingRollbackQueued
			|| state() == State::CompletedSuccessfully) {
			return false;
		}
		_cacheBindingRollbackQueued = true;
		return true;
	}
	[[nodiscard]] const MTPUser &user() const { return _user; }
	[[nodiscard]] const QByteArray &serialized() const { return _serialized; }
	[[nodiscard]] int streamVersion() const { return _streamVersion; }
	[[nodiscard]] std::unique_ptr<SessionSettings> takeSettings() {
		Expects(_settings != nullptr);
		return std::move(_settings);
	}
	[[nodiscard]] std::shared_ptr<Storage::details::WriteCancellation>
	cancellation() const {
		return _cancellation;
	}
	[[nodiscard]] std::optional<Storage::MtpAuthorizationWriteFailure>
	writeFailure() const {
		return _writeFailure;
	}
	[[nodiscard]] bool
	setWriteFailure(Storage::MtpAuthorizationWriteFailure failure) {
		if (state() != State::Writing) {
			return false;
		}
		_writeFailure = failure;
		return true;
	}
	[[nodiscard]] bool sessionPublished() const {
		const auto current = state();
		return current == State::Published
			   || current == State::CompletedSuccessfully;
	}
	[[nodiscard]] bool claimAuthorizationFailure() {
		if (!authorizationFailureObserved() || _authorizationFailureHandled) {
			return false;
		}
		_authorizationFailureHandled = true;
		return true;
	}
	[[nodiscard]] bool writeMtpDataOnCompletion() const {
		return _writeMtpDataOnCompletion;
	}
	[[nodiscard]] bool canRecordCompletionWrite() const {
		const auto current = state();
		return current == State::Pending || current == State::Writing
			   || current == State::ClearingIntent
			   || current == State::Published;
	}
	[[nodiscard]] QString skippedCompletionWriteReason() const {
		return (state() == State::ResumingAfterRollback)
				   ? u"session creation is resuming after a rollback, and its "
					 "authorization snapshot persists this data if written"_q
			   : (state() == State::RestoringIntent)
				   ? u"session creation is ending and restoring the failure "
					 "marker"_q
				   : u"session creation has completed"_q;
	}
	[[nodiscard]] bool setWriteMtpDataOnCompletion(bool value) {
		if (!canRecordCompletionWrite()) {
			return false;
		}
		_writeMtpDataOnCompletion = value;
		return true;
	}
	[[nodiscard]] bool writeMtpConfigOnCompletion() const {
		return _writeMtpConfigOnCompletion;
	}
	[[nodiscard]] bool setWriteMtpConfigOnCompletion(bool value) {
		if (!canRecordCompletionWrite()) {
			return false;
		}
		_writeMtpConfigOnCompletion = value;
		return true;
	}
	[[nodiscard]] State state() const { return _state; }
	[[nodiscard]] bool isCompleted() const {
		const auto current = state();
		return current == State::CompletedSuccessfully
			   || current == State::CompletedUnsuccessfully;
	}
	[[nodiscard]] bool active() const {
		return !isCompleted() && state() != State::RestoringIntent;
	}
	[[nodiscard]] bool beginResumingAfterRollback() {
		return transition(State::ResumingAfterRollback);
	}
	[[nodiscard]] bool beginWriting() { return transition(State::Writing); }
	[[nodiscard]] bool beginClearingIntent() {
		return transition(State::ClearingIntent);
	}
	[[nodiscard]] bool beginRestoringIntent() {
		return transition(State::RestoringIntent);
	}
	bool recordAuthorizationFailure() {
		const auto failure = _authorizationFailure;
		const auto guard = std::lock_guard(failure->mutex);
		if (isCompleted(state())) {
			return false;
		}
		failure->observed.store(true, std::memory_order_release);
		return true;
	}
	[[nodiscard]] bool authorizationFailureObserved() const noexcept {
		return _authorizationFailure->observed.load(std::memory_order_acquire);
	}
	[[nodiscard]] std::shared_ptr<AuthorizationFailure>
	shareAuthorizationFailure() const {
		return _authorizationFailure;
	}
	[[nodiscard]] bool tryPublish() { return transition(State::Published); }
	[[nodiscard]] bool tryCompletePublication() {
		return transition(State::CompletedSuccessfully);
	}
	[[nodiscard]] bool finish(bool result) {
		if (state() == State::CompletedSuccessfully) {
			if (!result) {
				return false;
			}
			result = !authorizationFailureObserved();
		} else if (state() == State::CompletedUnsuccessfully) {
			return false;
		} else if (result) {
			if (!transition(State::CompletedSuccessfully)) {
				if (!transition(State::CompletedUnsuccessfully)) {
					return false;
				}
				result = false;
			}
		} else if (!transition(State::CompletedUnsuccessfully)) {
			return false;
		}
		if (auto callback = base::take(_done)) {
			callback(result);
			return true;
		}
		return false;
	}
	void finishAfterFailureMarker(bool written) {
		if (state() != State::RestoringIntent) {
			return;
		}
		if (!written) {
			LOG(("MTP Error: could not persist the authorization failure "
				 "marker; the account is not guaranteed closed across "
				 "restart."));
		}
		if (!finish(false)) {
			LOG(("MTP Error: refused to complete the pending session after "
				 "failure-marker restoration."));
		}
	}

  private:
	[[nodiscard]] bool transition(State next) {
		const auto failure = _authorizationFailure;
		const auto guard = std::lock_guard(failure->mutex);
		const auto current = state();
		if (!allowsTransition(current, next)) {
			return false;
		}
		if ((next == State::Published || next == State::CompletedSuccessfully)
			&& failure->observed.load(std::memory_order_acquire)) {
			return false;
		}
		_state = next;
		return true;
	}
	[[nodiscard]] static bool allowsTransition(State from, State to) {
		switch (from) {
		case State::Pending:
			return to == State::Writing || to == State::ResumingAfterRollback
				   || to == State::RestoringIntent
				   || to == State::CompletedUnsuccessfully;
		case State::ResumingAfterRollback:
			return to == State::CompletedSuccessfully
				   || to == State::CompletedUnsuccessfully;
		case State::Writing:
			return to == State::ClearingIntent || to == State::RestoringIntent
				   || to == State::CompletedUnsuccessfully;
		case State::ClearingIntent:
			return to == State::Published || to == State::RestoringIntent
				   || to == State::CompletedUnsuccessfully;
		case State::RestoringIntent:
			return to == State::CompletedUnsuccessfully;
		case State::Published:
			return to == State::RestoringIntent
				   || to == State::CompletedSuccessfully
				   || to == State::CompletedUnsuccessfully;
		case State::CompletedSuccessfully:
		case State::CompletedUnsuccessfully:
			return false;
		}
		Unexpected("PendingSessionCreation::State in allowsTransition.");
		return false;
	}
	[[nodiscard]] static bool isCompleted(State state) noexcept {
		return state == State::CompletedSuccessfully
			   || state == State::CompletedUnsuccessfully;
	}

	uint64 _mtpGeneration = 0;
	MTP::CustomServer _pin;
	MTP::DcId _authorizationMainDcId = 0;
	MTP::AuthKeyPtr _authorizationMainDcKey;
	QByteArray _previousOptions;
	bool _markedAuthorized = false;
	UserId _userId;
	std::optional<Storage::ServerCacheBinding> _provisionalCacheBinding;
	std::shared_ptr<std::atomic_bool> _cacheBindingCreated;
	bool _cacheBindingRollbackQueued = false;
	MTPUser _user;
	QByteArray _serialized;
	int _streamVersion = 0;
	std::unique_ptr<SessionSettings> _settings;
	Fn<void(bool)> _done;
	bool _writeMtpDataOnCompletion = false;
	bool _writeMtpConfigOnCompletion = false;
	std::optional<Storage::MtpAuthorizationWriteFailure> _writeFailure;
	State _state = State::Pending;
	bool _authorizationFailureHandled = false;
	std::shared_ptr<AuthorizationFailure> _authorizationFailure;
	std::shared_ptr<Storage::details::WriteCancellation> _cancellation
		= std::make_shared<Storage::details::WriteCancellation>();
};
using details::PendingSessionCreation;

Account::Account(not_null<Domain *> domain, const QString &dataName, int index)
	: _domain(domain), _local(std::make_unique<Storage::Account>(
						   this, ComposeDataString(dataName, index))),
	  _serverEndpointRefreshRetryTimer(std::make_unique<QTimer>()),
	  _serverEndpointVerificationTimer(std::make_unique<QTimer>()) {
	_serverEndpointRefreshRetryTimer->setSingleShot(true);
	_serverEndpointVerificationTimer->setSingleShot(true);
	QObject::connect(
		_serverEndpointRefreshRetryTimer.get(), &QTimer::timeout,
		[=] { requestServerEndpointRefresh(_serverEndpointRefreshDcId); });
	QObject::connect(
		_serverEndpointVerificationTimer.get(), &QTimer::timeout, [=] {
			LOG(("MTP Error: endpoint verification timed out for dc %1.")
					.arg(_serverEndpointRefreshDcId));
			serverEndpointVerificationFinished({
				.reason = MTP::EndpointVerificationFailureReason::TimedOut,
			});
		});
}

Account::~Account() {
	cancelServerEndpointRefresh();
	const auto pendingSessionCreation = bool(_pendingSessionCreation);
	cancelPendingSessionCreation();
	// Auth keys are normally persisted from a postponed write request. During
	// shutdown the event loop can finish before that callback runs, so take a
	// final durable authorization snapshot while the MTP instance still owns
	// the current key and pin.
	if (!pendingSessionCreation && _mtp && !_mtp->dcOptions().blocked()
		&& !_mtp->dcOptions().unenrolled()
		&& _mtp->isServerEnrollmentNetworkAllowed()
		&& !_local->mtpAuthorizationWriteFailed()
		&& !_serverCacheBindingMismatchPending) {
		static_cast<void>(details::CommitTeardownMtpAuthorization(
			_local.get(),
			[] {},
			[=] {
				// Keep the last recoverable on-disk binding and key snapshot;
				// never leave a live instance looking usable after its final
				// authorization commit failed.
				if (!_local->writeMtpAuthorizationFailure()) {
					LOG(("MTP Error: could not persist the authorization failure "
						"marker; keeping the account blocked for this shutdown."));
				} else {
					LOG(("MTP Error: final authorization snapshot failed; "
						"keeping the account blocked for restart."));
				}
				_mtp->dcOptions().constructBlocked();
			}));
	}
	if (const auto session = maybeSession()) {
		session->saveSettingsNowIfNeeded();
		_local->writeSearchSuggestionsIfNeeded();
	}
	destroySession(DestroyReason::Quitting);
}

Storage::Domain &Account::domainLocal() const {
	return _domain->local();
}

[[nodiscard]] Storage::StartResult Account::legacyStart(
		const QByteArray &passcode) {
	Expects(!_appConfig);

	return _local->legacyStart(passcode);
}

std::unique_ptr<MTP::Config> Account::prepareToStart(
		std::shared_ptr<MTP::AuthKey> localKey) {
	return _local->start(std::move(localKey));
}

void Account::start(std::unique_ptr<MTP::Config> config) {
	if (!details::ShouldRestoreStoredSession(
			bool(_sessionUserId), !_sessionUserSerialized.isEmpty())) {
		_sessionUserId = 0;
		_sessionUserSerialized = {};
		_sessionUserStreamVersion = 0;
		_storedSessionSettings.reset();
	}
	_appConfig = std::make_unique<AppConfig>(this);

	// An account pinned to a user-entered endpoint and RSA key must
	// never fall through to Telegram's built-in table and keys, which
	// would put a normal login screen in front of the user with
	// Telegram's own servers behind it. A config that holds the pin
	// settles it whatever the marker says; otherwise the marker
	// decides, and an unreadable marker counts as pinned.
	const auto originalPin = config
		? config->customServer()
		: MTP::CustomServer();
	const auto forgetBinding = Storage::ServerCacheBinding{
		.fingerprintKnown = bool(originalPin.key),
		.fingerprint = originalPin.key
			? originalPin.key->fingerprint()
			: uint64(0),
		.userIdKnown = bool(_sessionUserId),
		.userId = _sessionUserId.bare,
	};
	auto failure = [&] {
		if (_local->serverForgetBlocked()) {
			return PinFailure::ForgetTransitionFailed;
		} else if (_local->mtpAuthorizationWriteFailed()) {
			return PinFailure::AuthorizationWriteFailed;
		} else if (config && config->hasCustomServer()) {
			return PinFailure::None;
		} else if (_local->customServerPinUnknown()) {
			return PinFailure::MarkerUnreadable;
		} else if (details::ShouldBlockRestoredSessionWithoutServerPin(
				bool(_sessionUserId),
				config && config->hasCustomServer())) {
			return PinFailure::PinMissing;
		} else if (!_local->hasStoredCustomServer()) {
			return PinFailure::None;
		} else if (!config) {
			return PinFailure::ConfigUnreadable;
		}
		// The blob parsed and carries no pin: the crash window between
		// the marker flush and the config write leaves exactly this on
		// disk, as does a rollback to a binary that drops the block.
		return PinFailure::PinMissing;
	}();
	if (failure == PinFailure::None && _sessionUserId && config
		&& config->customServer().key) {
		const auto bindingStatus = _local->checkServerCacheBinding(
			config->customServer().key->fingerprint(), _sessionUserId.bare);
		if (bindingStatus == Storage::ServerCacheBindingStatus::Unreadable) {
			failure = PinFailure::CacheBindingUnreadable;
		} else if (_local->serverCacheBindingRollbackBlocked()
				   || (bindingStatus == Storage::ServerCacheBindingStatus::None
					   && !_local->ensureServerCacheBinding(
						   Storage::ServerCacheBinding{
							   .fingerprintKnown = true,
							   .fingerprint
							   = config->customServer().key->fingerprint(),
							   .userIdKnown = true,
							   .userId = _sessionUserId.bare,
						   }))) {
			failure = PinFailure::CacheBindingWriteFailed;
		}
	}
	if (failure == PinFailure::None
		&& !_sessionUserId
		&& (!config || !config->hasCustomServer())
		&& (!_mtpFields.keys.empty() || !_mtpKeysToDestroy.empty())
		&& !_local->ensureServerCacheBinding(Storage::ServerCacheBinding())) {
		failure = PinFailure::CacheBindingWriteFailed;
	}
	if (failure != PinFailure::None) {
		LOG(("MTP Error: custom server pin could not be honoured (%1), "
			"refusing to fall back to production."
			).arg(QString::fromUtf8(PinFailureLog(failure))));
		// A blocked account must not construct a Session from a restored
		// identity or carry its old keys into a later server enrollment.
		if (!_local->mtpAuthorizationWriteFailed()) {
			_unclosedUserId = _sessionUserId;
		}
		_sessionUserId = 0;
		_sessionUserSerialized = {};
		_sessionUserStreamVersion = 0;
		_storedSessionSettings.reset();
		_mtpFields.keys.clear();
		_mtpKeysToDestroy.clear();
		_mtpKeysToDestroyPin.reset();
		config = std::make_unique<MTP::Config>(MTP::Environment::Production);
		config->dcOptions().constructBlocked();
		// The authorization-write marker is already durable and has its own
		// reason. Other startup failures need the custom-server marker because
		// the blocked config is never written back.
		if (failure != PinFailure::AuthorizationWriteFailed) {
			_local->writeCustomServerBlocked(
				failure == PinFailure::MarkerUnreadable);
		}
		// Only a config write clears the markers, and a blocked account
		// never performs one, so without a way out the block is
		// terminal — including for an account that never had a custom
		// server and whose config reads perfectly. The box is that way
		// out; see MakePinFailureBox() for why it is built by hand.
		crl::on_main(this, [=] {
			Ui::show(MakePinFailureBox(failure, crl::guard(this, [=] {
				LOG(("MTP Info: forgetting the custom server pin for "
					"this account on the user's request."));
				return details::CommitServerForget(
					_local.get(),
					forgetBinding,
					[] { Core::Restart(); });
			})));
		});
	} else if (!config) {
		config = std::make_unique<MTP::Config>(
			Core::App().fallbackProductionConfig());
	}
	if (failure == PinFailure::None
		&& !_sessionUserId
		&& !config->blocked()
		&& !config->hasCustomServer()) {
		// A fresh account must not carry Telegram's built-in endpoints or
		// RSA keys while the enrollment form is waiting for a user-selected
		// server. Keep this state editable; blocked() is reserved for an
		// unreadable persisted pin and intentionally disables the form.
		config->dcOptions().constructUnenrolled();
	}
	const auto customServer = config->customServer();
	const auto currentPinAuthorized = customServer.key
		&& config->dcOptions().isAuthorized(customServer.dcId);
	if (!_sessionUserId
		&& (!customServer.key
			|| !currentPinAuthorized
			|| config->dcOptions().blocked()
			|| config->dcOptions().unenrolled())) {
		// An unenrolled account cannot carry authorization state from the
		// previous pin. Drop both the live keys and deferred destruction list
		// before the new enrollment can resume the instance.
		_mtpFields.keys.clear();
		discardStaleAuthorizationState();
	} else if (!_mtpKeysToDestroy.empty()) {
		if (!currentPinAuthorized
			|| !_mtpKeysToDestroyPin
			|| !MTP::SameCustomServerPin(
				*_mtpKeysToDestroyPin,
				customServer)) {
			discardStaleAuthorizationState();
		} else {
			_mtpKeysToDestroyPin = customServer;
		}
	}
	const auto restoringSession = bool(_sessionUserId);
	const auto startPaused
		= restoringSession
		  || (!customServer.key
			  || !config->dcOptions().isAuthorized(customServer.dcId));
	if (!startMtp(std::move(config), startPaused)) {
		return;
	}
	if (!startPaused) {
		_appConfig->start();
	}
	watchProxyChanges();
	watchSessionChanges();
}

void Account::prepareToStartAdded(
		std::shared_ptr<MTP::AuthKey> localKey) {
	_local->startAdded(std::move(localKey));
}

void Account::watchProxyChanges() {
	using ProxyChange = Core::Application::ProxyChange;

	Core::App().proxyChanges(
	) | rpl::on_next([=](const ProxyChange &change) {
		const auto key = [&](const MTP::ProxyData &proxy) {
			return (proxy.type == MTP::ProxyData::Type::Mtproto
				|| proxy.type == MTP::ProxyData::Type::Web)
				? std::make_pair(proxy.host, proxy.port)
				: std::make_pair(QString(), uint32(0));
		};
		if (_mtp) {
			_mtp->restart();
			if (key(change.was) != key(change.now)) {
				_mtp->reInitConnection(_mtp->mainDcId());
			}
		}
		if (_mtpForKeysDestroy) {
			if (!authorizationStateMatchesCurrentPin(_mtpForKeysDestroyPin)) {
				discardStaleAuthorizationState();
			} else {
				_mtpForKeysDestroy->restart();
			}
		}
	}, _lifetime);
}

bool Account::authorizationStateMatchesCurrentPin(
		const std::optional<MTP::CustomServer> &pin) const {
	if (!_mtp || !pin || !pin->key || !_mtp->dcOptions().hasCustomServer()) {
		return false;
	}
	const auto currentPin = _mtp->dcOptions().customServer();
	return currentPin.key
		&& _mtp->dcOptions().isAuthorized(currentPin.dcId)
		&& MTP::SameCustomServerPin(*pin, currentPin);
}

void Account::watchSessionChanges() {
	sessionChanges(
	) | rpl::on_next([=](Session *session) {
		if (!session && _mtp) {
			_mtp->setUserPhone(QString());
		}
	}, _lifetime);
}

uint64 Account::willHaveSessionUniqueId(MTP::Config *config) const {
	// See also Session::uniqueId.
	if (!_sessionUserId) {
		return 0;
	}
	return _sessionUserId.bare
		| (config && config->isTestMode() ? 0x0100'0000'0000'0000ULL : 0ULL);
}

bool Account::createSession(
		const MTPUser &user,
		std::unique_ptr<SessionSettings> settings) {
	return createSession(
		user,
		QByteArray(),
		0,
		settings ? std::move(settings) : std::make_unique<SessionSettings>());
}

void Account::createSessionAsync(const MTPUser &user,
								 std::unique_ptr<SessionSettings> settings,
								 Fn<void(bool)> done) {
	Expects(bool(done));
	auto completion = std::make_shared<Fn<void(bool)>>(std::move(done));
	if (!createSession(user, QByteArray(), 0,
					   settings ? std::move(settings)
								: std::make_unique<SessionSettings>(),
					   [completion](bool result) mutable {
						   if (auto done = base::take(*completion)) {
							   done(result);
						   }
					   })) {
		if (auto callback = base::take(*completion)) {
			callback(false);
		}
	}
}

bool Account::createSession(
		UserId id,
		QByteArray serialized,
		int streamVersion,
		std::unique_ptr<SessionSettings> settings) {
	DEBUG_LOG(("sessionUserSerialized.size: %1").arg(serialized.size()));
	return createSession(MakeStoredSessionUser(id, serialized, streamVersion),
						 serialized, streamVersion, std::move(settings));
}

bool Account::createSession(
		const MTPUser &user,
		QByteArray serialized,
		int streamVersion,
		std::unique_ptr<SessionSettings> settings) {
	return createSession(user, std::move(serialized), streamVersion,
						 std::move(settings), nullptr);
}

bool Account::createSession(
	const MTPUser &user, QByteArray serialized, int streamVersion,
	std::unique_ptr<SessionSettings> settings, Fn<void(bool)> done,
	bool retryCacheBindingRollback,
	std::shared_ptr<PendingSessionCreation> replacingPending) {
	const auto replacingExpectedPending
		= replacingPending && _pendingSessionCreation == replacingPending
		  && replacingPending->state()
				 == PendingSessionCreation::State::ResumingAfterRollback;
	if (!_mtp || _loggingOut
		|| (_pendingSessionCreation && !replacingExpectedPending) || _session
		|| _sessionValue.current()) {
		if (!_mtp) {
			LOG(("MTP Error: refused session creation without an MTP "
				 "instance."));
		} else if (_loggingOut) {
			LOG(("MTP Error: refused session creation while logging out."));
		} else if (_pendingSessionCreation) {
			LOG(("MTP Error: refused duplicate session creation while an "
				 "authorization write is pending."));
		} else {
			LOG((
				"MTP Error: refused session creation because a session already "
				"exists."));
		}
		return false;
	}
	if (retryCacheBindingRollback) {
		_sessionCreationAttemptGeneration.fetch_add(1,
													std::memory_order_acq_rel);
	}

	const auto userId = UserId(user.c_user().vid());
	const auto customServer = _mtp->dcOptions().customServer();
	const auto authorizationMainDcId
		= replacingPending ? replacingPending->authorizationMainDcId()
						   : _mtp->mainDcId();
	const auto authorizationMainDcKey
		= replacingPending
			  ? replacingPending->authorizationMainDcKey()
			  : FindMainDcAuthorizationKey(authorizationMainDcId,
										   _mtp->getKeysForWrite());
	const auto authorizedDcId = customServer.key
		? customServer.dcId
		: _mtp->mainDcId();
	const auto fingerprint = customServer.key
		? customServer.key->fingerprint()
		: uint64(0);
	const auto cacheBinding = _local->checkServerCacheBinding(
		fingerprint,
		userId.bare);
	const auto cacheBindingToWrite = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = fingerprint,
		.userIdKnown = true,
		.userId = userId.bare,
	};
	if (_local->serverCacheBindingRollbackBlocked()) {
		if (!done || !retryCacheBindingRollback) {
			LOG(("MTP Error: refused session creation because server "
				 "cache-binding "
				 "rollback is pending or failed."));
			return false;
		}
		const auto rollback = _local->serverCacheBindingRollbackBinding();
		if (!rollback) {
			LOG((
				"MTP Error: refused session creation because the failed server "
				"cache-binding rollback has no recorded binding."));
			done(false);
			return true;
		}
		auto reservation = std::make_shared<PendingSessionCreation>(
			PendingSessionCreation::Params{
				.mtpGeneration = _mtpGeneration,
				.pin = customServer,
				.authorizationMainDcId = authorizationMainDcId,
				.authorizationMainDcKey = authorizationMainDcKey,
				.userId = userId,
				.user = user,
				.serialized = serialized,
				.streamVersion = streamVersion,
				.settings = std::move(settings),
				.done = std::move(done),
			});
		setPendingSessionCreation(reservation);
		const auto weak = base::make_weak(this);
		_local->rollbackServerCacheBindingAsync(
			rollback->binding,
			[weak, reservation](bool rolledBack) {
				const auto strong = weak.get();
				const auto resumable
					= strong && rolledBack
					  && strong->_pendingSessionCreation == reservation
					  && reservation->active()
					  && !reservation->cancellation()->cancelled()
					  && !reservation->authorizationFailureObserved()
					  && !strong->_loggingOut
					  && strong->isCurrentAuthorizationSnapshot(reservation);
				if (!resumable) {
					if (strong
						&& strong->_pendingSessionCreation == reservation) {
						strong->applyPendingAuthorizationFailure(reservation);
						strong->clearPendingSessionCreation(reservation);
					}
					if (!reservation->isCompleted()
						&& !reservation->finish(false)) {
						LOG(("MTP Error: refused to complete the rejected "
							 "session reservation."));
					}
					return;
				}
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
				if (auto before = base::take(
						strong
							->_beforePendingSessionRollbackResumeForRegressionTest)) {
					before();
				}
#endif
				if (!reservation->beginResumingAfterRollback()) {
					strong->clearPendingSessionCreation(reservation);
					LOG(("MTP Error: refused to resume the session "
						 "reservation."));
					if (!reservation->finish(false)) {
						LOG(("MTP Error: refused to complete the rejected "
							 "session reservation."));
					}
					return;
				}
				const auto resumed = strong->createSession(
					reservation->user(), reservation->serialized(),
					reservation->streamVersion(), reservation->takeSettings(),
					[reservation](bool committed) {
						if (!reservation->finish(committed)) {
							LOG(("MTP Error: refused to complete the resumed "
								 "session reservation."));
						}
					},
					false, reservation);
				if (reservation->authorizationFailureObserved()) {
					// Copied: the logout resets the member.
					const auto current = strong->_pendingSessionCreation;
					strong->applyPendingAuthorizationFailure(current);
					if (strong->_pendingSessionCreation) {
						strong->cancelPendingSessionCreation();
					} else if (!reservation->isCompleted()
							   && !reservation->finish(false)) {
						LOG(("MTP Error: refused to complete the rejected "
							 "session reservation."));
					}
					return;
				}
				if (!resumed) {
					strong->clearPendingSessionCreation(reservation);
					if (!reservation->finish(false)) {
						LOG(("MTP Error: refused to complete the resumed "
							 "session "
							 "reservation."));
					}
				}
			},
			rollback->created);
		return true;
	}
	if (cacheBinding == Storage::ServerCacheBindingStatus::Unreadable) {
		LOG(("MTP Error: refused session creation because the server "
			 "cache binding could not be read."));
		return false;
	}
	if (cacheBinding == Storage::ServerCacheBindingStatus::Mismatch) {
		if (!_mtp->dcOptions().isAuthorized(authorizedDcId)
			&& !_mtp->dcOptions().markAuthorized(authorizedDcId)) {
			return false;
		}
		_serverCacheBindingMismatchPending = true;
		_mtp->stopForServerEnrollment();
		_mtpValue = _mtp.get();
		_serverCacheBindingMismatch.fire({});
		return false;
	}
	const auto needsCacheBinding
		= cacheBinding == Storage::ServerCacheBindingStatus::None
		  && bool(customServer.key);
	if (needsCacheBinding && !done
		&& !_local->ensureServerCacheBinding(cacheBindingToWrite)) {
		LOG(("MTP Error: could not persist the server cache binding before "
			 "session creation."));
		return false;
	}
	_serverCacheBindingMismatchPending = false;

	if (!done) {
		_session = std::make_unique<Session>(this, user, std::move(settings));
		if (!serialized.isEmpty()) {
			local().readSelf(_session.get(), serialized, streamVersion);
		}
	}
	const auto previousOptions = _mtp->dcOptions().serialize();
	const auto markedAuthorized = _mtp->dcOptions().markAuthorized(
		authorizedDcId);
	if (done) {
		auto pending = std::make_shared<PendingSessionCreation>(
			PendingSessionCreation::Params{
				.mtpGeneration = _mtpGeneration,
				.pin = customServer,
				.authorizationMainDcId = authorizationMainDcId,
				.authorizationMainDcKey = authorizationMainDcKey,
				.previousOptions = previousOptions,
				.markedAuthorized = markedAuthorized,
				.userId = userId,
				.provisionalCacheBinding
				= customServer.key ? std::make_optional(cacheBindingToWrite)
								   : std::nullopt,
				.user = user,
				.serialized = std::move(serialized),
				.streamVersion = streamVersion,
				.settings = std::move(settings),
				.done = std::move(done),
				.authorizationFailure
				= replacingPending
					  ? replacingPending->shareAuthorizationFailure()
					  : nullptr,
			});
		setPendingSessionCreation(pending, replacingPending);
		const auto beginAuthorizationWrite = crl::guard(this, [=] {
			if (_pendingSessionCreation != pending || _loggingOut
				|| !isCurrentAuthorizationSnapshot(pending)) {
				crl::on_main(this, [=] {
					finishPendingSessionCreation(pending, false);
				});
				return;
			}
			if (!pending->beginWriting()) {
				LOG(("MTP Error: refused to start the pending authorization "
					 "write."));
				finishPendingSessionCreation(pending, false);
				return;
			}
			_local->writeMtpAuthorizationAsync(
				pending->cancellation(),
				[=]() -> std::optional<QByteArray> {
					if (_pendingSessionCreation != pending || _loggingOut
						|| pending->cancellation()->cancelled()
						|| !isCurrentAuthorizationSnapshot(pending)) {
						return std::nullopt;
					}
					return serializeMtpAuthorization(pending->userId());
				},
				crl::guard(this,
						   [=](bool committed) {
							   finishPendingSessionCreation(pending, committed);
						   }),
				crl::guard(
					this, [=](Storage::MtpAuthorizationWriteFailure failure) {
						const auto state = pending->state();
						if (state == PendingSessionCreation::State::Writing) {
							if (!pending->setWriteFailure(failure)) {
								LOG(("MTP Error: refused to record the "
									 "authorization write failure."));
							}
						} else if (state
									   != PendingSessionCreation::State::
										   RestoringIntent
								   && !pending->isCompleted()) {
							LOG(("MTP Error: ignored an authorization write "
								 "failure outside the writing phase."));
						}
					}));
		});
		if (customServer.key) {
			_local->ensureServerCacheBindingAsync(
				cacheBindingToWrite, pending->cancellation(),
				crl::guard(this,
						   [=](bool written) {
							   if (written) {
								   beginAuthorizationWrite();
							   } else {
								   finishPendingSessionCreation(pending, false,
																true);
							   }
						   }),
				pending->cacheBindingCreated());
		} else {
			beginAuthorizationWrite();
		}
		return true;
	}
	const auto instance = _mtp.get();
	const auto restoreOptions = [this, instance, previousOptions] {
		if (_mtp.get() != instance) {
			return;
		}
		if (!instance->dcOptions().constructFromSerialized(previousOptions)) {
			instance->dcOptions().constructBlocked();
		}
	};
	const auto committed = details::CommitPostAuthMtpAuthorization(
		_local.get(),
		[=] {
			if (!_mtpKeysToDestroy.empty()) {
				destroyMtpKeys(base::take(_mtpKeysToDestroy));
			}
			// Session construction can fail the durable authorization commit.
			// Register it only after that commit succeeds, while it is still
			// unpublished and before observers see the session.
			Core::App().downloadManager().trackSession(_session.get());
			_sessionValue = _session.get();
			_sessionUserId = 0;
		},
		[=] {
			if (!local().writeMtpAuthorizationFailure()) {
				LOG(("MTP Error: could not persist the authorization failure "
					 "marker; keeping the account closed for this run, but "
					 "restart closure is not guaranteed."));
			}
			LOG(("MTP Error: could not synchronously persist the authorization "
				"state; keeping the account closed."));
			if (markedAuthorized) {
				restoreOptions();
				if (!local().writeMtpConfig(true)) {
					LOG(("MTP Error: could not persist the restored config; "
						 "the account is not guaranteed closed on restart."));
					if (_mtp.get() == instance) {
						instance->dcOptions().constructBlocked();
					}
				}
			} else {
				if (_mtp.get() == instance) {
					instance->dcOptions().clearAuthorized();
					instance->dcOptions().constructBlocked();
				}
			}
			_session.reset();
		});
	if (!committed) {
		return false;
	}

	Ensures(_session != nullptr);
	local().writeSelf();
	return true;
}

bool Account::isCurrent(
	const std::shared_ptr<PendingSessionCreation> &pending) const {
	return pending && _mtp && pending->mtpGeneration() == _mtpGeneration
		   && SameAuthorizationPin(pending->pin(),
								   _mtp->dcOptions().customServer());
}

bool Account::isCurrentAuthorizationSnapshot(
	const std::shared_ptr<PendingSessionCreation> &pending) const {
	return isCurrent(pending)
		   && pending->authorizationSnapshotMainDcKeyMatches(
			   _mtp->mainDcId(), _mtp->getKeysForWrite());
}

bool Account::isCurrentAuthorizationReset(uint64 generation,
										  const MTP::Instance *instance,
										  const MTP::CustomServer &pin) const {
	if (!instance || generation != _mtpGeneration || _mtp.get() != instance) {
		return false;
	}
	if (_authorizationResetBlockedGeneration == generation) {
		return SameAuthorizationPin(_authorizationResetBlockedPin, pin)
			   && instance->dcOptions().blocked();
	}
	return SameAuthorizationPin(pin, instance->dcOptions().customServer());
}

void Account::setPendingSessionCreation(
	std::shared_ptr<PendingSessionCreation> pending,
	std::shared_ptr<PendingSessionCreation> replacing) {
	Expects(_pendingSessionCreation == replacing);
	std::atomic_store_explicit(&_pendingSessionCreationFailureTarget, pending,
							   std::memory_order_release);
	_pendingSessionCreation = std::move(pending);
}

void Account::clearPendingSessionCreation(
	const std::shared_ptr<PendingSessionCreation> &pending) {
	if (_pendingSessionCreation != pending) {
		return;
	}
	_pendingSessionCreation = nullptr;
	std::atomic_store_explicit(&_pendingSessionCreationFailureTarget,
							   std::shared_ptr<PendingSessionCreation>(),
							   std::memory_order_release);
	_pendingSessionCleared.fire({});
}

UserId Account::pendingSessionUserId() const {
	const auto &pending = _pendingSessionCreation;
	return (pending && !pending->isCompleted()
			&& !pending->cancellation()->cancelled())
			   ? pending->userId()
			   : UserId();
}

bool Account::pendingAuthorizationFailureApplies(
	const std::shared_ptr<PendingSessionCreation> &pending) const {
	if (!pending || !pending->authorizationFailureObserved()) {
		return false;
	}
	const auto rejectedPublished = pending->sessionPublished() && _session;
	return (rejectedPublished || _pendingSessionCreation == pending)
		   && isCurrent(pending);
}

void Account::applyPendingAuthorizationFailure(
	const std::shared_ptr<PendingSessionCreation> &pending) {
	if (pendingAuthorizationFailureApplies(pending)
		&& pending->claimAuthorizationFailure() && !_loggingOut) {
		loggedOut(loggedOutUserId(), _storedSessionRestorePending);
	}
}

bool Account::handlePendingAuthorizationFailure(
	const std::shared_ptr<PendingSessionCreation> &pending) {
	const auto applies = pendingAuthorizationFailureApplies(pending);
	applyPendingAuthorizationFailure(pending);
	return applies;
}

void Account::rollbackPendingServerCacheBinding(
	const std::shared_ptr<PendingSessionCreation> &pending) {
	if (!pending || !pending->queueCacheBindingRollback()) {
		return;
	}
	_local->rollbackServerCacheBindingAsync(pending->provisionalCacheBinding(),
											nullptr,
											pending->cacheBindingCreated());
}

void Account::cancelPendingSessionCreation() {
	const auto pending = _pendingSessionCreation;
	if (!pending || pending->isCompleted()) {
		return;
	}
	_sessionCreationAttemptGeneration.fetch_add(1, std::memory_order_acq_rel);
	if (_storedSessionRestorePending) {
		_storedSessionRestoreCancelled = true;
	}
	if (pending->state() == PendingSessionCreation::State::RestoringIntent) {
		return;
	}
	const auto current = isCurrent(pending);
	const auto authorizationWriteStarted
		= pending->state() == PendingSessionCreation::State::Writing
		  || pending->state() == PendingSessionCreation::State::ClearingIntent
		  || pending->state() == PendingSessionCreation::State::Published;
	pending->cancellation()->cancel();
	// WHY: the writer is ordered, so this marker restore lands before
	// any replacement write and a crash mid-wipe stays closed. It isn't
	// retried, because a failed restore is closed by those writes.
	const auto shouldRestoreFailureMarker = authorizationWriteStarted;
	const auto sessionWasPublished
		= _session && (_sessionValue.current() == _session.get());
	if (!shouldRestoreFailureMarker) {
		clearPendingSessionCreation(pending);
	}
	rollbackPendingServerCacheBinding(pending);
	if (current && pending->markedAuthorized()
		&& !_mtp->dcOptions().constructFromSerialized(
			pending->previousOptions())) {
		_mtp->dcOptions().constructBlocked();
	}
	if (!sessionWasPublished) {
		_session.reset();
	}
	if (shouldRestoreFailureMarker) {
		if (!pending->beginRestoringIntent()) {
			LOG(("MTP Error: refused to restore the pending authorization "
				 "failure marker."));
			if (!pending->finish(false)) {
				LOG(("MTP Error: refused to complete the canceled session "
					 "creation."));
			}
			return;
		}
		writePendingSessionCreationFailureMarker(pending);
		return;
	}
	if (!pending->finish(false)) {
		LOG(("MTP Error: refused to complete the canceled session creation."));
	}
}

void Account::finishPendingSessionCreation(
	const std::shared_ptr<PendingSessionCreation> &pending, bool committed,
	bool cacheBindingFailed) {
	if (!pending || pending->isCompleted()) {
		return;
	}
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	if (auto hold
		= base::take(_holdPendingSessionCompletionForRegressionTest)) {
		hold([=] {
			finishPendingSessionCreation(pending, committed,
										 cacheBindingFailed);
		});
		return;
	}
#endif
	if (handlePendingAuthorizationFailure(pending)
		|| pending->state() == PendingSessionCreation::State::RestoringIntent) {
		return;
	}
	const auto valid = _pendingSessionCreation == pending && !_loggingOut
					   && isCurrentAuthorizationSnapshot(pending)
					   && !pending->cancellation()->cancelled() && !_session
					   && !_sessionValue.current()
					   && !pending->authorizationFailureObserved();
	if (committed && !valid) {
		const auto reason = (_pendingSessionCreation != pending)
								? u"the pending attempt was replaced"_q
							: (_loggingOut) ? u"logout is in progress"_q
							: (!isCurrent(pending))
								? u"the MTP instance or server pin changed"_q
							: (!isCurrentAuthorizationSnapshot(pending))
								? u"the main DC authorization key changed"_q
							: (pending->cancellation()->cancelled())
								? u"the attempt was canceled"_q
							: (_session || _sessionValue.current())
								? u"another session is already published"_q
							: pending->authorizationFailureObserved()
								? u"the server rejected the authorization"_q
								: u"the attempt is no longer valid"_q;
		LOG(("MTP Error: discarded the durable authorization because %1.")
				.arg(reason));
	}
	if (committed && valid) {
		if (pending->state() == PendingSessionCreation::State::Writing) {
			if (!pending->beginClearingIntent()) {
				LOG(("MTP Error: refused to clear the pending authorization "
					 "intent."));
				finishPendingSessionCreation(pending, false);
				return;
			}
			clearPendingSessionCreationIntent(pending, 1);
			return;
		}
		_session = std::make_unique<Session>(this, pending->user(),
											 pending->takeSettings());
		if (!pending->serialized().isEmpty()) {
			local().readSelf(_session.get(), pending->serialized(),
							 pending->streamVersion());
		}
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
		if (auto before
			= base::take(_beforePendingSessionPublicationForRegressionTest)) {
			before();
		}
#endif
		if (pending->tryPublish()) {
			if (!_mtpKeysToDestroy.empty()) {
				destroyMtpKeys(base::take(_mtpKeysToDestroy));
			}
			Core::App().downloadManager().trackSession(_session.get());
			const auto attemptSession = _session.get();
			_sessionUserId = 0;
			const auto weak = base::make_weak(this);
			_sessionValue = attemptSession;
			const auto strong = weak.get();
			if (!strong) {
				LOG(("MTP Error: discarded the durable authorization because "
					 "the "
					 "account was destroyed during session publication."));
				if (pending->active() && !pending->finish(false)) {
					LOG(("MTP Error: refused to complete the destroyed "
						 "session creation."));
				}
				return;
			}
			if (!strong->_session
				|| strong->_sessionValue.current() != strong->_session.get()
				|| strong->_loggingOut || !strong->isCurrent(pending)
				|| !strong->isCurrentAuthorizationSnapshot(pending)
				|| pending->cancellation()->cancelled()
				|| pending->authorizationFailureObserved()
				|| !pending->tryCompletePublication()) {
				const auto reason
					= (!strong->_session)
						  ? u"logout destroyed the new session during publication"_q
					  : (strong->_sessionValue.current()
						 != strong->_session.get())
						  ? u"a session-value observer replaced the publication"_q
					  : strong->_loggingOut
						  ? u"logout began during publication"_q
					  : !strong->isCurrent(pending)
						  ? u"the MTP instance or server pin changed during publication"_q
					  : !strong->isCurrentAuthorizationSnapshot(pending)
						  ? u"the main DC authorization key changed during publication"_q
					  : pending->cancellation()->cancelled()
						  ? u"session creation was canceled during publication"_q
					  : pending->authorizationFailureObserved()
						  ? u"the server rejected the authorization during publication"_q
						  : u"the MTP instance or server pin changed during publication"_q;
				LOG(("MTP Error: discarded the durable authorization because "
					 "%1.")
						.arg(reason));
				if (pending->active()
					&& strong->_pendingSessionCreation == pending) {
					if (strong->handlePendingAuthorizationFailure(pending)) {
						return;
					}
					strong->cancelPendingSessionCreation();
				}
				if (const auto afterObservers = weak.get();
					afterObservers
					&& afterObservers->_session.get() == attemptSession) {
					if (afterObservers->_sessionValue.current()
						== attemptSession) {
						if (afterObservers->_loggingOut) {
							afterObservers->destroySession(
								DestroyReason::LoggedOut);
							return;
						}
						afterObservers->_sessionValue = nullptr;
					}
					if (const auto afterUnpublish = weak.get();
						afterUnpublish
						&& afterUnpublish->_session.get() == attemptSession) {
						afterUnpublish->_session.reset();
					}
				}
				return;
			}
			strong->_unclosedUserId = 0;
			strong->clearPendingSessionCreation(pending);
			strong->local().writeSelf();
			if (pending->writeMtpDataOnCompletion()) {
				strong->_local->writeMtpData();
			}
			if (pending->writeMtpConfigOnCompletion()) {
				strong->_local->writeMtpConfig();
			}
			if (!pending->finish(true)) {
				LOG(("MTP Error: refused to complete the published session "
					 "creation."));
			}
			return;
		}
		LOG(("MTP Error: discarded the durable authorization because the "
			 "authorization failure was recorded during publication."));
		_session.reset();
	}
	const auto authorizationWriteStarted
		= pending->state() == PendingSessionCreation::State::Writing
		  || pending->state() == PendingSessionCreation::State::ClearingIntent
		  || pending->state() == PendingSessionCreation::State::Published;
	const auto authorizationClearFailed
		= pending->state() == PendingSessionCreation::State::ClearingIntent;
	const auto shouldRestoreFailureMarker
		= authorizationWriteStarted
		  || (_storedSessionRestorePending
			  && _pendingSessionCreation == pending);
	if (!shouldRestoreFailureMarker && _pendingSessionCreation == pending) {
		clearPendingSessionCreation(pending);
	}
	pending->cancellation()->cancel();
	rollbackPendingServerCacheBinding(pending);
	if (isCurrent(pending)) {
		if (pending->markedAuthorized()) {
			if (!_mtp->dcOptions().constructFromSerialized(
					pending->previousOptions())) {
				_mtp->dcOptions().constructBlocked();
			}
		} else {
			_mtp->dcOptions().clearAuthorized();
			_mtp->dcOptions().constructBlocked();
		}
	}
	_session.reset();
	if (!committed) {
		if (cacheBindingFailed) {
			LOG(("MTP Error: could not persist the server cache binding; "
				 "keeping the account closed."));
		} else if (authorizationClearFailed) {
			LOG(("MTP Error: could not durably clear the pending authorization "
				 "failure marker; keeping the account closed."));
		} else if (pending->writeFailure()
				   == Storage::MtpAuthorizationWriteFailure::Intent) {
			LOG(("MTP Error: could not persist the write-ahead authorization "
				 "intent; keeping the account closed for this run, but restart "
				 "closure is not guaranteed."));
		} else if (pending->writeFailure()
				   == Storage::MtpAuthorizationWriteFailure::Stale) {
			LOG(("MTP Error: dropped a stale authorization snapshot; keeping "
				 "the account closed."));
		} else if (pending->writeFailure()
				   == Storage::MtpAuthorizationWriteFailure::Snapshot) {
			LOG(("MTP Error: could not persist the authorization snapshot; "
				 "keeping the account closed."));
		} else if (authorizationWriteStarted) {
			LOG(("MTP Error: authorization persistence was canceled; keeping "
				 "the "
				 "account closed."));
		} else {
			LOG(("MTP Error: refused to persist the authorization because the "
				 "pending attempt was no longer current."));
		}
	}
	if (shouldRestoreFailureMarker) {
		_unclosedUserId = pending->userId();
		if (!pending->beginRestoringIntent()) {
			LOG(("MTP Error: refused to restore the failed authorization "
				 "intent."));
			if (!pending->finish(false)) {
				LOG(("MTP Error: refused to complete the failed authorization "
					 "intent."));
			}
			return;
		}
		writePendingSessionCreationFailureMarker(pending);
		return;
	}
	clearPendingSessionCreation(pending);
	if (!pending->finish(false)) {
		LOG(("MTP Error: refused to complete the failed session creation."));
	}
}

void Account::finishPendingSessionCreationAfterFailureMarker(
	const std::shared_ptr<PendingSessionCreation> &pending, bool written) {
	if (!pending
		|| pending->state() != PendingSessionCreation::State::RestoringIntent) {
		return;
	}
	if (written) {
		_unclosedUserId = 0;
	}
	applyPendingAuthorizationFailure(pending);
	clearPendingSessionCreation(pending);
	pending->finishAfterFailureMarker(written);
}

void Account::writePendingSessionCreationFailureMarker(
	const std::shared_ptr<PendingSessionCreation> &pending) {
	Expects(pending != nullptr);
	Expects(pending->state() == PendingSessionCreation::State::RestoringIntent);
	const auto weak = base::make_weak(this);
	_local->writeMtpAuthorizationFailureAsync([weak, pending](bool written) {
		if (const auto strong = weak.get()) {
			strong->finishPendingSessionCreationAfterFailureMarker(pending,
																   written);
		} else {
			pending->finishAfterFailureMarker(written);
		}
	});
}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
void Account::recordPendingAuthorizationFailureForRegressionTest() {
	Expects(_pendingSessionCreation != nullptr);
	_pendingSessionCreation->recordAuthorizationFailure();
}

bool Account::pendingAuthorizationFailureObservedForRegressionTest() const {
	return _pendingSessionCreation
		   && _pendingSessionCreation->authorizationFailureObserved();
}

bool Account::pendingAuthorizationWriteStartedForRegressionTest() const {
	return _pendingSessionCreation
		   && (_pendingSessionCreation->state()
				   == PendingSessionCreation::State::Writing
			   || _pendingSessionCreation->state()
					  == PendingSessionCreation::State::ClearingIntent);
}

bool Account::pendingAuthorizationIntentClearingForRegressionTest() const {
	return _pendingSessionCreation
		   && _pendingSessionCreation->state()
				  == PendingSessionCreation::State::ClearingIntent;
}
#endif

void Account::clearPendingSessionCreationIntent(
	const std::shared_ptr<PendingSessionCreation> &pending, int retriesLeft) {
	Expects(pending != nullptr);
	Expects(pending->state() == PendingSessionCreation::State::ClearingIntent);
	_local->clearMtpAuthorizationFailureAsync(
		pending->cancellation(), crl::guard(this, [=](bool cleared) {
			if (pending->state()
					== PendingSessionCreation::State::RestoringIntent
				|| pending->isCompleted()) {
				return;
			}
			if (cleared) {
				finishPendingSessionCreation(pending, true);
				return;
			}
			if (_pendingSessionCreation != pending
				|| pending->state()
					   != PendingSessionCreation::State::ClearingIntent
				|| pending->cancellation()->cancelled()) {
				finishPendingSessionCreation(pending, false);
				return;
			}
			if (retriesLeft > 0) {
				LOG(("MTP Error: failed to clear the pending authorization "
					 "failure marker; retrying before publication."));
				clearPendingSessionCreationIntent(pending, retriesLeft - 1);
				return;
			}
			LOG(("MTP Error: could not durably clear the pending authorization "
				 "failure marker; rolling the attempt back."));
			finishPendingSessionCreation(pending, false);
		}));
}

void Account::destroySession(DestroyReason reason) {
	// While the stored user id is still known. Not from the destructor,
	// where the account list is being torn down.
	if (reason != DestroyReason::Quitting) {
		if (_storedSessionRestorePending) {
			endStoredSessionRestore();
		} else if (sessionExists()) {
			_domain->accountSessionEnded(this, session().uniqueId());
		}
	}
	_storedSessionSettings.reset();
	_sessionUserId = 0;
	_unclosedUserId = 0;
	_sessionUserSerialized = {};
	if (!sessionExists()) {
		return;
	}

	// Assigning _sessionValue fires sessionChanges() synchronously, and a
	// listener may enter a nested event dispatch that drains crl::on_main.
	// Nothing may delete this Account while we're still on the stack.
	_destroyingSession = true;
	_sessionValue = nullptr;

	if (reason == DestroyReason::LoggedOut) {
		_sessionCachesCleared = _session->finishLogout();
	}
	_session = nullptr;
	_destroyingSession = false;
}

void Account::endStoredSessionRestore() {
	if (!std::exchange(_storedSessionRestorePending, false)) {
		return;
	}
	_domain->accountSessionEnded(
		this, sessionExists()
				  ? session().uniqueId()
				  : willHaveSessionUniqueId(_mtp ? &_mtp->config() : nullptr));
}

bool Account::destroyingSession() const {
	return _destroyingSession;
}

bool Account::sessionExists() const {
	return (_sessionValue.current() != nullptr);
}

Session &Account::session() const {
	Expects(sessionExists());

	return *_sessionValue.current();
}

Session *Account::maybeSession() const {
	return _sessionValue.current();
}

rpl::producer<Session*> Account::sessionValue() const {
	return _sessionValue.value();
}

rpl::producer<Session*> Account::sessionChanges() const {
	return _sessionValue.changes();
}

rpl::producer<> Account::sessionRestored() const {
	return _sessionRestored.events();
}

rpl::producer<> Account::sessionRestoreFailed() const {
	return _sessionRestoreFailed.events();
}

rpl::producer<not_null<MTP::Instance*>> Account::mtpValue() const {
	return _mtpValue.value() | rpl::map([](MTP::Instance *instance) {
		return not_null{ instance };
	});
}

rpl::producer<not_null<MTP::Instance*>> Account::mtpMainSessionValue() const {
	return mtpValue() | rpl::map([=](not_null<MTP::Instance*> instance) {
		return instance->mainDcIdValue() | rpl::map_to(instance);
	}) | rpl::flatten_latest();
}

rpl::producer<MTPUpdates> Account::mtpUpdates() const {
	return _mtpUpdates.events();
}

rpl::producer<> Account::mtpNewSessionCreated() const {
	return _mtpNewSessionCreated.events();
}

rpl::producer<> Account::serverCacheBindingMismatch() const {
	return _serverCacheBindingMismatch.events();
}

void Account::setMtpMainDcId(MTP::DcId mainDcId) {
	Expects(!_mtp);

	_mtpFields.mainDcId = mainDcId;
}

void Account::setLegacyMtpKey(std::shared_ptr<MTP::AuthKey> key) {
	Expects(!_mtp);
	Expects(key != nullptr);

	_mtpFields.keys.push_back(std::move(key));
}

QByteArray Account::serializeMtpAuthorization() const {
	return serializeMtpAuthorization(nullptr);
}

QByteArray Account::serializeMtpAuthorization(bool *hasKeys) const {
	if (hasKeys) {
		*hasKeys = false;
	}
	const auto serialize = [&](MTP::DcId mainDcId,
							   const MTP::AuthKeysList &keys,
							   const MTP::AuthKeysList &keysToDestroy) {
		if (hasKeys) {
			*hasKeys = !keys.empty() || !keysToDestroy.empty();
		}
		const auto keysSize = [](auto &list) {
			const auto keyDataSize = MTP::AuthKey::Data().size();
			return sizeof(qint32)
				+ list.size() * (sizeof(qint32) + keyDataSize);
		};
		const auto writeKeys = [](
				QDataStream &stream,
				const MTP::AuthKeysList &keys) {
			stream << qint32(keys.size());
			for (const auto &key : keys) {
				stream << qint32(key->dcId());
				key->write(stream);
			}
		};

		auto result = QByteArray();
		// wide tag + userId + mainDcId
		auto size = 2 * sizeof(quint64) + sizeof(qint32);
		size += keysSize(keys) + keysSize(keysToDestroy);
		result.reserve(size);
		{
			QDataStream stream(&result, QIODevice::WriteOnly);
			stream.setVersion(QDataStream::Qt_5_1);

			const auto currentUserId = _session
				? _session->userId()
				: UserId();
			stream
				<< quint64(kWideIdsTag)
				<< quint64(currentUserId.bare)
				<< qint32(mainDcId);
			writeKeys(stream, keys);
			writeKeys(stream, keysToDestroy);

			DEBUG_LOG(("MTP Info: Keys written, userId: %1, dcId: %2"
				).arg(currentUserId.bare
				).arg(mainDcId));
		}
		return result;
	};
	if (_mtp) {
		auto keys = _mtp->getKeysForWrite();
		const auto currentPin = _mtp->dcOptions().customServer();
		const auto currentPinAuthorized = currentPin.key
			&& _mtp->dcOptions().isAuthorized(currentPin.dcId);
		if (!_sessionUserId && !sessionExists() && !currentPinAuthorized) {
			keys.clear();
		}
		auto keysToDestroy = MTP::AuthKeysList();
		if (_mtpForKeysDestroy
			&& authorizationStateMatchesCurrentPin(_mtpForKeysDestroyPin)) {
			keysToDestroy = _mtpForKeysDestroy->getKeysForWrite();
		}
		if (authorizationStateMatchesCurrentPin(_mtpKeysToDestroyPin)) {
			keysToDestroy.insert(
				keysToDestroy.end(),
				_mtpKeysToDestroy.begin(),
				_mtpKeysToDestroy.end());
		}
		return serialize(_mtp->mainDcId(), keys, keysToDestroy);
	}
	const auto &keys = _mtpFields.keys;
	// A deferred key list has no trusted pin identity until the live MTP
	// instance verifies it. Never carry it across a restart where that
	// association is unavailable.
	const auto keysToDestroy = MTP::AuthKeysList();
	return serialize(_mtpFields.mainDcId, keys, keysToDestroy);
}

QByteArray Account::serializeMtpAuthorization(UserId userId) const {
	auto hasKeys = false;
	auto serialized = serializeMtpAuthorization(&hasKeys);
	return details::WithMtpAuthorizationUserId(std::move(serialized),
											   userId.bare, hasKeys);
}

void Account::setSessionUserId(UserId userId) {
	Expects(!sessionExists());

	_sessionUserId = userId;
}

UserId Account::takeSessionUserId() {
	Expects(!sessionExists());

	return base::take(_sessionUserId);
}

void Account::setSessionFromStorage(
		std::unique_ptr<SessionSettings> data,
		QByteArray &&selfSerialized,
		int32 selfStreamVersion) {
	Expects(!sessionExists());

	DEBUG_LOG(("sessionUserSerialized set: %1"
		).arg(selfSerialized.size()));

	_storedSessionSettings = std::move(data);
	_sessionUserSerialized = std::move(selfSerialized);
	_sessionUserStreamVersion = selfStreamVersion;
}

SessionSettings *Account::getSessionSettings() {
	if (_sessionUserId) {
		return _storedSessionSettings
			? _storedSessionSettings.get()
			: nullptr;
	} else if (const auto session = maybeSession()) {
		return &session->settings();
	}
	return nullptr;
}

void Account::setMtpAuthorization(const QByteArray &serialized) {
	Expects(!_mtp);

	QDataStream stream(serialized);
	stream.setVersion(QDataStream::Qt_5_1);

	auto legacyUserId = Serialize::read<qint32>(stream);
	auto legacyMainDcId = Serialize::read<qint32>(stream);
	auto userId = quint64();
	auto mainDcId = qint32();
	if (((uint64(legacyUserId) << 32) | uint64(legacyMainDcId))
		== kWideIdsTag) {
		userId = Serialize::read<quint64>(stream);
		mainDcId = Serialize::read<qint32>(stream);
	} else {
		userId = legacyUserId;
		mainDcId = legacyMainDcId;
	}
	if (stream.status() != QDataStream::Ok) {
		LOG(("MTP Error: "
			"Could not read main fields from mtp authorization."));
		return;
	}

	setSessionUserId(userId);
	_mtpFields.mainDcId = mainDcId;

	const auto readKeys = [&](auto &keys) {
		const auto count = Serialize::read<qint32>(stream);
		if (stream.status() != QDataStream::Ok) {
			LOG(("MTP Error: "
				"Could not read keys count from mtp authorization."));
			return;
		}
		keys.reserve(count);
		for (auto i = 0; i != count; ++i) {
			const auto dcId = Serialize::read<qint32>(stream);
			const auto keyData = Serialize::read<MTP::AuthKey::Data>(stream);
			if (stream.status() != QDataStream::Ok) {
				LOG(("MTP Error: "
					"Could not read key from mtp authorization."));
				return;
			}
			keys.push_back(std::make_shared<MTP::AuthKey>(MTP::AuthKey::Type::ReadFromFile, dcId, keyData));
		}
	};
	readKeys(_mtpFields.keys);
	readKeys(_mtpKeysToDestroy);
	LOG(("MTP Info: "
		"read keys, current: %1, to destroy: %2"
		).arg(_mtpFields.keys.size()
		).arg(_mtpKeysToDestroy.size()));
}

bool Account::beginServerReenrollment(details::ServerReenrollmentPrompt prompt,
									  bool accepted, Fn<void(bool)> done) {
	if (!done) {
		return false;
	}
	return details::CommitServerReenrollment(
		prompt, accepted, [this, done = std::move(done)]() mutable {
			if (!_mtp) {
				return false;
			}
			const auto pin = _mtp->dcOptions().customServer();
			if (!pin.key || !_mtp->dcOptions().isAuthorized(pin.dcId)) {
				return false;
			}
			cancelPendingSessionCreation();
			++_serverReenrollmentsQueued;
			_local->writeServerReenrollmentTombstoneAsync(crl::guard(
				this, [this, done = std::move(done)](bool written) mutable {
					if (written) {
						cancelServerEndpointRefresh();
						_mtp->stopForServerEnrollment();
					} else {
						--_serverReenrollmentsQueued;
						if (&_domain->active() != this) {
							const auto domain = _domain;
							crl::on_main(&Core::App(), [=] {
								domain->removeRedundantAccounts();
							});
						}
					}
					done(written);
				}));
			return true;
		});
}

bool Account::startMtp(
		std::unique_ptr<MTP::Config> config,
		bool startPaused) {
	Expects(!_mtp);

	const auto restoringSession = bool(_sessionUserId);
	const auto pausedUntilSessionCommit = startPaused || restoringSession;
	auto fields = base::take(_mtpFields);
	fields.mainDcId = MTP::ServerEnrollmentMainDcId({
		.hasAuthenticatedSession = restoringSession,
		.storedMainDcId = fields.mainDcId,
		.pinnedServerDcId = config->customServer().dcId,
	});
	fields.config = std::move(config);
	fields.deviceModel = Platform::DeviceModelPretty();
	fields.systemVersion = Platform::SystemVersionPretty();
	fields.startPaused = pausedUntilSessionCommit;
	++_mtpGeneration;
	_mtp = std::make_unique<MTP::Instance>(
		MTP::Instance::Mode::Normal,
		std::move(fields));

	const auto writingKeys = _mtp->lifetime().make_state<bool>(false);
	_mtp->writeKeysRequests(
	) | rpl::filter([=] {
		return !*writingKeys;
	}) | rpl::on_next([=] {
		*writingKeys = true;
		Ui::PostponeCall(_mtp.get(), [=] {
			if (!_pendingSessionCreation) {
				local().writeMtpData();
			} else if (!_pendingSessionCreation->setWriteMtpDataOnCompletion(
						   true)) {
				LOG(("MTP Info: skipped an MTP data write, %1.")
						.arg(_pendingSessionCreation
								 ->skippedCompletionWriteReason()));
			}
			*writingKeys = false;
		});
	}, _mtp->lifetime());

	const auto writingConfig = _lifetime.make_state<bool>(false);
	rpl::merge(
		_mtp->config().updates(),
		_mtp->dcOptions().changed() | rpl::to_empty
	) | rpl::filter([=] {
		return !*writingConfig;
	}) | rpl::on_next([=] {
		*writingConfig = true;
		Ui::PostponeCall(_mtp.get(), [=] {
			if (!_pendingSessionCreation) {
				local().writeMtpConfig();
			} else if (!_pendingSessionCreation->setWriteMtpConfigOnCompletion(
						   true)) {
				LOG(("MTP Info: skipped an MTP config write, %1.")
						.arg(_pendingSessionCreation
								 ->skippedCompletionWriteReason()));
			}
			*writingConfig = false;
		});
	}, _lifetime);

	_mtpFields.mainDcId = _mtp->mainDcId();

	_mtp->setUpdatesHandler([=](const MTP::Response &message) {
		checkForUpdates(message) || checkForNewSession(message);
	});
	const auto globalFailGeneration = _mtpGeneration;
	_mtp->setGlobalFailHandler([=](const MTP::Error &error,
								   const MTP::Response &) {
		const auto errorType = error.type();
		const auto attemptGeneration
			= _sessionCreationAttemptGeneration.load(std::memory_order_acquire);
		const auto pending = std::atomic_load_explicit(
			&_pendingSessionCreationFailureTarget, std::memory_order_acquire);
		if (pending && pending->mtpGeneration() == globalFailGeneration
			&& _sessionCreationAttemptGeneration.load(std::memory_order_acquire)
				   == attemptGeneration) {
			pending->recordAuthorizationFailure();
		}
		crl::on_main(this, [=] {
			if (_mtpGeneration != globalFailGeneration) {
				LOG(("MTP Error: ignored global failure %1 from a replaced "
					 "MTP instance.")
						.arg(errorType));
				return;
			}
			if (_sessionCreationAttemptGeneration.load(
					std::memory_order_acquire)
				!= attemptGeneration) {
				LOG(("MTP Error: ignored global failure %1 from a stale "
					 "session-creation attempt.")
						.arg(errorType));
				return;
			}
			if (const auto pending = _pendingSessionCreation;
				pending && pending->authorizationFailureObserved()) {
				if (!handlePendingAuthorizationFailure(pending)) {
					LOG(("MTP Error: global failure %1 ignored for a "
						 "replaced or stale session creation.")
							.arg(errorType));
					return;
				}
				LOG(("MTP Error: global failure forced logout: %1")
						.arg(errorType));
			} else if (sessionExists()) {
				LOG(("MTP Error: global failure forced logout: %1")
						.arg(errorType));
				logOut();
			}
		});
	});
	const auto mainDcConnection
		= _mtp->lifetime().make_state<Api::details::UpdateConnectionState>(
			_mtp->dcstate(_mtp->mainDcId()) == MTP::ConnectedState);
	_mtp->setStateChangedHandler([=](MTP::ShiftedDcId dc, int32 state) {
		const auto mainDc = (dc == _mtp->mainDcId());
		MTP::HandleServerEndpointRefreshConnectedState(
			mainDc, state, MTP::ConnectedState, _endpointRefresh.hasCandidate(),
			[=] {
				_serverEndpointRefreshFailures = 0;
				_serverEndpointRefreshIdentityFailure = false;
				cancelServerEndpointRefresh();
			});
		if (mainDc) {
			Core::App().settings().proxy().connectionTypeChangesNotify();
			Core::App().checkProxyRotation(this, state);
			if (mainDcConnection->update(state == MTP::ConnectedState)) {
				if (const auto session = maybeSession()) {
					session->updates().getDifferenceAfterReconnect();
				}
			}
		}
	});
	_mtp->serverEndpointRefreshRequested()
		| rpl::on_next(
			[=](MTP::ShiftedDcId shiftedDcId) {
				requestServerEndpointRefresh(shiftedDcId);
			},
			_mtp->lifetime());
	_mtp->pinnedServerFailure()
		| rpl::on_next(
			[=](const std::optional<MTP::PinnedServerFailureReport> &report) {
				_serverEndpointRefreshIdentityFailure = report.has_value();
			},
			_mtp->lifetime());
	_mtp->setSessionResetHandler([=](MTP::ShiftedDcId shiftedDcId) {
		if (const auto session = maybeSession()) {
			if (shiftedDcId == _mtp->mainDcId()) {
				session->updates().getDifference();
			}
		}
	});

	// A paused enrollment account must not create the separate key-destroyer
	// instance either. Keep these keys until the account has authenticated,
	// when createSession() resumes their normal cleanup path.
	if (!pausedUntilSessionCommit && !_mtpKeysToDestroy.empty()) {
		destroyMtpKeys(base::take(_mtpKeysToDestroy));
	}

	if (restoringSession) {
		_storedSessionRestorePending = true;
		_storedSessionRestoreCancelled = false;
		const auto instance = _mtp.get();
		const auto generation = _mtpGeneration;
		const auto weak = base::make_weak(this);
		if (!createSession(
				MakeStoredSessionUser(_sessionUserId, _sessionUserSerialized,
									  _sessionUserStreamVersion),
				_sessionUserSerialized, _sessionUserStreamVersion,
				(_storedSessionSettings ? std::move(_storedSessionSettings)
										: std::make_unique<SessionSettings>()),
				[weak, instance, generation](bool committed) {
					const auto strong = weak.get();
					if (!strong || strong->_mtp.get() != instance
						|| strong->_mtpGeneration != generation) {
						LOG(("MTP Info: ignored a stored authorization restore "
							 "result (committed: %1) for a replaced account or "
							 "MTP instance.")
								.arg(Logs::b(committed)));
						return;
					}
					if (!committed) {
						if (strong->_storedSessionRestoreCancelled) {
							strong->endStoredSessionRestore();
							LOG(("MTP Info: stored authorization restore for "
								 "account '%1' "
								 "was cancelled.")
									.arg(strong->local().dataName()));
							return;
						}
						if (!strong->_serverCacheBindingMismatchPending) {
							instance->dcOptions().constructBlocked();
						}
						LOG(("MTP Error: stored authorization for account '%1' "
							 "could not be restored; keeping the account "
							 "blocked.")
								.arg(strong->local().dataName()));
						strong->endStoredSessionRestore();
						strong->_sessionRestoreFailed.fire({});
						Ui::show(Ui::MakeInformBox(Lang::Hard::ServerError()));
						return;
					}
					strong->_sessionUserSerialized = {};
					strong->_sessionUserStreamVersion = 0;
					strong->_restoredSession = true;
					strong->_storedSessionRestorePending = false;
					instance->resume();
					const auto resumed = weak.get();
					if (!resumed || resumed->_mtp.get() != instance
						|| resumed->_mtpGeneration != generation
						|| !resumed->sessionExists()
						|| !instance->isServerEnrollmentNetworkAllowed()) {
						return;
					}
					if (const auto session = resumed->maybeSession()) {
						session->changes().sendNotifications();
					}
					const auto published = weak.get();
					if (!published || published->_mtp.get() != instance
						|| !published->sessionExists()) {
						return;
					}
					published->_sessionRestored.fire({});
					published->_appConfig->start();
					Core::App().checkStartUrls();
				})) {
			// The instance was held behind the enrollment gate until the
			// authorization snapshot committed. Do not publish it, resume
			// network traffic, or consume the stored user id after failure.
			if (!_serverCacheBindingMismatchPending) {
				_mtp->dcOptions().constructBlocked();
			}
			LOG(("MTP Error: stored authorization for account '%1' "
				 "could not be restored; keeping the account blocked.")
					.arg(local().dataName()));
			_unclosedUserId = _sessionUserId;
			endStoredSessionRestore();
			_mtpValue = _mtp.get();
			_sessionRestoreFailed.fire({});
			if (!_serverCacheBindingMismatchPending) {
				crl::on_main(&Core::App(), [] {
					Ui::show(Ui::MakeInformBox(Lang::Hard::ServerError()));
				});
			}
			return false;
		}
	}
	_storedSessionSettings = nullptr;

	if (const auto session = maybeSession()) {
		// Skip all pending self updates so that we won't local().writeSelf.
		session->changes().sendNotifications();
	}

	_mtpValue = _mtp.get();
	return true;
}

bool Account::checkForUpdates(const MTP::Response &message) {
	auto updates = MTPUpdates();
	auto from = message.reply.constData();
	if (!updates.read(from, from + message.reply.size())) {
		return false;
	}
	if (const auto pending = _pendingSessionCreation;
		pending && Api::HasForceLogoutNotification(updates)
		&& pending->recordAuthorizationFailure()) {
		LOG(("MTP Error: forced logout during session creation."));
		pending->cancellation()->cancel();
		crl::on_main(this, [=] {
			if (!handlePendingAuthorizationFailure(pending)) {
				LOG(("MTP Error: forced logout ignored for a replaced or "
					 "stale session creation."));
			}
		});
	}
	_mtpUpdates.fire(std::move(updates));
	return true;
}

bool Account::checkForNewSession(const MTP::Response &message) {
	auto newSession = MTPNewSession();
	auto from = message.reply.constData();
	if (!newSession.read(from, from + message.reply.size())) {
		return false;
	}
	_mtpNewSessionCreated.fire({});
	return true;
}

void Account::logOut() {
	if (_loggingOut) {
		return;
	}
	_loggingOut = true;
	const auto userId = loggedOutUserId();
	const auto storedSessionRestoreWasPending = _storedSessionRestorePending;
	cancelPendingSessionCreation();
	const auto done
		= [=] { loggedOut(userId, storedSessionRestoreWasPending); };
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	if (_interceptLogoutForRegressionTest) {
		_interceptLogoutForRegressionTest = false;
		_logoutDoneForRegressionTest = done;
		return;
	}
#endif
	if (_mtp) {
		_mtp->logout(done);
	} else {
		// We log out because we've forgotten passcode.
		done();
	}
}

bool Account::loggingOut() const {
	return _loggingOut;
}

void Account::forcedLogOut() {
	if (sessionExists() || _pendingSessionCreation) {
		loggedOut(loggedOutUserId(), _storedSessionRestorePending);
	}
}

UserId Account::loggedOutUserId() {
	if (sessionExists()) {
		return session().userId();
	}
	if (_pendingSessionCreation && !_pendingSessionCreation->isCompleted()) {
		return _pendingSessionCreation->userId();
	}
	return _sessionUserId;
}

void Account::loggedOut(UserId sessionUserId,
						bool storedSessionRestoreWasPending) {
	cancelPendingSessionCreation();
	_loggingOut = false;
	cancelServerEndpointRefresh();
	_restoredSession = false;
	local().clearTelegramStickerBotTokenAsync(
		crl::guard(&Core::App(), [](bool cleared) {
			if (!cleared) {
				LOG(("Failed to remove saved Telegram sticker bot token at "
					 "logout."));
				Core::App().showSecureSaveError();
			}
		}));
	Media::Player::mixer()->stopAndClear();
	destroySession(DestroyReason::LoggedOut);
	Expects(!sessionExists());
	if (_mtp) {
		// Logging out returns the account to enrollment. Stop all queued
		// work and drop the independent key-destroyer before clearing
		// authorization, so a proxy callback cannot restart the old pin.
		_mtp->stopForServerEnrollment();
		discardStaleAuthorizationState();
		_mtp->dcOptions().clearAuthorized();
		const auto unbound = !_mtp->dcOptions().blocked()
			&& !_mtp->dcOptions().hasCustomServer();
		if (unbound) {
			_mtp->dcOptions().constructUnenrolled();
		}
		_storedSessionRestorePending = storedSessionRestoreWasPending;
		resetAuthorizationKeys(sessionUserId);
	} else {
		discardStaleAuthorizationState();
		_mtpFields.keys.clear();
	}
	// WHY: clearing again would take a new identity and wipe a cache that
	// the logged out session refused to touch.
	using ResetCaches = Storage::Account::ResetCaches;
	local().reset(crl::guard(&Core::App(),
							 [](bool cleaned) {
								 if (!cleaned) {
									 Core::App().showSecureSaveError();
								 }
							 }),
				  _session ? ResetCaches::Held : ResetCaches::Clear,
				  base::take(_sessionCachesCleared));
	cSetOtherOnline(0);
}

void Account::discardStaleAuthorizationState() {
	_mtpForKeysDestroy = nullptr;
	_mtpForKeysDestroyPin.reset();
	_mtpKeysToDestroy.clear();
	_mtpKeysToDestroyPin.reset();
}

void Account::destroyMtpKeys(MTP::AuthKeysList &&keys) {
	Expects(_mtp != nullptr);

	if (keys.empty()) {
		return;
	}
	const auto currentPin = _mtp->dcOptions().customServer();
	const auto currentPinAuthorized = currentPin.key
		&& _mtp->dcOptions().isAuthorized(currentPin.dcId);
	if (!currentPinAuthorized) {
		// There is no verified destination to which these old keys can be
		// sent. Drop both the pending list and any independent destroyer.
		discardStaleAuthorizationState();
		return;
	}
	if (_mtpForKeysDestroy
		&& !authorizationStateMatchesCurrentPin(_mtpForKeysDestroyPin)) {
		// A pin change invalidates the copied config before a proxy callback
		// or logout gets a chance to observe it.
		_mtpForKeysDestroy = nullptr;
		_mtpForKeysDestroyPin.reset();
	}
	if (!_mtpKeysToDestroyPin
		|| !MTP::SameCustomServerPin(
			*_mtpKeysToDestroyPin,
			currentPin)) {
		// Keys loaded without a persisted pin, or queued for another pin,
		// must not be reused against the newly authorized server.
		_mtpKeysToDestroyPin.reset();
		return;
	}
	_mtpKeysToDestroyPin.reset();
	if (_mtpForKeysDestroy) {
		_mtpForKeysDestroy->addKeysForDestroy(std::move(keys));
		local().writeMtpData();
		return;
	}
	auto destroyFields = MTP::Instance::Fields();

	destroyFields.mainDcId = MTP::Instance::Fields::kNoneMainDc;
	destroyFields.config = std::make_unique<MTP::Config>(_mtp->config());
	destroyFields.keys = std::move(keys);
	destroyFields.deviceModel = Platform::DeviceModelPretty();
	destroyFields.systemVersion = Platform::SystemVersionPretty();
	_mtpForKeysDestroyPin = currentPin;
	_mtpForKeysDestroy = std::make_unique<MTP::Instance>(
		MTP::Instance::Mode::KeysDestroyer,
		std::move(destroyFields));
	_mtpForKeysDestroy->writeKeysRequests(
	) | rpl::on_next([=] {
		local().writeMtpData();
	}, _mtpForKeysDestroy->lifetime());
	_mtpForKeysDestroy->allKeysDestroyed(
	) | rpl::on_next([=] {
		LOG(("MTP Info: all keys scheduled for destroy are destroyed."));
		crl::on_main(this, [=] {
			_mtpForKeysDestroy = nullptr;
			_mtpForKeysDestroyPin.reset();
			local().writeMtpData();
		});
	}, _mtpForKeysDestroy->lifetime());
}

void Account::suggestMainDcId(MTP::DcId mainDcId) {
	Expects(_mtp != nullptr);

	_mtp->suggestMainDcId(mainDcId);
	if (_mtpFields.mainDcId != MTP::Instance::Fields::kNotSetMainDc) {
		_mtpFields.mainDcId = mainDcId;
	}
}

void Account::destroyStaleAuthorizationKeys() {
	Expects(_mtp != nullptr);

	for (const auto &key : _mtp->getKeysForWrite()) {
		// Disable this for now.
		if (key->type() == MTP::AuthKey::Type::ReadFromFile) {
			_mtpKeysToDestroy = _mtp->getKeysForWrite();
			const auto currentPin = _mtp->dcOptions().customServer();
			if (currentPin.key
				&& _mtp->dcOptions().isAuthorized(currentPin.dcId)) {
				_mtpKeysToDestroyPin = currentPin;
			} else {
				_mtpKeysToDestroyPin.reset();
			}
			LOG(("MTP Info: destroying stale keys, count: %1"
				).arg(_mtpKeysToDestroy.size()));
			resetAuthorizationKeys();
			return;
		}
	}
}

void Account::setHandleLoginCode(Fn<void(QString)> callback) {
	_handleLoginCode = std::move(callback);
}

void Account::handleLoginCode(const QString &code) const {
	if (_handleLoginCode) {
		_handleLoginCode(code);
	}
}

void Account::setPendingSignupInvite(PendingSignupInvite invite) {
	_pendingSignupInvite = std::move(invite);
}

PendingSignupInvite Account::takePendingSignupInvite() {
	return base::take(_pendingSignupInvite);
}

MTP::ServerEndpointRefreshEligibility
Account::serverEndpointRefreshEligibility(const MTP::CustomServer &pin) const {
	if (!sessionExists() || !_mtp) {
		return {};
	}
	const auto &options = _mtp->dcOptions();
	const auto keys = _mtp->getKeysForWrite();
	const auto hasStoredAuthKey
		= ranges::any_of(keys, [&](const MTP::AuthKeyPtr &key) {
			  return key && key->dcId() == pin.dcId
					 && key->type() == MTP::AuthKey::Type::ReadFromFile;
		  });
	return {
		.restoredSession = _restoredSession,
		.pinAuthorized = pin.key && options.isAuthorized(pin.dcId),
		.canResume = MTP::CanResumeServerEnrollment(options),
		.cacheBindingMismatch = _serverCacheBindingMismatchPending,
		.hasStoredAuthKey = hasStoredAuthKey,
		.identityFailure = _serverEndpointRefreshIdentityFailure,
	};
}

bool Account::canRefreshServerEndpoint() const {
	if (!sessionExists() || !_mtp) {
		return false;
	}
	const auto pin = _mtp->dcOptions().customServer();
	return MTP::CanRefreshServerEndpoint(serverEndpointRefreshEligibility(pin),
										 pin);
}

void Account::requestServerEndpointRefresh(MTP::ShiftedDcId shiftedDcId) {
	if (!_mtp
		|| MTP::BareDcId(shiftedDcId) != _mtp->dcOptions().customServer().dcId
		|| _serverEndpointRefreshRetryTimer->isActive()
		|| (_serverEndpointRefreshDiscovery
			&& _serverEndpointRefreshDiscovery->running())
		|| _endpointRefresh.hasOriginal() || _mtpForEndpointVerification) {
		return;
	}
	_serverEndpointRefreshDcId = shiftedDcId;
	const auto pin = _mtp->dcOptions().customServer();
	if (!_endpointRefresh.begin(serverEndpointRefreshEligibility(pin), pin)) {
		return;
	}
	const auto selection = MTP::CheckServerSelection(
		QString::fromStdString(pin.serverSelection));
	auto &proxySettings = Core::App().settings().proxy();
	const auto networkProxy = Intro::details::ServerEndpointRefreshNetworkProxy(
		proxySettings.settings(), proxySettings.selected());
	if (!_serverEndpointRefreshDiscovery) {
		_serverEndpointRefreshDiscovery = std::make_unique<
			Intro::details::ServerEndpointRefreshDiscovery>();
	}
	const auto started = _serverEndpointRefreshDiscovery->start(
		selection, QString::fromStdString(pin.discoveryOrigin), networkProxy,
		{
			.finished =
				[=](MTP::ServerDiscoveryResult result) {
					serverEndpointRefreshDiscovered(std::move(result));
				},
			.failed =
				[=](Intro::details::ServerEndpointRefreshFailure failure) {
					const auto statusCode
						= failure.httpStatusCode
							  ? QString::number(failure.httpStatusCode)
							  : u"n/a"_q;
					const auto responseStatus
						= failure.responseStatus
							  ? QString::fromLatin1(
									MTP::ServerDiscoveryResponseStatusName(
										*failure.responseStatus))
							  : u"n/a"_q;
					LOG(("MTP Error: server endpoint discovery at %1 for dc %2 "
						 "failed: %3, response status %4, HTTP status %5.")
							.arg(QString::fromStdString(pin.discoveryOrigin))
							.arg(pin.dcId)
							.arg(Intro::details::
									 ServerEndpointRefreshFailureName(
										 failure.status))
							.arg(responseStatus)
							.arg(statusCode));
					_endpointRefresh.reset();
					++_serverEndpointRefreshFailures;
					scheduleServerEndpointRefreshRetry();
				},
		});
	if (!started && _endpointRefresh.hasOriginal()) {
		_endpointRefresh.reset();
	}
}

void Account::serverEndpointRefreshDiscovered(
	MTP::ServerDiscoveryResult result) {
	if (!canRefreshServerEndpoint() || !_endpointRefresh.hasOriginal()
		|| !_mtp) {
		LOG(("MTP Error: endpoint refresh discovery result for dc %1 was "
			 "discarded because eligibility or account state changed.")
				.arg(_serverEndpointRefreshDcId));
		if (_serverEndpointRefreshDiscovery) {
			_serverEndpointRefreshDiscovery->cancel();
		}
		_endpointRefresh.reset();
		return;
	}
	const auto original = _endpointRefresh.original();
	const auto current = _mtp->dcOptions().customServer();
	if (!MTP::SameCustomServerPin(original, current)) {
		_serverEndpointRefreshDiscovery->cancel();
		_endpointRefresh.reset();
		return;
	}
	const auto selection = MTP::CheckServerSelection(
		QString::fromStdString(original.serverSelection));
	auto buildFailure = MTP::CustomServerDiscoveryFailure::None;
	const auto candidate = MTP::BuildCustomServerFromDiscovery(
		selection, result, QString::fromStdString(original.discoveryOrigin),
		&buildFailure);
	if (!candidate) {
		LOG(("MTP Error: server endpoint discovery returned an unusable "
			 "endpoint for dc %1: %2.")
				.arg(original.dcId)
				.arg(MTP::CustomServerDiscoveryFailureName(buildFailure)));
		_serverEndpointRefreshDiscovery->cancel();
		_endpointRefresh.reset();
		++_serverEndpointRefreshFailures;
		scheduleServerEndpointRefreshRetry();
		return;
	}
	const auto identityFailure = _endpointRefresh.setCandidate(*candidate);
	if (identityFailure
		!= MTP::CustomServerEndpointRefreshIdentityFailure::None) {
		if (identityFailure
			== MTP::CustomServerEndpointRefreshIdentityFailure::DcIdMismatch) {
			LOG(("MTP Error: endpoint refresh discovery changed dc id %1 to "
				 "%2.")
					.arg(original.dcId)
					.arg(candidate->dcId));
			_serverEndpointRefreshIdentityFailure = true;
			_mtp->onPinnedServerFailure(original.dcId,
										MTP::PinnedServerFailure::DcIdMismatch);
		} else if (identityFailure
				   == MTP::CustomServerEndpointRefreshIdentityFailure::
					   KeyMismatch) {
			LOG(("MTP Error: endpoint refresh discovery returned a different "
				 "key for dc %1.")
					.arg(original.dcId));
			_serverEndpointRefreshIdentityFailure = true;
			_mtp->onPinnedServerFailure(
				original.dcId, MTP::PinnedServerFailure::KeyMismatch,
				candidate->key ? candidate->key->fingerprint() : 0);
		}
		_serverEndpointRefreshDiscovery->cancel();
		_endpointRefresh.reset();
		if (!_serverEndpointRefreshIdentityFailure) {
			++_serverEndpointRefreshFailures;
			scheduleServerEndpointRefreshRetry();
		}
		return;
	}
	if (MTP::SameCustomServerEndpoint(current, *candidate)
		&& _mtp->isServerEnrollmentNetworkAllowed()) {
		_serverEndpointRefreshFailures = 0;
		cancelServerEndpointRefresh();
		return;
	}
	const auto key = [&] {
		for (const auto &stored : _mtp->getKeysForWrite()) {
			if (stored && stored->dcId() == original.dcId
				&& stored->type() == MTP::AuthKey::Type::ReadFromFile) {
				return stored;
			}
		}
		return MTP::AuthKeyPtr();
	}();
	if (!key) {
		LOG(("MTP Error: endpoint refresh has no stored auth key for dc %1.")
				.arg(original.dcId));
		_serverEndpointRefreshDiscovery->cancel();
		_endpointRefresh.reset();
		return;
	}
	_mtp->pauseForServerEndpointRefresh();

	auto fields = MTP::Instance::Fields();
	fields.mainDcId = original.dcId;
	fields.config = std::make_unique<MTP::Config>(_mtp->config());
	if (!fields.config->dcOptions().refreshCustomServerEndpoint(original,
																*candidate)) {
		LOG(("MTP Error: could not stage the refreshed endpoint for dc %1.")
				.arg(original.dcId));
		_serverEndpointRefreshDiscovery->cancel();
		_mtp->resume();
		_endpointRefresh.reset();
		++_serverEndpointRefreshFailures;
		scheduleServerEndpointRefreshRetry();
		return;
	}
	fields.keys.push_back(key);
	_endpointRefreshProofKey = key;
	fields.deviceModel = Platform::DeviceModelPretty();
	fields.systemVersion = Platform::SystemVersionPretty();
	fields.startPaused = true;
	_mtpForEndpointVerification = std::make_unique<MTP::Instance>(
		MTP::Instance::Mode::EndpointVerifier, std::move(fields));
	const auto verifier = _mtpForEndpointVerification.get();
	verifier->pinnedServerFailure()
		| rpl::on_next(
			[=](const std::optional<MTP::PinnedServerFailureReport> &report) {
				if (report && _mtp) {
					_serverEndpointRefreshIdentityFailure = true;
					_mtp->onPinnedServerFailure(
						report->shiftedDcId, report->failure,
						report->presentedFingerprint, report->pinnedHostname,
						report->dialledAddress);
				}
			},
			verifier->lifetime());
	verifier->endpointVerificationResult()
		| rpl::on_next(
			[=](MTP::EndpointVerificationConfigResult verification) {
				crl::on_main(this, [=] {
					if (_mtpForEndpointVerification.get() == verifier) {
						serverEndpointVerificationFinished(verification);
					}
				});
			},
			verifier->lifetime());
	_serverEndpointVerificationTimer->start(15 * 1000);
	verifier->resume();
}

void Account::serverEndpointVerificationFinished(
	MTP::EndpointVerificationConfigResult verification) {
	_serverEndpointVerificationTimer->stop();
	if (_serverEndpointRefreshDiscovery) {
		_serverEndpointRefreshDiscovery->cancel();
	}
	if (!_endpointRefresh.hasCandidate() || !_mtp) {
		_mtpForEndpointVerification = nullptr;
		_endpointRefreshProofKey = nullptr;
		return;
	}
	const auto authenticated = verification.authenticated;
	auto verifier = std::move(_mtpForEndpointVerification);
	Expects(verifier != nullptr);
	const auto proofKey = base::take(_endpointRefreshProofKey);
	const auto original = _endpointRefresh.original();
	const auto candidate = _endpointRefresh.candidate();
	const auto current = _mtp->dcOptions().customServer();
	const auto keys = _mtp->getKeysForWrite();
	const auto proofKeyUnchanged
		= proofKey && ranges::any_of(keys, [&](const auto &key) {
			  return key && key->dcId() == proofKey->dcId()
					 && key->type() == MTP::AuthKey::Type::ReadFromFile
					 && key->equals(proofKey);
		  });
	auto committed = false;
	if (authenticated && proofKeyUnchanged
		&& MTP::SameCustomServerPin(original, current)) {
		const auto committedRefresh = _endpointRefresh.commit(
			authenticated,
			[&] {
				const auto refreshed
					= _mtp->dcOptions().refreshCustomServerEndpoint(original,
																	candidate);
				if (!refreshed) {
					LOG(("MTP Error: could not update the active endpoint for "
						 "dc %1.")
							.arg(original.dcId));
				}
				return refreshed;
			},
			[&] {
				const auto persisted = local().writeMtpConfig(true);
				if (!persisted) {
					LOG(("MTP Error: could not persist the refreshed endpoint "
						 "for dc %1.")
							.arg(original.dcId));
				}
				return persisted;
			},
			[&] {
				if (_mtpKeysToDestroyPin
					&& MTP::SameCustomServerPin(*_mtpKeysToDestroyPin,
												original)) {
					_mtpKeysToDestroyPin = candidate;
				}
				_mtp->resume();
			},
			[&] {
				if (!_mtp->dcOptions().refreshCustomServerEndpoint(candidate,
																   original)) {
					LOG(("MTP Error: could not roll back the unpersisted "
						 "endpoint for dc %1.")
							.arg(original.dcId));
				}
			});
		committed = committedRefresh;
	} else if (!authenticated) {
		LOG(("MTP Error: refreshed endpoint verification refused for dc %1: "
			 "%2.")
				.arg(original.dcId)
				.arg(MTP::EndpointVerificationFailureReasonName(
					verification.reason)));
	} else {
		LOG(("MTP Error: pin or auth key changed before endpoint verification "
			 "committed "
			 "for dc %1.")
				.arg(original.dcId));
	}
	_endpointRefresh.reset();
	if (committed) {
		_serverEndpointRefreshFailures = 0;
		_serverEndpointRefreshRetryTimer->stop();
		return;
	}
	++_serverEndpointRefreshFailures;
	scheduleServerEndpointRefreshRetry();
}

void Account::scheduleServerEndpointRefreshRetry() {
	if (!canRefreshServerEndpoint()) {
		LOG(("MTP Error: endpoint refresh retry stopped because the pin for "
			 "dc %1 is no longer eligible.")
				.arg(_serverEndpointRefreshDcId));
		return;
	}
	if (_serverEndpointRefreshRetryTimer->isActive()) {
		return;
	}
	if (!MTP::ShouldScheduleServerEndpointRefreshRetry(
			canRefreshServerEndpoint(),
			_serverEndpointRefreshRetryTimer->isActive())) {
		return;
	}
	_serverEndpointRefreshRetryTimer->start(
		MTP::ServerEndpointRefreshRetryDelayMs(_serverEndpointRefreshFailures));
}

void Account::cancelServerEndpointRefresh() {
	if (_serverEndpointRefreshDiscovery) {
		_serverEndpointRefreshDiscovery->cancel();
	}
	_serverEndpointRefreshRetryTimer->stop();
	_serverEndpointVerificationTimer->stop();
	_mtpForEndpointVerification = nullptr;
	_endpointRefreshProofKey = nullptr;
	_endpointRefresh.reset();
}

void Account::resetAuthorizationKeys(UserId sessionUserId) {
	Expects(_mtp != nullptr);
	const auto forgetUserId = sessionUserId ? sessionUserId : loggedOutUserId();
	++_authorizationResetWritesPending;
	const auto storedRestoreWasPending = _storedSessionRestorePending;
	cancelPendingSessionCreation();
	if (sessionExists() || storedRestoreWasPending) {
		if (sessionExists()) {
			LOG(("MTP Info: resetting authorization keys is logging out the "
				 "live session."));
		} else {
			LOG(("MTP Info: resetting authorization keys is cancelling the "
				 "stored-session restore."));
		}
		const auto hadSession = sessionExists();
		destroySession(DestroyReason::LoggedOut);
		// A logout that calls this reset keeps the result it already holds.
		if (hadSession) {
			if (const auto cleared = base::take(_sessionCachesCleared)) {
				cleared(crl::guard(&Core::App(), [](bool ok) {
					if (!ok) {
						Core::App().showSecureSaveError();
					}
				}));
			}
		}
	}
	cancelServerEndpointRefresh();

	{
		const auto old = base::take(_mtp);
		auto config = std::make_unique<MTP::Config>(old->config());
		config->dcOptions().clearAuthorized();
		const auto customServer = config->customServer();
		if (!_sessionUserId
			&& !config->blocked()
			&& !customServer.key) {
			config->dcOptions().constructUnenrolled();
		}
		const auto startPaused = !_sessionUserId
			&& (!customServer.key
				|| !config->dcOptions().isAuthorized(customServer.dcId));
		startMtp(std::move(config), startPaused);
	}
	if (storedRestoreWasPending) {
		_sessionRestoreFailed.fire({});
	}
	const auto resetMtp = _mtp.get();
	const auto resetGeneration = _mtpGeneration;
	const auto pin = resetMtp->dcOptions().customServer();
	const auto binding = Storage::ServerCacheBinding{
		.fingerprintKnown = bool(pin.key),
		.fingerprint = pin.key ? pin.key->fingerprint() : uint64(0),
		.userIdKnown = bool(forgetUserId),
		.userId = forgetUserId.bare,
	};
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	_forgetBindingForRegressionTest = binding;
#endif
	_local->writeMtpConfigAndDataAsync(crl::guard(this, [=](bool written) {
		if (!isCurrentAuthorizationReset(resetGeneration, resetMtp, pin)) {
			LOG(("MTP Info: ignored a stale authorization reset completion."));
			finishAuthorizationResetWrite(resetGeneration, resetMtp, pin,
										  false);
			return;
		}
		if (written) {
			finishAuthorizationResetWrite(resetGeneration, resetMtp, pin, true);
			return;
		}
		LOG(("MTP Error: could not persist replacement authorization state; "
			 "keeping the account blocked."));
		_authorizationResetBlockedGeneration = resetGeneration;
		_authorizationResetBlockedPin = pin;
		resetMtp->dcOptions().constructBlocked();
		_local->writeMtpAuthorizationFailureAsync(
			crl::guard(this, [=](bool marked) {
				const auto current = isCurrentAuthorizationReset(
					resetGeneration, resetMtp, pin);
				finishAuthorizationResetWrite(resetGeneration, resetMtp, pin,
											  false);
				if (!current) {
					LOG(("MTP Info: ignored a stale authorization reset marker "
						 "completion."));
					return;
				}
				if (!marked) {
					LOG(("MTP Error: could not persist the authorization "
						 "failure marker during key reset; restart closure "
						 "is not guaranteed."));
				}
				Ui::show(MakePinFailureBox(
					PinFailure::AuthorizationWriteFailed, crl::guard(this, [=] {
						if (!isCurrentAuthorizationReset(resetGeneration,
														 resetMtp, pin)) {
							return false;
						}
						return details::CommitServerForget(
							_local.get(), binding, [] { Core::Restart(); });
					})));
			}));
	}));
}

void Account::finishAuthorizationResetWrite(uint64 generation,
											MTP::Instance *instance,
											MTP::CustomServer pin,
											bool written) {
	Expects(_authorizationResetWritesPending > 0);
	if (written && isCurrentAuthorizationReset(generation, instance, pin)) {
		_authorizationResetSucceededGeneration = generation;
		_authorizationResetSucceededMtp = instance;
		_authorizationResetSucceededPin = std::move(pin);
	}
	--_authorizationResetWritesPending;
	if (_authorizationResetWritesPending
		|| _authorizationResetSucceededGeneration != _mtpGeneration
		|| _authorizationResetSucceededMtp != _mtp.get() || !_mtp
		|| !SameAuthorizationPin(_authorizationResetSucceededPin,
								 _mtp->dcOptions().customServer())) {
		return;
	}
	const auto domain = _domain;
	crl::on_main(&Core::App(), [=] { domain->removeRedundantAccounts(); });
}

} // namespace Main
