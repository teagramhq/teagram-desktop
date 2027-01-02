/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <iterator>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "calls/calls_instance.h"
#include "lang/translate_provider_selection.h"
#include "main/proxy_checks.h"
#include "main/proxy_deletion.h"
#include "main/session_feature_support.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/details/mtproto_websocket_socket.h"
#include "mtproto/connection_server_resolving.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/proxy_check.h"
#include "mtproto/session.h"
#include "ui/controls/compose_ai_button_factory.h"
#ifdef Q_OS_UNIX
#include "tests/unit/system_resolver_fixture.h"
#endif

#include <QtCore/QByteArray>
#include <QtCore/QDataStream>
#include <QtCore/QEventLoop>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QHostInfo>
#include <QtNetwork/QNetworkProxy>

namespace MTP::details {
namespace {

int UnitConnectionCounter = 0;

} // namespace

using UnitConnectionFactory = Fn<ConnectionPointer(
	not_null<Instance*> instance,
	DcOptions::Variants::Protocol protocol,
	QThread *thread,
	const bytes::vector &secret,
	const ProxyData &proxy)>;

const UnitConnectionFactory *UnitConnectionFactoryInstance = nullptr;

using UnitWebSocketConnectionFactory = Fn<ConnectionPointer(
	QThread *thread, const ProxyData &proxy, const QString &webSocketEndpoint)>;

const UnitWebSocketConnectionFactory *UnitWebSocketFactoryInstance = nullptr;

ConnectionPointer::ConnectionPointer() = default;

ConnectionPointer::ConnectionPointer(AbstractConnection *value)
: _value(value) {
}

ConnectionPointer::ConnectionPointer(std::nullptr_t) {
}

ConnectionPointer::ConnectionPointer(ConnectionPointer &&other)
: _value(base::take(other._value)) {
}

ConnectionPointer &ConnectionPointer::operator=(ConnectionPointer &&other) {
	reset(base::take(other._value));
	return *this;
}

AbstractConnection *ConnectionPointer::get() const {
	return _value;
}

void ConnectionPointer::reset(AbstractConnection *value) {
	if (_value == value) {
		return;
	}
	delete _value;
	_value = value;
}

ConnectionPointer::operator AbstractConnection*() const {
	return get();
}

AbstractConnection *ConnectionPointer::operator->() const {
	return get();
}

AbstractConnection &ConnectionPointer::operator*() const {
	return *get();
}

ConnectionPointer::operator bool() const {
	return get() != nullptr;
}

ConnectionPointer::~ConnectionPointer() {
	reset();
}

AbstractConnection::AbstractConnection(
		QThread *thread,
		const ProxyData &proxy)
: _proxy(proxy)
, _debugId(QString::number(++UnitConnectionCounter)) {
	moveToThread(thread);
}

ConnectionPointer AbstractConnection::Create(
	not_null<Instance *> instance, DcOptions::Variants::Protocol protocol,
	QThread *thread, const bytes::vector &secret, const ProxyData &proxy,
	const QString &webSocketEndpoint) {
	if (UnitWebSocketFactoryInstance) {
		return (*UnitWebSocketFactoryInstance)(thread, proxy,
											   webSocketEndpoint);
	}
	Expects(UnitConnectionFactoryInstance != nullptr);
	return (*UnitConnectionFactoryInstance)(
		instance,
		protocol,
		thread,
		secret,
		proxy);
}

} // namespace MTP::details

namespace MTP::details {

DcOptions *UnitProxyCheckOptions = nullptr;

struct WebSocketSocketTestAccess {
	static void Receive(WebSocketSocket &socket, const QByteArray &frames) {
		socket._state = WebSocketSocket::State::Connected;
		socket._incoming += frames;
		socket.handleFrames();
	}
};

} // namespace MTP::details

namespace MTP {

DcId Instance::mainDcId() const {
	Expects(details::UnitProxyCheckOptions != nullptr);
	return details::UnitProxyCheckOptions->customServer().dcId;
}

DcOptions &Instance::dcOptions() const {
	Expects(details::UnitProxyCheckOptions != nullptr);
	return *details::UnitProxyCheckOptions;
}

} // namespace MTP

namespace {

using namespace MTP;

// Telegram's production public key. Its fingerprint is fixed by the
// MTProto specification — SHA1 over the TL serialisation of (n, e),
// bytes 12..20 read as a little-endian int64 — so the constant below is
// derivable from the protocol rather than from this implementation, and
// third-party MTProto libraries publish the same value. That is what
// makes it an oracle: a change to the digest's encoding (operand order,
// TL length prefix, padding, offset, endianness) moves the fingerprint
// off this number while still compiling and still looking plausible.
const char kProductionKey[] = "\
-----BEGIN RSA PUBLIC KEY-----\n\
MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n\
5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n\
62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n\
+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n\
t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n\
5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n\
-----END RSA PUBLIC KEY-----";

constexpr auto kProductionKeyFingerprint = qint64(-3414540481677951611LL);

[[nodiscard]] bytes::const_span KeyBytes() {
	return bytes::make_span(kProductionKey, sizeof(kProductionKey) - 1);
}

[[nodiscard]] std::shared_ptr<details::RSAPublicKey> MakeKey() {
	return std::make_shared<details::RSAPublicKey>(KeyBytes());
}

[[nodiscard]] CustomServer MakeCustomServer() {
	return CustomServer{
		.dcId = 2,
		.ip = "10.4.1.7",
		.port = 8443,
		.key = MakeKey(),
	};
}

struct ProxyCheckObservation {
	ProxyData::Type proxyType = ProxyData::Type::None;
	QString addressPassedToChild;
	int port = 0;
	bool connected = false;
};

struct UnitHostLookupResponse {
	QList<QHostAddress> addresses;
	QHostInfo::HostInfoError error = QHostInfo::NoError;
	bool timeout = false;
};

enum class OwnerRemovalDnsResponse {
	NoErrorNoData,
	NxDomain,
	RejectedAddress,
};

class UnitHostResolver final {
public:
	MTP::details::ServerHostnameResolver resolver() {
		return {
			.lookup = [this](
					const QString &,
					QObject *,
					bool,
					Fn<void(const QHostInfo &)> callback) {
				if (_nextResponse >= _responses.size()) {
					return qint64(-1);
				}
				const auto &response = _responses[_nextResponse++];
				if (response.timeout) {
					return qint64(1);
				}
				QHostInfo info;
				info.setError(response.error);
				info.setAddresses(response.addresses);
				callback(info);
				return qint64(-1);
			},
			.abort = [this](qint64) {
				++_aborts;
			}
		};
	}

	void resolve(
			const QString &,
			bool,
			QHostInfo &info) {
		if (_nextResponse >= _responses.size()) {
			info.setError(QHostInfo::HostNotFound);
			return;
		}
		const auto &response = _responses[_nextResponse++];
		info.setError(response.error);
		info.setAddresses(response.addresses);
	}

	void add(UnitHostLookupResponse response) {
		_responses.push_back(std::move(response));
	}

	[[nodiscard]] int lookups() const {
		return _nextResponse;
	}

	[[nodiscard]] int aborts() const {
		return _aborts;
	}

private:
	std::vector<UnitHostLookupResponse> _responses;
	int _nextResponse = 0;
	int _aborts = 0;

};

void SetDefaultHostnameResolver(UnitHostResolver &resolver) {
	details::SetServerHostnameResolverTestLookup(
		[&resolver](const QString &hostname, bool ipv6, QHostInfo &info) {
			resolver.resolve(hostname, ipv6, info);
		});
}

class ProxyCheckObserver final : public details::AbstractConnection {
public:
	ProxyCheckObserver(
		QThread *thread,
		const ProxyData &proxy,
		ProxyCheckObservation *observation)
	: details::AbstractConnection(thread, proxy)
	, _observation(observation) {
	}

	details::ConnectionPointer clone(const ProxyData &) override {
		return nullptr;
	}

	crl::time pingTime() const override {
		return 0;
	}

	crl::time fullConnectTimeout() const override {
		return 0;
	}

	void sendData(mtpBuffer &&) override {
	}

	void disconnectFromServer() override {
	}

	void connectToServer(
			const QString &address,
			int port,
			const bytes::vector &,
			int16,
			bool) override {
		_observation->addressPassedToChild = address;
		_observation->port = port;
		_observation->proxyType = _proxy.type;
		_observation->connected = true;
		connected();
	}

	bool isConnected() const override {
		return _observation->connected;
	}

	int32 debugState() const override {
		return 0;
	}

	QString transport() const override {
		return u"test"_q;
	}

	QString tag() const override {
		return u"test"_q;
	}

private:
	ProxyCheckObservation *_observation = nullptr;

};

struct ScriptedTransportLog {
	std::vector<QString> endpoints;
	std::vector<QString> addresses;
	bool tcpSucceeds = false;
	bool webSocketSucceeds = false;
	bool webSocketBrowserOnly = false;
};

class ScriptedConnection final : public details::AbstractConnection {
  public:
	ScriptedConnection(QThread *thread, const ProxyData &proxy,
					   const QString &webSocketEndpoint,
					   ScriptedTransportLog *log)
		: details::AbstractConnection(thread, proxy),
		  _webSocketEndpoint(webSocketEndpoint), _log(log) {}

	details::ConnectionPointer clone(const ProxyData &) override {
		return nullptr;
	}

	crl::time pingTime() const override { return 0; }

	crl::time fullConnectTimeout() const override { return 0; }

	void sendData(mtpBuffer &&) override {}

	void disconnectFromServer() override {}

	void connectToServer(const QString &address, int, const bytes::vector &,
						 int16, bool) override {
		_log->endpoints.push_back(_webSocketEndpoint);
		_log->addresses.push_back(address);
		const auto succeeds = _webSocketEndpoint.isEmpty()
								  ? _log->tcpSucceeds
								  : _log->webSocketSucceeds;
		QTimer::singleShot(0, this, [=] {
			if (succeeds) {
				_connected = true;
				connected();
			} else {
				error(!_webSocketEndpoint.isEmpty()
							  && _log->webSocketBrowserOnly
						  ? MTP::details::kErrorCodeBrowserOnly
						  : kErrorCodeOther);
			}
		});
	}

	bool isConnected() const override { return _connected; }

	int32 debugState() const override { return 0; }

	QString transport() const override { return u"test"_q; }

	QString tag() const override { return u"test"_q; }

  private:
	QString _webSocketEndpoint;
	ScriptedTransportLog *_log = nullptr;
	bool _connected = false;
};

struct ScriptedOutcome {
	ScriptedTransportLog log;
	int lookups = 0;
	bool connected = false;
	bool failed = false;
};

[[nodiscard]] ScriptedOutcome RunScriptedServerConnection(
	bool tcpSucceeds, bool webSocketSucceeds, const QString &webSocketEndpoint,
	ProxyData::Type proxyType = ProxyData::Type::None,
	const QString &hostname = u"demo.example.com"_q, bool ipv6 = false,
	bool bothAddressFamilies = false,
	QList<QHostAddress> webSocketAnswers = {QHostAddress(u"8.8.4.4"_q)},
	bool webSocketBrowserOnly = false,
	QList<QHostAddress> mtprotoAnswers = {QHostAddress(u"8.8.8.88"_q)},
	bool webSocketOnly = false) {
	auto result = ScriptedOutcome();
	result.log.tcpSucceeds = tcpSucceeds;
	result.log.webSocketSucceeds = webSocketSucceeds;
	result.log.webSocketBrowserOnly = webSocketBrowserOnly;
	UnitHostResolver resolver;
	if (!QHostAddress(hostname).isNull()) {
		resolver.add({.addresses = webSocketAnswers});
	} else {
		if (!webSocketOnly) {
			resolver.add({.addresses = mtprotoAnswers});
		}
		resolver.add({.addresses = webSocketAnswers});
	}
	const auto fakeInstance = reinterpret_cast<Instance *>(quintptr(1));
	const details::UnitWebSocketConnectionFactory factory
		= [&](QThread *thread, const ProxyData &data, const QString &endpoint) {
			  return details::ConnectionPointer::New<ScriptedConnection>(
				  thread, data, endpoint, &result.log);
		  };
	details::UnitWebSocketFactoryInstance = &factory;
	auto proxy = ProxyData();
	proxy.type = proxyType;
	auto connection = details::CreateServerConnection(
		not_null<Instance *>(fakeInstance), DcOptions::Variants::Tcp,
		QThread::currentThread(), bytes::vector(), proxy, hostname, ipv6,
		resolver.resolver(), webSocketEndpoint, u"demo.example.com"_q,
		bothAddressFamilies, webSocketOnly);
	QEventLoop loop;
	QTimer guard;
	guard.setSingleShot(true);
	QObject::connect(&guard, &QTimer::timeout, &loop, &QEventLoop::quit);
	QObject::connect(connection.get(), &details::AbstractConnection::connected,
					 &loop, [&] {
						 result.connected = true;
						 loop.quit();
					 });
	QObject::connect(connection.get(), &details::AbstractConnection::error,
					 &loop, [&](qint32) {
						 result.failed = true;
						 loop.quit();
					 });
	guard.start(5000);
	connection->connectToServer(QString(), 443, {}, 2, false);
	if (!result.connected && !result.failed) {
		loop.exec();
	}
	result.lookups = resolver.lookups();
	connection.reset();
	details::UnitWebSocketFactoryInstance = nullptr;
	return result;
}

[[nodiscard]] std::unique_ptr<details::WebSocketSocket> MakeWebSocketSocket() {
	return std::make_unique<details::WebSocketSocket>(
		not_null<QThread *>(QThread::currentThread()),
		u"wss://transport.example.com/apiws"_q, QString(), QNetworkProxy(),
		false);
}

void RunEventLoopOnce() {
	QEventLoop loop;
	QTimer::singleShot(0, &loop, &QEventLoop::quit);
	loop.exec();
}

[[nodiscard]] bool ServerFramesFailTheSocket(const QByteArray &frames) {
	auto socket = MakeWebSocketSocket();
	auto errors = 0;
	auto lifetime = rpl::lifetime();
	socket->error() | rpl::on_next([&] { ++errors; }, lifetime);
	details::WebSocketSocketTestAccess::Receive(*socket, frames);
	RunEventLoopOnce();
	return errors == 1 && !socket->hasBytesAvailable();
}

[[nodiscard]] QByteArray ServerFrame(uchar first, const QByteArray &payload) {
	Expects(payload.size() < 126);

	auto result = QByteArray();
	result.append(char(first));
	result.append(char(payload.size()));
	result.append(payload);
	return result;
}

const auto kUpgradeKey = QByteArray("dGhlIHNhbXBsZSBub25jZQ==");

[[nodiscard]] QByteArray ValidUpgradeResponse() {
	return QByteArray("HTTP/1.1 101 Switching Protocols\r\n"
					  "Upgrade: websocket\r\n"
					  "Connection: Upgrade\r\n"
					  "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n"
					  "Sec-WebSocket-Protocol: binary\r\n"
					  "\r\n");
}

[[nodiscard]] bool UpgradeIsRejected(QByteArray response) {
	auto error = QString();
	const auto result
		= details::ParseWebSocketUpgrade(response, kUpgradeKey, error);
	return result == details::WebSocketUpgradeResult::Rejected
		   && !error.isEmpty();
}

} // namespace

// The discovered key must match the fingerprint the server logs at startup,
// so client and server have to agree on this number exactly. Getting it wrong
// is invisible at compile time and shows up only as an auth-key exchange that
// never completes.
TEST_CASE(RsaPublicKeyFingerprintMatchesTheProtocol) {
	const auto key = MakeKey();
	CHECK(key->valid());
	CHECK_EQ(qint64(key->fingerprint()), kProductionKeyFingerprint);
}

// The same key rebuilt from the (n, e) byte pair that gets persisted has
// to come out with the same fingerprint, or a pinned account stops
// recognising its own server after a restart.
TEST_CASE(RsaPublicKeySurvivesTheBytePairRoundTrip) {
	const auto key = MakeKey();
	CHECK(key->valid());

	const auto restored = details::RSAPublicKey(key->getN(), key->getE());
	CHECK(restored.valid());
	CHECK_EQ(qint64(restored.fingerprint()), kProductionKeyFingerprint);
}

// The custom-server block. Endpoint identity and key bytes are written;
// the fingerprint is recomputed on load. Every field matters: without
// dcId the CDN-shadowing refusal matches nothing and the pin is
// silently ineffective.
TEST_CASE(PinnedCustomServerSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);
	const auto server = MakeCustomServer();
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));

	CHECK(restored.hasCustomServer());
	CHECK(restored.isCustomServerPinned(server.dcId));
	CHECK(restored.refusesProductionFallback());

	const auto got = restored.customServer();
	CHECK_EQ(got.dcId, server.dcId);
	CHECK_EQ(got.ip, server.ip);
	CHECK_EQ(got.port, server.port);
	CHECK(got.key != nullptr);
	if (got.key) {
		CHECK(got.key->valid());
		CHECK_EQ(qint64(got.key->fingerprint()), kProductionKeyFingerprint);
	}
}

