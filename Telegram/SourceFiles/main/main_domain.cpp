/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "main/main_domain.h"
#include "main/main_domain_passcode.h"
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
#include "export/export_settings.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "data/data_peer_values.h" // Data::AmPremiumValue.
#include "lang/lang_keys.h"
#include "ui/toast/toast.h"

namespace Main {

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
		if (_local->consumeAccountsSaveFailureMarker()) {
			Ui::Toast::Show(tr::lng_accounts_save_failed(tr::now));
		}
		crl::on_main(&Core::App(), [=] { suggestExportIfNeeded(); });
	} else {
		Assert(!started());
	}
	return result;
}

void Domain::finish() {
	if (started()) {
		_local->finishQueuedPasscodeRemoval();
	}
	if (started() && (_writeAccountsScheduled || _writeAccountsAgain)) {
		const auto flushed
			= Main::details::FlushPendingAccountsWriteBeforeFinish(
				true, *_local,
				[&](int attempt) {
					LOG(("App Error: could not write accounts list before "
						 "shutdown "
						 "(attempt %1).")
							.arg(attempt));
				},
				[&] {
					LOG(("App Error: could not persist accounts save failure "
						 "marker."));
				});
		if (!flushed) {
			auto indexes = QString();
			for (const auto &entry : _accounts) {
				if (!indexes.isEmpty()) {
					indexes += u", "_q;
				}
				indexes += QString::number(entry.index);
			}
			LOG(("App Error: could not flush accounts list before "
				 "shutdown; account indexes in the failed snapshot: %1.")
					.arg(indexes));
		}
	}
	_writeAccountsScheduled = false;
	_writeAccountsAgain = false;
	_accountToActivate = -1;
	_active.reset(nullptr);
	base::take(_accounts);
}

void Domain::suggestExportIfNeeded() {
	Expects(started());

	for (const auto &[index, account] : _accounts) {
		if (const auto session = account->maybeSession()) {
			const auto settings = session->local().readExportSettings();
			if (const auto availableAt = settings.availableAt) {
				session->data().suggestStartExport(availableAt);
			}
		}
	}
}

void Domain::accountAddedInStorage(AccountWithIndex accountWithIndex) {
	Expects(accountWithIndex.account != nullptr);

	for (const auto &[index, _] : _accounts) {
		if (index == accountWithIndex.index) {
			Unexpected("Repeated account index.");
		}
	}
	_accounts.push_back(std::move(accountWithIndex));
}

void Domain::activateFromStorage(int index) {
	auto slots = std::vector<details::AccountActivationSlot>();
	slots.reserve(_accounts.size());
	for (const auto &[accountIndex, account] : _accounts) {
		slots.push_back({
			.index = accountIndex,
			.serverReenrollmentReserved
			= account->local().serverReenrollmentSlotReserved(),
		});
	}
	_accountToActivate
		= details::SelectAccountForActivation(index, slots).value_or(index);
}

int Domain::activeForStorage() const {
	return _accountToActivate;
}

void Domain::resetWithForgottenPasscode() {
	++_linkedEnrollmentAttempt;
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

	// Keep one account active only so startup can construct its intro
	// window when every slot is reserved. A pending cleanup account stays
	// network-paused, and the saved-server and selection guards reject
	// resume and commit.
	auto toActivate = _accounts.front().account.get();
	auto safeToActivate = (Account *)nullptr;
	for (const auto &[index, account] : _accounts) {
		if (details::CanActivateAccount(
				account->local().serverReenrollmentSlotReserved())) {
			if (!safeToActivate || index == _accountToActivate) {
				safeToActivate = account.get();
			}
		}
		watchSession(account.get());
	}
	if (safeToActivate) {
		toActivate = safeToActivate;
	}

	activate(toActivate);
	removePasscodeIfEmptyAfterStarting(Core::App());
}

const std::vector<Domain::AccountWithIndex> &Domain::accounts() const {
	return _accounts;
}

std::vector<not_null<Account*>> Domain::orderedAccounts() const {
	auto order = Core::App().settings().accountsOrder();
	auto accounts = ranges::views::all(
		_accounts
	) | ranges::views::transform([](const Domain::AccountWithIndex &a) {
		return not_null{ a.account.get() };
	}) | ranges::to_vector;
	auto sessions = std::vector<Main::details::LegacyAccountOrderId<uint64>>();
	for (const auto &account : accounts) {
		if (!account->sessionExists()) {
			continue;
		}
		const auto &session = account->session();
		sessions.push_back({
			.legacyId = Main::details::LegacySessionUniqueIdForOrder(
				session.userId().bare, session.isTestMode()),
			.currentId = session.uniqueId(),
		});
	}
	const auto migratedOrder
		= Main::details::MigrateLegacyAccountsOrder(order, sessions);
	if (migratedOrder != order) {
		order = migratedOrder;
		Core::App().settings().setAccountsOrder(order);
		Core::App().saveSettingsDelayed();
	}
	ranges::stable_sort(accounts, [&](
			not_null<Account*> a,
			not_null<Account*> b) {
		const auto aIt = a->sessionExists()
			? ranges::find(order, a->session().uniqueId())
			: end(order);
		const auto bIt = b->sessionExists()
			? ranges::find(order, b->session().uniqueId())
			: end(order);
		return aIt < bIt;
	});
	return accounts;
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
	return addWithConfig(std::move(config), mainDcId);
}

