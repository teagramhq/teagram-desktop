/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_set.h"
#include "base/timer.h"
#include "core/core_settings.h"
#include "data/data_msg_id.h"
#include "data/data_peer_id.h"
#include "storage/storage_domain.h"
#include "window/window_separate_id.h"

class PeerData;

namespace Core {
class Application;
} // namespace Core

namespace Data {
class Thread;
} // namespace Data

namespace Main {
class Account;
class Session;
} // namespace Main

namespace Window {

class Controller;
class RestoreShell;
class SessionController;

enum class SavedChatSection {
	Chat = 0,
	Pinned = 1,
	Scheduled = 2,
	AdminLog = 3,
};

struct SavedChat {
	PeerId peer = 0;
	uint64 accessHash = 0;
	MsgId topicRootId = 0;
	PeerId monoforumPeer = 0;
	uint64 monoforumAccessHash = 0;
	MsgId msgId = 0;
	SavedChatSection section = SavedChatSection::Chat;

	[[nodiscard]] bool valid() const {
		return (peer != 0);
	}
};

[[nodiscard]] bool SameChat(const SavedChat &a, const SavedChat &b);
[[nodiscard]] SavedChat SavedChatFromThread(
	not_null<Data::Thread*> thread,
	MsgId msgId = 0);
[[nodiscard]] uint64 SavedAccessHash(not_null<PeerData*> peer);

struct SavedWindow {
	int accountIndex = -1;
	uint64 userPeer = 0;
	SeparateType type = SeparateType::Primary;
	int sharedMediaType = 0;
	SavedChat thread;
	Core::WindowPosition position;
	QString title;
	std::vector<SavedChat> chats;
};

namespace details {

inline bool
RedactSavedWindowTitlesForLocalPasscode(std::vector<SavedWindow> &windows,
										bool hasLocalPasscode) {
	auto redacted = false;
	if (hasLocalPasscode) {
		for (auto &window : windows) {
			redacted = redacted || !window.title.isEmpty();
			window.title = QString();
		}
	}
	return redacted;
}

// A passcode set before this launch fires no change event, and the locked
// domain isn't started yet to report it, so this goes by the lock.
inline void
RewriteStoredSavedWindowsOnLockedLaunch(std::vector<SavedWindow> &stored,
										bool locked, Fn<void()> rewrite) {
	if (RedactSavedWindowTitlesForLocalPasscode(stored, locked)) {
		rewrite();
	}
}

// Saved windows live in settings, which the local passcode doesn't encrypt,
// so titles written before it was set have to be rewritten right away.
inline void
RewriteSavedWindowsOnLocalPasscodeEnable(not_null<Storage::Domain *> domain,
										 Fn<void()> rewrite,
										 rpl::lifetime &lifetime) {
	domain->localPasscodeChanged()
		| rpl::on_next(
			[=] {
				if (domain->hasLocalPasscode()) {
					rewrite();
				}
			},
			lifetime);
}

template <typename Account, typename Callback>
void WhenSessionRestored(Account *account, Callback callback,
						 rpl::lifetime &lifetime) {
	rpl::merge(account->sessionRestored() | rpl::map_to(true),
			   account->sessionRestoreFailed() | rpl::map_to(false))
		| rpl::take(1) | rpl::filter([](bool restored) { return restored; })
		| rpl::on_next([callback = std::move(callback)](bool) { callback(); },
					   lifetime);
}

template <typename Host> struct SavedWindowsRestore {
	static void Begin(Host *host) {
		if (host->_restoring || host->quitting()) {
			return;
		}
		host->hideOffer();
		host->_restoring = true;
		if (!host->_undecided.empty()) {
			host->_toRestore.insert(
				begin(host->_toRestore),
				std::make_move_iterator(begin(host->_undecided)),
				std::make_move_iterator(end(host->_undecided)));
			host->_undecided.clear();
		}
		StartReady(host);

		auto accounts = base::flat_set<decltype(host->accountFor(
			host->_toRestore.front()))>();
		for (const auto &data : host->_toRestore) {
			const auto account = host->accountFor(data);
			if (!account || !accounts.emplace(account).second) {
				continue;
			}
			rpl::merge(account->sessionRestored(),
					   account->sessionRestoreFailed())
				| rpl::take(1)
				| rpl::on_next(
					[host] {
						crl::on_main(host, [host] { StartReady(host); });
					},
					host->_lifetime);
		}
	}

	static void StartReady(Host *host) {
		if (host->quitting()) {
			return;
		} else if (host->passcodeLocked()) {
			// A shell shows names before finishStep() looks at the lock.
			StartWhenUnlocked(host);
			return;
		}
		auto waiting = std::vector<SavedWindow>();
		auto list = host->_toRestore;
		for (auto &data : list) {
			const auto account = host->accountFor(data);
			if (account && account->storedSessionRestorePending()) {
				waiting.push_back(std::move(data));
			} else {
				host->startStep(std::move(data));
			}
		}
		host->_toRestore = std::move(waiting);
		host->checkRestoreFinished();
	}

	static void StartWhenUnlocked(Host *host) {
		if (std::exchange(host->_waitingForUnlock, true)) {
			return;
		}
		host->passcodeLockValue()
			| rpl::filter([](bool locked) { return !locked; }) | rpl::take(1)
			| rpl::on_next(
				[host](bool) {
					host->_waitingForUnlock = false;
					crl::on_main(host, [host] { StartReady(host); });
				},
				host->_lifetime);
	}
};

} // namespace details

class SavedWindows final : public base::has_weak_ptr {
public:
	explicit SavedWindows(not_null<Core::Application*> app);
	~SavedWindows();

