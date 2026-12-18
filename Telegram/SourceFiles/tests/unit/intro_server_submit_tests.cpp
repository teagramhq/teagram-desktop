/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/bytes.h"
#include "intro/intro_server.h"
#include "mtproto/details/mtproto_rsa_public_key.h"

#include <functional>
#include <optional>
#include <utility>

namespace {

using Intro::details::CanCommitServerSelection;
using Intro::details::CanConfirmServerFingerprint;
using Intro::details::CanResumeSavedServer;
using Intro::details::CheckServerKey;
using Intro::details::ServerKeyCheck;
using Intro::details::ServerKeyConfirmationRequired;
using Intro::details::ServerStepIsReadOnly;
using Intro::details::ServerStepState;
using Intro::details::ShowServerReenrollmentFailure;
using Intro::details::SubmitSavedServer;

constexpr char kServerTestKey[]
	= "-----BEGIN RSA PUBLIC KEY-----\n"
	  "MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g\n"
	  "5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO\n"
	  "62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/\n"
	  "+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9\n"
	  "t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs\n"
	  "5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB\n"
	  "-----END RSA PUBLIC KEY-----";

[[nodiscard]] MTP::details::RSAPublicKey MakeServerTestKey() {
	return MTP::details::RSAPublicKey(
		bytes::make_span(kServerTestKey, sizeof(kServerTestKey) - 1));
}

TEST_CASE(BrowserOnlyRefusalReopensSavedServerSelection) {
	auto refused = ServerStepState();
	refused.hasCustomServer = true;
	refused.browserOnlyServerRefused = true;
	CHECK(!ServerStepIsReadOnly(refused));

	auto ordinary = refused;
	ordinary.browserOnlyServerRefused = false;
	CHECK(ServerStepIsReadOnly(ordinary));

	auto authorized = refused;
	authorized.hasSession = true;
	CHECK(ServerStepIsReadOnly(authorized));

	auto blocked = refused;
	blocked.blocked = true;
	CHECK(ServerStepIsReadOnly(blocked));
}

TEST_CASE(BrowserOnlyRefusalAllowsReplacingPreAuthServer) {
	CHECK(CanCommitServerSelection(ServerStepState()));

	auto refused = ServerStepState();
	refused.hasCustomServer = true;
	refused.browserOnlyServerRefused = true;
	CHECK(CanCommitServerSelection(refused));

	auto ordinary = refused;
	ordinary.browserOnlyServerRefused = false;
	CHECK(!CanCommitServerSelection(ordinary));

	auto blocked = refused;
	blocked.blocked = true;
	CHECK(!CanCommitServerSelection(blocked));

	auto authorized = refused;
	authorized.hasSession = true;
	CHECK(!CanCommitServerSelection(authorized));
}

TEST_CASE(ConfirmedServerIdentityUsesRSAKeyBytes) {
	const auto accepted = MakeServerTestKey();
	const auto same
		= MTP::details::RSAPublicKey(accepted.getN(), accepted.getE());
	auto changedModulus = accepted.getN();
	changedModulus.back() = bytes::type(
		gsl::to_integer<unsigned char>(changedModulus.back()) ^ 0x01);
	const auto changed
		= MTP::details::RSAPublicKey(changedModulus, accepted.getE());

	CHECK(accepted.valid());
	CHECK(same.valid());
	CHECK(changed.valid());
	CHECK(CheckServerKey(nullptr, &accepted) == ServerKeyCheck::Enroll);
	CHECK(ServerKeyConfirmationRequired(CheckServerKey(nullptr, &accepted)));
	CHECK(CheckServerKey(&accepted, &same) == ServerKeyCheck::Match);
	CHECK(CheckServerKey(&accepted, &changed) == ServerKeyCheck::Confirm);
	CHECK(ServerKeyConfirmationRequired(CheckServerKey(&accepted, &changed)));
	CHECK(!ServerKeyConfirmationRequired(CheckServerKey(&accepted, &same)));
	CHECK(CheckServerKey(nullptr, nullptr) == ServerKeyCheck::Refuse);
	CHECK(!ServerKeyConfirmationRequired(CheckServerKey(nullptr, nullptr)));
}

TEST_CASE(ServerFingerprintConfirmationRejectsInactiveAndSupersededAttempts) {
	CHECK(CanConfirmServerFingerprint(true, 7, 7));
	CHECK(!CanConfirmServerFingerprint(false, 7, 7));
	CHECK(!CanConfirmServerFingerprint(true, 8, 7));
}

TEST_CASE(ReenrollmentMarkerBlocksSavedResumeAndServerBinding) {
	auto pending = ServerStepState();
	pending.serverReenrollmentPending = true;
	CHECK(ServerStepIsReadOnly(pending));
	CHECK(!CanResumeSavedServer(pending));
	CHECK(!CanCommitServerSelection(pending));

	auto showedError = false;
	auto wentToUsername = false;
	SubmitSavedServer(
		pending, [&] { showedError = true; }, [&] { wentToUsername = true; });
	CHECK(!showedError);
	CHECK(!wentToUsername);
}

TEST_CASE(SubmitSavedServerShowsErrorOnRefusal) {
	auto showedError = false;
	auto wentToUsername = false;
	const auto showError = [&] { showedError = true; };
	const auto advance = [&] { wentToUsername = true; };
	auto refused = ServerStepState();
	refused.browserOnlyServerRefused = true;
	SubmitSavedServer(refused, showError, advance);

	CHECK(showedError);
	CHECK(!wentToUsername);
}

TEST_CASE(ServerReenrollmentFailureRestartsAfterAcknowledgement) {
	auto restarted = false;
	auto acknowledge = std::function<void()>();
	ShowServerReenrollmentFailure(
		[&](std::function<void()> callback) {
			acknowledge = std::move(callback);
		},
		[&] { restarted = true; });

	CHECK(!restarted);
	CHECK(acknowledge != nullptr);
	if (acknowledge) {
		acknowledge();
	}
	CHECK(restarted);
}

} // namespace
