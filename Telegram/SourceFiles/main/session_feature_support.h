#pragma once

#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_proxy_data.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace Main::details {

[[nodiscard]] inline bool callsSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool webProxySupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool proxySupported(const MTP::ProxyData &proxy,
										 const MTP::DcOptions *options) {
	return (proxy.type != MTP::ProxyData::Type::Web)
		   || (options && webProxySupported(*options));
}

// Removing a proxy may only offer Undo when restoring it is allowed.
[[nodiscard]] inline bool
proxyRemovalRestorable(const MTP::ProxyData &proxy,
					   const MTP::DcOptions *options) {
	return proxySupported(proxy, options);
}

// Undo of a selection change re-selects only a supported proxy.
[[nodiscard]] inline bool
proxySelectionRestorable(const MTP::ProxyData &previous,
						 const MTP::DcOptions *options) {
	return proxySupported(previous, options);
}

// Returns the undo callback only when it may be offered, else an empty one.
template <typename Undo>
[[nodiscard]] inline Undo proxySelectionUndo(const MTP::ProxyData &previous,
											 const MTP::DcOptions *options,
											 Undo undo) {
	if (!proxySelectionRestorable(previous, options)) {
		return Undo();
	}
	return undo;
}

// A session whose active WEB proxy it cannot use connects nowhere.
[[nodiscard]] inline bool webProxyRefused(const MTP::ProxyData &active,
										  const MTP::DcOptions &options) {
	return (active.type == MTP::ProxyData::Type::Web)
		   && !webProxySupported(options);
}

[[nodiscard]] inline bool
proxyConnectionCheckAllowed(const MTP::ProxyData &candidate,
							const MTP::ProxyData &active,
							const MTP::DcOptions &options) {
	return (candidate.type != MTP::ProxyData::Type::Web)
		   && !webProxyRefused(active, options);
}

enum class ProxyCheckRefresh {
	None,
	PreviousAndCurrent,
	All,
};

[[nodiscard]] inline ProxyCheckRefresh
proxyChecksToRefresh(const MTP::ProxyData &previous,
					 const MTP::ProxyData &active,
					 const MTP::DcOptions &options) {
	if (previous == active) {
		return ProxyCheckRefresh::None;
	}
	if (webProxyRefused(previous, options)
		|| webProxyRefused(active, options)) {
		return ProxyCheckRefresh::All;
	}
	return ProxyCheckRefresh::PreviousAndCurrent;
}

template <typename Start>
[[nodiscard]] inline bool startProxyConnectionCheckIfAllowed(
	const MTP::ProxyData &candidate, const MTP::ProxyData &active,
	const MTP::DcOptions &options, Start &&start) {
	if (!proxyConnectionCheckAllowed(candidate, active, options)) {
		return false;
	}
	std::forward<Start>(start)();
	return true;
}

template <typename Cancel>
[[nodiscard]] inline bool cancelProxyConnectionCheckIfUnavailable(
	const MTP::ProxyData &candidate, const MTP::ProxyData &active,
	const MTP::DcOptions &options, bool deleted, Cancel &&cancel) {
	if (!deleted && proxyConnectionCheckAllowed(candidate, active, options)) {
		return false;
	}
	std::forward<Cancel>(cancel)();
	return true;
}

template <typename Rows, typename Reset, typename Refresh, typename Update>
inline void refreshAllProxyChecks(Rows &rows, const MTP::ProxyData &active,
								  const MTP::DcOptions &options, Reset &&reset,
								  Refresh &&refresh, Update &&update) {
	for (auto &row : rows) {
		const auto cancelled = cancelProxyConnectionCheckIfUnavailable(
			row.data, active, options, row.deleted, [&] { reset(row); });
		if (!cancelled) {
			refresh(row);
		}
		update(row);
	}
}