TEST_CASE(ExistingServerPinCopiesOnlyIntoFreshUnenrolledOptions) {
	const auto server = MakeCustomServer();
	auto ordinary = DcOptions(Environment::Production);
	CHECK(!ordinary.setCustomServerFromExistingAccount(server));

	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));
	CHECK(linked.hasCustomServer());
	CHECK(linked.isCustomServerPinned(server.dcId));
	CHECK(MTP::SameCustomServerPin(linked.customServer(), server));
	CHECK(!linked.isAuthorized(server.dcId));
	CHECK(linked.hasInheritedPinTrust());
}

TEST_CASE(RejectedPinInheritanceReportsTheAccountState) {
	const auto server = MakeCustomServer();
	auto options = DcOptions(Environment::Production);
	const auto checkRefusal = [&](const QString &reason) {
		Test::Unit::ClearCapturedLogs();
		CHECK(!options.setCustomServerFromExistingAccount(server));
		CHECK(Test::Unit::TakeCapturedLogs().contains(reason));
	};
	checkRefusal(u"unenrolled=0"_q);
	options.constructBlocked();
	checkRefusal(u"blocked=1"_q);
	options.constructUnenrolled();
	CHECK(options.markAuthorized(server.dcId));
	checkRefusal(u"authorized=1"_q);
	options.constructUnenrolled();
	CHECK(options.setCustomServerFromExistingAccount(server));
	checkRefusal(u"pinned=1"_q);
	CHECK(options.hasInheritedPinTrust());
	options.constructBlocked();
	CHECK(!options.hasCustomServer());
	CHECK(!options.hasInheritedPinTrust());
}

TEST_CASE(ExistingServerPinTrustPersistsIndependentlyOfAuthorization) {
	const auto server = MakeCustomServer();
	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));
	CHECK(linked.hasInheritedPinTrust());
	CHECK(!linked.isAuthorized(server.dcId));
	CHECK(linked.hasCustomServer());
	CHECK(MTP::SameCustomServerPin(linked.customServer(), server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(linked.serialize()));
	CHECK(restored.hasInheritedPinTrust());
	CHECK(!restored.isAuthorized(server.dcId));
}

TEST_CASE(ConfirmedCopiedPinReplacementLeavesTheSourcePinUnchanged) {
	const auto server = MakeCustomServer();
	auto replacement = server;
	auto replacementModulus = server.key->getN();
	replacementModulus.back() = bytes::type(
		gsl::to_integer<unsigned char>(replacementModulus.back()) ^ 0x02);
	replacement.key = std::make_shared<details::RSAPublicKey>(
		replacementModulus, server.key->getE());
	auto source = DcOptions(Environment::Production);
	CHECK(source.setCustomServer(server));

	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));

	linked.constructUnenrolled();
	CHECK(!linked.hasCustomServer());
	CHECK(!linked.hasInheritedPinTrust());
	CHECK(linked.setCustomServer(replacement));
	CHECK(!linked.hasInheritedPinTrust());
	CHECK(MTP::SameCustomServerPin(linked.customServer(), replacement));

	CHECK(source.hasCustomServer());
	CHECK(MTP::SameCustomServerPin(source.customServer(), server));
	CHECK(!source.hasInheritedPinTrust());
}

// Authorization state is server-scoped. A copied key-destruction state may
// only be reused when the endpoint and verified key are exactly unchanged.
TEST_CASE(AuthorizationStateCannotCrossServerPin) {
	const auto original = MakeCustomServer();
	CHECK(SameCustomServerPin(original, original));
	CHECK(!SameCustomServerPin(CustomServer(), original));

	const auto key = MakeKey();
	auto changedKey = original;
	auto n = key->getN();
	n.back() = bytes::type(
		gsl::to_integer<unsigned char>(n.back()) ^ 0x01);
	changedKey.key = std::make_shared<details::RSAPublicKey>(
		n,
		key->getE());
	CHECK(changedKey.key->valid());
	CHECK(!SameCustomServerPin(changedKey, original));

	auto changed = original;
	changed.port += 1;
	CHECK(!SameCustomServerPin(original, changed));

	changed = original;
	changed.webSocketEndpoint = "wss://transport.example.com/apiws";
	CHECK(!SameCustomServerPin(original, changed));

	changed = original;
	changed.webSocketOnly = true;
	CHECK(!SameCustomServerPin(original, changed));
}

TEST_CASE(CustomServerSessionTagsDistinguishSelectedPorts) {
	auto first = MakeCustomServer();
	first.serverSelection = "server.example.com:8443";
	auto second = first;
	second.serverSelection = "server.example.com:9443";

	const auto firstTag = MTP::CustomServerSessionTag(first);
	const auto secondTag = MTP::CustomServerSessionTag(second);
	CHECK(firstTag != secondTag);
}

TEST_CASE(CustomServerWebSocketEndpointSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "8.8.8.88";
	server.serverSelection = "server.example.com";
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin
		= "https://server.example.com/.well-known/teagramd/client";
	server.webSocketEndpoint = "wss://transport.example.com/apiws";
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK_EQ(restored.customServer().webSocketEndpoint,
			 server.webSocketEndpoint);
	CHECK(!restored.customServer().webSocketOnly);
}

TEST_CASE(CustomServerWebSocketOnlyModeSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "transport.example.com";
	server.ip.clear();
	server.port = 443;
	server.serverSelection = "server.example.com:2443";
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin
		= "https://server.example.com/.well-known/teagramd/client";
	server.webSocketEndpoint = "wss://transport.example.com/apiws";
	server.webSocketOnly = true;
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.customServer().webSocketOnly);
	CHECK_EQ(restored.customServer().hostname, "transport.example.com");
	CHECK(restored.customServer().ip.empty());
	CHECK_EQ(restored.customServer().port, 443);
	CHECK_EQ(restored.customServer().webSocketEndpoint,
			 server.webSocketEndpoint);
}

TEST_CASE(VersionEightWebSocketBindingRestoresWithTcpFirstMode) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "8.8.4.4";
	server.port = 443;
	server.serverSelection = "server.example.com";
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin
		= "https://server.example.com/.well-known/teagramd/client";
	server.webSocketEndpoint = "wss://transport.example.com/apiws";
	CHECK(options.setCustomServer(server));

	auto versionEight = options.serialize();
	versionEight.chop(sizeof(qint32) * 2);
	QDataStream stream(&versionEight, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	CHECK(stream.device()->seek(0));
	stream << qint32(-8);
	CHECK(stream.status() == QDataStream::Ok);

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(versionEight));
	CHECK(!restored.customServer().webSocketOnly);
	CHECK_EQ(restored.customServer().webSocketEndpoint,
			 server.webSocketEndpoint);
}

TEST_CASE(MatchingCommitKeepsInheritedPinTrust) {
	const auto server = MakeCustomServer();
	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));

	// The intro commits the discovered server once its key matches the copy.
	CHECK(linked.setCustomServer(server));
	CHECK(linked.hasInheritedPinTrust());

	auto rekeyed = server;
	auto modulus = server.key->getN();
	modulus.back()
		= bytes::type(gsl::to_integer<unsigned char>(modulus.back()) ^ 0x02);
	rekeyed.key
		= std::make_shared<details::RSAPublicKey>(modulus, server.key->getE());
	CHECK(linked.setCustomServer(rekeyed));
	CHECK(!linked.hasInheritedPinTrust());
}

TEST_CASE(CommittingAnotherHostDropsInheritedPinTrust) {
	const auto server = MakeCustomServer();
	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));

	auto other = server;
	other.ip = "100.112.103.90";
	CHECK(linked.setCustomServer(other));
	CHECK(!linked.hasInheritedPinTrust());
}

TEST_CASE(VersionNineDefaultsInheritedPinTrustToFalse) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));
	auto versionNine = options.serialize();
	versionNine.chop(sizeof(qint32));
	QDataStream stream(&versionNine, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	CHECK(stream.device()->seek(0));
	stream << qint32(-9);
	CHECK(stream.status() == QDataStream::Ok);

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(versionNine));
	CHECK(!restored.hasInheritedPinTrust());
}

TEST_CASE(VersionTenRequiresInheritedPinTrustTrailer) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));
	auto serialized = options.serialize();
	serialized.chop(sizeof(qint32));

	auto restored = DcOptions(Environment::Production);
	CHECK(!restored.constructFromSerialized(serialized));
}

TEST_CASE(VersionTenRejectsInvalidInheritedPinTrustValue) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));
	auto serialized = options.serialize();
	QDataStream stream(&serialized, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	CHECK(stream.device()->seek(serialized.size() - qint64(sizeof(qint32))));
	stream << qint32(2);
	CHECK(stream.status() == QDataStream::Ok);

	auto restored = DcOptions(Environment::Production);
	CHECK(!restored.constructFromSerialized(serialized));
}

TEST_CASE(VersionTenRejectsInheritedPinTrustWithoutPin) {
	auto options = DcOptions(Environment::Production);
	auto serialized = options.serialize();
	QDataStream stream(&serialized, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	CHECK(stream.device()->seek(serialized.size() - qint64(sizeof(qint32))));
	stream << qint32(1);
	CHECK(stream.status() == QDataStream::Ok);

	auto restored = DcOptions(Environment::Production);
	CHECK(!restored.constructFromSerialized(serialized));
}

TEST_CASE(WebSocketFallbackWaitsForTcpExhaustion) {
	using details::ShouldAttemptWebSocketFallback;
	using ProxyType = ProxyData::Type;
	CHECK(!ShouldAttemptWebSocketFallback(false, true, false, ProxyType::None));
	CHECK(!ShouldAttemptWebSocketFallback(true, false, false, ProxyType::None));
	CHECK(!ShouldAttemptWebSocketFallback(true, true, true, ProxyType::None));
	CHECK(
		!ShouldAttemptWebSocketFallback(true, true, false, ProxyType::Mtproto));
	CHECK(ShouldAttemptWebSocketFallback(true, true, false, ProxyType::None));
	CHECK(
		!ShouldAttemptWebSocketFallback(true, true, false, ProxyType::Socks5));
	CHECK(!ShouldAttemptWebSocketFallback(true, true, false, ProxyType::Http));
}

TEST_CASE(ServerConnectionFallsBackToWebSocketAfterTcpFails) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(false, true, endpoint);
	CHECK(result.connected);
	CHECK(!result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 2);
	if (result.log.endpoints.size() != 2) {
		return;
	}
	CHECK(result.log.endpoints[0].isEmpty());
	CHECK_EQ(result.log.addresses[0], u"8.8.8.88"_q);
	CHECK_EQ(result.log.endpoints[1], endpoint);
	CHECK_EQ(result.log.addresses[1], u"8.8.4.4"_q);
}

TEST_CASE(ServerConnectionSkipsPrivateMtprotoAddressesForWebSocket) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(
		false, true, endpoint, ProxyData::Type::None,
		u"mtproto.tailaa4918.ts.net"_q, false, false,
		{QHostAddress(u"8.8.4.4"_q)}, false, {QHostAddress(u"100.64.1.10"_q)});
	CHECK(result.connected);
	CHECK(!result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 1);
	if (result.log.endpoints.size() != 1) {
		return;
	}
	CHECK_EQ(result.log.endpoints.front(), endpoint);
	CHECK_EQ(result.log.addresses.front(), u"8.8.4.4"_q);
}

TEST_CASE(ServerConnectionUsesAlternateFamilyBeforeWebSocketFallback) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(
		true, false, endpoint, ProxyData::Type::None, u"demo.example.com"_q,
		false, true, {QHostAddress(u"8.8.4.4"_q)}, false,
		{QHostAddress(u"2001:4860:4860::8888"_q)});
	CHECK(result.connected);
	CHECK(!result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 1);
	if (result.log.endpoints.size() != 1) {
		return;
	}
	CHECK(result.log.endpoints.front().isEmpty());
	CHECK_EQ(result.log.addresses.front(), u"2001:4860:4860::8888"_q);
}

TEST_CASE(ServerConnectionStartsWithWebSocketForWebSocketOnlyBinding) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(
		false, true, endpoint, ProxyData::Type::None,
		u"mtproto.tailaa4918.ts.net"_q, false, false,
		{QHostAddress(u"8.8.4.4"_q)}, false, {QHostAddress(u"100.64.1.10"_q)},
		true);
	CHECK(result.connected);
	CHECK(!result.failed);
	CHECK_EQ(result.lookups, 1);
	CHECK_EQ(int(result.log.endpoints.size()), 1);
	if (result.log.endpoints.size() != 1) {
		return;
	}
	CHECK_EQ(result.log.endpoints.front(), endpoint);
	CHECK_EQ(result.log.addresses.front(), u"8.8.4.4"_q);
}

TEST_CASE(ServerConnectionFailsWhenTcpAndWebSocketFail) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(false, false, endpoint);
	CHECK(!result.connected);
	CHECK(result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 2);
	if (result.log.endpoints.size() != 2) {
		return;
	}
	CHECK_EQ(result.log.endpoints[1], endpoint);
}

TEST_CASE(ServerConnectionStopsAfterBrowserOnlyWebSocketRefusal) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	// clang-format off
	const auto result = RunScriptedServerConnection(
		false,
		false,
		endpoint,
		ProxyData::Type::None,
		u"demo.example.com"_q,
		false,
		false,
		{ QHostAddress(u"8.8.4.4"_q), QHostAddress(u"8.8.8.8"_q) },
		true);
	// clang-format on
	CHECK(!result.connected);
	CHECK(result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 2);
	if (result.log.endpoints.size() != 2) {
		return;
	}
	CHECK(result.log.endpoints[0].isEmpty());
	CHECK_EQ(result.log.addresses[0], u"8.8.8.88"_q);
	CHECK_EQ(result.log.endpoints[1], endpoint);
	CHECK_EQ(result.log.addresses[1], u"8.8.4.4"_q);
}

TEST_CASE(ServerConnectionNeverAttemptsWebSocketWhenTcpConnects) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(true, true, endpoint);
	CHECK(result.connected);
	CHECK_EQ(int(result.log.endpoints.size()), 1);
	if (result.log.endpoints.size() != 1) {
		return;
	}
	CHECK(result.log.endpoints[0].isEmpty());
	CHECK_EQ(result.lookups, 1);
}

TEST_CASE(ServerConnectionWithoutWebSocketEndpointStaysOnTcp) {
	const auto result = RunScriptedServerConnection(false, true, QString());
	CHECK(!result.connected);
	CHECK(result.failed);
	CHECK_EQ(int(result.log.endpoints.size()), 1);
	if (result.log.endpoints.size() != 1) {
		return;
	}
	CHECK(result.log.endpoints[0].isEmpty());
	CHECK_EQ(result.lookups, 1);
}

TEST_CASE(ServerConnectionThroughProxyNeverAttemptsWebSocket) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto result = RunScriptedServerConnection(false, true, endpoint,
													ProxyData::Type::Socks5);
	CHECK(!result.connected);
	CHECK(result.failed);
	for (const auto &used : result.log.endpoints) {
		CHECK(used.isEmpty());
	}
}

TEST_CASE(LiteralPinFallsBackToWebSocketAcrossAddressFamilies) {
	const auto endpoint = u"wss://transport.example.com/apiws"_q;
	const auto v6 = QHostAddress(u"2001:4860:4860::8888"_q);
	const auto v4 = QHostAddress(u"8.8.4.4"_q);
	const auto run = [&](const QString &literal, bool ipv6, bool both,
						 const QHostAddress &answer) {
		return RunScriptedServerConnection(false, true, endpoint,
										   ProxyData::Type::None, literal, ipv6,
										   both, {answer});
	};

	const auto fromV4 = run(u"8.8.8.88"_q, false, true, v6);
	CHECK(fromV4.connected);
	CHECK_EQ(int(fromV4.log.endpoints.size()), 2);
	if (fromV4.log.endpoints.size() == 2) {
		CHECK_EQ(fromV4.log.addresses[0], u"8.8.8.88"_q);
		CHECK_EQ(fromV4.log.endpoints[1], endpoint);
		CHECK_EQ(fromV4.log.addresses[1], v6.toString());
	}

	const auto fromV6 = run(u"2001:4860:4860::8844"_q, true, true, v4);
	CHECK(fromV6.connected);
	CHECK_EQ(int(fromV6.log.endpoints.size()), 2);
	if (fromV6.log.endpoints.size() == 2) {
		CHECK_EQ(fromV6.log.endpoints[1], endpoint);
		CHECK_EQ(fromV6.log.addresses[1], u"8.8.4.4"_q);
	}

	const auto sameFamily = run(u"8.8.8.88"_q, false, false, v4);
	CHECK(sameFamily.connected);
	const auto otherFamilyOff = run(u"8.8.8.88"_q, false, false, v6);
	CHECK(otherFamilyOff.failed);
	CHECK_EQ(int(otherFamilyOff.log.endpoints.size()), 1);
}

