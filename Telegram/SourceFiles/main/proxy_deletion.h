#pragma once

#include "core/core_settings_proxy.h"
#include "mtproto/proxy_check.h"

namespace Main::details {

struct ProxyDeletionResult final {
	bool removed = false;
	bool selectionCleared = false;
	bool selectionWasEnabled = false;
	MTP::ProxyData previousSelection;
};

template <typename State>
inline void resetProxyCheckers(MTP::ProxyCheckConnection &v4,
							   MTP::ProxyCheckConnection &v6, State &state,
							   State notTested, int &ping) {
	MTP::ResetProxyCheckers(v4, v6);
	state = notTested;
	ping = 0;
}

template <typename State>
[[nodiscard]] inline ProxyDeletionResult deleteProxyFromSettings(
	bool &deleted, const MTP::ProxyData &proxy, Core::SettingsProxy &settings,
	MTP::ProxyCheckConnection &v4, MTP::ProxyCheckConnection &v6, State &state,
	State notTested, int &ping) {
	if (deleted) {
		return {};
	}
	deleted = true;
	resetProxyCheckers(v4, v6, state, notTested, ping);
	if (!settings.removeFromList(proxy)) {
		return {};
	}
	if (settings.selected() != proxy) {
		return {.removed = true};
	}
	const auto previousSelection = settings.selected();
	const auto selectionWasEnabled = settings.isEnabled();
	settings.setSelected(MTP::ProxyData());
	return {
		.removed = true,
		.selectionCleared = true,
		.selectionWasEnabled = selectionWasEnabled,
		.previousSelection = previousSelection,
	};
}

} // namespace Main::details