template <typename Cancel>
[[nodiscard]] inline bool cancelProxyConnectionCheckOnSelectionChange(
	const MTP::ProxyData &candidate, const MTP::ProxyData &active,
	const MTP::DcOptions &options, bool finished, bool hasCheckers,
	Cancel &&cancel) {
	if (finished || !hasCheckers) {
		return false;
	}
	return cancelProxyConnectionCheckIfUnavailable(
		candidate, active, options, false, std::forward<Cancel>(cancel));
}

template <typename Update>
inline void forEachProxySelectionChange(const MTP::ProxyData &previous,
										const MTP::ProxyData &current,
										Update &&update) {
	if (previous != current) {
		update(previous);
	}
	update(current);
}

template <typename Rows, typename ProxyOf, typename Refresh>
inline void updateProxySelectionRows(const MTP::ProxyData &previous,
									 const MTP::ProxyData &current, Rows &rows,
									 ProxyOf &&proxyOf, Refresh &&refresh) {
	forEachProxySelectionChange(previous, current, [&](const auto &proxy) {
		const auto row = std::find_if(
			std::begin(rows), std::end(rows),
			[&](const auto &value) { return proxyOf(value) == proxy; });
		if (row != std::end(rows)) {
			refresh(*row);
		}
	});
}

template <typename Settings, typename Values, typename Apply>
inline void forEachProxyListChangeBatch(Settings &settings,
										const Values &values, Apply &&apply) {
	auto batch = settings.batchListChanges();
	for (const auto &value : values) {
		apply(value);
	}
}