TEST_CASE(WebSocketUsesBothFamiliesOnlyWhenBothAreEnabledWithoutProxy) {
	using details::WebSocketUsesBothAddressFamilies;
	using ProxyType = ProxyData::Type;
	CHECK(WebSocketUsesBothAddressFamilies(ProxyType::None, true, true, true,
										   true));
	CHECK(!WebSocketUsesBothAddressFamilies(ProxyType::Socks5, true, true, true,
											true));
	CHECK(!WebSocketUsesBothAddressFamilies(ProxyType::None, false, true, true,
											true));
	CHECK(!WebSocketUsesBothAddressFamilies(ProxyType::None, true, false, true,
											true));
	CHECK(!WebSocketUsesBothAddressFamilies(ProxyType::None, true, true, false,
											true));
	CHECK(!WebSocketUsesBothAddressFamilies(ProxyType::None, true, true, true,
											false));
}

TEST_CASE(ObfuscatedStartNonceRejectsReservedPrefixes) {
	const auto nonce = [](uint32 first, uint32 second) {
		auto result = bytes::vector(64, bytes::type(0x55));
		memcpy(result.data(), &first, sizeof(first));
		memcpy(result.data() + sizeof(first), &second, sizeof(second));
		return result;
	};
	auto socket = MakeWebSocketSocket();
	const auto good = [&](uint32 first, uint32 second) {
		const auto bytes = nonce(first, second);
		return socket->isGoodStartNonce(bytes::make_span(bytes));
	};
	CHECK(good(0x12345678U, 0x9ABCDEF0U));
	CHECK(!good(0x123456EFU, 0x9ABCDEF0U));
	CHECK(!good(0x44414548U, 0x9ABCDEF0U));
	CHECK(!good(0x54534F50U, 0x9ABCDEF0U));
	CHECK(!good(0x20544547U, 0x9ABCDEF0U));
	CHECK(!good(0xEEEEEEEEU, 0x9ABCDEF0U));
	CHECK(!good(0xDDDDDDDDU, 0x9ABCDEF0U));
	CHECK(!good(0x02010316U, 0x9ABCDEF0U));
	CHECK(!good(0x12345678U, 0x00000000U));
}

TEST_CASE(WebSocketFallbackAsksForAFirstAttemptLongEnoughToReachIt) {
	const auto fakeInstance = reinterpret_cast<Instance *>(quintptr(1));
	const auto make = [&](const QString &endpoint) {
		return details::CreateServerConnection(
			not_null<Instance *>(fakeInstance), DcOptions::Variants::Tcp,
			QThread::currentThread(), bytes::vector(), ProxyData(),
			u"demo.example.com"_q, false, {}, endpoint, u"demo.example.com"_q,
			false);
	};
	const auto withFallback = make(u"wss://transport.example.com/apiws"_q);
	const auto withoutFallback = make(QString());
	CHECK(withFallback->firstPassConnectTimeout() > 0);
	CHECK_EQ(int(withFallback->firstPassConnectTimeout()),
			 int(withFallback->fullConnectTimeout()));
	CHECK_EQ(int(withoutFallback->firstPassConnectTimeout()), 0);
}

TEST_CASE(WebSocketUpgradeAcceptsAValidResponseAndKeepsFollowingBytes) {
	const auto frame = QByteArray("\x82\x01\x2a", 3);
	auto incoming = ValidUpgradeResponse() + frame;
	auto error = QString();
	CHECK(details::ParseWebSocketUpgrade(incoming, kUpgradeKey, error)
		  == details::WebSocketUpgradeResult::Accepted);
	CHECK(error.isEmpty());
	CHECK(incoming == frame);
}

TEST_CASE(WebSocketUpgradeWaitsForTheWholeResponse) {
	auto incoming = QByteArray("HTTP/1.1 101 Switching Protocols\r\n"
							   "Upgrade: websocket\r\n");
	const auto before = incoming;
	auto error = QString();
	CHECK(details::ParseWebSocketUpgrade(incoming, kUpgradeKey, error)
		  == details::WebSocketUpgradeResult::Incomplete);
	CHECK(incoming == before);
}

TEST_CASE(WebSocketUpgradeRecognizesBrowserOnlyPolicyRefusal) {
	auto incoming = QByteArray("HTTP/1.1 403 Forbidden\r\n"
							   "tEaGrAm-cLiEnT-pOlIcY: browser-only\r\n"
							   "\r\n");
	auto error = QString();
	const auto result
		= details::ParseWebSocketUpgrade(incoming, kUpgradeKey, error);
	CHECK(result == details::WebSocketUpgradeResult::BrowserOnly);
}

TEST_CASE(WebSocketUpgradeRejects403WithoutBrowserOnlyPolicy) {
	auto incoming = QByteArray("HTTP/1.1 403 Forbidden\r\n\r\n");
	CHECK(UpgradeIsRejected(incoming));
}

TEST_CASE(WebSocketUpgradeIgnoresBrowserOnlyPolicyOutside403) {
	auto incoming = ValidUpgradeResponse();
	incoming.replace("\r\n\r\n",
					 "\r\nTeagram-Client-Policy: browser-only\r\n\r\n");
	auto error = QString();
	CHECK(details::ParseWebSocketUpgrade(incoming, kUpgradeKey, error)
		  == details::WebSocketUpgradeResult::Accepted);
}

TEST_CASE(WebSocketUpgradeRequiresExactBrowserOnlyPolicyValue) {
	auto incoming = QByteArray("HTTP/1.1 403 Forbidden\r\n"
							   "Teagram-Client-Policy: Browser-only\r\n"
							   "\r\n");
	auto error = QString();
	CHECK(details::ParseWebSocketUpgrade(incoming, kUpgradeKey, error)
		  == details::WebSocketUpgradeResult::Rejected);
}

TEST_CASE(WebSocketUpgradeRejectsRefusalAndBadHeaders) {
	const auto valid = ValidUpgradeResponse();
	auto refused = valid;
	refused.replace("101 Switching Protocols", "403 Forbidden");
	CHECK(UpgradeIsRejected(refused));
	auto wrongAccept = valid;
	wrongAccept.replace("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=",
						"AAAAAAAAAAAAAAAAAAAAAAAAAAA=");
	CHECK(UpgradeIsRejected(wrongAccept));
	auto wrongProtocol = valid;
	wrongProtocol.replace("binary", "chat");
	CHECK(UpgradeIsRejected(wrongProtocol));
	auto extension = valid;
	extension.replace(
		"\r\n\r\n", "\r\nSec-WebSocket-Extensions: permessage-deflate\r\n\r\n");
	CHECK(UpgradeIsRejected(extension));
	auto duplicate = valid;
	duplicate.replace("\r\n\r\n", "\r\nUpgrade: websocket\r\n\r\n");
	CHECK(UpgradeIsRejected(duplicate));
	auto bareLf = valid;
	bareLf.replace("Connection: Upgrade\r\n", "Connection: Upgrade\n");
	CHECK(UpgradeIsRejected(bareLf));
	CHECK(UpgradeIsRejected(QByteArray(20000, 'a')));
}

TEST_CASE(WebSocketServerFrameParsesShortMediumAndLongLengths) {
	using details::ParseWebSocketServerFrame;
	using details::WebSocketFrame;
	using details::WebSocketFrameStatus;
	const auto lengths = std::array{3, 125, 126, 65535, 65536};
	for (const auto length : lengths) {
		const auto payload = QByteArray(length, 'x');
		auto incoming = QByteArray();
		incoming.append(char(0x82));
		auto headerSize = 2;
		if (length < 126) {
			incoming.append(char(length));
		} else if (length <= 0xFFFF) {
			incoming.append(char(126));
			incoming.append(char(length >> 8));
			incoming.append(char(length & 0xFF));
			headerSize = 4;
		} else {
			incoming.append(char(127));
			for (auto shift = 56; shift >= 0; shift -= 8) {
				incoming.append(char((quint64(length) >> shift) & 0xFF));
			}
			headerSize = 10;
		}
		incoming.append(payload);
		incoming.append("tail");
		auto frame = WebSocketFrame();
		CHECK(ParseWebSocketServerFrame(incoming, frame)
			  == WebSocketFrameStatus::Complete);
		CHECK_EQ(int(frame.opcode), 2);
		CHECK(frame.final);
		CHECK(frame.payload == payload);
		CHECK_EQ(frame.size, headerSize + length);
	}
}

TEST_CASE(WebSocketServerFrameWaitsForMoreBytes) {
	using details::ParseWebSocketServerFrame;
	using details::WebSocketFrame;
	using details::WebSocketFrameStatus;
	auto frame = WebSocketFrame();
	CHECK(ParseWebSocketServerFrame(QByteArray("\x82", 1), frame)
		  == WebSocketFrameStatus::Incomplete);
	CHECK(ParseWebSocketServerFrame(QByteArray("\x82\x03"
											   "ab",
											   4),
									frame)
		  == WebSocketFrameStatus::Incomplete);
	CHECK(ParseWebSocketServerFrame(QByteArray("\x82\x7e\x01", 3), frame)
		  == WebSocketFrameStatus::Incomplete);
	CHECK(ParseWebSocketServerFrame(QByteArray("\x82\x7f\x00", 3), frame)
		  == WebSocketFrameStatus::Incomplete);
}

TEST_CASE(WebSocketServerFrameRejectsMaskedReservedAndOversizeFrames) {
	using details::ParseWebSocketServerFrame;
	using details::WebSocketFrame;
	using details::WebSocketFrameStatus;
	auto frame = WebSocketFrame();
	const auto invalid = [&](const QByteArray &incoming) {
		return ParseWebSocketServerFrame(incoming, frame)
			   == WebSocketFrameStatus::Invalid;
	};
	CHECK(invalid(QByteArray("\x82\x83\x01\x02\x03\x04"
							 "abc",
							 9)));
	CHECK(invalid(QByteArray("\xc2\x01x", 3)));
	CHECK(invalid(QByteArray("\xa2\x01x", 3)));
	CHECK(invalid(QByteArray("\x92\x01x", 3)));
	CHECK(invalid(QByteArray("\x82\x7f\x80\x00\x00\x00\x00\x00\x00\x01", 10)));
	CHECK(invalid(QByteArray("\x82\x7f\x00\x00\x00\x00\x01\x00\x00\x41", 10)));
	CHECK(invalid(QByteArray("\x09\x00", 2)));
	CHECK(invalid(QByteArray("\x89\x7e\x00\x7e", 4)));
}

TEST_CASE(WebSocketServerFrameCarriesControlOpcodesAndPayloads) {
	using details::ParseWebSocketServerFrame;
	using details::WebSocketFrame;
	using details::WebSocketFrameStatus;
	auto frame = WebSocketFrame();
	CHECK(ParseWebSocketServerFrame(ServerFrame(0x89, "ping"), frame)
		  == WebSocketFrameStatus::Complete);
	CHECK_EQ(int(frame.opcode), 9);
	CHECK(frame.payload == QByteArray("ping"));
	CHECK(ParseWebSocketServerFrame(
			  ServerFrame(0x88, QByteArray("\x03\xe8", 2)), frame)
		  == WebSocketFrameStatus::Complete);
	CHECK_EQ(int(frame.opcode), 8);
	CHECK_EQ(frame.payload.size(), 2);
	CHECK(ParseWebSocketServerFrame(ServerFrame(0x02, "ab"), frame)
		  == WebSocketFrameStatus::Complete);
	CHECK(!frame.final);
}

TEST_CASE(WebSocketClientFrameMasksPayloadAndEncodesLengths) {
	const auto mask = bytes::vector{
		bytes::type(0x01),
		bytes::type(0x02),
		bytes::type(0x03),
		bytes::type(0x04),
	};
	const auto encode = [&](uchar opcode, const QByteArray &payload) {
		return details::EncodeWebSocketClientFrame(opcode, payload,
												   bytes::make_span(mask));
	};

	CHECK(encode(0x2, QByteArray("abc"))
		  == QByteArray("\x82\x83\x01\x02\x03\x04\x60\x60\x60", 9));
	CHECK(encode(0xA, QByteArray("ping"))
		  == QByteArray("\x8a\x84\x01\x02\x03\x04\x71\x6b\x6d\x63", 10));
	CHECK(encode(0x8, QByteArray())
		  == QByteArray("\x88\x80\x01\x02\x03\x04", 6));

	const auto medium = encode(0x2, QByteArray(300, '\0'));
	CHECK_EQ(medium.size(), 4 + 4 + 300);
	CHECK_EQ(int(uchar(medium[0])), 0x82);
	CHECK_EQ(int(uchar(medium[1])), 0x80 | 126);
	CHECK_EQ(int(uchar(medium[2])), 0x01);
	CHECK_EQ(int(uchar(medium[3])), 0x2c);
	CHECK_EQ(int(uchar(medium[8])), 0x01);
	CHECK_EQ(int(uchar(medium[9])), 0x02);

	const auto large = encode(0x2, QByteArray(70000, '\0'));
	CHECK_EQ(large.size(), 10 + 4 + 70000);
	CHECK_EQ(int(uchar(large[1])), 0x80 | 127);
	CHECK_EQ(int(uchar(large[7])), 0x01);
	CHECK_EQ(int(uchar(large[8])), 0x11);
	CHECK_EQ(int(uchar(large[9])), 0x70);
}

TEST_CASE(WebSocketSocketReassemblesFragmentedMessages) {
	auto socket = MakeWebSocketSocket();
	const auto frames = ServerFrame(0x02, "ab") + ServerFrame(0x00, "cd")
						+ ServerFrame(0x80, "ef");
	details::WebSocketSocketTestAccess::Receive(*socket, frames);
	auto buffer = bytes::vector(16);
	const auto count = socket->read(bytes::make_span(buffer));
	CHECK_EQ(int(count), 6);
	CHECK(QByteArray(reinterpret_cast<const char *>(buffer.data()), int(count))
		  == QByteArray("abcdef"));
}

TEST_CASE(WebSocketSocketFailsOnProtocolViolations) {
	CHECK(ServerFramesFailTheSocket(ServerFrame(0x80, "ab")));
	CHECK(ServerFramesFailTheSocket(ServerFrame(0x02, "ab")
									+ ServerFrame(0x82, "cd")));
	CHECK(ServerFramesFailTheSocket(ServerFrame(0x81, "text")));
	CHECK(ServerFramesFailTheSocket(ServerFrame(0x88, "x")));
	CHECK(ServerFramesFailTheSocket(ServerFrame(0x83, "ab")));
	CHECK(ServerFramesFailTheSocket(QByteArray("\x82\x83"
											   "abcdef",
											   8)));
}

TEST_CASE(WebSocketSocketDeliversErrorsAfterTheFailingCallReturns) {
	auto socket = std::make_unique<details::WebSocketSocket>(
		not_null<QThread *>(QThread::currentThread()),
		u"ws://transport.example.com/apiws"_q, QString(), QNetworkProxy(),
		false);
	auto errors = 0;
	auto lifetime = rpl::lifetime();
	socket->error()
		| rpl::on_next(
			[&] {
				++errors;
				socket.reset();
			},
			lifetime);
	socket->connectToHost(QString(), 443);
	CHECK_EQ(errors, 0);
	CHECK(socket != nullptr);
	RunEventLoopOnce();
	CHECK_EQ(errors, 1);
	CHECK(socket == nullptr);
}

TEST_CASE(WebSocketSocketDeliversDataAfterFrameParsingReturns) {
	auto socket = MakeWebSocketSocket();
	auto notifications = 0;
	auto lifetime = rpl::lifetime();
	socket->readyRead()
		| rpl::on_next(
			[&] {
				++notifications;
				socket.reset();
			},
			lifetime);
	const auto frame = ServerFrame(0x82, "abc");
	details::WebSocketSocketTestAccess::Receive(*socket, frame + frame);
	CHECK_EQ(notifications, 0);
	CHECK(socket != nullptr);
	RunEventLoopOnce();
	CHECK_EQ(notifications, 1);
	CHECK(socket == nullptr);
}

TEST_CASE(ServerAddressFamiliesInterleaveInPreferredOrder) {
	using details::InterleaveServerAddressFamilies;
	const auto preferred = QList<QHostAddress>{
		QHostAddress(u"2001:4860:4860::8888"_q),
		QHostAddress(u"2001:4860:4860::8844"_q),
	};
	const auto other = QList<QHostAddress>{
		QHostAddress(u"8.8.8.8"_q),
		QHostAddress(u"8.8.4.4"_q),
	};
	const auto result = InterleaveServerAddressFamilies(preferred, other, 3);
	CHECK_EQ(result.size(), 3);
	CHECK(result.at(0) == preferred.at(0));
	CHECK(result.at(1) == other.at(0));
	CHECK(result.at(2) == preferred.at(1));
}

// Address-only discovery stores the normalized selection and the origin that
// authenticated it alongside the operational binding. Losing either field
// on restart would turn a verified enrollment into an unclassified legacy
// pin, so the complete metadata must survive the same encrypted config blob.
TEST_CASE(DiscoveredCustomServerMetadataSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.serverSelection = "10.4.1.7:8443";
	server.discoveryPolicy = ServerDiscoveryPolicy::LocalDirect;
	server.discoveryOrigin = "local:10.4.1.7:8443";
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));

	const auto got = restored.customServer();
	CHECK_EQ(got.serverSelection, server.serverSelection);
	CHECK(got.discoveryPolicy == server.discoveryPolicy);
	CHECK_EQ(got.discoveryOrigin, server.discoveryOrigin);
}

