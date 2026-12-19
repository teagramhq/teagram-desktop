/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/mtproto_proxy_data.h"

#include <array>

namespace Core {

struct ProxyDataCacheChange {
	enum class Type {
		ResolvedDomain,
		PromotedIp,
	};
	Type type = Type::ResolvedDomain;
	QString host;
	QStringList ips;
	crl::time expireAt = 0;
	QString ip;
};

namespace details {
class SettingsProxyListChangesBatch;
}

class SettingsProxy final {
public:
	static constexpr auto kProxyRotationTimeouts = std::array{
		5,
		10,
		15,
		30,
		60,
	};
	static constexpr auto kDefaultProxyRotationTimeout = 10;

	SettingsProxy();

	[[nodiscard]] bool isEnabled() const;
	[[nodiscard]] bool isSystem() const;
	[[nodiscard]] bool isDisabled() const;

	[[nodiscard]] rpl::producer<> connectionTypeChanges() const;
	[[nodiscard]] rpl::producer<> connectionTypeValue() const;
	void connectionTypeChangesNotify();

	[[nodiscard]] bool tryIPv6() const;
	void setTryIPv6(bool value);

	[[nodiscard]] bool useProxyForCalls() const;
	void setUseProxyForCalls(bool value);

	[[nodiscard]] bool proxyRotationEnabled() const;
	void setProxyRotationEnabled(bool value);

	[[nodiscard]] int proxyRotationTimeout() const;
	void setProxyRotationTimeout(int value);

	[[nodiscard]] MTP::ProxyData::Settings settings() const;
	void setSettings(MTP::ProxyData::Settings value);

	[[nodiscard]] MTP::ProxyData selected() const;
	void setSelected(MTP::ProxyData value);

	[[nodiscard]] bool checkIpWarningShown() const;
	void setCheckIpWarningShown(bool value);

	[[nodiscard]] const std::vector<int> &proxyRotationPreferredIndices() const;
	void setProxyRotationPreferredIndices(std::vector<int> value);
	[[nodiscard]] bool promoteProxyRotationPreferredIndex(int index);

	[[nodiscard]] const std::vector<MTP::ProxyData> &list() const;
	[[nodiscard]] rpl::producer<> listChanges() const;
	[[nodiscard]] rpl::producer<ProxyDataCacheChange> listDataChanges() const;
	[[nodiscard]] details::SettingsProxyListChangesBatch batchListChanges();
	void setList(std::vector<MTP::ProxyData> value);
	void addToList(MTP::ProxyData value);
	void insertToList(int index, MTP::ProxyData value);
	[[nodiscard]] bool removeFromList(const MTP::ProxyData &value);
	[[nodiscard]] bool replaceInList(
		const MTP::ProxyData &was,
		MTP::ProxyData value);
	[[nodiscard]] bool replaceInListIfChanged(const MTP::ProxyData &was,
											  MTP::ProxyData value);
	[[nodiscard]] int indexInList(const MTP::ProxyData &value) const;
	[[nodiscard]] bool updateResolvedDomain(const QString &host,
											const QStringList &ips,
											crl::time expireAt);
	[[nodiscard]] bool promoteResolvedIp(const QString &host,
										 const QString &ip);

	[[nodiscard]] QByteArray serialize() const;
	bool setFromSerialized(const QByteArray &serialized);

private:
  friend class details::SettingsProxyListChangesBatch;
  void listChangesNotify();
  void endListChangesBatch();
  void listDataChangesNotify(ProxyDataCacheChange change);

  bool _tryIPv6 = false;
  bool _useProxyForCalls = false;
  bool _proxyRotationEnabled = false;
  bool _checkIpWarningShown = false;
  int _proxyRotationTimeout = kDefaultProxyRotationTimeout;
  MTP::ProxyData::Settings _settings = MTP::ProxyData::Settings::System;
  MTP::ProxyData _selected;
  std::vector<MTP::ProxyData> _list;
  std::vector<int> _proxyRotationPreferredIndices;
  int _listChangesBatchCount = 0;
  bool _listChangesPending = false;

  rpl::event_stream<> _connectionTypeChanges;
  rpl::event_stream<> _listChanges;
  rpl::event_stream<ProxyDataCacheChange> _listDataChanges;
};

namespace details {

class SettingsProxyListChangesBatch final {
  public:
	SettingsProxyListChangesBatch(const SettingsProxyListChangesBatch &)
		= delete;
	SettingsProxyListChangesBatch &
	operator=(const SettingsProxyListChangesBatch &) = delete;
	~SettingsProxyListChangesBatch();

  private:
	friend class ::Core::SettingsProxy;
	explicit SettingsProxyListChangesBatch(SettingsProxy *owner);
	SettingsProxy *_owner = nullptr;
};

} // namespace details

} // namespace Core
