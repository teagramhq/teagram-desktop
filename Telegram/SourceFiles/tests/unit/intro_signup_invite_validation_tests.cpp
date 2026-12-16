/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "intro/intro_signup_invite_validation.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_discovery.h"

#include <memory>
#include <optional>

namespace {

using Intro::details::ClassifyInviteSignInFailure;
using Intro::details::InviteSignInFailure;
using Intro::details::NormalizeInviteSecret;
using Intro::details::ShouldStartInviteStep;
using Intro::details::SignupInviteInputForServer;

const auto kInviteSecret
	= u"3f9a6c0e5b2d41a7c8e9f0b1d2c3a4b5e6f708192a3b4c5d6e7f8091a2b3c4d5"_q;
const auto kUpperInviteSecret
	= u"3F9A6C0E5B2D41A7C8E9F0B1D2C3A4B5E6F708192A3B4C5D6E7F8091A2B3C4D5"_q;

const char kInviteServerKey[] = "\
-----BEGIN RSA PUBLIC KEY-----\n\
MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n\
5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n\
62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n\
+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n\
t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n\
5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n\
-----END RSA PUBLIC KEY-----";

[[nodiscard]] MTP::CustomServer MakeInviteServer() {
	return MTP::CustomServer{
		.dcId = 2,
		.ip = "10.4.1.7",
		.port = 8443,
		.key = std::make_shared<MTP::details::RSAPublicKey>(
			bytes::make_span(kInviteServerKey, sizeof(kInviteServerKey) - 1)),
		.serverSelection = "server.example.com:8443",
	};
}

TEST_CASE(InviteSecretAcceptsCodeAndLinkFragment) {
	CHECK_EQ(NormalizeInviteSecret(kInviteSecret), kInviteSecret);
	CHECK_EQ(NormalizeInviteSecret(kUpperInviteSecret), kInviteSecret);
	CHECK_EQ(
		NormalizeInviteSecret(
			u" https://links.example.test/invite# 3F9A6C0E5B2D41A7C8E9F0B1D2C3A4B5E6F708192A3B4C5D6E7F8091A2B3C4D5 \n"_q),
		kInviteSecret);
}

TEST_CASE(InviteSecretRejectsIncompleteOrMalformedInput) {
	CHECK(NormalizeInviteSecret(QString()).isEmpty());
	CHECK(NormalizeInviteSecret(kInviteSecret.left(63)).isEmpty());
	CHECK(NormalizeInviteSecret(kInviteSecret + u"g"_q).isEmpty());
	CHECK(NormalizeInviteSecret(u"https://links.example.test/invite"_q)
			  .isEmpty());
	CHECK(NormalizeInviteSecret(u"https://links.example.test/invite#"_q)
			  .isEmpty());
}

TEST_CASE(InviteSignInFailuresKeepInviteErrorsOnTheInviteStep) {
	CHECK(ClassifyInviteSignInFailure(u"INVITE_HASH_INVALID"_q, false)
		  == InviteSignInFailure::Unusable);
	CHECK(ClassifyInviteSignInFailure(u"INPUT_REQUEST_INVALID"_q, false)
		  == InviteSignInFailure::RegistrationClosed);
	CHECK(ClassifyInviteSignInFailure(u"FLOOD_WAIT_30"_q, true)
		  == InviteSignInFailure::FloodWait);
	CHECK(ClassifyInviteSignInFailure(u"SERVER_UNAVAILABLE"_q, false)
		  == InviteSignInFailure::Other);
}

TEST_CASE(ExpiredUsernameCodeOnInviteStepReturnsToUsernameEntry) {
	CHECK(ClassifyInviteSignInFailure(u"PHONE_CODE_INVALID"_q, false)
		  == InviteSignInFailure::UsernameCodeExpired);
	CHECK(ClassifyInviteSignInFailure(u"PHONE_CODE_EXPIRED"_q, false)
		  == InviteSignInFailure::UsernameCodeExpired);
}

TEST_CASE(RejectedInviteReturnsToInviteStepRegardlessOfCachedMode) {
	CHECK(ShouldStartInviteStep(false, true));
	CHECK(!ShouldStartInviteStep(false, false));
	CHECK(ShouldStartInviteStep(true, false));
	CHECK(ShouldStartInviteStep(false, false, true));
}

TEST_CASE(TypeFiveInviteSecretIsBoundToTheLinkedServerPin) {
	const auto pin = MakeInviteServer();
	const auto selection = u"server.example.com:8443"_q;
	const auto secret = u"invite-secret"_q;
	auto sent = SignupInviteInputForServer(secret, selection, pin, selection,
										   QString());
	CHECK(sent.has_value());
	if (sent) {
		CHECK_EQ(*sent, secret);
	}

	auto mismatched = SignupInviteInputForServer(
		secret, u"other.example.com:8443"_q, pin, std::nullopt, QString());
	CHECK(!mismatched.has_value());

	auto wrongDestination = SignupInviteInputForServer(
		secret, selection, pin, u"other.example.com:8443"_q, QString());
	CHECK(!wrongDestination.has_value());

	auto defaultInviteOnLinkedServer = SignupInviteInputForServer(
		secret, selection, pin, std::nullopt,
		MTP::DefaultTeagramServerDiscoveryOrigin());
	CHECK(!defaultInviteOnLinkedServer.has_value());
}

} // namespace
