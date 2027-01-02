/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/bytes.h"
#include "core/fragment_link_v1.h"
#include "core/local_url_conversion.h"
#include "core/start_url_queue.h"
#include "intro/intro_server_discovery.h"
#include "logs.h"
#include "main/main_account.h"
#include "main/main_domain_policy.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_discovery.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QList>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

constexpr char kServerTestKey[]
	= "-----BEGIN RSA PUBLIC KEY-----\n"
	  "MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n"
	  "5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n"
	  "62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n"
	  "+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n"
	  "t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n"
	  "5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n"
	  "-----END RSA PUBLIC KEY-----";

[[nodiscard]] MTP::CustomServer MakeLinkedServerPin() {
	auto result = MTP::CustomServer();
	result.key = std::make_shared<MTP::details::RSAPublicKey>(
		bytes::make_span(kServerTestKey, sizeof(kServerTestKey) - 1));
	result.serverSelection = "server.example.com:8443";
	return result;
}

using Core::FragmentLinkV1::CanOpenOnDefaultServer;
using Core::FragmentLinkV1::ConfirmationGate;
using Core::FragmentLinkV1::ConfirmationPrompt;
using Core::FragmentLinkV1::Decode;
using Core::FragmentLinkV1::DecodeUrl;
using Core::FragmentLinkV1::DispatchUrl;
using Core::FragmentLinkV1::Encode;
using Core::FragmentLinkV1::IsV1UrlCandidate;
using Core::FragmentLinkV1::Link;
using Core::FragmentLinkV1::LinkForPath;
using Core::FragmentLinkV1::RequiresCrossServerConsent;
using Core::FragmentLinkV1::Type;
using Core::FragmentLinkV1::UrlDispatchHandlers;
using Core::FragmentLinkV1::UrlStatus;

static_assert(!std::is_invocable_v<
			  decltype(&Main::PendingLinkedServer::ForLink), QString, Link>);
static_assert(
	!std::is_invocable_v<decltype(&Main::PendingLinkedServer::ForInviteSecret),
						 QString, QString, bool, QString>);
static_assert(!std::is_aggregate_v<UrlDispatchHandlers>);
static_assert(!std::is_default_constructible_v<UrlDispatchHandlers>);
static_assert(std::is_constructible_v<
			  UrlDispatchHandlers, UrlDispatchHandlers::ShowConfirmation,
			  UrlDispatchHandlers::OpenLink, UrlDispatchHandlers::OpenLink,
			  UrlDispatchHandlers::OpenLink>);
static_assert(!std::is_constructible_v<
			  UrlDispatchHandlers, UrlDispatchHandlers::ShowConfirmation,
			  UrlDispatchHandlers::OpenLink, UrlDispatchHandlers::OpenLink>);
static_assert(!std::is_copy_constructible_v<ConfirmationGate>);
static_assert(!std::is_copy_assignable_v<ConfirmationGate>);

[[nodiscard]] Link ExpectedLink(const QJsonObject &input) {
	auto result = Link();
	result.type = static_cast<Type>(input.value(u"type"_q).toInt());
	result.host = input.value(u"host"_q).toString();
	result.username = input.value(u"username"_q).toString();
	result.channelId = input.value(u"channel_id"_q).toString().toULongLong();
	result.messageId = input.value(u"message_id"_q).toString().toULongLong();
	result.hash = QByteArray::fromHex(
		input.value(u"join_hash_hex"_q).toString().toLatin1());
	result.secret = QByteArray::fromHex(
		input.value(u"secret_hex"_q).toString().toLatin1());
	result.shortName = input.value(u"short_name"_q).toString();
	return result;
}

