/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "mtproto/connection_tcp.h"
#include "mtproto/details/mtproto_abstract_socket.h"
#include "mtproto/mtproto_proxy_data.h"
#include "mtproto/web_proxy/web_proxy_transport.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

TEST_CASE(StockWebProxyTcpSocketRegistersTransportStream) {
	auto proxy = MTP::ProxyData();
	proxy.type = MTP::ProxyData::Type::Web;
	proxy.setWebAddress(u"proxy.example"_q);
	proxy.port = 443;
	proxy.password = u"00112233445566778899aabbccddeeff"_q;
	CHECK(proxy.valid());

	const auto wasDisabled = !MTP::WebProxy::Transport::ToggleWebviewDisabled();
	if (wasDisabled) {
		const auto disabled = MTP::WebProxy::Transport::ToggleWebviewDisabled();
		CHECK(!disabled);
	}
	MTP::WebProxy::Transport::Deactivate();
	const auto restore = gsl::finally([=] {
		MTP::WebProxy::Transport::Shutdown();
		if (!wasDisabled) {
			[[maybe_unused]] const auto disabled
				= MTP::WebProxy::Transport::ToggleWebviewDisabled();
		}
	});
	MTP::WebProxy::Transport::Activate(proxy);

	auto socket = MTP::details::CreateTcpConnectionSocket(
		QThread::currentThread(), proxy, {}, false, {}, {});
	auto disconnected = false;
	auto lifetime = rpl::lifetime();
	socket->disconnected()
		| rpl::on_next([&] { disconnected = true; }, lifetime);
	socket->connectToHost(proxy.host, proxy.port);
	MTP::WebProxy::Transport::Deactivate();
	QCoreApplication::processEvents();

	CHECK(disconnected);
}