TEST_CASE(CustomServerMatchesSelectionRequiresTheSamePinnedHostAndPort) {
	auto server = MakeCustomServer();
	CHECK(CustomServerMatchesSelection(u"10.4.1.7:8443"_q, server));
	CHECK(!CustomServerMatchesSelection(u"10.4.1.7:443"_q, server));
	CHECK(!CustomServerMatchesSelection(u"server.example.com:8443"_q, server));

	server.serverSelection = "server.example.com:8443";
	CHECK(CustomServerMatchesSelection(u"server.example.com:8443"_q, server));
	CHECK(!CustomServerMatchesSelection(u"10.4.1.7:8443"_q, server));

	server.key = std::make_shared<details::RSAPublicKey>();
	CHECK(!CustomServerMatchesSelection(u"server.example.com:8443"_q, server));
}

TEST_CASE(StoredPublicLocalDirectPinLoadsButNewOneIsRefused) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.serverSelection = "10.4.1.7:8443";
	server.discoveryPolicy = ServerDiscoveryPolicy::LocalDirect;
	server.discoveryOrigin = "local:10.4.1.7:8443";
	CHECK(options.setCustomServer(server));

	auto serialized = options.serialize();
	CHECK(serialized.contains("10.4.1.7"));
	serialized.replace("10.4.1.7", "8.8.8.88");

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(serialized));
	CHECK(restored.hasCustomServer());
	CHECK(restored.refusesProductionFallback());
	const auto got = restored.customServer();
	CHECK_EQ(got.ip, "8.8.8.88");
	CHECK_EQ(got.serverSelection, "8.8.8.88:8443");
	CHECK(got.discoveryPolicy == ServerDiscoveryPolicy::LocalDirect);
	CHECK_EQ(got.discoveryOrigin, "local:8.8.8.88:8443");
	CHECK(got.key != nullptr);
	if (got.key) {
		CHECK_EQ(qint64(got.key->fingerprint()),
			qint64(kProductionKeyFingerprint));
	}

	auto fresh = DcOptions(Environment::Production);
	server.ip = "8.8.8.88";
	server.serverSelection = "8.8.8.88:8443";
	server.discoveryOrigin = "local:8.8.8.88:8443";
	CHECK(!fresh.setCustomServer(server));
}

TEST_CASE(StoredSpecialUseLocalDirectPinsRemainLoadableButNewOnesAreRefused) {
	const auto cases = {
		std::pair{ "192.168.1.1", "169.254.1.1" },
		std::pair{ "192.168.1.10", "203.0.113.10" },
	};
	for (const auto &[sourceAddress, address] : cases) {
		auto source = DcOptions(Environment::Production);
		auto server = MakeCustomServer();
		server.ip = sourceAddress;
		server.serverSelection = std::string(sourceAddress) + ":8443";
		server.discoveryPolicy = ServerDiscoveryPolicy::LocalDirect;
		server.discoveryOrigin = std::string("local:") + sourceAddress + ":8443";
		CHECK(source.setCustomServer(server));

		auto serialized = source.serialize();
		const auto serializedSize = serialized.size();
		serialized.replace(sourceAddress, address);
		CHECK_EQ(serialized.size(), serializedSize);

		auto restored = DcOptions(Environment::Production);
		CHECK(restored.constructFromSerialized(serialized));
		CHECK(restored.hasCustomServer());
		CHECK(restored.refusesProductionFallback());
		const auto got = restored.customServer();
		CHECK_EQ(got.ip, address);
		CHECK_EQ(got.serverSelection, std::string(address) + ":8443");
		CHECK_EQ(
			got.discoveryOrigin,
			std::string("local:") + address + ":8443");
		CHECK(got.discoveryPolicy == ServerDiscoveryPolicy::LocalDirect);
		CHECK(got.key != nullptr);
		if (got.key) {
			CHECK_EQ(qint64(got.key->fingerprint()),
				qint64(kProductionKeyFingerprint));
		}

		auto fresh = DcOptions(Environment::Production);
		server.ip = address;
		server.serverSelection = std::string(address) + ":8443";
		server.discoveryOrigin = std::string("local:") + address + ":8443";
		CHECK(!fresh.setCustomServer(server));
	}
}

TEST_CASE(PublicHttpsDiscoveryEnrollsWithPublicResolvedAddress) {
	const auto selection = CheckServerSelection(u"server.example.com"_q);
	const auto key = MakeKey();
	const auto der = key->getSubjectPublicKeyInfo();
	const auto encoded = QString::fromLatin1(QByteArray(
		reinterpret_cast<const char *>(der.data()),
		int(der.size())).toBase64());
	for (const auto &endpoint : {
		u"8.8.8.88:8443"_q,
		u"mtproto.example.com:8443"_q,
	}) {
		const auto json
			= QJsonDocument(
				  QJsonObject{
					  {u"version"_q, 1},
					  {u"websocket"_q,
					   QJsonObject{{u"endpoint"_q,
									u"wss://transport.example.com/apiws"_q}}},
					  {u"mtproto"_q, QJsonObject{{u"endpoint"_q, endpoint},
												 {u"dc_id"_q, 2},
												 {u"rsa_spki"_q, encoded}}}})
				  .toJson(QJsonDocument::Compact);
		auto result = ParsePublicDiscoveryResponse(selection, json);
		CHECK(result.valid());
		CHECK_EQ(result.endpoint, endpoint);
		CHECK_EQ(result.webSocketEndpoint,
				 u"wss://transport.example.com/apiws"_q);
		CHECK(result.policy == ServerDiscoveryPolicy::PublicHttps);
		result.resolvedAddress = u"8.8.8.88"_q;
		const auto server = BuildCustomServerFromDiscovery(selection, result);
		CHECK(server.has_value());
		if (!server) {
			continue;
		}
		CHECK_EQ(server->ip, "8.8.8.88");
		CHECK_EQ(server->webSocketEndpoint,
				 "wss://transport.example.com/apiws");
		CHECK_EQ(server->serverSelection, "server.example.com");
		CHECK(server->discoveryPolicy == ServerDiscoveryPolicy::PublicHttps);
		CHECK_EQ(server->discoveryOrigin,
				 "https://server.example.com/.well-known/teagramd/client");

		auto options = DcOptions(Environment::Production);
		CHECK(options.setCustomServer(*server));

		auto restored = DcOptions(Environment::Production);
		CHECK(restored.constructFromSerialized(options.serialize()));
		const auto got = restored.customServer();
		CHECK_EQ(got.ip, "8.8.8.88");
		CHECK_EQ(got.port, 8443);
		CHECK_EQ(got.webSocketEndpoint, "wss://transport.example.com/apiws");
		CHECK(got.discoveryPolicy == ServerDiscoveryPolicy::PublicHttps);
		CHECK_EQ(got.discoveryOrigin, server->discoveryOrigin);
		CHECK(got.key != nullptr);
		if (got.key) {
			CHECK_EQ(qint64(got.key->fingerprint()),
				qint64(key->fingerprint()));
		}
	}
}

TEST_CASE(PublicHttpsLegacyDiscoveryOriginRestoresStoredEndpoint) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "8.8.8.88";
	server.port = 8443;
	server.serverSelection = "server.example.com";
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin
		= "https://server.example.com/.well-known/teagramd/client";
	CHECK(options.setCustomServer(server));

	auto serialized = options.serialize();
	const auto currentOrigin
		= QByteArray("https://server.example.com/.well-known/teagramd/client");
	const auto legacyOrigin
		= QByteArray("https://server.example.com/.well-known/telegramd/client");
	const auto originOffset = serialized.indexOf(currentOrigin);
	CHECK(originOffset >= int(sizeof(qint32)));
	if (originOffset < int(sizeof(qint32))) {
		return;
	}
	serialized.replace(originOffset, currentOrigin.size(), legacyOrigin);
	QDataStream stream(&serialized, QIODevice::ReadWrite);
	stream.setVersion(QDataStream::Qt_5_1);
	CHECK(stream.device()->seek(originOffset - qint64(sizeof(qint32))));
	stream << qint32(legacyOrigin.size());
	CHECK(stream.status() == QDataStream::Ok);

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(serialized));
	CHECK(restored.hasCustomServer());
	const auto got = restored.customServer();
	CHECK_EQ(got.ip, server.ip);
	CHECK_EQ(got.port, server.port);
	CHECK_EQ(got.serverSelection, server.serverSelection);
	CHECK_EQ(got.discoveryOrigin, legacyOrigin.toStdString());
}

TEST_CASE(PublicHttpsSameOriginDiscoveryRetainsHostname) {
	const auto selection = CheckServerSelection(
		u"telegram-server.tailaa4918.ts.net"_q);
	const auto key = MakeKey();
	const auto der = key->getSubjectPublicKeyInfo();
	const auto json = QJsonDocument(QJsonObject{
		{ u"version"_q, 1 },
		{ u"mtproto"_q, QJsonObject{
			{ u"endpoint"_q,
				u"telegram-server.tailaa4918.ts.net:2443"_q },
			{ u"dc_id"_q, 2 },
			{ u"rsa_spki"_q, QString::fromLatin1(QByteArray(
				reinterpret_cast<const char *>(der.data()),
				int(der.size())).toBase64()) }
		} }
	}).toJson(QJsonDocument::Compact);
	auto result = ParsePublicDiscoveryResponse(selection, json);
	CHECK(result.valid());
	result.resolvedAddress = u"100.124.236.66"_q;

	const auto server = BuildCustomServerFromDiscovery(selection, result);
	CHECK(server.has_value());
	if (!server) {
		return;
	}
	CHECK_EQ(server->hostname, "telegram-server.tailaa4918.ts.net");
	CHECK(server->ip.empty());
	CHECK_EQ(server->port, 2443);
	CHECK(!server->ipv6);

	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(*server));
	const auto variants = options.lookup(server->dcId, DcType::Regular, false);
	for (const auto address : {
		DcOptions::Variants::IPv4,
		DcOptions::Variants::IPv6,
	}) {
		const auto &tcp = variants.data[address][DcOptions::Variants::Tcp];
		CHECK_EQ(int(tcp.size()), 1);
		if (tcp.size() == 1) {
			CHECK_EQ(tcp.front().ip, server->hostname);
			CHECK_EQ(tcp.front().port, server->port);
		}
		CHECK(variants.data[address][DcOptions::Variants::Http].empty());
	}

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	const auto got = restored.customServer();
	CHECK_EQ(got.hostname, server->hostname);
	CHECK(got.ip.empty());
	CHECK_EQ(got.port, server->port);
}

TEST_CASE(HostnamePinRejectsInvalidCanonicalRestoreAndOlderVersion) {
	const auto selection = CheckServerSelection(u"server.example.com"_q);
	const auto key = MakeKey();
	const auto der = key->getSubjectPublicKeyInfo();
	auto result = ParsePublicDiscoveryResponse(
		selection,
		QJsonDocument(QJsonObject{
			{ u"version"_q, 1 },
			{ u"mtproto"_q, QJsonObject{
				{ u"endpoint"_q, u"server.example.com:2443"_q },
				{ u"dc_id"_q, 2 },
				{ u"rsa_spki"_q, QString::fromLatin1(QByteArray(
					reinterpret_cast<const char *>(der.data()),
					int(der.size())).toBase64()) }
			} }
		}).toJson(QJsonDocument::Compact));
	result.resolvedAddress = u"8.8.8.8"_q;
	const auto server = BuildCustomServerFromDiscovery(selection, result);
	CHECK(server.has_value());
	if (!server) {
		return;
	}

	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(*server));
	const auto serialized = options.serialize();
	const auto hostnameOffset = serialized.lastIndexOf("server.example.com");
	CHECK(hostnameOffset >= 0);
	if (hostnameOffset < 0) {
		return;
	}
	auto invalidCanonical = serialized;
	invalidCanonical.replace(
		hostnameOffset,
		QByteArray("server.example.com").size(),
		"Server.example.com");
	auto restored = DcOptions(Environment::Production);
	CHECK(!restored.constructFromSerialized(invalidCanonical));

	auto olderVersion = serialized;
	olderVersion[0] = char(0xFF);
	olderVersion[1] = char(0xFF);
	olderVersion[2] = char(0xFF);
	olderVersion[3] = char(0xFA);
	CHECK(!restored.constructFromSerialized(olderVersion));
}

TEST_CASE(PublicMagicDnsTailnetBindingSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "100.124.236.66";
	server.port = 2443;
	server.serverSelection = "telegram-server.tailaa4918.ts.net";
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://telegram-server.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.hasCustomServer());
	const auto got = restored.customServer();
	CHECK_EQ(got.ip, server.ip);
	CHECK_EQ(got.port, server.port);
	CHECK_EQ(got.serverSelection, server.serverSelection);
	CHECK(got.discoveryPolicy == server.discoveryPolicy);
	CHECK_EQ(got.discoveryOrigin, server.discoveryOrigin);
	CHECK_EQ(got.dcId, server.dcId);
	CHECK(got.key != nullptr);
	CHECK(got.key->valid());
}

TEST_CASE(HistoricalLiteralBindingsRestoreUnchanged) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "100.124.236.66";
	server.port = 2443;
	server.serverSelection = "100.124.236.66:2443";
	server.discoveryPolicy = ServerDiscoveryPolicy::LocalDirect;
	server.discoveryOrigin = "local:100.124.236.66:2443";
	CHECK(options.setCustomServer(server));

	const auto serialized = options.serialize();
	const auto historicalTail
		= int(sizeof(qint32) * 9 + server.serverSelection.size()
			  + server.discoveryOrigin.size());
	const auto customBlockEnd = serialized.size() - historicalTail;
	for (const auto &[version, tail] : {
			 std::pair{3, 0},
			 std::pair{4, int(sizeof(qint32))},
			 std::pair{5, int(sizeof(qint32) * 4)
							  + int(server.serverSelection.size())
							  + int(server.discoveryOrigin.size())},
			 std::pair{6, int(sizeof(qint32) * 5)
							  + int(server.serverSelection.size())
							  + int(server.discoveryOrigin.size())},
			 std::pair{7, int(sizeof(qint32) * 6)
							  + int(server.serverSelection.size())
							  + int(server.discoveryOrigin.size())},
		 }) {
		auto fixture = serialized.left(customBlockEnd + tail);
		QDataStream stream(&fixture, QIODevice::ReadWrite);
		stream.setVersion(QDataStream::Qt_5_1);
		stream << qint32(-version);

		auto restored = DcOptions(Environment::Production);
		CHECK(restored.constructFromSerialized(fixture));
		CHECK(restored.hasCustomServer());
		const auto got = restored.customServer();
		CHECK_EQ(got.dcId, server.dcId);
		CHECK_EQ(got.ip, server.ip);
		CHECK_EQ(got.port, server.port);
		CHECK(got.hostname.empty());
		CHECK(got.webSocketEndpoint.empty());
		CHECK(got.key != nullptr);
		if (got.key) {
			CHECK_EQ(qint64(got.key->fingerprint()), kProductionKeyFingerprint);
		}
	}
}

TEST_CASE(PinnedNon80EndpointRestoresAsDirectTcpOnly) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "100.124.236.66";
	server.port = 2443;
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));

	const auto direct = restored.lookup(server.dcId, DcType::Regular, false);
	const auto &directTcp = direct.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Tcp];
	CHECK(directTcp.size() == 1);
	if (directTcp.size() == 1) {
		CHECK_EQ(directTcp.front().ip, server.ip);
		CHECK_EQ(directTcp.front().port, 2443);
	}
	CHECK(direct.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Http].empty());

	const auto proxied = restored.lookup(server.dcId, DcType::Regular, true);
	const auto &proxiedTcp = proxied.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Tcp];
	CHECK(proxiedTcp.size() == 1);
	if (proxiedTcp.size() == 1) {
		CHECK_EQ(proxiedTcp.front().ip, server.ip);
		CHECK_EQ(proxiedTcp.front().port, 2443);
	}
	CHECK(proxied.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Http].empty());
}

TEST_CASE(PinnedEndpointUsesTcpThroughHttpProxy) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.ip = "100.124.236.66";
	server.port = 2443;
	CHECK(options.setCustomServer(server));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.hasCustomServer());
	const auto pin = restored.customServer();
	CHECK_EQ(pin.ip, server.ip);
	CHECK_EQ(pin.port, server.port);
	CHECK(pin.key != nullptr);
	if (pin.key) {
		CHECK(pin.key->valid());
		CHECK_EQ(qint64(pin.key->fingerprint()), kProductionKeyFingerprint);
	}

	const auto checkProtocol = ProxyCheckProtocol(
		ProxyData::Type::Http,
		restored.hasCustomServer());
	CHECK(checkProtocol == DcOptions::Variants::Tcp);
	CHECK(ProxyCheckProtocol(
		ProxyData::Type::Http,
		false) == DcOptions::Variants::Http);

	const auto proxied = restored.lookup(server.dcId, DcType::Regular, true);
	const auto &proxiedTcp = proxied.data[DcOptions::Variants::IPv4][checkProtocol];
	CHECK(proxiedTcp.size() == 1);
	if (proxiedTcp.size() == 1) {
		CHECK_EQ(proxiedTcp.front().ip, server.ip);
		CHECK_EQ(proxiedTcp.front().port, 2443);
	}
	CHECK(proxied.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Http].empty());
}

