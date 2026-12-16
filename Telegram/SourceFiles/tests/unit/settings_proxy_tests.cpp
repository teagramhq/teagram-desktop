/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "core/core_settings_proxy.h"

TEST_CASE(ProxyListChangesNotifyOpenSettingsViews) {
	auto settings = Core::SettingsProxy();
	auto lifetime = rpl::lifetime();
	auto changes = 0;
	auto visible = std::vector<MTP::ProxyData>();
	settings.listChanges()
		| rpl::on_next(
			[&] {
				++changes;
				visible = settings.list();
			},
			lifetime);

	auto proxy = MTP::ProxyData();
	proxy.type = MTP::ProxyData::Type::Socks5;
	settings.addToList(proxy);
	CHECK_EQ(changes, 1);
	CHECK_EQ(int(visible.size()), 1);

	auto updated = proxy;
	updated.host = u"proxy.example"_q;
	CHECK(settings.replaceInList(proxy, updated));
	CHECK_EQ(changes, 2);
	CHECK_EQ(int(visible.size()), 1);
	CHECK_EQ(visible.front().host, updated.host);

	CHECK(settings.removeFromList(updated));
	CHECK_EQ(changes, 3);
	CHECK(visible.empty());
}

TEST_CASE(ProxyRefreshPersistsExpirationForSameAddresses) {
	auto settings = Core::SettingsProxy();
	auto proxy = MTP::ProxyData();
	proxy.type = MTP::ProxyData::Type::Socks5;
	proxy.host = u"proxy.example"_q;
	proxy.resolvedIPs = {u"192.0.2.1"_q, u"192.0.2.2"_q};
	proxy.resolvedExpireAt = 100;
	settings.addToList(proxy);

	auto updated = proxy;
	updated.resolvedExpireAt = 200;
	CHECK(settings.replaceInListIfChanged(proxy, updated));

	CHECK(settings.list().front().resolvedIPs == proxy.resolvedIPs);
	CHECK_EQ(qint64(settings.list().front().resolvedExpireAt),
			 qint64(updated.resolvedExpireAt));
}

TEST_CASE(ProxyGoodIpReorderingPersistsToProxyList) {
	auto settings = Core::SettingsProxy();
	auto proxy = MTP::ProxyData();
	proxy.type = MTP::ProxyData::Type::Socks5;
	proxy.host = u"proxy.example"_q;
	proxy.resolvedIPs = {u"192.0.2.1"_q, u"192.0.2.2"_q};
	proxy.resolvedExpireAt = 100;
	settings.addToList(proxy);

	auto updated = proxy;
	updated.resolvedIPs = {u"192.0.2.2"_q, u"192.0.2.1"_q};
	CHECK(settings.replaceInListIfChanged(proxy, updated));

	CHECK(settings.list().front().resolvedIPs == updated.resolvedIPs);
}