[[nodiscard]] inline bool webProxyTransportHasEligibleSession(
	const std::vector<const MTP::DcOptions *> &sessions) {
	for (const auto options : sessions) {
		if (options && webProxySupported(*options)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] inline bool webProxyTransportShouldBeActive(
	const MTP::ProxyData &selected, bool enabled,
	const std::vector<const MTP::DcOptions *> &sessions) {
	return enabled && selected.type == MTP::ProxyData::Type::Web
		   && selected.valid() && webProxyTransportHasEligibleSession(sessions);
}

[[nodiscard]] inline bool proxyRowCanEdit(bool deleted, bool restorable) {
	return !deleted || restorable;
}

[[nodiscard]] inline bool proxyRotationAllowed(const MTP::ProxyData &selected,
											   const MTP::DcOptions &options) {
	return !webProxyRefused(selected, options);
}

// A refused WEB selection starts no rotation probe and no switch.
[[nodiscard]] inline bool
proxyRotationObservable(bool configured, const MTP::ProxyData &selected,
						const std::vector<const MTP::DcOptions *> &accounts) {
	if (!configured) {
		return false;
	}
	for (const auto options : accounts) {
		if (!proxyRotationAllowed(selected, *options)) {
			return false;
		}
	}
	return true;
}

template <typename Restore>
[[nodiscard]] inline bool restoreProxyIfSupported(const MTP::ProxyData &proxy,
												  const MTP::DcOptions *options,
												  Restore &&restore) {
	if (!proxySupported(proxy, options)) {
		return false;
	}
	std::forward<Restore>(restore)();
	return true;
}

// Undo of a removed proxy: restores it, or reports the refusal through
// `feedback` so the user is told why nothing happened.
template <typename Restore, typename Feedback>
inline bool undoProxyRemoval(const MTP::ProxyData &proxy,
							 const MTP::DcOptions *options, Restore &&restore,
							 Feedback &&feedback) {
	if (restoreProxyIfSupported(proxy, options,
								std::forward<Restore>(restore))) {
		return true;
	}
	feedback(u"Proxy can't be restored on this account."_q);
	return false;
}

[[nodiscard]] inline bool callLinkAllowed(const MTP::DcOptions &options) {
	return callsSupported(options);
}

[[nodiscard]] inline bool botAppsSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool paidFeaturesSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool storiesSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool exportSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool passportSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool aiComposeSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool serverTranslationSupported(
		const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
cloudResourcesSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

class CloudResourceGrant final {
  public:
	CloudResourceGrant(const CloudResourceGrant &) = default;
	CloudResourceGrant(CloudResourceGrant &&) = default;
	CloudResourceGrant &operator=(const CloudResourceGrant &) = default;
	CloudResourceGrant &operator=(CloudResourceGrant &&) = default;

  private:
	CloudResourceGrant() = default;

	friend std::optional<CloudResourceGrant>
	cloudResourceGrant(const MTP::DcOptions &options);
};

[[nodiscard]] inline std::optional<CloudResourceGrant>
cloudResourceGrant(const MTP::DcOptions &options) {
	return cloudResourcesSupported(options)
			   ? std::optional<CloudResourceGrant>(CloudResourceGrant())
			   : std::nullopt;
}

[[nodiscard]] inline bool
dictionaryManifestAccessSupported(const MTP::DcOptions &options) {
	return cloudResourcesSupported(options);
}

[[nodiscard]] inline bool
cloudEmojiSetsListedSupported(const MTP::DcOptions &options) {
	return cloudResourcesSupported(options);
}

[[nodiscard]] inline bool
dictionaryManagerSaveAllowed(const MTP::DcOptions &options, bool rowsBuilt) {
	return rowsBuilt && cloudResourceGrant(options).has_value();
}

[[nodiscard]] inline bool
advancedManageDictionariesMenuItemSupported(const MTP::DcOptions &options) {
	return cloudResourcesSupported(options);
}

[[nodiscard]] inline bool
composerManageDictionariesMenuItemSupported(const MTP::DcOptions &options) {
	return cloudResourcesSupported(options);
}

[[nodiscard]] inline bool
automaticChatTranslationEnabled(bool serverSupported, bool settingEnabled,
								bool premium, bool channelAutoTranslation) {
	return serverSupported && settingEnabled
		   && (premium || channelAutoTranslation);
}

[[nodiscard]] inline bool canEditChannelAutoTranslation(bool serverSupported,
														bool canEdit) {
	return serverSupported && canEdit;
}

[[nodiscard]] inline bool shouldSaveChannelAutoTranslation(bool serverSupported,
														   bool hasSavedValue) {
	return serverSupported && hasSavedValue;
}

[[nodiscard]] inline bool
sharedFoldersSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
accountBioEditSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
accountUsernameEditSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool noForwardsSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
chatThemeEditingSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
scheduledMessagesSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

[[nodiscard]] inline bool
welcomeMessagesSupported(const MTP::DcOptions &options) {
	return !(options.hasCustomServer() || options.blocked());
}

template <typename Peer>
[[nodiscard]] inline bool noForwardsSupportedForPeer(const Peer &peer) {
	return noForwardsSupported(peer->session().mtp().dcOptions());
}

template <typename Peer>
[[nodiscard]] inline bool chatThemeEditingSupportedForPeer(const Peer &peer) {
	return chatThemeEditingSupported(peer->session().mtp().dcOptions());
}

template <typename Peer>
[[nodiscard]] inline bool scheduledMessagesSupportedForPeer(const Peer &peer) {
	return scheduledMessagesSupported(peer->session().mtp().dcOptions());
}

template <typename Peer>
[[nodiscard]] inline bool scheduledSendAllowedForPeer(const Peer &peer,
													  bool scheduled) {
	return !scheduled || scheduledMessagesSupportedForPeer(peer);
}

template <typename Callback>
inline void
refreshAccountUsernameCacheIfSupported(const MTP::DcOptions &options,
									   Callback &&refresh) {
	if (accountUsernameEditSupported(options)) {
		refresh();
	}
}

template <typename User>
[[nodiscard]] inline bool accountBioEditorTargetSupported(const User &self) {
	return accountBioEditSupported(self.session().mtp().dcOptions());
}

template <typename Session>
[[nodiscard]] inline bool
accountBioSearchTargetSupported(const Session &session) {
	return accountBioEditSupported(session.mtp().dcOptions());
}

} // namespace Main::details