TEST_CASE(StartProxyCheckUsesVettedLiteralForAllTransportPaths) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "telegram-server.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://telegram-server.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;

	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	for (const auto proxyType : {
		ProxyData::Type::None,
		ProxyData::Type::Socks5,
		ProxyData::Type::Http,
	}) {
		UnitHostResolver resolver;
		resolver.add({
			.addresses = {
				QHostAddress(u"8.8.8.8"_q),
				QHostAddress(u"127.0.0.1"_q),
				QHostAddress(u"10.0.0.1"_q),
				QHostAddress(u"100.124.236.66"_q),
			},
		});
		ProxyData proxy;
		proxy.type = proxyType;
		proxy.host = u"127.0.0.1"_q;
		proxy.port = 1080;
		ProxyCheckObservation observation;
		bool done = false;
		bool failed = false;
		ProxyCheckConnection v4;
		ProxyCheckConnection v6;
		const details::UnitConnectionFactory factory = [&](
			not_null<Instance*>,
			DcOptions::Variants::Protocol protocol,
			QThread *thread,
			const bytes::vector &secret,
			const ProxyData &data) {
			CHECK(protocol == DcOptions::Variants::Tcp);
			return details::ConnectionPointer::New<ProxyCheckObserver>(
				thread,
				data,
				&observation);
		};
		details::UnitConnectionFactoryInstance = &factory;
		StartProxyCheck(
			not_null<Instance*>(fakeInstance),
			proxy,
			false,
			v4,
			v6,
			[&](details::AbstractConnection *, int) { done = true; },
			[&](details::AbstractConnection *) { failed = true; },
			resolver.resolver());

		CHECK(v4);
		CHECK(!v6);
		CHECK(done);
		CHECK(!failed);
		CHECK_EQ(
			observation.addressPassedToChild,
			u"100.124.236.66"_q);
		CHECK(observation.addressPassedToChild
			!= u"telegram-server.tailaa4918.ts.net"_q);
		CHECK_EQ(observation.port, 2443);
		CHECK(observation.proxyType == proxyType);
		v4.reset();
		details::UnitConnectionFactoryInstance = nullptr;
	}
	details::UnitProxyCheckOptions = nullptr;
}

TEST_CASE(StartProxyCheckRejectsFailedHostnameResolution) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "telegram-server.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://telegram-server.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;

	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	for (const auto &response : {
		UnitHostLookupResponse{
			.error = QHostInfo::HostNotFound,
		},
		UnitHostLookupResponse{
			.addresses = {
				QHostAddress(u"8.8.8.8"_q),
				QHostAddress(u"127.0.0.1"_q),
				QHostAddress(u"10.0.0.1"_q),
			},
		},
	}) {
		UnitHostResolver resolver;
		resolver.add(response);
		ProxyData proxy;
		proxy.type = ProxyData::Type::Socks5;
		proxy.host = u"127.0.0.1"_q;
		proxy.port = 1080;
		ProxyCheckObservation observation;
		int factoryCalls = 0;
		bool done = false;
		bool failed = false;
		ProxyCheckConnection v4;
		ProxyCheckConnection v6;
		const details::UnitConnectionFactory factory = [&](
			not_null<Instance*>,
			DcOptions::Variants::Protocol,
			QThread *thread,
			const bytes::vector &,
			const ProxyData &data) {
			++factoryCalls;
			return details::ConnectionPointer::New<ProxyCheckObserver>(
				thread,
				data,
				&observation);
		};
		details::UnitConnectionFactoryInstance = &factory;
		StartProxyCheck(
			not_null<Instance*>(fakeInstance),
			proxy,
			false,
			v4,
			v6,
			[&](details::AbstractConnection *, int) { done = true; },
			[&](details::AbstractConnection *) { failed = true; },
			resolver.resolver());

		CHECK(v4);
		CHECK(!v6);
		CHECK(!done);
		CHECK(failed);
		CHECK_EQ(factoryCalls, 0);
		CHECK(!observation.connected);
		v4.reset();
		details::UnitConnectionFactoryInstance = nullptr;
	}

	UnitHostResolver timeoutResolver;
	timeoutResolver.add({ .timeout = true });
	ProxyData proxy;
	proxy.type = ProxyData::Type::Http;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 8080;
	ProxyCheckObservation observation;
	int factoryCalls = 0;
	bool done = false;
	bool failed = false;
	ProxyCheckConnection v4;
	ProxyCheckConnection v6;
	const details::UnitConnectionFactory factory = [&](
		not_null<Instance*>,
		DcOptions::Variants::Protocol,
		QThread *thread,
		const bytes::vector &,
		const ProxyData &data) {
		++factoryCalls;
		return details::ConnectionPointer::New<ProxyCheckObserver>(
			thread,
			data,
			&observation);
	};
	details::UnitConnectionFactoryInstance = &factory;
	StartProxyCheck(
		not_null<Instance*>(fakeInstance),
		proxy,
		false,
		v4,
		v6,
		[&](details::AbstractConnection *, int) { done = true; },
		[&](details::AbstractConnection *) { failed = true; },
		timeoutResolver.resolver());
	CHECK(v4);
	CHECK(!done);
	CHECK(!failed);
	CHECK_EQ(factoryCalls, 0);
	v4->timedOut();
	CHECK(failed);
	CHECK_EQ(factoryCalls, 0);
	CHECK_EQ(timeoutResolver.aborts(), 1);
	v4.reset();
	details::UnitConnectionFactoryInstance = nullptr;
	details::UnitProxyCheckOptions = nullptr;
}

void VerifyDeferredProxyCheckCancellation(bool deleted) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "proxy-check-cancel.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://proxy-check-cancel.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;

	const auto fakeInstance = reinterpret_cast<Instance *>(quintptr(1));
	auto settings = Core::SettingsProxy();
	auto proxy = ProxyData();
	proxy.type = ProxyData::Type::Socks5;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 1080;
	auto web = ProxyData();
	web.type = ProxyData::Type::Web;
	web.host = u"web-proxy.example"_q;
	web.port = 443;
	web.password = u"00112233445566778899aabbccddeeff"_q;

	auto loop = QEventLoop();
	auto lookupContexts = std::vector<QPointer<QObject>>();
	auto completions = 0;
	auto info = QHostInfo();
	info.setAddresses({
		QHostAddress(u"8.8.8.8"_q),
		QHostAddress(u"2001:4860:4860::8888"_q),
	});
	const auto resolver = details::ServerHostnameResolver{
		.lookup =
			[&](const QString &, QObject *context, bool,
				Fn<void(const QHostInfo &)> callback) {
				lookupContexts.push_back(context);
				const auto owner = QPointer<QObject>(context);
				QTimer::singleShot(
					20, &loop,
					[&, owner, callback = std::move(callback), info]() mutable {
						++completions;
						if (owner) {
							callback(info);
						}
					});
				return qint64(1);
			},
		.abort = [](qint64) {},
	};
	ProxyCheckObservation observation;
	auto childConnections = 0;
	const details::UnitConnectionFactory factory
		= [&](not_null<Instance *>, DcOptions::Variants::Protocol,
			  QThread *thread, const bytes::vector &, const ProxyData &data) {
			  ++childConnections;
			  return details::ConnectionPointer::New<ProxyCheckObserver>(
				  thread, data, &observation);
		  };
	details::UnitConnectionFactoryInstance = &factory;
	auto v4 = ProxyCheckConnection();
	auto v6 = ProxyCheckConnection();
	StartProxyCheck(
		not_null<Instance *>(fakeInstance), proxy, true, v4, v6,
		[](details::AbstractConnection *, int) {},
		[](details::AbstractConnection *) {}, resolver);
	CHECK(HasProxyCheckers(v4, v6));
	CHECK(v4);
	CHECK(v6);
	CHECK_EQ(int(lookupContexts.size()), 2);
	for (const auto &context : lookupContexts) {
		CHECK(!context.isNull());
	}

	if (deleted) {
		settings.addToList(proxy);
		settings.setSelected(proxy);
		auto itemDeleted = false;
		auto status = 1;
		auto ping = 123;
		auto cancellationsBeforeSelectionChange = 0;
		for (const auto &context : lookupContexts) {
			QObject::connect(context.data(), &QObject::destroyed, [&] {
				if (settings.selected() == proxy) {
					++cancellationsBeforeSelectionChange;
				}
			});
		}
		const auto result = Main::details::deleteProxyFromSettings(
			itemDeleted, proxy, settings, v4, v6, status, 0, ping);
		CHECK(itemDeleted);
		CHECK(result.removed);
		CHECK(result.selectionCleared);
		CHECK(result.previousSelection == proxy);
		CHECK_EQ(cancellationsBeforeSelectionChange, 2);
		CHECK_EQ(status, 0);
		CHECK_EQ(ping, 0);
		CHECK(settings.list().empty());
		CHECK(!settings.selected());
		CHECK(!HasProxyCheckers(v4, v6));
	} else {
		auto finished = false;
		auto unavailable = 0;
		auto lifetime = rpl::lifetime();
		Main::details::watchProxyStatusCheck(
			settings, proxy, [&] { return &options; }, finished, v4, v6,
			[&] { ++unavailable; }, lifetime);
		settings.setSelected(web);
		settings.setSettings(ProxyData::Settings::Disabled);
		settings.connectionTypeChangesNotify();
		CHECK(!finished);
		CHECK_EQ(unavailable, 0);
		CHECK(HasProxyCheckers(v4, v6));

		settings.setSettings(ProxyData::Settings::Enabled);
		settings.connectionTypeChangesNotify();
		CHECK(finished);
		CHECK_EQ(unavailable, 1);
		CHECK(!HasProxyCheckers(v4, v6));
		settings.connectionTypeChangesNotify();
		CHECK_EQ(unavailable, 1);
	}
	for (const auto &context : lookupContexts) {
		CHECK(context.isNull());
	}

	QTimer::singleShot(40, &loop, &QEventLoop::quit);
	loop.exec();
	CHECK_EQ(completions, 2);
	CHECK_EQ(childConnections, 0);
	CHECK(!HasProxyCheckers(v4, v6));

	details::UnitConnectionFactoryInstance = nullptr;
	details::UnitProxyCheckOptions = nullptr;
}

TEST_CASE(RefusedWebSelectionCancelsStatusCheckBeforeDelayedDnsConnects) {
	VerifyDeferredProxyCheckCancellation(false);
}

TEST_CASE(DeletingSelectedProxyCancelsPendingCheckBeforeClearingSelection) {
	VerifyDeferredProxyCheckCancellation(true);
}

TEST_CASE(HostnameConnectionRetriesWithFreshResolution) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "telegram-server.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://telegram-server.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;

	UnitHostResolver resolver;
	resolver.add({
		.addresses = { QHostAddress(u"100.124.236.66"_q) },
	});
	resolver.add({
		.addresses = { QHostAddress(u"100.124.236.67"_q) },
	});
	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	ProxyData proxy;
	proxy.type = ProxyData::Type::Socks5;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 1080;
	QStringList dialled;
	for (auto i = 0; i != 2; ++i) {
		ProxyCheckObservation observation;
		bool done = false;
		bool failed = false;
		ProxyCheckConnection v4;
		ProxyCheckConnection v6;
		const details::UnitConnectionFactory factory = [&](
			not_null<Instance*>,
			DcOptions::Variants::Protocol,
			QThread *thread,
			const bytes::vector &,
			const ProxyData &data) {
			return details::ConnectionPointer::New<ProxyCheckObserver>(
				thread,
				data,
				&observation);
		};
		details::UnitConnectionFactoryInstance = &factory;
		StartProxyCheck(
			not_null<Instance*>(fakeInstance),
			proxy,
			false,
			v4,
			v6,
			[&](details::AbstractConnection *, int) { done = true; },
			[&](details::AbstractConnection *) { failed = true; },
			resolver.resolver());
		CHECK(done);
		CHECK(!failed);
		dialled.push_back(observation.addressPassedToChild);
		v4.reset();
		details::UnitConnectionFactoryInstance = nullptr;
	}
	CHECK_EQ(resolver.lookups(), 2);
	CHECK_EQ(dialled.value(0), u"100.124.236.66"_q);
	CHECK_EQ(dialled.value(1), u"100.124.236.67"_q);
	details::UnitProxyCheckOptions = nullptr;
}

TEST_CASE(DefaultHostnameResolverDoesNotReusePreviousAnswer) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "resolver-test.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://resolver-test.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;

	const auto answers = std::vector{
		QHostAddress(u"100.124.236.66"_q),
		QHostAddress(u"100.124.236.67"_q),
	};
	UnitHostResolver resolver;
	for (const auto &answer : answers) {
		resolver.add({ .addresses = { answer } });
	}
	SetDefaultHostnameResolver(resolver);

	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	ProxyData proxy;
	proxy.type = ProxyData::Type::Socks5;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 1080;
	QStringList dialled;
	for (const auto &expected : answers) {
		ProxyCheckObservation observation;
		bool done = false;
		bool failed = false;
		ProxyCheckConnection v4;
		ProxyCheckConnection v6;
		const details::UnitConnectionFactory factory = [&](
			not_null<Instance*>,
			DcOptions::Variants::Protocol,
			QThread *thread,
			const bytes::vector &,
			const ProxyData &data) {
			return details::ConnectionPointer::New<ProxyCheckObserver>(
				thread,
				data,
				&observation);
		};
		details::UnitConnectionFactoryInstance = &factory;
		QEventLoop loop;
		StartProxyCheck(
			not_null<Instance*>(fakeInstance),
			proxy,
			false,
			v4,
			v6,
			[&](details::AbstractConnection *, int) {
				done = true;
				loop.quit();
			},
			[&](details::AbstractConnection *) {
				failed = true;
				loop.quit();
			});
		if (!done && !failed) {
			QTimer::singleShot(2000, &loop, &QEventLoop::quit);
			loop.exec();
		}
		CHECK(done);
		CHECK(!failed);
		if (done) {
			dialled.push_back(observation.addressPassedToChild);
		}
		CHECK_EQ(observation.addressPassedToChild, expected.toString());
		v4.reset();
		details::UnitConnectionFactoryInstance = nullptr;
	}
	CHECK_EQ(resolver.lookups(), int(answers.size()));
	CHECK_EQ(dialled.value(0), answers[0].toString());
	CHECK_EQ(dialled.value(1), answers[1].toString());
	details::SetServerHostnameResolverTestLookup({});
	details::UnitProxyCheckOptions = nullptr;
}

#ifdef Q_OS_UNIX
TEST_CASE(DefaultHostnameResolverUsesSystemResolver) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "system-resolver-fixture.test";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://system-resolver-fixture.test/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;
	details::SetServerHostnameResolverTestLookup({});

	const auto answers = std::vector{
		QHostAddress(u"8.8.8.8"_q),
		QHostAddress(u"8.8.4.4"_q),
	};
	const auto proxyTypes = std::vector{
		ProxyData::Type::Socks5,
		ProxyData::Type::Http,
	};
	const uint32_t systemAnswers[] = {
		0x08080808,
		0x08080404,
		0x08080808,
		0x08080404,
	};
	UnitSystemResolverSetAnswers(systemAnswers, std::size(systemAnswers));

	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	ProxyData proxy;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 1080;
	QStringList dialled;
	for (const auto proxyType : proxyTypes) {
		proxy.type = proxyType;
		for (const auto &expected : answers) {
			ProxyCheckObservation observation;
			bool done = false;
			bool failed = false;
			ProxyCheckConnection v4;
			ProxyCheckConnection v6;
			const details::UnitConnectionFactory factory = [&](
				not_null<Instance*>,
				DcOptions::Variants::Protocol protocol,
				QThread *thread,
				const bytes::vector &,
				const ProxyData &data) {
				CHECK(protocol == DcOptions::Variants::Tcp);
				return details::ConnectionPointer::New<ProxyCheckObserver>(
					thread,
					data,
					&observation);
			};
			details::UnitConnectionFactoryInstance = &factory;
			QEventLoop loop;
			StartProxyCheck(
				not_null<Instance*>(fakeInstance),
				proxy,
				false,
				v4,
				v6,
				[&](details::AbstractConnection *, int) {
					done = true;
					loop.quit();
				},
				[&](details::AbstractConnection *) {
					failed = true;
					loop.quit();
				});
			if (!done && !failed) {
				QTimer::singleShot(2000, &loop, &QEventLoop::quit);
				loop.exec();
			}
			CHECK(done);
			CHECK(!failed);
			CHECK_EQ(observation.addressPassedToChild, expected.toString());
			CHECK(observation.addressPassedToChild
				!= u"system-resolver-fixture.test"_q);
			CHECK(observation.proxyType == proxyType);
			dialled.push_back(observation.addressPassedToChild);
			v4.reset();
			details::UnitConnectionFactoryInstance = nullptr;
		}
	}
	const auto expectedLookups = int(answers.size() * proxyTypes.size());
	CHECK_EQ(UnitSystemResolverLookups(), expectedLookups);
	CHECK_EQ(dialled.value(0), answers[0].toString());
	CHECK_EQ(dialled.value(1), answers[1].toString());
	CHECK_EQ(dialled.value(2), answers[0].toString());
	CHECK_EQ(dialled.value(3), answers[1].toString());
	UnitSystemResolverSetAnswers(nullptr, 0);
	details::UnitProxyCheckOptions = nullptr;
}

