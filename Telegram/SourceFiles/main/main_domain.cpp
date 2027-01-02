/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "main/main_domain.h"
#include "main/main_domain_policy.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "core/shortcuts.h"
#include "core/crash_reports.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "data/data_session.h"
#include "data/data_changes.h"
#include "data/data_user.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_dc_options.h"
#include "storage/storage_domain.h"
#include "storage/storage_account.h"
#include "storage/localstorage.h"
#include "export/export_settings.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "data/data_peer_values.h" // Data::AmPremiumValue.

namespace Main {

namespace {

// WHY: accounts without a session, `uniqueId` zero, sort last, so that
// removing a signed out one moves no acc=N position of the others.
[[nodiscard]] int OrderPosition(const std::vector<uint64> &order,
								uint64 uniqueId) {
	return uniqueId ? int(ranges::find(order, uniqueId) - begin(order))
					: int(order.size()) + 1;
}

} // namespace

Domain::Domain(const QString &dataName)
: _dataName(dataName)
, _local(std::make_unique<Storage::Domain>(this, dataName)) {
	_active.changes(
	) | rpl::take(1) | rpl::on_next([=] {
		// In case we had a legacy passcoded app we start settings here.
		Core::App().startSettingsAndBackground();

		crl::on_main(this, [=] {
			Core::App().notifications().createManager();
		});
	}, _lifetime);

	_active.changes(
	) | rpl::map([](Main::Account *account) {
		return account ? account->sessionValue() : rpl::never<Session*>();
		}) | rpl::flatten_latest(
	) | rpl::map([](Main::Session *session) {
		return session
			? session->changes().peerFlagsValue(
				session->user(),
				Data::PeerUpdate::Flag::Username)
			: rpl::never<Data::PeerUpdate>();
	}) | rpl::flatten_latest(
	) | rpl::on_next([](const Data::PeerUpdate &update) {
		CrashReports::SetAnnotation("Username", update.peer->username());
	}, _lifetime);
}

Domain::~Domain() = default;

bool Domain::started() const {
	return !_accounts.empty();
}

Storage::StartResult Domain::start(const QByteArray &passcode) {
	Expects(!started());

	const auto result = _local->start(passcode);
	if (result == Storage::StartResult::Success) {
		activateAfterStarting();
	} else {
		Assert(!started());
	}
	return result;
}

void Domain::finish() {
	_accountToActivate = -1;
	_active.reset(nullptr);
	_endedSessions.clear();
	base::take(_accounts);
}

void Domain::accountAddedInStorage(AccountWithIndex accountWithIndex) {
	Expects(accountWithIndex.account != nullptr);

	for (const auto &[index, _] : _accounts) {
		if (index == accountWithIndex.index) {
			Unexpected("Repeated account index.");
		}
	}
	const auto account = accountWithIndex.account.get();
	_accounts.push_back(std::move(accountWithIndex));
	account->sessionRestored() | rpl::take(1)
		| rpl::on_next(
			[=] {
				const auto session = account->maybeSession();
				if (!session) {
					return;
				}
				const auto settings = session->local().readExportSettings();
				if (const auto availableAt = settings.availableAt) {
					session->data().suggestStartExport(availableAt);
				}
			},
			_lifetime);
	account->sessionRestoreFailed()
		| rpl::on_next(
			[] {
				crl::on_main(&Core::App(),
							 [] { Core::App().checkStartUrls(); });
			},
			_lifetime);
}

void Domain::activateFromStorage(int index) {
	_accountToActivate = index;
}

int Domain::activeForStorage() const {
	return _accountToActivate;
}

void Domain::resetWithForgottenPasscode() {
	if (_accounts.empty()) {
		_local->startFromScratch();
		activateAfterStarting();
	} else {
		for (const auto &[index, account] : _accounts) {
			account->logOut();
		}
	}
}

void Domain::activateAfterStarting() {
	Expects(started());

	auto toActivate = _accounts.front().account.get();
	for (const auto &[index, account] : _accounts) {
		if (index == _accountToActivate) {
			toActivate = account.get();
		}
		watchSession(account.get());
	}

	activate(toActivate);
	removePasscodeIfEmpty();
}

const std::vector<Domain::AccountWithIndex> &Domain::accounts() const {
	return _accounts;
}

std::vector<not_null<Account*>> Domain::orderedAccounts() const {
	const auto order = Core::App().settings().accountsOrder();
	auto accounts = ranges::views::all(
		_accounts
	) | ranges::views::transform([](const Domain::AccountWithIndex &a) {
		return not_null{ a.account.get() };
	}) | ranges::to_vector;
	ranges::stable_sort(
		accounts, std::less<>(), [&](not_null<Account *> account) {
			return OrderPosition(order, account->sessionExists()
											? account->session().uniqueId()
											: uint64());
		});
	return accounts;
}

void Domain::accountSessionEnded(not_null<const Account *> account,
								 uint64 uniqueId) {
	_endedSessions.push_back({account.get(), uniqueId});
	// A session can end inside start(), before every account is listed.
	const auto listed = ranges::contains(
		_accounts, account.get(),
		[](const AccountWithIndex &entry) { return entry.account.get(); });
	if (listed) {
		moveEndedSessionStartLinks();
	} else {
		crl::on_main(this, [=] { moveEndedSessionStartLinks(); });
	}
}

void Domain::moveEndedSessionStartLinks() {
	if (_endedSessions.empty()) {
		return;
	}
	const auto positions = positionsWithoutEndedSessions();
	_endedSessions.clear();
	Core::MoveStartLinkAccounts(positions);
}

std::vector<int> Domain::positionsWithoutEndedSessions() const {
	const auto order = Core::App().settings().accountsOrder();
	const auto findEnded = [&](const Account *account) {
		return ranges::find(_endedSessions, account, &EndedSession::account);
	};
	// orderedAccounts() as it is once every pending restore publishes.
	const auto sorted = [&](bool withEnded) {
		auto accounts
			= ranges::views::all(_accounts)
			  | ranges::views::transform([](const Domain::AccountWithIndex &a) {
					return a.account.get();
				})
			  | ranges::to_vector;
		ranges::stable_sort(accounts, std::less<>(), [&](Account *account) {
			const auto ended = findEnded(account);
			const auto uniqueId = (ended != end(_endedSessions))
									  ? (withEnded ? ended->uniqueId : uint64())
								  : account->sessionExists()
									  ? account->session().uniqueId()
								  : account->storedSessionRestorePending()
									  ? account->willHaveSessionUniqueId(
											&account->mtp().config())
									  : uint64();
			return OrderPosition(order, uniqueId);
		});
		return accounts;
	};
	const auto before = sorted(true);
	const auto after = sorted(false);
	return ranges::views::all(before)
		   | ranges::views::transform([&](Account *account) {
				 return (findEnded(account) != end(_endedSessions))
							? 0
							: int(ranges::find(after, account) - begin(after))
								  + 1;
			 })
		   | ranges::to_vector;
}

rpl::producer<> Domain::accountsChanges() const {
	return _accountsChanges.events();
}

Account *Domain::maybeLastOrSomeAuthedAccount() {
	auto result = (Account*)nullptr;
	for (const auto &[index, account] : _accounts) {
		if (!account->sessionExists()) {
			continue;
		} else if (index == _lastActiveIndex) {
			return account.get();
		} else if (!result) {
			result = account.get();
		}
	}
	return result;
}

int Domain::accountsAuthedCount() const {
	auto result = 0;
	for (const auto &[index, account] : _accounts) {
		if (account->sessionExists()) {
			++result;
		}
	}
	return result;
}

rpl::producer<Account*> Domain::activeValue() const {
	return _active.value();
}

Account &Domain::active() const {
	Expects(!_accounts.empty());

	Ensures(_active.current() != nullptr);
	return *_active.current();
}

rpl::producer<not_null<Account*>> Domain::activeChanges() const {
	return _active.changes() | rpl::map([](Account *value) {
		return not_null{ value };
	});
}

rpl::producer<Session*> Domain::activeSessionChanges() const {
	return _activeSessions.events();
}

rpl::producer<Session*> Domain::activeSessionValue() const {
	const auto current = _accounts.empty()
		? nullptr
		: active().maybeSession();
	return rpl::single(current) | rpl::then(_activeSessions.events());
}

int Domain::unreadBadge() const {
	return _unreadBadge;
}

bool Domain::unreadBadgeMuted() const {
	return _unreadBadgeMuted;
}

rpl::producer<> Domain::unreadBadgeChanges() const {
	return _unreadBadgeChanges.events();
}

void Domain::notifyUnreadBadgeChanged() {
	for (const auto &[index, account] : _accounts) {
		if (const auto session = account->maybeSession()) {
			session->data().notifyUnreadBadgeChanged();
		}
	}
}

void Domain::updateUnreadBadge() {
	_unreadBadge = 0;
	_unreadBadgeMuted = true;
	for (const auto &[index, account] : _accounts) {
		if (const auto session = account->maybeSession()) {
			const auto data = &session->data();
			_unreadBadge += data->unreadBadge();
			if (!data->unreadBadgeMuted()) {
				_unreadBadgeMuted = false;
			}
		}
	}
	_unreadBadgeChanges.fire({});
}

void Domain::scheduleUpdateUnreadBadge() {
	if (_unreadBadgeUpdateScheduled || Core::Quitting()) {
		return;
	}
	_unreadBadgeUpdateScheduled = true;
	Core::App().postponeCall(crl::guard(&Core::App(), [=] {
		_unreadBadgeUpdateScheduled = false;
		updateUnreadBadge();
	}));
}

not_null<Main::Account*> Domain::add(MTP::Environment environment) {
	Expects(started());
	Expects(_accounts.size() < kPremiumMaxAccounts);

	static const auto cloneConfig = [](const MTP::Config &config) {
		return std::make_unique<MTP::Config>(config);
	};
	auto mainDcId = MTP::Instance::Fields::kNotSetMainDc;
	const auto accountConfig = [&](not_null<Account*> account) {
		mainDcId = account->mtp().mainDcId();
		return cloneConfig(account->mtp().config());
	};
	// A new account never inherits another one's pinned custom server:
	// the endpoint and key are per-account state the user has to enter
	// and verify, and copying them would silently point an account the
	// user meant for Telegram at a private server.
	const auto usable = [&](not_null<Account*> account) {
		const auto &config = account->mtp().config();
		return (account->mtp().environment() == environment)
			&& !config.hasCustomServer()
			&& !config.blocked();
	};
	auto config = [&] {
		if (usable(_active.current())) {
			return accountConfig(_active.current());
		}
		for (const auto &[index, account] : _accounts) {
			if (usable(account.get())) {
				return accountConfig(account.get());
			}
		}
		return (environment == MTP::Environment::Production)
			? cloneConfig(Core::App().fallbackProductionConfig())
			: std::make_unique<MTP::Config>(environment);
	}();
	auto index = 0;
	while (ranges::contains(_accounts, index, &AccountWithIndex::index)) {
		++index;
	}
	_accounts.push_back(AccountWithIndex{
		.index = index,
		.account = std::make_unique<Account>(this, _dataName, index)
	});
	const auto account = _accounts.back().account.get();
	account->setMtpMainDcId(mainDcId);
	_local->startAdded(account, std::move(config));
	watchSession(account);
	_accountsChanges.fire({});

	auto &settings = Core::App().settings();
	if (_accounts.size() == 2 && !settings.mainMenuAccountsShown()) {
		settings.setMainMenuAccountsShown(true);
		Core::App().saveSettingsDelayed();
	}

	return account;
}

bool Domain::addActivated(MTP::Environment environment, bool newWindow,
						  QString signupInviteSecret,
						  QString signupInviteOrigin) {
	const auto added = [&](not_null<Main::Account *> account) {
		const auto queueSignupInvite = [&] {
			account->setPendingSignupInvite({
				.secret = signupInviteSecret,
				.discoveryOrigin = signupInviteOrigin,
			});
		};
		Window::Controller *window = nullptr;
		if (!newWindow) {
			window = details::SelectSignupInviteWindow(
				Core::App().separateWindowFor(account),
				account.get() == _active.current(),
				[] { return Core::App().activePrimaryWindow(); });
		}
		if (!signupInviteSecret.isEmpty()) {
			const auto hasOpenIntro = window && window->widget()->hasIntro();
			details::DeliverSignupInviteToIntro(
				newWindow, hasOpenIntro,
				[&] {
					return window
						   && window->widget()->setSignupInviteSecret(
							   signupInviteSecret, signupInviteOrigin);
				},
				queueSignupInvite);
		}
		if (newWindow) {
			Core::App().ensureSeparateWindowFor(account);
		} else if (window) {
			window->activate();
		} else {
			activate(account);
		}
	};
	if (accounts().size() < maxAccounts()) {
		added(add(environment));
		return true;
	} else if (signupInviteSecret.isEmpty()) {
		for (auto &[index, account] : accounts()) {
			if (details::CanReuseAccountForAdding(
					account->sessionExists(), account->sessionPending(),
					account->serverWipeExpected(),
					account->mtp().environment() == environment,
					account->mtp().dcOptions().blocked())) {
				added(account.get());
				return true;
			}
		}
	} else {
		const auto &list = accounts();
		auto slots = std::vector<details::SignupInviteSlot>();
		slots.reserve(list.size());
		for (const auto &item : list) {
			const auto account = item.account.get();
			const auto &config = account->mtp().config();
			const auto pin = config.customServer();
			slots.push_back({
				.hasSession = account->sessionExists(),
				.sessionPending = account->sessionPending(),
				.wipeExpected = account->serverWipeExpected(),
				.sameEnvironment = account->mtp().environment() == environment,
				.defaultServer = MTP::IsDefaultTeagramServer(pin),
				.blocked = config.blocked(),
			});
		}
		if (const auto selected = details::SelectSignupInviteSlot(slots)) {
			added(list[*selected].account.get());
			return true;
		}
	}
	return false;
}

void Domain::watchSession(not_null<Account*> account) {
	account->sessionValue(
	) | rpl::filter([=](Session *session) {
		return session != nullptr;
	}) | rpl::on_next([=](Session *session) {
		session->data().unreadBadgeChanges(
		) | rpl::on_next([=] {
			scheduleUpdateUnreadBadge();
		}, session->lifetime());

		Data::AmPremiumValue(
			session
		) | rpl::on_next([=] {
			_lastMaxAccounts = maxAccounts();
		}, session->lifetime());
	}, account->lifetime());

	account->sessionChanges()
		| rpl::on_next(
			[=](Session *session) {
				Core::App().refreshGlobalProxy();
				if (session) {
					return;
				}
				scheduleUpdateUnreadBadge();
				closeAccountWindows(account);
				if (!Core::Quitting()) {
					crl::on_main(&Core::App(),
								 [=] { removeRedundantAccounts(); });
				}
			},
			account->lifetime());
}

void Domain::closeAccountWindows(not_null<Main::Account*> account) {
	auto another = (Main::Account*)nullptr;
	for (auto i = _accounts.begin(); i != _accounts.end(); ++i) {
		const auto other = not_null(i->account.get());
		if (other == account) {
			continue;
		} else if (Core::App().separateWindowFor(other)) {
			const auto that = Core::App().separateWindowFor(account);
			if (that) {
				that->close();
			}
		} else if (!another
			|| (other->sessionExists() && !another->sessionExists())) {
			another = other;
		}
	}
	if (another) {
		activate(another);
	}
}

bool Domain::removePasscodeIfEmpty() {
	if (_accounts.size() != 1) {
		return false;
	}
	const auto account = _active.current();
	if (!account || account->sessionExists()
		|| account->sessionCreationPending()
		|| account->authorizationResetPending()
		|| account->serverReenrollmentQueued()
		|| account->willHaveSessionUniqueId(nullptr) != 0
		|| account->unclosedUserId()
		|| account->local().mtpAuthorizationWriteFailed()) {
		return false;
	}
	Local::reset();

	// We completely logged out, remove the passcode if it was there.
	if (Core::App().passcodeLocked()) {
		Core::App().unlockPasscode();
	}
	if (!_local->hasLocalPasscode()) {
		return false;
	}
	_local->setPasscode(QByteArray());
	Core::App().settings().setSystemUnlockEnabled(false);
	Core::App().saveSettingsDelayed();
	return true;
}

void Domain::removeRedundantAccounts() {
	Expects(started());

	for (const auto &one : _accounts) {
		if (one.account->destroyingSession()) {
			// We were invoked from a crl::on_main drain that a nested
			// event dispatch started from inside that account's own
			// destroySession(). Erasing it now would free the object
			// under its own stack frame. Retry after unwinding.
			crl::on_main(&Core::App(), [=] {
				removeRedundantAccounts();
			});
			return;
		}
	}

	const auto was = _accounts.size();
	for (auto i = _accounts.begin(); i != _accounts.end();) {
		// The active account may not have a window during startup or a
		// headless regression, but dropping it invalidates _active.
		if (i->account.get() == _active.current()
			|| Core::App().separateWindowFor(not_null(i->account.get()))
			|| i->account->sessionExists()
			|| i->account->willHaveSessionUniqueId(nullptr) != 0
			|| i->account->unclosedUserId()
			|| i->account->local().mtpAuthorizationWriteFailed()
			|| i->account->sessionCreationPending()
			|| i->account->storedSessionRestorePending()
			|| i->account->authorizationResetPending()
			|| i->account->serverReenrollmentQueued()) {
			++i;
			continue;
		}
		checkForLastProductionConfig(i->account.get());
		i = _accounts.erase(i);
	}

	if (!removePasscodeIfEmpty() && _accounts.size() != was) {
		scheduleWriteAccounts();
		_accountsChanges.fire({});
	}
}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
bool Domain::removePendingAccountForRegressionTest(
	not_null<Account *> account) {
	if (account.get() == _active.current()
		|| !account->sessionCreationPending()) {
		return false;
	}
	const auto i = ranges::find(
		_accounts, account.get(),
		[](const AccountWithIndex &entry) { return entry.account.get(); });
	if (i == end(_accounts)) {
		return false;
	}
	checkForLastProductionConfig(i->account.get());
	_accounts.erase(i);
	scheduleWriteAccounts();
	_accountsChanges.fire({});
	return true;
}
#endif

void Domain::checkForLastProductionConfig(
		not_null<Main::Account*> account) {
	const auto mtp = &account->mtp();
	if (mtp->environment() != MTP::Environment::Production) {
		return;
	} else if (mtp->config().hasCustomServer() || mtp->config().blocked()) {
		// A pinned account is still Environment::Production, but making
		// its config the app-global fallback would hand the private
		// endpoint and key to the next account the user adds, which
		// would then silently authenticate against that server.
		return;
	}
	for (const auto &[index, other] : _accounts) {
		if (other.get() != account
			&& other->mtp().environment() == MTP::Environment::Production) {
			return;
		}
	}
	Core::App().refreshFallbackProductionConfig(mtp->config());
}

void Domain::maybeActivate(not_null<Main::Account*> account) {
	if (Core::App().separateWindowFor(account)) {
		activate(account);
	} else {
		Core::App().preventOrInvoke(crl::guard(account, [=] {
			activate(account);
		}));
	}
}

void Domain::activate(not_null<Main::Account*> account) {
	if (const auto window = Core::App().separateWindowFor(account)) {
		window->activate();
	}
	if (_active.current() == account.get()) {
		return;
	}
	const auto i = ranges::find(_accounts, account.get(), [](
			const AccountWithIndex &value) {
		return value.account.get();
	});
	Assert(i != end(_accounts));
	const auto changed = (_accountToActivate != i->index);
	auto wasAuthed = false;

	_activeLifetime.destroy();
	if (_active.current()) {
		_lastActiveIndex = _accountToActivate;
		wasAuthed = _active.current()->sessionExists();
	}
	_accountToActivate = i->index;
	_active = account.get();
	_active.current()->sessionValue(
	) | rpl::start_to_stream(_activeSessions, _activeLifetime);

	if (changed) {
		if (wasAuthed) {
			scheduleWriteAccounts();
		} else {
			crl::on_main(&Core::App(), [=] {
				removeRedundantAccounts();
				scheduleWriteAccounts();
			});
		}
	}
}

void Domain::scheduleWriteAccounts() {
	if (_writeAccountsScheduled) {
		return;
	}
	_writeAccountsScheduled = true;
	crl::on_main(&Core::App(), [=] {
		_writeAccountsScheduled = false;
		_local->writeAccounts();
	});
}

int Domain::maxAccounts() const {
	const auto premiumCount = ranges::count_if(accounts(), [](
			const Main::Domain::AccountWithIndex &d) {
		return d.account->sessionExists()
			&& (d.account->session().premium()
				|| d.account->session().isTestMode());
	});
	return std::min(int(premiumCount) + kMaxAccounts, kPremiumMaxAccounts);
}

rpl::producer<int> Domain::maxAccountsChanges() const {
	return _lastMaxAccounts.changes();
}

} // namespace Main
