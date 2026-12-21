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

enum class ProxyRestoreResult {
	Inserted,
	AlreadyListed,
};

[[nodiscard]] inline ProxyRestoreResult
restoreProxyToList(Core::SettingsProxy &settings,
				   std::vector<ProxyCheckItem>::iterator item,
				   std::vector<ProxyCheckItem>::const_iterator last) {
	if (settings.indexInList(item->data) >= 0) {
		item->deleted = false;
		return ProxyRestoreResult::AlreadyListed;
	}
	auto next = item + 1;
	while (next != last && next->deleted) {
		++next;
	}
	const auto index = (next == last) ? -1 : settings.indexInList(next->data);
	// Leave the row deleted until listChanges reaches every open window.
	settings.insertToList(index < 0 ? int(settings.list().size()) : index,
						  item->data);
	item->deleted = false;
	return ProxyRestoreResult::Inserted;
}

template <typename Refresh, typename Update>
inline void refreshProxyCheck(ProxyCheckItem &row, const MTP::ProxyData &active,
							  const MTP::DcOptions &options,
							  Refresh &&refreshChecker, Update &&updateView) {
	if (row.deleted
		|| !proxyConnectionCheckAllowed(row.data, active, options)) {
		row.resetChecker();
	} else {
		refreshChecker(row);
	}
	updateView(row);
}

template <typename Refresh, typename Update>
inline void synchronizeProxyRows(const Core::SettingsProxy &settings,
								 const MTP::DcOptions &options,
								 std::vector<ProxyCheckItem> &rows,
								 Refresh refreshChecker, Update updateView) {
	const auto active = activeProxy(settings);
	for (auto &row : rows) {
		const auto deleted = settings.indexInList(row.data) < 0;
		if (row.deleted != deleted) {
			row.deleted = deleted;
			refreshProxyCheck(row, active, options, refreshChecker, updateView);
		}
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
		for (auto &row : rows) {
			refreshProxyCheck(row, active, options, refreshChecker, updateView);
		}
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
