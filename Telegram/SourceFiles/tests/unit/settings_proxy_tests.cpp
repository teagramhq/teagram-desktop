/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "core/core_settings_proxy.h"
#include "main/session_feature_support.h"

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
	proxy.port = 1080;
	proxy.resolvedIPs = {u"192.0.2.1"_q, u"192.0.2.2"_q};
	proxy.resolvedExpireAt = 100;
	settings.addToList(proxy);
	settings.setSelected(proxy);
	settings.setSettings(MTP::ProxyData::Settings::Enabled);
	auto changes = 0;
	auto lifetime = rpl::lifetime();
	settings.listChanges() | rpl::on_next([&] { ++changes; }, lifetime);

	CHECK(settings.promoteResolvedIp(proxy.host, u"192.0.2.2"_q));

	const auto expected = std::vector<QString>{u"192.0.2.2"_q, u"192.0.2.1"_q};
	CHECK(settings.list().front().resolvedIPs == expected);
	CHECK(settings.selected().resolvedIPs == expected);
	CHECK_EQ(changes, 0);
}

TEST_CASE(ProxyDnsRefreshUpdatesCacheWithoutListChanges) {
	auto settings = Core::SettingsProxy();
	for (auto i = 0; i != 4; ++i) {
		auto proxy = MTP::ProxyData();
		proxy.type = MTP::ProxyData::Type::Socks5;
		proxy.host = u"proxy.example"_q;
		proxy.port = 1000 + i;
		proxy.resolvedIPs = {u"192.0.2.1"_q};
		proxy.resolvedExpireAt = 100;
		settings.addToList(std::move(proxy));
	}
	settings.setSelected(settings.list().front());
	settings.setSettings(MTP::ProxyData::Settings::Enabled);
	auto listChanges = 0;
	auto dataChanges = 0;
	auto lifetime = rpl::lifetime();
	settings.listChanges() | rpl::on_next([&] { ++listChanges; }, lifetime);
	settings.listDataChanges()
		| rpl::on_next([&](const auto &) { ++dataChanges; }, lifetime);

	CHECK(settings.updateResolvedDomain(u"proxy.example"_q, {u"192.0.2.1"_q},
										200));
	CHECK_EQ(listChanges, 0);
	CHECK_EQ(dataChanges, 1);
	CHECK(ranges::all_of(settings.list(), [](const MTP::ProxyData &proxy) {
		return proxy.resolvedIPs == std::vector<QString>{u"192.0.2.1"_q}
			   && proxy.resolvedExpireAt == 200;
	}));
}

TEST_CASE(ProxyListBatchNotifiesOpenViewsOnceForBulkEdits) {
	auto settings = Core::SettingsProxy();
	auto first = 0;
	auto second = 0;
	auto lifetime = rpl::lifetime();
	settings.listChanges() | rpl::on_next([&] { ++first; }, lifetime);
	settings.listChanges() | rpl::on_next([&] { ++second; }, lifetime);

	auto proxies = std::vector<MTP::ProxyData>();
	for (auto i = 0; i != 20; ++i) {
		auto proxy = MTP::ProxyData();
		proxy.type = MTP::ProxyData::Type::Socks5;
		proxy.host = QString::number(i);
		proxies.push_back(std::move(proxy));
	}
	Main::details::forEachProxyListChangeBatch(
		settings, proxies,
		[&](const MTP::ProxyData &proxy) { settings.addToList(proxy); });
	CHECK_EQ(first, 1);
	CHECK_EQ(second, 1);
	CHECK_EQ(int(settings.list().size()), 20);

	Main::details::forEachProxyListChangeBatch(
		settings, proxies, [&](const MTP::ProxyData &proxy) {
			CHECK(settings.removeFromList(proxy));
		});
	CHECK_EQ(first, 2);
	CHECK_EQ(second, 2);
	CHECK(settings.list().empty());
}