not_null<Main::Account *>
Domain::addWithConfig(std::unique_ptr<MTP::Config> config, int mainDcId) {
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

void Domain::addLinkedServerActivated(MTP::Environment environment,
									  PendingLinkedServer linkedServer) {
	Expects(started());
	// A later confirmed link replaces one still waiting for the disk.
	const auto attempt = ++_linkedEnrollmentAttempt;
	keepPreferencesForLinkedServer(crl::guard(
		this, [=, linkedServer = std::move(linkedServer)](bool kept) mutable {
			if (attempt != _linkedEnrollmentAttempt || !started()) {
				LOG(("Fragment Link Error: dropping linked server %1, "
					 "superseded before its enrollment could start.")
						.arg(linkedServer.displayHost()));
				Ui::Toast::Show(tr::lng_teagram_link_superseded(tr::now));
				return;
			} else if (!kept) {
				LOG(("Fragment Link Error: could not persist the linked-server "
					 "enrollment marker."));
				Ui::Toast::Show(
					tr::lng_teagram_link_add_server_failed(tr::now));
				return;
			}
			addKeptLinkedServer(environment, std::move(linkedServer));
		}));
}

void Domain::addKeptLinkedServer(MTP::Environment environment,
								 PendingLinkedServer linkedServer) {
	const auto pinnedServer = pruneAndSelectLinkedServerPin(
		linkedServer.selection(),
		[](not_null<Account *> account) {
			return account->mtp().config().customServer();
		},
		[&] { removeRedundantAccounts(); });
	if (!details::CanAddLinkedServerAccount(accounts().size(), maxAccounts())) {
		LOG(("Fragment Link Error: account limit reached while adding "
			 "linked server %1.")
				.arg(linkedServer.displayHost()));
		Ui::Toast::Show(tr::lng_accounts_limit_title(tr::now));
		return;
	}
	auto config = std::make_unique<MTP::Config>(environment);
	const auto mainDcId = details::ConfigureLinkedServerOptions(
		*config, pinnedServer, MTP::Instance::Fields::kNotSetMainDc);
	if (!mainDcId) {
		LOG(("Fragment Link Error: could not copy an existing "
			 "linked-server pin."));
		Ui::Toast::Show(tr::lng_teagram_link_add_server_failed(tr::now));
		return;
	}
	const auto account = addWithConfig(std::move(config), *mainDcId);
	account->setPendingLinkedServer(std::move(linkedServer));
	Core::App().ensureSeparateWindowFor(account);
}

bool Domain::addActivated(MTP::Environment environment, bool newWindow,
						  QString signupInviteSecret,
						  QString signupInviteOrigin) {
	const auto windowFor = [&](not_null<Main::Account *> account) {
		return details::SelectSignupInviteWindow(
			Core::App().separateWindowFor(account),
			account.get() == _active.current(), [&] {
				const auto primary = Core::App().activePrimaryWindow();
				return primary && &primary->account() == account.get()
						   ? primary
						   : nullptr;
			});
	};
	const auto added = [&](not_null<Main::Account *> account) {
		const auto queueSignupInvite = [&] {
			account->setPendingSignupInvite({
				.secret = signupInviteSecret,
				.discoveryOrigin = signupInviteOrigin,
			});
		};
		const auto window = newWindow ? nullptr : windowFor(account);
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
	if (signupInviteSecret.isEmpty()) {
		if (accounts().size() < maxAccounts()) {
			added(add(environment));
			return true;
		}
		for (auto &[index, account] : accounts()) {
			if (details::CanReuseSessionlessAccount(
					account->sessionExists(),
					account->mtp().environment() == environment,
					account->local().serverReenrollmentSlotReserved(),
					account->hasPendingLinkedServer())) {
				added(account.get());
				return true;
			}
		}
	} else {
		// If no intro matches, the link handler creates a pinned account.
		const auto &list = accounts();
		auto slots = std::vector<details::SignupInviteSlot>();
		slots.reserve(list.size());
		for (const auto &item : list) {
			const auto account = item.account.get();
			const auto &config = account->mtp().config();
			const auto pin = config.customServer();
			const auto hasSession = account->sessionExists();
			const auto sameEnvironment
				= account->mtp().environment() == environment;
			const auto window = windowFor(account);
			slots.push_back({
				.hasSession = hasSession,
				.sameEnvironment = sameEnvironment,
				.defaultServer = MTP::IsDefaultTeagramServer(pin),
				.blocked = details::SignupInviteSlotBlocked(
					config.blocked(), account->hasPendingLinkedServer(),
					hasSession, sameEnvironment,
					account->local().serverReenrollmentSlotReserved()),
				.hasOpenIntro = window && window->widget()->hasIntro(),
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
	account->sessionValue()
		| rpl::filter([=](Session *session) { return session != nullptr; })
		| rpl::on_next(
			[=](Session *session) {
				// From here on a logout resets preferences as usual.
				_local->clearLinkedEnrollmentMarker();
				scheduleWriteAccounts();

				session->data().unreadBadgeChanges()
					| rpl::on_next([=] { scheduleUpdateUnreadBadge(); },
								   session->lifetime());

				Data::AmPremiumValue(session)
					| rpl::on_next([=] { _lastMaxAccounts = maxAccounts(); },
								   session->lifetime());
			},
			account->lifetime());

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
								 [=] { removeRedundantAccountsAfterLogout(); });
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
		} else if (details::CanActivateAccount(
					   other->local().serverReenrollmentSlotReserved())
				   && (!another
					   || (other->sessionExists()
						   && !another->sessionExists()))) {
			another = other;
		}
	}
	if (another) {
		activate(another);
	}
}

void Domain::showPasscodeSaveFailure() {
	Ui::Toast::Show(tr::lng_passcode_save_failed(tr::now));
}

void Domain::removeRedundantAccounts() {
	removeRedundantAccounts([&](details::AccountCleanupReason reason) {
		cleanupRedundantAccounts(
			reason,
			[](not_null<Account *> account) {
				return Core::App().separateWindowFor(account) != nullptr;
			},
			[this] { return removePasscodeIfEmpty(Core::App()); });
	});
}

void Domain::removeRedundantAccountsAfterLogout() {
	removeRedundantAccountsAfterLogout(
		[&](details::AccountCleanupReason reason) {
			cleanupRedundantAccounts(
				reason,
				[](not_null<Account *> account) {
					return Core::App().separateWindowFor(account) != nullptr;
				},
				[this] { return removePasscodeIfEmpty(Core::App()); });
		});
}

void Domain::cleanupRedundantAccounts(
	details::AccountCleanupReason reason,
	const AccountWindowCheck &hasSeparateWindow,
	const PasscodeCleanup &removePasscodeIfEmpty) {
	Expects(started());

	for (const auto &one : _accounts) {
		if (one.account->destroyingSession()) {
			// We were invoked from a crl::on_main drain that a nested
			// event dispatch started from inside that account's own
			// destroySession(). Erasing it now would free the object
			// under its own stack frame. Retry after unwinding.
			crl::on_main(&Core::App(), [=] {
				if (reason == details::AccountCleanupReason::LastLogout) {
					removeRedundantAccountsAfterLogout();
				} else {
					removeRedundantAccounts();
				}
			});
			return;
		}
	}

	auto removed = false;
	auto passcodeWrite = false;
	details::RunAccountCleanup(
		reason,
		[&] {
			const auto was = _accounts.size();
			for (auto i = _accounts.begin(); i != _accounts.end();) {
				// The active account may not have a window during startup or a
				// headless regression, but dropping it invalidates _active.
				if (!details::CanRemoveRedundantAccount(
						i->account.get() == _active.current(),
						hasSeparateWindow(not_null(i->account.get())),
						i->account->sessionExists(),
						i->account->local().serverReenrollmentSlotReserved(),
						i->account->local().hasAcceptedServerKey())) {
					++i;
					continue;
				}
				checkForLastProductionConfig(i->account.get());
				i = _accounts.erase(i);
			}
			removed = (_accounts.size() != was);
		},
		[&] { passcodeWrite = removePasscodeIfEmpty(); });
	if (removed) {
		if (!passcodeWrite) {
			scheduleWriteAccounts();
		}
		_accountsChanges.fire({});
	}
}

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
			});
		}
	}
}

void Domain::scheduleWriteAccounts() {
	if (_writeAccountsScheduled) {
		_writeAccountsAgain = true;
		return;
	}
	_writeAccountsScheduled = true;
	crl::on_main(this, [=] {
		if (!started()) {
			_writeAccountsScheduled = false;
			_writeAccountsAgain = false;
			return;
		}
		Main::details::ScheduleDomainAccountsWrite(
			this, [](auto task) { crl::async(std::move(task)); },
			Main::details::MakeAsyncAccountsWriteSnapshotAdapter(
				*_local, _local->prepareAccountsWrite()),
			[=](int attempt) {
				LOG(("App Error: could not write accounts list (attempt "
					 "%1).")
						.arg(attempt));
			},
			[=](bool succeeded) {
				_writeAccountsScheduled = false;
				if (!started()) {
					_writeAccountsAgain = false;
					return;
				}
				if (!succeeded) {
					Ui::Toast::Show(tr::lng_accounts_save_failed(tr::now));
				}
				if (_writeAccountsAgain) {
					_writeAccountsAgain = false;
					scheduleWriteAccounts();
				}
			});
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