	[[nodiscard]] bool restoreOnLaunch() const;
	void setRestoreOnLaunch(bool restore);

	void attachToWindow(not_null<Controller*> window);
	void scheduleSave();
	void writeNow();

	void startRestore();
	void windowActivated();
	void windowClosed(not_null<Controller*> window);
	bool reopenLastClosed();
	bool closeActiveShell();

	[[nodiscard]] auto restorePositionFor(SeparateId id)
	-> std::optional<Core::WindowPosition>;

private:
	struct Step;
	struct BatchResolve;

	void save();
	[[nodiscard]] QByteArray collect() const;
	[[nodiscard]] std::optional<SavedWindow> serializeWindow(
		not_null<Controller*> window) const;

	void maybeBeginRestore();
	void maybeOfferRestore();
	void hideOffer();
	[[nodiscard]] bool worthOffering() const;
	void markAsked(bool restore);
	void beginRestore();
	friend struct details::SavedWindowsRestore<SavedWindows>;
	[[nodiscard]] bool quitting() const;
	[[nodiscard]] bool passcodeLocked() const;
	[[nodiscard]] rpl::producer<bool> passcodeLockValue() const;
	void discardRestore();
	void stashUndecided();
	void startStep(SavedWindow &&data);
	[[nodiscard]] Step *stepById(int stepId) const;
	[[nodiscard]] QString shellTitle(
		const SavedWindow &data,
		not_null<Main::Session*> session) const;
	void createShell(not_null<Step*> step);
	void queueFinishStep(int stepId);
	void finishStep(not_null<Step*> step);
	void finishStepWhenUnlocked(not_null<Step*> step);
	void abortStep(not_null<Step*> step, bool intoClosed);
	void markUnavailable(std::unique_ptr<Step> step);
	void pushClosed(SavedWindow &&data, RestoreShell *shell);
	void checkRestoreFinished();
	void finishRestore();
	void createWindow(const Step &step);
	void ensureStepWindow(
		not_null<Step*> step,
		SeparateId id,
		Core::WindowPosition position);
	void replayChats(
		not_null<Controller*> window,
		not_null<SessionController*> controller,
		const Step &step,
		Data::Thread *windowThread);
	void resolveSlot(not_null<Step*> step, int index);
	void waitPeer(
		not_null<Step*> step,
		PeerId peerId,
		Fn<void(PeerData*)> done);

	[[nodiscard]] Main::Account *accountFor(const SavedWindow &data) const;
	[[nodiscard]] Main::Session *sessionFor(const SavedWindow &data) const;
	[[nodiscard]] not_null<BatchResolve*> ensureBatchResolve(
		not_null<Main::Session*> session);
	[[nodiscard]] bool batchResolveDone(
		not_null<Main::Session*> session) const;
	[[nodiscard]] bool batchResolveCovered(
		not_null<Main::Session*> session,
		PeerId peerId) const;
	void rearmBatchResolve(not_null<Main::Session*> session);
	void sendBatchResolve(not_null<Main::Session*> session);
	void sendNextBatchRequest(not_null<Main::Session*> session);

	const not_null<Core::Application*> _app;
	base::Timer _saveTimer;

	std::vector<SavedWindow> _toRestore;
	std::vector<SavedWindow> _undecided;
	std::vector<SavedWindow> _closed;
	std::vector<std::unique_ptr<Step>> _steps;
	std::vector<std::unique_ptr<RestoreShell>> _deadShells;
	base::flat_map<
		Main::Session*,
		std::unique_ptr<BatchResolve>> _batches;
	std::optional<Core::WindowPosition> _restorePosition;
	Fn<void()> _hideOffer;
	int _stepIdCounter = 0;
	bool _domainReady = false;
	bool _offered = false;
	bool _announceOnFinish = false;
	bool _activatedOnce = false;
	bool _deferUntilActivated = false;
	bool _restoring = false;
	bool _restoreFinished = false;
	bool _waitingForUnlock = false;

	rpl::lifetime _lifetime;

};

} // namespace Window