TEST_CASE(SystemResolverFixtureForwardsLocalhost) {
	const auto resolved = QHostInfo::fromName(u"localhost"_q);
	const auto addresses = resolved.addresses();
	CHECK(resolved.error() == QHostInfo::NoError);
	CHECK(std::any_of(
		addresses.cbegin(),
		addresses.cend(),
		[](const QHostAddress &address) { return address.isLoopback(); }));
}
#endif // Q_OS_UNIX

void RunDefaultResolverOwnerRemovalCase(
		bool proxyCheck,
		OwnerRemovalDnsResponse responseKind) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.hostname = "owner-removal-test.tailaa4918.ts.net";
	server.ip.clear();
	server.port = 2443;
	server.serverSelection = server.hostname;
	server.discoveryPolicy = ServerDiscoveryPolicy::PublicHttps;
	server.discoveryOrigin = "https://owner-removal-test.tailaa4918.ts.net/"
							 ".well-known/teagramd/client";
	CHECK(options.setCustomServer(server));
	details::UnitProxyCheckOptions = &options;
	UnitHostResolver resolver;
	switch (responseKind) {
	case OwnerRemovalDnsResponse::NoErrorNoData:
		resolver.add({});
		break;
	case OwnerRemovalDnsResponse::NxDomain:
		resolver.add({ .error = QHostInfo::HostNotFound });
		break;
	case OwnerRemovalDnsResponse::RejectedAddress:
		resolver.add({
			.addresses = { QHostAddress(u"8.8.8.8"_q) },
		});
		break;
	}
	SetDefaultHostnameResolver(resolver);

	const auto fakeInstance = reinterpret_cast<Instance*>(quintptr(1));
	ProxyData proxy;
	proxy.type = ProxyData::Type::Socks5;
	proxy.host = u"127.0.0.1"_q;
	proxy.port = 1080;
	QEventLoop loop;
	bool failed = false;
	if (proxyCheck) {
		ProxyCheckConnection v4;
		ProxyCheckConnection v6;
		StartProxyCheck(
			not_null<Instance*>(fakeInstance),
			proxy,
			false,
			v4,
			v6,
			[&](details::AbstractConnection *, int) {
				loop.quit();
			},
			[&](details::AbstractConnection *) {
				const auto owner = QPointer<details::AbstractConnection>(
					v4.get());
				CHECK(!owner.isNull());
				failed = true;
				ResetProxyCheckers(v4, v6);
				CHECK(owner.isNull());
				loop.quit();
			});
		QTimer::singleShot(2000, &loop, &QEventLoop::quit);
		loop.exec();
		CHECK(!v4);
		CHECK(!v6);
	} else {
		auto connection = details::CreateServerConnection(
			not_null<Instance*>(fakeInstance),
			DcOptions::Variants::Tcp,
			QThread::currentThread(),
			{},
			proxy,
			QString::fromStdString(server.hostname),
			false);
		QObject::connect(
			connection.get(),
			&details::AbstractConnection::error,
			[&](int) {
				const auto owner = QPointer<details::AbstractConnection>(
					connection.get());
				CHECK(!owner.isNull());
				failed = true;
				connection.reset();
				CHECK(owner.isNull());
				loop.quit();
			});
		connection->connectToServer(
			{},
			server.port,
			{},
			server.dcId,
			false);
		QTimer::singleShot(2000, &loop, &QEventLoop::quit);
		loop.exec();
		CHECK(!connection);
	}
	CHECK(failed);
	CHECK_EQ(resolver.lookups(), 1);

	details::SetServerHostnameResolverTestLookup({});
	details::UnitProxyCheckOptions = nullptr;
}

TEST_CASE(DefaultResolverSurvivesProxyCheckOwnerRemoval) {
	for (const auto responseKind : {
		OwnerRemovalDnsResponse::NoErrorNoData,
		OwnerRemovalDnsResponse::NxDomain,
		OwnerRemovalDnsResponse::RejectedAddress,
	}) {
		RunDefaultResolverOwnerRemovalCase(true, responseKind);
	}
}

TEST_CASE(DefaultResolverSurvivesSessionTestConnectionOwnerRemoval) {
	for (const auto responseKind : {
		OwnerRemovalDnsResponse::NoErrorNoData,
		OwnerRemovalDnsResponse::NxDomain,
		OwnerRemovalDnsResponse::RejectedAddress,
	}) {
		RunDefaultResolverOwnerRemovalCase(false, responseKind);
	}
}

TEST_CASE(UnboundBuiltinDcRetainsHttpTransportCandidate) {
	const auto options = DcOptions(Environment::Production);
	const auto variants = options.lookup(2, DcType::Regular, false);
	CHECK(!variants.data[DcOptions::Variants::IPv4]
		[DcOptions::Variants::Http].empty());
}

// An unpinned config must round-trip as unpinned rather than picking up
// a half-written pin, and must keep its production fallback.
TEST_CASE(UnpinnedConfigSurvivesSerialization) {
	auto options = DcOptions(Environment::Production);

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));

	CHECK(!restored.hasCustomServer());
	CHECK(!restored.refusesProductionFallback());
}

// An account that has not selected a server must retain an editable intro
// flow, but it must not retain Telegram's endpoint table or RSA keys while it
// waits there. The state also has to survive a config write and reload.
TEST_CASE(UnenrolledConfigHasNoProductionEndpointsOrKeys) {
	auto options = DcOptions(Environment::Production);
	options.constructUnenrolled();

	CHECK(options.unenrolled());
	CHECK(!options.blocked());
	CHECK(!options.hasCustomServer());
	CHECK(options.refusesProductionFallback());
	CHECK(options.configEnumDcIds().empty());
	CHECK(options.lookup(2, DcType::Regular, false).data[0][0].empty());
	CHECK(!options.getDcRSAKey(
		2,
		QVector<MTPlong>(1, MTP_long(kProductionKeyFingerprint))).valid());

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.unenrolled());
	CHECK(restored.configEnumDcIds().empty());
	CHECK(!restored.getDcRSAKey(
		2,
		QVector<MTPlong>(1, MTP_long(kProductionKeyFingerprint))).valid());

	CHECK(restored.setCustomServer(MakeCustomServer()));
	CHECK(!restored.unenrolled());
	CHECK(restored.hasCustomServer());
}

TEST_CASE(PermanentAuthKeyGateComesOnlyFromPersistedPin) {
	auto options = DcOptions(Environment::Production);
	CHECK(!options.usesPermanentAuthKey(2));

	const auto server = MakeCustomServer();
	CHECK(options.setCustomServer(server));
	CHECK(options.usesPermanentAuthKey(server.dcId));
	CHECK(!options.usesPermanentAuthKey(server.dcId + 1));
	CHECK(options.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kConfigDcShift)));
	CHECK(options.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kBaseDownloadDcShift)));
	CHECK(options.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kBaseUploadDcShift)));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.usesPermanentAuthKey(server.dcId));
	CHECK(!restored.usesPermanentAuthKey(server.dcId + 1));
	CHECK(restored.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kConfigDcShift)));
	CHECK(restored.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kBaseDownloadDcShift)));
	CHECK(restored.usesPermanentAuthKey(
		ShiftDcId(server.dcId, kBaseUploadDcShift)));

	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	CHECK(!blocked.usesPermanentAuthKey(server.dcId));
}

TEST_CASE(ServerSuppliedOptionsCannotEnablePermanentAuthKey) {
	auto options = DcOptions(Environment::Production);
	options.constructAddOne(
		2,
		DcOptions::Flag::f_static,
		"10.4.1.7",
		8443,
		{});

	CHECK(!options.hasCustomServer());
	CHECK(!options.usesPermanentAuthKey(2));
	CHECK(!options.usesPermanentAuthKey(
		ShiftDcId(2, kConfigDcShift)));
	CHECK(!options.usesPermanentAuthKey(
		ShiftDcId(2, kBaseDownloadDcShift)));
}

// A pin is all-or-nothing: a server with no key leaves an account that
// looks pinned but is not, so it has to be refused outright.
TEST_CASE(CustomServerWithoutAKeyIsRefused) {
	auto options = DcOptions(Environment::Production);
	auto server = MakeCustomServer();
	server.key = nullptr;

	CHECK(!options.setCustomServer(server));
	CHECK(!options.hasCustomServer());
}

// A blocked account could not read its pinned settings back. It must be
// unable to reach any server at all rather than quietly fall back to
// Telegram's production DCs, so stored options must not reopen it.
TEST_CASE(BlockedConfigRefusesStoredOptions) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));
	const auto serialized = options.serialize();

	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	CHECK(blocked.blocked());

	CHECK(!blocked.constructFromSerialized(serialized));
	CHECK(blocked.blocked());
	CHECK(!blocked.hasCustomServer());
	CHECK(blocked.refusesProductionFallback());
}

TEST_CASE(SessionFeatureSupportUsesTheOwningConfig) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(custom.hasCustomServer());
	CHECK(blocked.blocked());
	CHECK(!blocked.hasCustomServer());
	CHECK(!stock.blocked());
	CHECK(!stock.hasCustomServer());

	using Capability = bool (*)(const DcOptions &);
	const auto capabilities = std::array<Capability, 15>{
		Main::details::callsSupported,
		Main::details::botAppsSupported,
		Main::details::paidFeaturesSupported,
		Main::details::storiesSupported,
		Main::details::exportSupported,
		Main::details::passportSupported,
		Main::details::aiComposeSupported,
		Main::details::serverTranslationSupported,
		Main::details::sharedFoldersSupported,
		Main::details::accountBioEditSupported,
		Main::details::accountUsernameEditSupported,
		Main::details::noForwardsSupported,
		Main::details::chatThemeEditingSupported,
		Main::details::scheduledMessagesSupported,
		Main::details::cloudResourcesSupported,
	};
	for (const auto capability : capabilities) {
		CHECK(!capability(custom));
		CHECK(!capability(blocked));
		CHECK(capability(stock));
	}

	for (const auto capability : capabilities) {
		CHECK(!capability(custom));
		CHECK(capability(stock));
	}
	for (const auto capability : capabilities) {
		CHECK(capability(stock));
		CHECK(!capability(custom));
	}
}

TEST_CASE(TelegramdCloudResourceUseSitesAreRefused) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	using Capability = bool (*)(const DcOptions &);
	const auto capabilities = std::array<Capability, 5>{
		Main::details::dictionaryManifestAccessSupported,
		Main::details::cloudEmojiSetsListedSupported,
		Main::details::advancedManageDictionariesMenuItemSupported,
		Main::details::composerManageDictionariesMenuItemSupported,
		[](const DcOptions &options) {
			return Main::details::dictionaryManagerSaveAllowed(options, true);
		},
	};
	for (const auto capability : capabilities) {
		CHECK(!capability(custom));
		CHECK(!capability(blocked));
		CHECK(capability(stock));
	}
	CHECK(!Main::details::dictionaryManagerSaveAllowed(stock, false));
}

TEST_CASE(TelegramdCloudResourceGrantsRequireStockSession) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(!Main::details::cloudResourceGrant(custom));
	CHECK(!Main::details::cloudResourceGrant(blocked));
	CHECK(Main::details::cloudResourceGrant(stock).has_value());
}

TEST_CASE(AiComposeButtonRequiresSupportedSessionWithPopulatedTones) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();

	CHECK(!Ui::AiComposeButtonAllowed(Main::details::aiComposeSupported(custom),
									  false, true));
	CHECK(!Ui::AiComposeButtonAllowed(
		Main::details::aiComposeSupported(blocked), false, true));
	CHECK(Ui::AiComposeButtonAllowed(Main::details::aiComposeSupported(stock),
									 false, true));
	CHECK(!Ui::AiComposeButtonAllowed(Main::details::aiComposeSupported(stock),
									  true, true));
	CHECK(!Ui::AiComposeButtonAllowed(Main::details::aiComposeSupported(stock),
									  false, false));
}

TEST_CASE(TelegramdPinnedSessionsRefuseCallLinksAndStarts) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	const auto pinnedAllowsCallLink = Main::details::callLinkAllowed(pinned);
	const auto stockAllowsCallLink = Main::details::callLinkAllowed(stock);
	const auto pinnedSupportsCalls = Main::details::callsSupported(pinned);
	const auto stockSupportsCalls = Main::details::callsSupported(stock);
	CHECK(!pinnedAllowsCallLink);
	CHECK(stockAllowsCallLink);
	CHECK(!pinnedSupportsCalls);
	CHECK(stockSupportsCalls);

	auto unavailableShown = false;
	CHECK(!Calls::details::AllowCallStart(pinnedSupportsCalls,
										  [&] { unavailableShown = true; }));
	CHECK(unavailableShown);

	auto stockUnavailableShown = false;
	CHECK(Calls::details::AllowCallStart(
		stockSupportsCalls, [&] { stockUnavailableShown = true; }));
	CHECK(!stockUnavailableShown);
}

TEST_CASE(TelegramdSessionsCannotUseWebProxy) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(!Main::details::webProxySupported(pinned));
	CHECK(Main::details::webProxySupported(stock));

	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	CHECK(!Main::details::proxySupported(web, &pinned));
	CHECK(Main::details::proxySupported(web, &stock));
	CHECK(!Main::details::proxySupported(web, nullptr));
	CHECK(Main::details::proxySupported(socks, nullptr));
}

TEST_CASE(TelegramdSessionsKeepRefusedWebProxyRestoreDeletedAndDisabled) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto deletedItems = std::vector<MTP::ProxyData>{web};
	auto settingsList = std::vector<MTP::ProxyData>();
	auto enabled = false;
	const auto restored
		= Main::details::restoreProxyIfSupported(web, &pinned, [&] {
			  settingsList.push_back(web);
			  deletedItems.clear();
			  enabled = true;
		  });
	CHECK(!restored);
	CHECK(settingsList.empty());
	CHECK(deletedItems.size() == 1);
	CHECK(deletedItems.front() == web);
	CHECK(!enabled);
}

TEST_CASE(TelegramdSessionsOfferNoUndoForRefusedWebProxyRemoval) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	CHECK(!Main::details::proxyRemovalRestorable(web, &pinned));
	CHECK(!Main::details::proxyRemovalRestorable(web, nullptr));
	CHECK(Main::details::proxyRemovalRestorable(web, &stock));
	CHECK(Main::details::proxyRemovalRestorable(socks, &pinned));
}

TEST_CASE(TelegramdSessionsOfferNoUndoForRefusedWebProxySelection) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	// Undo must not re-select a WEB proxy this session refuses.
	CHECK(!Main::details::proxySelectionRestorable(web, &pinned));
	CHECK(!Main::details::proxySelectionRestorable(web, nullptr));
	CHECK(Main::details::proxySelectionRestorable(web, &stock));
	CHECK(Main::details::proxySelectionRestorable(socks, &pinned));
	CHECK(Main::details::proxySelectionRestorable(MTP::ProxyData(), &pinned));
}

TEST_CASE(TelegramdSessionsDropUndoForRefusedWebProxySelection) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto restored = false;
	const auto undo = [&] { restored = true; };

	CHECK(!Main::details::proxySelectionUndo(web, &pinned, Fn<void()>(undo)));
	CHECK(!Main::details::proxySelectionUndo(web, nullptr, Fn<void()>(undo)));
	auto offered
		= Main::details::proxySelectionUndo(web, &stock, Fn<void()>(undo));
	CHECK(offered);
	CHECK(!restored);
	offered();
	CHECK(restored);
}

TEST_CASE(TelegramdSessionsRefuseOnlyWebProxyOnPinnedServer) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	// Only a WEB proxy on a pinned server is refused, never a direct route.
	CHECK(Main::details::webProxyRefused(web, pinned));
	CHECK(!Main::details::webProxyRefused(web, stock));
	CHECK(!Main::details::webProxyRefused(socks, pinned));
	CHECK(!Main::details::webProxyRefused(MTP::ProxyData(), pinned));
}

TEST_CASE(TelegramdSessionsDoNotProbeProxyAlternativesForRefusedWebSelection) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;

	auto attempts = 0;
	CHECK(!Main::details::startProxyConnectionCheckIfAllowed(
		socks, web, pinned, [&] { ++attempts; }));
	CHECK_EQ(attempts, 0);
	CHECK(Main::details::startProxyConnectionCheckIfAllowed(
		socks, web, stock, [&] { ++attempts; }));
	CHECK_EQ(attempts, 1);
}

TEST_CASE(TelegramdSessionsDoNotCheckStatusThroughAlternativeProxy) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;

	auto attempts = 0;
	CHECK(!Main::details::startProxyConnectionCheckIfAllowed(
		socks, web, pinned, [&] { ++attempts; }));
	CHECK_EQ(attempts, 0);
}

