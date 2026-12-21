#pragma once

#include "main/proxy_deletion.h"
#include "main/session_feature_support.h"

namespace Main::details {

struct ProxyCheckItem {
	enum class State {
		Connecting,
		Online,
		Checking,
		NotTested,
		Available,
		Unavailable,
		WaitingForBrowser,
		UnsupportedOnServer,
	};

	int id = 0;
	MTP::ProxyData data;
	bool deleted = false;
	MTP::ProxyCheckConnection checker;
	MTP::ProxyCheckConnection checkerv6;
	State state = State::Checking;
	int ping = 0;

	void resetChecker() {
		resetProxyCheckers(checker, checkerv6, state, State::NotTested, ping);
	}
};

[[nodiscard]] inline MTP::ProxyData
activeProxy(const Core::SettingsProxy &settings) {
	return settings.isEnabled() ? settings.selected() : MTP::ProxyData();
}

template <typename Options, typename Unavailable>
inline void
watchProxyStatusCheck(const Core::SettingsProxy &settings,
					  const MTP::ProxyData &candidate, Options getOptions,
					  bool &finished, MTP::ProxyCheckConnection &v4,
					  MTP::ProxyCheckConnection &v6, Unavailable setUnavailable,
					  rpl::lifetime &lifetime) {
	settings.connectionTypeChanges()
		| rpl::on_next(
			[=, &settings, &finished, &v4, &v6] {
				const auto options = getOptions();
				if (!options || finished || !MTP::HasProxyCheckers(v4, v6)
					|| proxyConnectionCheckAllowed(
						candidate, activeProxy(settings), *options)) {
					return;
				}
				finished = true;
				MTP::ResetProxyCheckers(v4, v6);
				setUnavailable();
			},
			lifetime);
}

template <typename Refresh, typename Update>
inline void refreshAllProxyChecks(std::vector<ProxyCheckItem> &rows,
								  const MTP::ProxyData &active,
								  const MTP::DcOptions &options,
								  Refresh &&refreshChecker,
								  Update &&updateView) {
	for (auto &row : rows) {
		if (row.deleted
			|| !proxyConnectionCheckAllowed(row.data, active, options)) {
			row.resetChecker();
		} else {
			refreshChecker(row);
		}
		updateView(row);
	}
}

template <typename Refresh, typename Update>
inline void refreshProxyChecksOnSelectionChange(
	const Core::SettingsProxy &settings, const MTP::DcOptions &options,
	MTP::ProxyData &lastActive, std::vector<ProxyCheckItem> &rows,
	Refresh refreshChecker, Update updateView) {
	const auto active = activeProxy(settings);
	const auto refresh = proxyChecksToRefresh(lastActive, active, options);
	const auto previous = std::exchange(lastActive, active);
	if (refresh == ProxyCheckRefresh::All) {
		refreshAllProxyChecks(rows, active, options, refreshChecker,
							  updateView);
		return;
	}
	updateProxySelectionRows(
		previous, active, rows,
		[](const ProxyCheckItem &row) -> const MTP::ProxyData & {
			return row.data;
		},
		[&](ProxyCheckItem &row) {
			if (refresh == ProxyCheckRefresh::None) {
				updateView(row);
			} else if (!row.deleted) {
				refreshChecker(row);
			}
		});
}

} // namespace Main::details