[[nodiscard]] QJsonObject ReadVectors() {
	const auto path
		= QDir(QString::fromUtf8(TDESKTOP_TEST_SOURCE_DIR))
			  .filePath(
				  u"Telegram/SourceFiles/tests/data/fragment-link-v1-vectors.json"_q);
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace

TEST_CASE(FragmentLinkV1MatchesTheSharedVectorFile) {
	const auto vectors = ReadVectors();
	const auto valid = vectors.value(u"valid"_q).toArray();
	const auto invalid = vectors.value(u"invalid"_q).toArray();
	CHECK(!valid.isEmpty());
	CHECK(!invalid.isEmpty());
	for (const auto &entry : valid) {
		const auto object = entry.toObject();
		const auto code = object.value(u"code"_q).toString();
		const auto decoded = Decode(code);
		CHECK(decoded.has_value());
		if (decoded) {
			CHECK(*decoded
				  == ExpectedLink(object.value(u"input"_q).toObject()));
			const auto encoded = Encode(*decoded);
			CHECK(encoded.has_value());
			if (encoded) {
				CHECK_EQ(*encoded, code);
			}
		}
	}
	for (const auto &entry : invalid) {
		CHECK(!Decode(entry.toObject().value(u"code"_q).toString()));
	}
}

TEST_CASE(FragmentLinkV1RejectsHostedLinksForOpening) {
	const auto valid = ReadVectors().value(u"valid"_q).toArray();
	auto sawDefault = false;
	auto sawHosted = false;
	for (const auto &entry : valid) {
		const auto decoded
			= Decode(entry.toObject().value(u"code"_q).toString());
		if (!decoded) {
			continue;
		} else if (decoded->host.isEmpty()) {
			sawDefault = true;
			CHECK(CanOpenOnDefaultServer(*decoded));
		} else {
			sawHosted = true;
			CHECK(!CanOpenOnDefaultServer(*decoded));
		}
	}
	CHECK(sawDefault);
	CHECK(sawHosted);
	CHECK(CanOpenOnDefaultServer(Link{.type = Type::Profile,
									  .host = u"server.teagram.io:443"_q,
									  .username = u"alice"_q}));
	CHECK(!CanOpenOnDefaultServer(Link{.type = Type::Profile,
									   .host = u"server.teagram.io:8443"_q,
									   .username = u"alice"_q}));
}

TEST_CASE(DefaultServerConfirmedLinkIsNotKeptWithoutWindow) {
	const auto link
		= Link{.type = Type::Profile, .host = {}, .username = u"alice"_q};
	auto pending = std::optional<Link>();
	auto opened = 0;
	const auto succeeded = Main::details::OpenConfirmedFragmentLinkInWindow(
		[] { return std::optional<int>(); }, [&] { pending = link; },
		[&](const auto &) { ++opened; });

	CHECK(!succeeded);
	CHECK(!pending.has_value());
	CHECK_EQ(opened, 0);
}

TEST_CASE(PendingLinksUseTheCheckedNormalizedSelection) {
	const auto checked = MTP::CheckServerSelection(u"SERVER.example:8443"_q);
	CHECK(checked.valid());
	const auto pending = Main::PendingLinkedServer::ForLink(checked, Link{});
	CHECK_EQ(pending.selection(), u"server.example:8443"_q);
	const auto invite = Main::PendingLinkedServer::ForInviteSecret(
		checked, u"invite"_q, false);
	CHECK_EQ(invite.selection(), pending.selection());
}

TEST_CASE(OnlyMatchingAccountsReceiveTheConfirmedLinkOnReuse) {
	struct Source {
		std::optional<Link> link;
		std::optional<Link> takeLinkedFragmentLink() {
			return std::exchange(link, std::nullopt);
		}
	};
	struct Target {
		std::optional<Link> pending;
		void setPendingConfirmedFragmentLink(Link link) {
			pending = std::move(link);
		}
	};
	const auto link = Link{.host = u"server.example"_q, .username = u"alice"_q};
	auto source = Source{link};
	auto target = Target();
	const auto reuse = [&](const std::string &identity) {
		return Main::details::TryReuseExistingAccount(
			MTP::Environment::Production, 42, "server|pin",
			MTP::Environment::Production, 42, identity, source, target);
	};
	CHECK(!reuse("server|other-pin"));
	CHECK(source.link == link);
	CHECK(!target.pending);
	CHECK(reuse("server|pin"));
	CHECK(!source.link);
	CHECK(target.pending == link);
}

TEST_CASE(FragmentLinkV1DispatchWaitsForConsentBeforeOpeningOtherServer) {
	auto gate = ConfirmationGate();
	const auto link = Link{.type = Type::Profile,
						   .host = u"xn--bcher-kva.example"_q,
						   .username = u"alice"_q};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	const auto url = u"https://web.teagram.io/"_q + *code;
	auto shownHost = QString();
	auto accepted = std::function<void()>();
	auto flow = Intro::details::ServerDiscoveryFlow();
	auto connectionStarts = 0;
	auto openedDefault = 0;
	const auto startDiscovery = [&](const MTP::ServerSelectionCheck &checked) {
		auto attempt = MTP::ServerDiscoveryAttempt::Acquire();
		CHECK(attempt.has_value());
		if (attempt) {
			CHECK(flow.start(checked,
							 {
								 .publicHttps = [&] { ++connectionStarts; },
							 }));
		}
	};
	const auto openOther = [&](const Link &confirmed) {
		CHECK(confirmed == link);
		const auto pending
			= Main::PendingLinkedServer::ForCrossServerLink(confirmed);
		CHECK(pending.has_value());
		if (pending) {
			CHECK(Intro::details::SubmitServerSelection(pending->selection(),
														{}, startDiscovery));
		}
	};
	// Observe starts across all flows, including one created by DispatchUrl
	// independently of the confirmed link handler.
	const auto attempts = [] {
		return int(Test::Unit::TakeCapturedLogs().count(
			u"Server discovery attempt started"_q));
	};
	Test::Unit::ClearCapturedLogs();
	CHECK(DispatchUrl(gate, url,
					  UrlDispatchHandlers(
						  [&](const Link &shown, ConfirmationPrompt prompt,
							  std::function<void()> callback) {
							  CHECK(prompt == ConfirmationPrompt::OtherServer);
							  shownHost = shown.host;
							  accepted = std::move(callback);
							  return std::function<void()>([] {});
						  },
						  openOther, [&](const Link &) { ++openedDefault; },
						  [](const Link &) {})));
	CHECK(RequiresCrossServerConsent(link));
	CHECK_EQ(shownHost, u"xn--bcher-kva.example"_q);
	CHECK_EQ(attempts(), 0);
	CHECK(!flow.active());
	CHECK_EQ(connectionStarts, 0);
	CHECK_EQ(openedDefault, 0);
	CHECK(accepted != nullptr);
	Test::Unit::ClearCapturedLogs();
	if (accepted) {
		accepted();
	}
	CHECK_EQ(attempts(), 1);
	CHECK(flow.active());
	CHECK_EQ(connectionStarts, 1);
}

TEST_CASE(FragmentLinkV1ForeignHostConfirmAndDispatchSmoke) {
	auto gate = ConfirmationGate();
	const auto link = Link{.type = Type::Profile,
						   .host = u"server.example.com:8443"_q,
						   .username = u"alice"_q};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	auto originatingPin = MakeLinkedServerPin();
	originatingPin.serverSelection = "origin.example.com:443";
	const auto selectedHost = MTP::CheckServerSelection(link.host);
	auto matchingPin = MakeLinkedServerPin();
	matchingPin.dcId = 2;
	matchingPin.hostname = "server.example.com";
	matchingPin.port = 8443;
	matchingPin.serverSelection
		= selectedHost.normalizedSelection.toStdString();
	matchingPin.discoveryPolicy = selectedHost.policy;
	matchingPin.discoveryOrigin
		= MTP::PublicDiscoveryUrl(selectedHost).toStdString();
	auto accepted = std::function<void()>();
	auto routed = 0;
	auto pending = std::optional<Main::PendingLinkedServer>();
	auto configured = std::optional<MTP::CustomServer>();
	CHECK(DispatchUrl(
		gate, u"https://web.teagram.io/"_q + *code,
		UrlDispatchHandlers(
			[&](const Link &shown, ConfirmationPrompt prompt,
				std::function<void()> callback) {
				CHECK(shown == link);
				CHECK(prompt == ConfirmationPrompt::OtherServer);
				accepted = std::move(callback);
				return std::function<void()>([] {});
			},
			[&](const Link &confirmed) {
				pending
					= Main::PendingLinkedServer::ForCrossServerLink(confirmed);
				const auto selected = Main::details::SelectLinkedServerPin(
					pending->selection(),
					std::vector<MTP::CustomServer>{matchingPin},
					[](const QString &selection,
					   const MTP::CustomServer &candidate) {
						return MTP::CustomServerMatchesSelection(selection,
																 candidate);
					});
				CHECK(selected.has_value());
				if (selected) {
					auto config = MTP::Config(MTP::Environment::Production);
					const auto mainDc
						= Main::details::ConfigureLinkedServerOptions(
							config, selected,
							MTP::Instance::Fields::kNotSetMainDc);
					CHECK(mainDc.has_value());
					if (mainDc) {
						configured = config.dcOptions().customServer();
						CHECK(Core::FragmentLinkV1::RouteClick(
							confirmed, *configured,
							[&](Type type, const Link &target) {
								CHECK(type == Type::Profile);
								CHECK(target == link);
								++routed;
							}));
					}
				}
			},
			[](const Link &) {}, [](const Link &) {}),
		&originatingPin));
	CHECK_EQ(routed, 0);
	CHECK(!pending.has_value());
	CHECK(accepted != nullptr);
	if (accepted) {
		accepted();
	}
	CHECK(pending.has_value());
	CHECK(configured.has_value());
	CHECK(configured
		  && MTP::CustomServerMatchesSelection(link.host, *configured));
	CHECK(configured && MTP::SameCustomServerPin(*configured, matchingPin));
	CHECK_EQ(routed, 1);
}

TEST_CASE(LaunchLogsOmitInviteFragments) {
	const auto code = Encode(Link{
		.type = Type::SignUpInvite,
		.host = u"server-b.example:8443"_q,
		.secret = QByteArray(32, 's'),
	});
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	const auto url = u"https://web.teagram.io/"_q + *code;
	const auto arguments = QStringList{u"Desktop"_q, u"--"_q, url};
	const auto commands = u"OPEN:"_q + QUrl(url).toString(QUrl::FullyEncoded)
						  + u";OPEN:"_q + url + u";"_q;
	const auto payload = code->mid(2);
	CHECK(!Logs::RedactLaunchFragments(arguments.join(' ')).contains(payload));
	CHECK(!Logs::RedactLaunchFragments(commands).contains(payload));
	CHECK(commands.contains(payload));
	CHECK_EQ(Logs::RedactLaunchFragments(u"Desktop -debug"_q),
			 u"Desktop -debug"_q);
}

TEST_CASE(UnlockedIntroPromptsOnceForLaunchInviteBeforeLogin) {
	const auto invite = Link{
		.type = Type::SignUpInvite,
		.host = u"server-b.example:8443"_q,
		.secret = QByteArray(32, 's'),
	};
	const auto code = Encode(invite);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	for (const auto startsLocked : {false, true}) {
		auto pending = QList<QUrl>{QUrl(u"https://web.teagram.io/"_q + *code)};
		auto prompts = 0;
		auto opened = 0;
		auto confirm = std::function<void()>();
		const auto open = [&](const Link &) { ++opened; };
		const auto process = [&](const QUrl &url) {
			return !DispatchUrl(
				url.toString(),
				UrlDispatchHandlers(
					[&](const Link &link, ConfirmationPrompt prompt,
						auto callback) {
						CHECK(link == invite);
						CHECK(prompt == ConfirmationPrompt::OtherServer);
						++prompts;
						confirm = std::move(callback);
						return std::function<void()>([] {});
					},
					open, open, open));
		};
		Core::ProcessStartUrlBatch(pending, startsLocked, process);
		CHECK_EQ(prompts, startsLocked ? 0 : 1);
		if (startsLocked) {
			Core::ProcessStartUrlBatch(pending, false, process);
		}
		CHECK_EQ(prompts, 1);
		CHECK(pending.isEmpty());
		Core::ProcessStartUrlBatch(pending, false, process);
		CHECK_EQ(prompts, 1);
		CHECK_EQ(opened, 0);
		CHECK(confirm != nullptr);
		if (confirm) {
			confirm();
		}
		CHECK_EQ(opened, 1);
	}
}

TEST_CASE(PasscodeUnlockOpensDefaultInviteOnceAfterBothWindowsUnlock) {
	auto pending = QList<QUrl>{
		QUrl(u"https://web.teagram.io/"
			 u"#~RQABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4f"_q)};
	struct Window {
		bool locked = true;
		void clearPasscodeLock() { locked = false; }
	};
	auto windows = std::vector<Window>(2);
	auto enumerated = false;
	const auto open = [&](const Link &link) {
		CHECK(link.type == Type::SignUpInvite);
		CHECK(link.host.isEmpty());
		CHECK(enumerated);
		CHECK(!windows[0].locked && !windows[1].locked);
		if (enumerated) {
			windows.emplace_back();
		}
	};
	const auto unexpected = [](const Link &) { CHECK(false); };
	const auto process = [&](const QUrl &url) {
		return !DispatchUrl(url.toString(),
							UrlDispatchHandlers(
								[](const Link &, ConfirmationPrompt, auto) {
									CHECK(false);
									return std::function<void()>();
								},
								unexpected, open, unexpected));
	};
	Core::ProcessStartUrlBatch(pending, true, process);
	CHECK(pending.size() == 1);
	auto checks = 0;
	Core::UnlockWindowsAndCheckStartUrls(
		[&](auto unlock) {
			for (auto &window : windows) {
				unlock(&window);
			}
			enumerated = true;
		},
		[&] {
			++checks;
			Core::ProcessStartUrlBatch(pending, false, process);
		});
	CHECK_EQ(checks, 1);
	CHECK(windows.size() == 3);
	CHECK(pending.isEmpty());
}

TEST_CASE(FileOpenInvalidatesConsentBeforeQueuedDelivery) {
	const auto code = Encode(Link{.type = Type::Profile,
								  .host = u"first.example"_q,
								  .username = u"alice"_q});
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	auto confirm = std::function<void()>();
	auto closed = 0;
	auto opened = 0;
	const auto open = [&](const Link &) { ++opened; };
	CHECK(DispatchUrl(u"https://web.teagram.io/"_q + *code,
					  UrlDispatchHandlers(
						  [&](const Link &, ConfirmationPrompt,
							  std::function<void()> callback) {
							  confirm = std::move(callback);
							  return std::function<void()>([&] { ++closed; });
						  },
						  open, open, open)));
	auto queued = QList<QUrl>();
	const auto next = QUrl(u"tonsite://second.example"_q);
	CHECK(Core::EnqueueFileOpenUrl(queued, next));
	CHECK_EQ(closed, 1);
	CHECK(confirm != nullptr);
	if (confirm) {
		confirm();
	}
	CHECK_EQ(opened, 0);
	CHECK(queued == QList<QUrl>{next});
	CHECK(!Core::EnqueueFileOpenUrl(queued, next));
	CHECK(queued.size() == 2);
}

TEST_CASE(StartUrlBatchIsRemovedBeforeReentrantDelivery) {
	const auto url = QUrl(u"https://web.teagram.io/#~QQHDpNc"_q);
	auto pending = QList<QUrl>{url};
	auto opened = 0;
	auto process = std::function<bool(const QUrl &)>();
	process = [&](const QUrl &candidate) {
		CHECK(candidate == url);
		++opened;
		Core::ProcessStartUrlBatch(pending, false, process);
		return false;
	};
	Core::ProcessStartUrlBatch(pending, false, process);
	CHECK_EQ(opened, 1);
	CHECK(pending.isEmpty());
}

TEST_CASE(FragmentLinkV1ConfirmedOpenRunsAfterDispatchReturns) {
	auto gate = ConfirmationGate();
	const auto link = Link{.type = Type::Profile,
						   .host = u"xn--bcher-kva.example"_q,
						   .username = u"alice"_q};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	const auto url = u"https://web.teagram.io/"_q + *code;
	const auto opened = std::make_shared<int>(0);
	auto accepted = std::function<void()>();
	CHECK(DispatchUrl(gate, url,
					  UrlDispatchHandlers(
						  [&](const Link &, ConfirmationPrompt,
							  std::function<void()> callback) {
							  accepted = std::move(callback);
							  return std::function<void()>([] {});
						  },
						  [opened](const Link &) { ++*opened; },
						  [opened](const Link &) { ++*opened; },
						  [](const Link &) {})));
	CHECK_EQ(*opened, 0);
	CHECK(accepted != nullptr);
	if (accepted) {
		accepted();
	}
	CHECK_EQ(*opened, 1);
}

TEST_CASE(FragmentLinkV1SamePinnedServerOpensInOriginAccount) {
	auto gate = ConfirmationGate();
	const auto pin = MakeLinkedServerPin();
	const auto link = Link{.type = Type::Profile,
						   .host = u"server.example.com:8443"_q,
						   .username = u"alice"_q};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	CHECK(RequiresCrossServerConsent(link));
	CHECK(MTP::CustomServerMatchesSelection(link.host, pin));
	auto accepted = std::function<void()>();
	auto confirmations = 0;
	auto openedOtherServer = 0;
	auto openedDefaultServer = 0;
	auto openedOriginAccount = 0;
	CHECK(DispatchUrl(gate, u"https://web.teagram.io/"_q + *code,
					  UrlDispatchHandlers(
						  [&](const Link &, ConfirmationPrompt prompt,
							  std::function<void()> callback) {
							  CHECK(prompt == ConfirmationPrompt::SameServer);
							  ++confirmations;
							  accepted = std::move(callback);
							  return std::function<void()>([] {});
						  },
						  [&](const Link &) { ++openedOtherServer; },
						  [&](const Link &) { ++openedDefaultServer; },
						  [&](const Link &opened) {
							  CHECK(opened == link);
							  ++openedOriginAccount;
						  }),
					  &pin));
	CHECK_EQ(confirmations, 1);
	CHECK_EQ(openedOtherServer, 0);
	CHECK_EQ(openedDefaultServer, 0);
	CHECK_EQ(openedOriginAccount, 0);
	CHECK(accepted != nullptr);
	if (accepted) {
		accepted();
	}
	CHECK_EQ(openedOtherServer, 0);
	CHECK_EQ(openedDefaultServer, 0);
	CHECK_EQ(openedOriginAccount, 1);
}

TEST_CASE(FragmentLinkV1SamePinnedServerInviteCanStillRequireConsent) {
	auto gate = ConfirmationGate();
	const auto pin = MakeLinkedServerPin();
	const auto link = Link{.type = Type::SignUpInvite,
						   .host = u"server.example.com:8443"_q,
						   .secret = QByteArray(32, 's')};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	CHECK(RequiresCrossServerConsent(link));
	CHECK(MTP::CustomServerMatchesSelection(link.host, pin));
	auto confirmations = 0;
	auto openedOtherServer = 0;
	auto openedOriginAccount = 0;
	auto accepted = std::function<void()>();
	auto pending = std::optional<Main::PendingLinkedServer>();
	CHECK(DispatchUrl(
		gate, u"https://web.teagram.io/"_q + *code,
		UrlDispatchHandlers(
			[&](const Link &, ConfirmationPrompt prompt,
				std::function<void()> callback) {
				CHECK(prompt == ConfirmationPrompt::SameServerInvite);
				++confirmations;
				accepted = std::move(callback);
				return std::function<void()>([] {});
			},
			[&](const Link &confirmed) {
				++openedOtherServer;
				pending = Main::PendingLinkedServer::ForCrossServerLink(
					confirmed, true);
			},
			[&](const Link &) { ++openedOriginAccount; }, [](const Link &) {}),
		&pin));
	CHECK_EQ(confirmations, 1);
	CHECK_EQ(openedOtherServer, 0);
	CHECK_EQ(openedOriginAccount, 0);
	CHECK(!pending.has_value());
	if (accepted) {
		accepted();
	}
	CHECK_EQ(openedOtherServer, 1);
	CHECK(pending.has_value());
	CHECK(pending && pending->sameServerInvite());
	CHECK(pending && pending->displayHost() == link.host);
}

TEST_CASE(DefaultServerInviteMatchesSourcePinForHostlessAndExplicitLinks) {
	auto pin = MakeLinkedServerPin();
	pin.serverSelection = "server.teagram.io:443";
	const auto selection = MTP::CheckServerSelection(u"server.teagram.io"_q);
	for (const auto &host : std::vector<QString>{
			 QString(),
			 u"server.teagram.io:443"_q,
		 }) {
		const auto link = Link{
			.type = Type::SignUpInvite,
			.host = host,
			.secret = QByteArray(32, 's'),
		};
		const auto code = Encode(link);
		CHECK(code.has_value());
		if (!code) {
			continue;
		}
		auto gate = ConfirmationGate();
		auto opened = false;
		CHECK(DispatchUrl(
			gate, u"https://web.teagram.io/"_q + *code,
			UrlDispatchHandlers(
				[](const Link &, ConfirmationPrompt, auto) {
					return std::function<void()>([] {});
				},
				[](const Link &) {},
				[&](const Link &routed) {
					opened = true;
					const auto sameServerInvite
						= Main::details::SameServerDefaultInvite(
							routed.host, selection.normalizedSelection, pin,
							MTP::CustomServerMatchesSelection);
					const auto pending
						= Main::PendingLinkedServer::ForInviteSecret(
							selection,
							QString::fromLatin1(routed.secret.toHex()),
							sameServerInvite, routed.host);
					CHECK(sameServerInvite);
					CHECK(pending.sameServerInvite());
				},
				[](const Link &) {})));
		CHECK(opened);
	}
}

TEST_CASE(FragmentLinkV1CrossServerInviteWaitsForConsentAndUsesConfirmedHost) {
	auto gate = ConfirmationGate();
	const auto link = Link{
		.type = Type::SignUpInvite,
		.host = u"server-b.example:8443"_q,
		.secret = QByteArray(32, 's'),
	};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	auto accepted = std::function<void()>();
	auto opened = 0;
	auto pending = std::optional<Main::PendingLinkedServer>();
	CHECK(DispatchUrl(
		gate, u"https://web.teagram.io/"_q + *code,
		UrlDispatchHandlers(
			[&](const Link &, ConfirmationPrompt prompt,
				std::function<void()> callback) {
				CHECK(prompt == ConfirmationPrompt::OtherServer);
				accepted = std::move(callback);
				return std::function<void()>([] {});
			},
			[&](const Link &confirmed) {
				++opened;
				pending
					= Main::PendingLinkedServer::ForCrossServerLink(confirmed);
			},
			[](const Link &) {}, [](const Link &) {})));
	CHECK_EQ(opened, 0);
	CHECK(!pending.has_value());
	CHECK(accepted != nullptr);
	if (accepted) {
		accepted();
	}
	CHECK_EQ(opened, 1);
	CHECK(pending.has_value());
	if (pending) {
		CHECK_EQ(pending->selection(), u"server-b.example:8443"_q);
		CHECK(std::holds_alternative<QString>(pending->opening()));
		if (const auto secret = std::get_if<QString>(&pending->opening())) {
			CHECK_EQ(*secret, QString::fromLatin1(link.secret.toHex()));
		}
	}
}

TEST_CASE(FragmentLinkV1DefaultHostDoesNotRequireCrossServerConsent) {
	CHECK(!RequiresCrossServerConsent(
		Link{.type = Type::Profile, .username = u"alice"_q}));
	CHECK(!RequiresCrossServerConsent(Link{
		.type = Type::Profile,
		.host = u"server.teagram.io:443"_q,
		.username = u"alice"_q,
	}));
	CHECK(RequiresCrossServerConsent(Link{
		.type = Type::Profile,
		.host = u"other.example:443"_q,
		.username = u"alice"_q,
	}));
}

TEST_CASE(FragmentLinkV1ConsentBindsConfirmationToTheLatestLink) {
	auto gate = ConfirmationGate();
	const auto first = Link{.type = Type::Profile,
							.host = u"first.example"_q,
							.username = u"alice"_q};
	const auto second = Link{.type = Type::Profile,
							 .host = u"second.example"_q,
							 .username = u"bob"_q};
	auto firstConsent = std::function<void()>();
	auto secondConsent = std::function<void()>();
	auto opened = std::vector<Link>();
	gate.request(
		first,
		[&](const Link &, std::function<void()> callback) {
			firstConsent = std::move(callback);
			return std::function<void()>([] {});
		},
		[&](const Link &confirmed) { opened.push_back(confirmed); });
	gate.cancel();
	gate.request(
		second,
		[&](const Link &, std::function<void()> callback) {
			secondConsent = std::move(callback);
			return std::function<void()>([] {});
		},
		[&](const Link &confirmed) { opened.push_back(confirmed); });

	CHECK(opened.empty());
	if (firstConsent) {
		firstConsent();
	}
	CHECK(opened.empty());
	if (secondConsent) {
		secondConsent();
	}
	CHECK_EQ(int(opened.size()), 1);
	if (!opened.empty()) {
		CHECK(opened.front() == second);
	}
}

TEST_CASE(FragmentLinkV1NonV1DispatchCancelsPendingConsent) {
	auto gate = ConfirmationGate();
	const auto first = Link{.type = Type::Profile,
							.host = u"first.example"_q,
							.username = u"alice"_q};
	auto firstConsent = std::function<void()>();
	auto opened = 0;
	auto closedBoxes = 0;
	gate.request(
		first,
		[&](const Link &, std::function<void()> callback) {
			firstConsent = std::move(callback);
			return std::function<void()>([&] { ++closedBoxes; });
		},
		[&](const Link &) { ++opened; });

	const auto handled = DispatchUrl(
		gate, u"https://web.teagram.io/turnstile.html?token=abc"_q,
		UrlDispatchHandlers([](const Link &, ConfirmationPrompt,
							   auto) { return std::function<void()>([] {}); },
							[&](const Link &) { ++opened; },
							[&](const Link &) { ++opened; },
							[](const Link &) {}));
	CHECK(!handled);
	CHECK_EQ(closedBoxes, 1);
	if (firstConsent) {
		firstConsent();
	}
	CHECK_EQ(opened, 0);
}

TEST_CASE(FragmentLinkV1OsStartUrlCancelsPendingConsent) {
	const auto link = Link{.type = Type::Profile,
						   .host = u"first.example"_q,
						   .username = u"alice"_q};
	const auto code = Encode(link);
	CHECK(code.has_value());
	if (!code) {
		return;
	}
	auto firstConsent = std::function<void()>();
	auto closedBoxes = 0;
	auto openedForeign = 0;
	auto openedTonSite = 0;
	auto pending = QList<QUrl>{
		QUrl(u"https://web.teagram.io/"_q + *code),
		QUrl(u"tonsite://second.example"_q),
	};
	Core::ProcessStartUrlBatch(pending, false, [&](const QUrl &candidate) {
		if (candidate.scheme() == u"tonsite"_q) {
			++openedTonSite;
			return false;
		}
		const auto handled = DispatchUrl(
			candidate.toString(),
			UrlDispatchHandlers(
				[&](const Link &, ConfirmationPrompt,
					std::function<void()> consent) {
					firstConsent = std::move(consent);
					return std::function<void()>([&] { ++closedBoxes; });
				},
				[&](const Link &) { ++openedForeign; },
				[&](const Link &) { ++openedForeign; }, [](const Link &) {}));
		return !handled;
	});
	CHECK_EQ(closedBoxes, 1);
	if (firstConsent) {
		firstConsent();
	}
	CHECK_EQ(openedForeign, 0);
	CHECK_EQ(openedTonSite, 1);
}

TEST_CASE(FragmentLinkV1UrlGateRejectsMalformedAndHostedUrls) {
	const auto invalid = std::vector<QString>{
		u"http://web.teagram.io/#~QQHDpNc"_q,
		u"https://web.teagram.io:8443/#~QQHDpNc"_q,
		u"https://user@web.teagram.io/#~QQHDpNc"_q,
		u"https://web.teagram.io/path#~QQHDpNc"_q,
		u"https://web.teagram.io/?q#~QQHDpNc"_q,
	};
	for (const auto &url : invalid) {
		CHECK(DecodeUrl(url).status == UrlStatus::Invalid);
	}
	CHECK(DecodeUrl(u"https://web.teagram.io.example.com/#~QQHDpNc"_q).status
		  == UrlStatus::NotV1);
	CHECK(DecodeUrl(u"https://web.teagram.io/#alice"_q).status
		  == UrlStatus::NotV1);
	CHECK(DecodeUrl(u"https://web.teagram.io/turnstile.html?token=abc"_q).status
		  == UrlStatus::NotV1);
}

TEST_CASE(FragmentLinkV1InvalidDispatchShowsUnsupportedHandler) {
	auto gate = ConfirmationGate();
	auto unsupported = 0;
	auto confirmationShown = 0;
	auto opened = 0;
	const auto handled = DispatchUrl(
		gate, u"https://web.teagram.io:8443/#~QQHDpNc"_q,
		UrlDispatchHandlers(
			[&](const Link &, ConfirmationPrompt, auto) {
				++confirmationShown;
				return std::function<void()>([] {});
			},
			[&](const Link &) { ++opened; }, [&](const Link &) { ++opened; },
			[&](const Link &) { ++opened; }, [&] { ++unsupported; }));

	CHECK(handled);
	CHECK_EQ(unsupported, 1);
	CHECK_EQ(confirmationShown, 0);
	CHECK_EQ(opened, 0);
}

TEST_CASE(FragmentLinkV1InvalidHiddenLinkIsGatedBeforeLegacyConversion) {
	const auto url = u"https://web.teagram.io/alice#~invalid"_q;
	CHECK(DecodeUrl(url).status == UrlStatus::Invalid);
	CHECK(IsV1UrlCandidate(url));
	CHECK_EQ(
		Core::TryConvertUrlToLocal(url, u"https://web.teagram.io/"_q, true),
		u"tg://resolve?domain=alice"_q);
	CHECK(!IsV1UrlCandidate(
		u"https://web.teagram.io/turnstile.html?token=abc"_q));
}

TEST_CASE(FragmentLinkV1BuildsSupportedInternalPathsSmoke) {
	const auto domain = u"https://web.teagram.io/"_q;
	const auto links = std::vector<std::pair<QString, QString>>{
		{u"alice"_q, u"https://web.teagram.io/#~QQHDpNc"_q},
		{u"alice/1"_q, u"https://web.teagram.io/#~QgQBw6TXAQ"_q},
		{u"c/123456789/42"_q, u"https://web.teagram.io/#~QwQHW80VKg"_q},
		{u"+ECAwQFBgcIA"_q, u"https://web.teagram.io/#~RBAgMEBQYHCA"_q},
		{u"addstickers/funny_cats"_q,
		 u"https://web.teagram.io/#~Rg-jJAT_640"_q},
		{u"addemoji/emoji_pack"_q, u"https://web.teagram.io/#~Rw6FK8h0mt0"_q},
	};
	for (const auto &[path, expected] : links) {
		CHECK_EQ(LinkForPath(path, domain, true), expected);
	}
}

TEST_CASE(FragmentLinkV1RequiresDefaultOriginForHostlessLinks) {
	const auto domain = u"https://web.teagram.io/"_q;
	CHECK_EQ(LinkForPath(u"alice"_q, domain, true),
			 u"https://web.teagram.io/#~QQHDpNc"_q);
	CHECK_EQ(LinkForPath(u"alice"_q, domain, false),
			 u"https://web.teagram.io/alice"_q);
}

TEST_CASE(FragmentLinkV1LeavesUnmappedAndNonDefaultPathsUnchanged) {
	CHECK_EQ(
		LinkForPath(u"addtheme/slug"_q, u"https://web.teagram.io/"_q, true),
		u"https://web.teagram.io/addtheme/slug"_q);
	CHECK_EQ(
		LinkForPath(u"alice?game=chess"_q, u"https://web.teagram.io/"_q, true),
		u"https://web.teagram.io/alice?game=chess"_q);
	CHECK_EQ(LinkForPath(u"+1234567890"_q, u"https://web.teagram.io/"_q, true),
			 u"https://web.teagram.io/+1234567890"_q);
	CHECK_EQ(LinkForPath(u"addlist/some_group"_q, u"https://web.teagram.io/"_q,
						 true),
			 u"https://web.teagram.io/addlist/some_group"_q);
	CHECK_EQ(LinkForPath(u"alice"_q, u"https://chat.example.org/"_q, true),
			 u"https://chat.example.org/alice"_q);
}