TEST_CASE(ProxySelectionChangesRefreshAndCancelTheRightChecks) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	web.setWebAddress(u"proxy.example"_q);
	web.port = 443;
	web.password = u"00112233445566778899aabbccddeeff"_q;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	socks.host = u"socks.example"_q;
	socks.port = 1080;
	auto http = MTP::ProxyData();
	http.type = MTP::ProxyData::Type::Http;
	http.host = u"http.example"_q;
	http.port = 8080;

	using Item = Main::details::ProxyCheckItem;
	using State = Item::State;
	auto removed = socks;
	removed.port = 1081;
	for (const auto disable : {true, false}) {
		auto settings = Core::SettingsProxy();
		settings.setSelected(socks);
		settings.setSettings(ProxyData::Settings::Enabled);
		auto lastActive = Main::details::activeProxy(settings);
		auto rows = std::vector<Item>();
		rows.push_back({0, web});
		rows.push_back({1, socks});
		rows.push_back({2, http});
		rows.push_back({3, removed, true});
		auto refreshed = std::vector<int>();
		auto shown = std::array<State, 4>();
		const auto selectionChanged = [&] {
			Main::details::refreshProxyChecksOnSelectionChange(
				settings, pinned, lastActive, rows,
				[&](Item &row) {
					refreshed.push_back(row.id);
					row.state = State::Checking;
				},
				[&](const Item &row) { shown[row.id] = row.state; });
		};
		settings.setSelected(web);
		selectionChanged();
		CHECK(refreshed.empty());
		for (const auto state : shown) {
			CHECK(state == State::NotTested);
		}

		if (disable) {
			settings.setSettings(ProxyData::Settings::Disabled);
		} else {
			settings.setSelected(socks);
		}
		selectionChanged();
		CHECK((refreshed == std::vector<int>{1, 2}));
		CHECK(shown[0] == State::NotTested);
		CHECK(shown[1] == State::Checking);
		CHECK(shown[2] == State::Checking);
		CHECK(shown[3] == State::NotTested);

		refreshed.clear();
		selectionChanged();
		CHECK(refreshed.empty());

		settings.setSettings(ProxyData::Settings::Enabled);
		settings.setSelected(http);
		selectionChanged();
		if (disable) {
			CHECK((refreshed == std::vector<int>{2}));
		} else {
			CHECK((refreshed == std::vector<int>{1, 2}));
		}
	}
	CHECK(Main::details::proxyChecksToRefresh(web, socks, stock)
		  == Main::details::ProxyCheckRefresh::PreviousAndCurrent);
	CHECK(Main::details::proxyChecksToRefresh(socks, http, pinned)
		  == Main::details::ProxyCheckRefresh::PreviousAndCurrent);
	CHECK(Main::details::proxyChecksToRefresh(socks, socks, pinned)
		  == Main::details::ProxyCheckRefresh::None);
}

TEST_CASE(RestoringUnselectedProxyPublishesItsCheckInBothWindows) {
	using Item = Main::details::ProxyCheckItem;
	using State = Item::State;
	struct Window {
		std::vector<Item> rows;
		int checks = 0;
		int updates = 0;
		bool deleted = true;
		State shown = State::NotTested;
	};
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto socks = ProxyData();
	socks.type = ProxyData::Type::Socks5;
	socks.host = u"socks.example"_q;
	socks.port = 1080;
	auto other = socks;
	other.port = 1081;
	auto web = ProxyData();
	web.type = ProxyData::Type::Web;
	web.setWebAddress(u"proxy.example"_q);
	web.port = 443;
	web.password = u"00112233445566778899aabbccddeeff"_q;
	CHECK(web.valid());

	for (const auto refused : {false, true}) {
		const auto active = refused ? web : socks;
		auto settings = Core::SettingsProxy();
		settings.setList({other, active});
		settings.setSelected(active);
		settings.setSettings(ProxyData::Settings::Enabled);
		auto windows = std::array<Window, 2>();
		auto lifetime = rpl::lifetime();
		auto restoring = false;
		for (auto &window : windows) {
			window.rows.push_back({1, other});
			window.rows.push_back({2, active});
			settings.listChanges()
				| rpl::on_next(
					[&] {
						if (restoring) {
							CHECK(window.rows.front().deleted);
						}
						Main::details::synchronizeProxyRows(
							settings, pinned, window.rows,
							[&](Item &row) {
								++window.checks;
								row.state = State::Checking;
							},
							[&](const Item &row) {
								CHECK_EQ(row.id, 1);
								++window.updates;
								window.deleted = row.deleted;
								window.shown = row.state;
							});
					},
					lifetime);
		}
		auto &rows = windows.front().rows;
		auto &row = rows.front();
		const auto result = Main::details::deleteProxyFromSettings(
			row.deleted, row.data, settings, row.checker, row.checkerv6,
			row.state, State::NotTested, row.ping);
		CHECK(result.removed);
		CHECK(!result.selectionCleared);
		for (auto &window : windows) {
			CHECK(window.rows.front().deleted);
			window.updates = 0;
		}

		restoring = true;
		CHECK(Main::details::restoreProxyToList(settings, rows.begin(),
												rows.end())
			  == Main::details::ProxyRestoreResult::Inserted);

		CHECK(settings.selected() == active);
		CHECK_EQ(settings.indexInList(other), 0);
		for (const auto &window : windows) {
			CHECK_EQ(window.checks, refused ? 0 : 1);
			CHECK_EQ(window.updates, 1);
			CHECK(!window.deleted);
			CHECK(window.shown
				  == (refused ? State::NotTested : State::Checking));
		}
	}
}

TEST_CASE(RestoringAlreadyListedProxyClearsDeletedFlag) {
	using Item = Main::details::ProxyCheckItem;
	auto proxy = ProxyData();
	proxy.type = ProxyData::Type::Socks5;
	proxy.host = u"socks.example"_q;
	proxy.port = 1080;
	auto settings = Core::SettingsProxy();
	settings.addToList(proxy);
	auto changes = 0;
	auto lifetime = rpl::lifetime();
	settings.listChanges() | rpl::on_next([&] { ++changes; }, lifetime);
	auto rows = std::vector<Item>();
	rows.push_back({1, proxy});
	rows.front().deleted = true;

	CHECK(Main::details::restoreProxyToList(settings, rows.begin(), rows.end())
		  == Main::details::ProxyRestoreResult::AlreadyListed);

	CHECK(!rows.front().deleted);
	CHECK_EQ(int(settings.list().size()), 1);
	CHECK_EQ(changes, 0);
}

TEST_CASE(ProxySelectionChangeRefreshesBothSavedAndNewRows) {
	struct Row final {
		MTP::ProxyData proxy;
		int refreshes = 0;
	};
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	web.setWebAddress(u"proxy.example"_q);
	web.port = 443;
	web.password = u"00112233445566778899aabbccddeeff"_q;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	socks.host = u"socks.example"_q;
	socks.port = 1080;
	auto rows = std::vector<Row>{
		{.proxy = web},
		{.proxy = socks},
	};

	Main::details::updateProxySelectionRows(
		web, socks, rows,
		[](const Row &row) -> const MTP::ProxyData & { return row.proxy; },
		[](Row &row) { ++row.refreshes; });

	CHECK_EQ(rows[0].refreshes, 1);
	CHECK_EQ(rows[1].refreshes, 1);
}

TEST_CASE(WebProxyTransportStopsWhenLastEligibleSessionCloses) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	auto selected = MTP::ProxyData();
	selected.type = MTP::ProxyData::Type::Web;
	selected.setWebAddress(u"proxy.example"_q);
	selected.port = 443;
	selected.password = u"00112233445566778899aabbccddeeff"_q;
	const auto saved = selected;
	auto sessions = std::vector<const DcOptions *>{&stock, &pinned};
	CHECK(Main::details::webProxyTransportShouldBeActive(selected, true,
														 sessions));
	sessions.erase(begin(sessions));
	CHECK(!Main::details::webProxyTransportShouldBeActive(selected, true,
														  sessions));
	CHECK(selected == saved);
}

TEST_CASE(DeletedProxyCanOnlyBeEditedWhenItCanBeRestored) {
	CHECK(Main::details::proxyRowCanEdit(false, false));
	CHECK(Main::details::proxyRowCanEdit(true, true));
	CHECK(!Main::details::proxyRowCanEdit(true, false));
}

TEST_CASE(TelegramdSessionsStopProxyRotationOnRefusedWebSelection) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	CHECK(!Main::details::proxyRotationAllowed(web, pinned));
	CHECK(Main::details::proxyRotationAllowed(web, stock));
	CHECK(Main::details::proxyRotationAllowed(socks, pinned));
}

TEST_CASE(TelegramdSessionsNeverObserveRotationOnRefusedWebSelection) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	auto socks = MTP::ProxyData();
	socks.type = MTP::ProxyData::Type::Socks5;
	// One pinned production session refuses the WEB selection: no probe starts.
	CHECK(!Main::details::proxyRotationObservable(true, web, {&pinned}));
	CHECK(
		!Main::details::proxyRotationObservable(true, web, {&stock, &pinned}));
	CHECK(Main::details::proxyRotationObservable(true, web, {&stock}));
	CHECK(Main::details::proxyRotationObservable(true, socks, {&pinned}));
	CHECK(!Main::details::proxyRotationObservable(false, socks, {&stock}));
}

TEST_CASE(TelegramdSessionsRefuseWebProxyUndoAfterSessionSwitch) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;
	// Removed on a stock session, so Undo is offered.
	CHECK(Main::details::proxyRemovalRestorable(web, &stock));
	// Undo clicked after switching to a pinned session: refused, not restored.
	auto restored = false;
	const auto restore = [&] { restored = true; };
	CHECK(!Main::details::restoreProxyIfSupported(web, &pinned, restore));
	CHECK(!restored);
}

TEST_CASE(TelegramdSessionsReportRefusedWebProxyUndo) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto web = MTP::ProxyData();
	web.type = MTP::ProxyData::Type::Web;

	auto restored = false;
	auto feedback = std::vector<QString>();
	const auto restore = [&] { restored = true; };
	const auto report = [&](const QString &text) { feedback.push_back(text); };

	CHECK(!Main::details::undoProxyRemoval(web, &pinned, restore, report));
	CHECK(!restored);
	CHECK(feedback.size() == 1);
	CHECK(feedback.front() == u"Proxy can't be restored on this account."_q);

	feedback.clear();
	CHECK(Main::details::undoProxyRemoval(web, &stock, restore, report));
	CHECK(restored);
	CHECK(feedback.empty());
}

TEST_CASE(TelegramdSessionsCannotManageWelcomeMessages) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(!Main::details::welcomeMessagesSupported(pinned));
	CHECK(Main::details::welcomeMessagesSupported(stock));
}

TEST_CASE(TelegramdSessionsCannotUploadVideoProfilePhotos) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(!Main::details::profileVideoUploadSupported(pinned));
	CHECK(!Main::details::profileVideoUploadSupported(blocked));
	CHECK(Main::details::profileVideoUploadSupported(stock));
}

TEST_CASE(ConferenceCallLinkRequestsRequireCallSupport) {
	auto pinned = DcOptions(Environment::Production);
	CHECK(pinned.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	const auto checkRequest
		= [](const DcOptions &options, bool expectedRequest) {
			  auto requests = 0;
			  auto unavailableShown = false;
			  const auto ran = Calls::details::RunCallStartIfAllowed(
				  Main::details::callLinkAllowed(options),
				  [&] { unavailableShown = true; }, [&] { ++requests; });
			  CHECK_EQ(ran, expectedRequest);
			  CHECK_EQ(requests, expectedRequest ? 1 : 0);
			  CHECK_EQ(unavailableShown, !expectedRequest);
		  };
	checkRequest(pinned, false);
	checkRequest(blocked, false);
	checkRequest(stock, true);
}

TEST_CASE(AccountUsernameCacheRefreshRequiresEditableSession) {
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();

	const auto refreshCount = [](const DcOptions &options) {
		auto requests = 0;
		Main::details::refreshAccountUsernameCacheIfSupported(
			options, [&] { ++requests; });
		return requests;
	};
	CHECK_EQ(refreshCount(stock), 1);
	CHECK_EQ(refreshCount(custom), 0);
	CHECK_EQ(refreshCount(blocked), 0);
}

TEST_CASE(AutomaticChatTranslationRequiresServerSupport) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	const auto enabled = [](const DcOptions &options) {
		return Main::details::automaticChatTranslationEnabled(
			Main::details::serverTranslationSupported(options), true, true,
			true);
	};
	CHECK(!enabled(custom));
	CHECK(!enabled(blocked));
	CHECK(enabled(stock));
	CHECK(!Main::details::automaticChatTranslationEnabled(
		Main::details::serverTranslationSupported(stock), false, true, true));
}

TEST_CASE(ChannelAutoTranslationRequiresServerSupport) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();

	CHECK(!Main::details::canEditChannelAutoTranslation(
		Main::details::serverTranslationSupported(custom), true));
	CHECK(!Main::details::canEditChannelAutoTranslation(
		Main::details::serverTranslationSupported(blocked), true));
	CHECK(Main::details::canEditChannelAutoTranslation(
		Main::details::serverTranslationSupported(stock), true));
	CHECK(!Main::details::canEditChannelAutoTranslation(
		Main::details::serverTranslationSupported(stock), false));

	CHECK(!Main::details::shouldSaveChannelAutoTranslation(
		Main::details::serverTranslationSupported(custom), true));
	CHECK(!Main::details::shouldSaveChannelAutoTranslation(
		Main::details::serverTranslationSupported(blocked), true));
	CHECK(Main::details::shouldSaveChannelAutoTranslation(
		Main::details::serverTranslationSupported(stock), true));
	CHECK(!Main::details::shouldSaveChannelAutoTranslation(
		Main::details::serverTranslationSupported(stock), false));
}

TEST_CASE(TranslationProviderSelectionRespectsSessionAndAvailability) {
	using Choice = Ui::details::TranslateProviderChoice;
	const auto flags = std::array{false, true};
	for (const auto serverSupported : flags) {
		for (const auto hasUrlTemplate : flags) {
			for (const auto secureUrlTemplate : flags) {
				for (const auto platformAvailable : flags) {
					for (const auto usePlatformTranslation : flags) {
						const auto actual
							= Ui::details::ChooseTranslateProvider(
								serverSupported, hasUrlTemplate,
								secureUrlTemplate, platformAvailable,
								usePlatformTranslation);
						auto expected = Choice::Unavailable;
						if (serverSupported) {
							if (hasUrlTemplate) {
								expected = Choice::Url;
							} else if (platformAvailable
									   && usePlatformTranslation) {
								expected = Choice::Platform;
							} else {
								expected = Choice::MTProto;
							}
						} else if (hasUrlTemplate && secureUrlTemplate) {
							expected = Choice::Url;
						} else if (platformAvailable) {
							expected = Choice::Platform;
						}
						CHECK(actual == expected);
						if (!serverSupported) {
							CHECK(actual != Choice::MTProto);
						}
					}
				}
			}
		}
	}
}

TEST_CASE(TranslationProviderUrlTemplatesRequireHttpsAndAHost) {
	CHECK(Ui::details::HasTranslateUrlTemplate(
		u"https://translate.example/?q=%q"_q));
	CHECK(Ui::details::IsSecureTranslateUrlTemplate(
		u"https://translate.example/?q=%q"_q));
	CHECK(!Ui::details::IsSecureTranslateUrlTemplate(
		u"http://translate.example/?q=%q"_q));
	CHECK(!Ui::details::IsSecureTranslateUrlTemplate(
		u"https:///translate?q=%q"_q));
	CHECK(!Ui::details::IsSecureTranslateUrlTemplate(
		u"https://translate.example/%q/%zz"_q));
	CHECK(!Ui::details::HasTranslateUrlTemplate(
		u"https://translate.example/?q=%s"_q));
}

TEST_CASE(TranslationProviderSelectionDoesNotShareStockPreference) {
	using Choice = Ui::details::TranslateProviderChoice;
	const auto select = [](bool serverSupported, bool usePlatformTranslation) {
		return Ui::details::ChooseTranslateProvider(
			serverSupported, false, false, true, usePlatformTranslation);
	};
	{
		const auto customBeforeStock = select(false, false);
		const auto stockAfterPreferenceChange = select(true, true);
		const auto customAfterStock = select(false, true);
		CHECK(customBeforeStock == Choice::Platform);
		CHECK(stockAfterPreferenceChange == Choice::Platform);
		CHECK(customAfterStock == customBeforeStock);
	}
	{
		const auto stockBeforeCustom = select(true, false);
		const auto customAfterStock = select(false, true);
		const auto stockAfterCustom = select(true, true);
		CHECK(stockBeforeCustom == Choice::MTProto);
		CHECK(customAfterStock == Choice::Platform);
		CHECK(stockAfterCustom == Choice::Platform);
	}
}

TEST_CASE(TranslationProviderSelectionUsesOwningDcOptions) {
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	const auto choose = [](const DcOptions &options) {
		return Ui::details::ChooseTranslateProvider(
			Main::details::serverTranslationSupported(options), false, false,
			false, true);
	};
	CHECK(choose(custom) == Ui::details::TranslateProviderChoice::Unavailable);
	CHECK(choose(blocked) == Ui::details::TranslateProviderChoice::Unavailable);
	CHECK(choose(stock) == Ui::details::TranslateProviderChoice::MTProto);
}

struct BioTargetTestMtp {
	const DcOptions &options;

	[[nodiscard]] const DcOptions &dcOptions() const { return options; }
};

struct BioTargetTestSession {
	quint64 userId = 0;
	BioTargetTestMtp mtpInstance;

	[[nodiscard]] const BioTargetTestMtp &mtp() const { return mtpInstance; }
};

struct BioTargetTestUser {
	const BioTargetTestSession &owner;

	[[nodiscard]] const BioTargetTestSession &session() const { return owner; }
};

TEST_CASE(StockAndCustomBioTargetsFollowTheirOwningSessions) {
	auto stock = DcOptions(Environment::Production);
	stock.constructFromBuiltIn();
	auto custom = DcOptions(Environment::Production);
	CHECK(custom.setCustomServer(MakeCustomServer()));

	const auto stockSession = BioTargetTestSession{42, {stock}};
	const auto customSession = BioTargetTestSession{42, {custom}};
	const auto stockUser = BioTargetTestUser{stockSession};
	const auto customUser = BioTargetTestUser{customSession};
	CHECK_EQ(stockSession.userId, customSession.userId);

	CHECK(Main::details::accountBioEditorTargetSupported(stockUser));
	CHECK(Main::details::accountBioSearchTargetSupported(stockSession));
	CHECK(!Main::details::accountBioEditorTargetSupported(customUser));
	CHECK(!Main::details::accountBioSearchTargetSupported(customSession));
}

TEST_CASE(BlockedAccountWithoutCustomPinHasNoBioTargets) {
	auto blocked = DcOptions(Environment::Production);
	blocked.constructBlocked();

	CHECK(blocked.blocked());
	CHECK(!blocked.hasCustomServer());

	const auto session = BioTargetTestSession{42, {blocked}};
	const auto user = BioTargetTestUser{session};
	CHECK(!Main::details::accountBioEditorTargetSupported(user));
	CHECK(!Main::details::accountBioSearchTargetSupported(session));
}

TEST_CASE(AccountBioTargetsStayOwnedAcrossSwitchOrdersWithEqualIds) {
	auto stockOptions = DcOptions(Environment::Production);
	stockOptions.constructFromBuiltIn();
	auto customOptions = DcOptions(Environment::Production);
	CHECK(customOptions.setCustomServer(MakeCustomServer()));
	const auto stock = BioTargetTestSession{42, {stockOptions}};
	const auto custom = BioTargetTestSession{42, {customOptions}};
	const auto stockUser = BioTargetTestUser{stock};
	const auto customUser = BioTargetTestUser{custom};
	CHECK_EQ(stock.userId, custom.userId);

	const auto checkTargets = [](const BioTargetTestSession &searchOwner,
								 const BioTargetTestUser &editorOwner,
								 bool editorExpected, bool searchExpected) {
		CHECK_EQ(Main::details::accountBioEditorTargetSupported(editorOwner),
				 editorExpected);
		CHECK_EQ(Main::details::accountBioSearchTargetSupported(searchOwner),
				 searchExpected);
	};
	const auto checkSwitchOrder =
		[&](const BioTargetTestSession &first,
			const BioTargetTestUser &firstUser, bool firstSupported,
			const BioTargetTestSession &second,
			const BioTargetTestUser &secondUser, bool secondSupported) {
			checkTargets(first, firstUser, firstSupported, firstSupported);
			checkTargets(second, secondUser, secondSupported, secondSupported);
			checkTargets(first, firstUser, firstSupported, firstSupported);
		};

	checkSwitchOrder(stock, stockUser, true, custom, customUser, false);
	checkSwitchOrder(custom, customUser, false, stock, stockUser, true);
	checkTargets(stock, customUser, false, true);
	checkTargets(custom, stockUser, true, false);
}

TEST_CASE(AccountUsernameEditorsFollowTheirOwningSessionAcrossSwitchOrders) {
	auto stockOptions = DcOptions(Environment::Production);
	stockOptions.constructFromBuiltIn();
	auto customOptions = DcOptions(Environment::Production);
	CHECK(customOptions.setCustomServer(MakeCustomServer()));
	auto blockedOptions = DcOptions(Environment::Production);
	blockedOptions.constructBlocked();

	const auto stock = BioTargetTestSession{42, {stockOptions}};
	const auto custom = BioTargetTestSession{42, {customOptions}};
	const auto blocked = BioTargetTestSession{42, {blockedOptions}};
	const auto stockUser = BioTargetTestUser{stock};
	const auto customUser = BioTargetTestUser{custom};
	const auto blockedUser = BioTargetTestUser{blocked};
	CHECK_EQ(stock.userId, custom.userId);

	const auto supported = [](const BioTargetTestUser &user) {
		return Main::details::accountUsernameEditSupported(
			user.session().mtp().dcOptions());
	};
	const auto checkSwitchOrder
		= [&](const BioTargetTestUser &first, bool firstExpected,
			  const BioTargetTestUser &second, bool secondExpected) {
			  CHECK_EQ(supported(first), firstExpected);
			  CHECK_EQ(supported(second), secondExpected);
			  CHECK_EQ(supported(first), firstExpected);
		  };

	checkSwitchOrder(stockUser, true, customUser, false);
	checkSwitchOrder(customUser, false, stockUser, true);
	CHECK(!supported(blockedUser));
	CHECK(!supported(customUser));
}

TEST_CASE(ChatActionsFollowTheirOwningSessionAcrossSwitchOrdersAndWindows) {
	auto stockOptions = DcOptions(Environment::Production);
	stockOptions.constructFromBuiltIn();
	auto customOptions = DcOptions(Environment::Production);
	CHECK(customOptions.setCustomServer(MakeCustomServer()));
	const auto stock = BioTargetTestSession{42, {stockOptions}};
	const auto custom = BioTargetTestSession{42, {customOptions}};
	const auto stockPeer = BioTargetTestUser{stock};
	const auto customPeer = BioTargetTestUser{custom};
	CHECK_EQ(stock.userId, custom.userId);

	using Features = std::array<bool, 3>;
	constexpr auto kStockFeatures = Features{true, true, true};
	constexpr auto kCustomFeatures = Features{false, false, false};
	const auto featuresFor = [](const BioTargetTestUser &peer) {
		const auto owner = &peer;
		return Features{
			Main::details::noForwardsSupportedForPeer(owner),
			Main::details::chatThemeEditingSupportedForPeer(owner),
			Main::details::scheduledMessagesSupportedForPeer(owner),
		};
	};
	const auto checkSwitchOrder
		= [&](const BioTargetTestUser &first, Features firstExpected,
			  const BioTargetTestUser &second, Features secondExpected) {
			  CHECK(featuresFor(first) == firstExpected);
			  CHECK(featuresFor(second) == secondExpected);
			  CHECK(featuresFor(first) == firstExpected);
			  CHECK(Main::details::scheduledSendAllowedForPeer(&first, false));
			  CHECK_EQ(Main::details::scheduledSendAllowedForPeer(&first, true),
					   firstExpected[2]);
		  };
	checkSwitchOrder(stockPeer, kStockFeatures, customPeer, kCustomFeatures);
	checkSwitchOrder(customPeer, kCustomFeatures, stockPeer, kStockFeatures);

	struct WindowPeer {
		const BioTargetTestUser *peer = nullptr;
	};
	const auto primaryWindow = WindowPeer{&stockPeer};
	const auto separateWindow = WindowPeer{&customPeer};
	CHECK(featuresFor(*primaryWindow.peer) == kStockFeatures);
	CHECK(featuresFor(*separateWindow.peer) == kCustomFeatures);
}

// A pin is immutable for the life of the account. Peer and message ids
// are small server-scoped integers, so reading one server's cached ids
// against another sends a forward for "user 12345" to an unrelated
// person. A different pin must be refused and the original kept.
TEST_CASE(PinnedCustomServerRefusesADifferentPin) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));

	auto different = MakeCustomServer();
	different.ip = "10.4.1.8";
	CHECK(!options.setCustomServer(different));

	const auto got = options.customServer();
	CHECK_EQ(got.ip, original.ip);
	CHECK_EQ(got.port, original.port);
	CHECK(options.refusesProductionFallback());
}

// The key is what authenticates the server to the client, so the same
// endpoint with a different key is still a different server.
TEST_CASE(PinnedCustomServerRefusesADifferentKey) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));

	auto n = MakeKey()->getN();
	n.back() = bytes::type(
		gsl::to_integer<unsigned char>(n.back()) ^ 0x01);
	auto forged = std::make_shared<details::RSAPublicKey>(
		n,
		MakeKey()->getE());
	CHECK(forged->valid());

	auto different = MakeCustomServer();
	different.key = forged;
	CHECK(!options.setCustomServer(different));

	const auto got = options.customServer();
	CHECK(got.key != nullptr);
	if (got.key) {
		CHECK_EQ(qint64(got.key->fingerprint()), kProductionKeyFingerprint);
	}
}

// Before authorization, a pin is replaceable even when an auth key was
// already created for the first handshake.
TEST_CASE(PinReplaceableForNeverAuthorizedAccountAfterKeyExists) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));

	auto n = MakeKey()->getN();
	n.back() = bytes::type(
		gsl::to_integer<unsigned char>(n.back()) ^ 0x01);
	auto corrected = MakeCustomServer();
	corrected.key = std::make_shared<details::RSAPublicKey>(
		n,
		MakeKey()->getE());
	CHECK(corrected.key->valid());

	CHECK(options.setCustomServer(corrected));

	const auto got = options.customServer();
	CHECK(got.key != nullptr);
	if (got.key) {
		CHECK_EQ(
			qint64(got.key->fingerprint()),
			qint64(corrected.key->fingerprint()));
	}
}

// The first config response can report a different DC after the
// handshake. Before authorization, correcting that pin is still allowed.
TEST_CASE(PinReplaceableForNeverAuthorizedAccountAfterDcIdMismatch) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));

	auto corrected = MakeCustomServer();
	corrected.dcId = 3;
	corrected.ip = "10.4.1.8";

	CHECK(options.setCustomServer(corrected));

	const auto got = options.customServer();
	CHECK_EQ(got.dcId, corrected.dcId);
}

TEST_CASE(AuthorizedAccountStillRefusesADifferentPin) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));

	auto different = MakeCustomServer();
	different.ip = "10.4.1.8";
	different.dcId = 3;
	CHECK(!options.setCustomServer(different));
}

// Authorization is independent of the mutable auth-key store. It remains
// present after a config round trip, which models relaunch and key churn.
TEST_CASE(AuthorizationMarkerSurvivesKeyRemoval) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));

	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(options.serialize()));
	CHECK(restored.isAuthorized(original.dcId));

	auto different = MakeCustomServer();
	different.ip = "10.4.1.8";
	different.dcId = 3;
	CHECK(!restored.setCustomServer(different));
}

TEST_CASE(FullAccountResetClearsAuthorizationMarker) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	CHECK(options.clearAuthorized());
	CHECK(!options.isAuthorized(original.dcId));

	auto replacement = MakeCustomServer();
	replacement.ip = "10.4.1.8";
	CHECK(options.setCustomServer(replacement));
}

// Startup and config rewrites re-apply the stored pin through the same
// setter, so the identical pin must stay allowed.
TEST_CASE(ReapplyingTheIdenticalPinSucceeds) {
	auto options = DcOptions(Environment::Production);
	CHECK(options.setCustomServer(MakeCustomServer()));

	CHECK(options.setCustomServer(MakeCustomServer()));
	CHECK(options.hasCustomServer());
	CHECK(options.refusesProductionFallback());

	const auto serialized = options.serialize();
	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(serialized));
	CHECK(restored.isCustomServerPinned(MakeCustomServer().dcId));
}

// The first connection is the first operation that can identify the user
// to the newly pinned server. The exact endpoint and key therefore have to
// be serialized before that connection is allowed to start.
TEST_CASE(EnrollmentPinIsPersistedBeforeTheFirstConnection) {
	auto options = DcOptions(Environment::Production);
	const auto server = MakeCustomServer();
	auto serialized = QByteArray();
	auto connected = false;

	CHECK(CommitServerEnrollment(
		[&] { return options.setCustomServer(server); },
		[&] {
			serialized = options.serialize();
			return true;
		},
		[&] {
			connected = true;
			CHECK(!serialized.isEmpty());
		}));

	CHECK(connected);
	auto restored = DcOptions(Environment::Production);
	CHECK(restored.constructFromSerialized(serialized));
	const auto got = restored.customServer();
	CHECK_EQ(got.dcId, server.dcId);
	CHECK_EQ(got.ip, server.ip);
	CHECK_EQ(got.port, server.port);
	CHECK(got.key != nullptr);
	if (got.key) {
		CHECK_EQ(qint64(got.key->fingerprint()),
			qint64(server.key->fingerprint()));
	}
}

// The check and the apply must be one atomic step under the write lock.
// With the comparison in a separate read-lock scope, two concurrent
// callers can each observe an unpinned account, both proceed, and the
// later write replaces the first pin. Two distinct servers hammered at
// one DcOptions must therefore never both get accepted.
TEST_CASE(ConcurrentSetCustomServerAcceptsOnlyOneDistinctPin) {
	auto other = MakeCustomServer();
	other.ip = "10.4.1.9";

	constexpr auto kPasses = 100;
	constexpr auto kThreads = 8;

	// A single gated pass hits the losing interleaving of the broken
	// read-check-then-write pattern only a few percent of the time, so
	// one pass pins nothing. The whole scenario repeats from a fresh
	// DcOptions every pass and the invariant is asserted on each: a
	// reintroduction has to survive a hundred fresh chances.
	for (auto pass = 0; pass != kPasses; ++pass) {
		auto options = DcOptions(Environment::Production);
		CHECK(options.markAuthorized(2));

		std::atomic<int> acceptedOriginal = 0;
		std::atomic<int> acceptedOther = 0;

		// Every thread waits at the gate until all of them are ready,
		// so the calls really overlap instead of serialising by
		// accident.
		std::atomic<int> ready = 0;
		std::atomic<bool> go = false;

		auto threads = std::vector<std::thread>();
		threads.reserve(kThreads);
		for (auto i = 0; i != kThreads; ++i) {
			const auto attemptOriginal = (i % 2) == 0;
			// attemptOriginal is a loop-body local: it must be captured
			// by value, the thread runs long after the iteration is
			// over.
			threads.emplace_back([&, attemptOriginal] {
				++ready;
				while (!go.load(std::memory_order_acquire)) {
					std::this_thread::yield();
				}
				const auto ok = options.setCustomServer(
					attemptOriginal ? MakeCustomServer() : other);
				(attemptOriginal ? acceptedOriginal : acceptedOther)
					+= (ok ? 1 : 0);
			});
		}
		while (ready.load() != kThreads) {
			std::this_thread::yield();
		}
		go.store(true, std::memory_order_release);
		for (auto &thread : threads) {
			thread.join();
		}

		CHECK((acceptedOriginal == 0) || (acceptedOther == 0));
		CHECK((acceptedOriginal + acceptedOther) > 0);
		const auto got = options.customServer();
		if (acceptedOriginal > 0) {
			CHECK_EQ(got.ip, MakeCustomServer().ip);
		} else {
			CHECK_EQ(got.ip, other.ip);
		}
	}
}

// A refused overwrite returns before any state is touched, so it must
// not lift or weaken the production-fallback block.
TEST_CASE(RefusedOverwriteLeavesFallbackBlockInForce) {
	auto options = DcOptions(Environment::Production);
	const auto original = MakeCustomServer();
	CHECK(options.setCustomServer(original));
	CHECK(options.markAuthorized(original.dcId));
	CHECK(options.refusesProductionFallback());

	auto different = MakeCustomServer();
	different.ip = "10.4.1.8";
	CHECK(!options.setCustomServer(different));
	CHECK(options.refusesProductionFallback());
	CHECK(options.isCustomServerPinned(different.dcId));

	// The no-key refusal keeps the same property.
	auto keyless = MakeCustomServer();
	keyless.key = nullptr;
	CHECK(!options.setCustomServer(keyless));
	CHECK(options.refusesProductionFallback());
}

TEST_CASE(LinkedServerCopyStartsWithoutAuthorizedDcs) {
	const auto server = MakeCustomServer();
	auto source = DcOptions(Environment::Production);
	CHECK(source.setCustomServer(server));
	CHECK(source.markAuthorized(server.dcId));
	CHECK(source.isAuthorized(server.dcId));

	auto linked = DcOptions(Environment::Production);
	linked.constructUnenrolled();
	CHECK(linked.setCustomServerFromExistingAccount(server));
	CHECK(linked.hasCustomServer());
	CHECK(MTP::SameCustomServerPin(linked.customServer(), server));
	for (auto dcId = DcId(1); dcId <= 5; ++dcId) {
		CHECK(!linked.isAuthorized(dcId));
	}
	CHECK(!linked.isAuthorized(server.dcId));
	CHECK(source.isAuthorized(server.dcId));
}
