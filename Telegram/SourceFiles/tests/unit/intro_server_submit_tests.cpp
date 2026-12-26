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
using Intro::details::CheckSelectedServerKey;
using Intro::details::CheckServerKey;
using Intro::details::ServerKeyCheck;
using Intro::details::ServerKeyConfirmationRequired;
using Intro::details::ServerStepIsReadOnly;
using Intro::details::ServerStepLocked;
using Intro::details::ServerStepMode;
using Intro::details::ServerStepWasBrowserOnlyRefused;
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

TEST_CASE(ServerStepModesDefineAllSelectionAndResumePermissions) {
	struct Permissions {
		ServerStepMode mode;
		bool locked;
		bool browserOnlyRefused;
		bool canResume;
		bool readOnly;
		bool canCommit;
	};
	using enum ServerStepMode;
	constexpr Permissions cases[] = {
		{Selection, false, false, true, false, true},
		{SavedCustomServer, false, false, true, true, false},
		{BrowserOnlyRefused, false, true, false, false, true},
		{BrowserOnlyRefusedCustomServer, false, true, false, false, true},
		{AuthorizedSession, true, false, false, false, false},
		{AuthorizedCustomServer, true, false, false, true, false},
		{Blocked, true, false, false, true, false},
		{ReenrollmentPending, true, false, false, true, false},
	};
	for (const auto &row : cases) {
		CHECK_EQ(ServerStepLocked(row.mode), row.locked);
		CHECK_EQ(ServerStepWasBrowserOnlyRefused(row.mode),
				 row.browserOnlyRefused);
		CHECK_EQ(CanResumeSavedServer(row.mode), row.canResume);
		CHECK_EQ(ServerStepIsReadOnly(row.mode), row.readOnly);
		CHECK_EQ(CanCommitServerSelection(row.mode), row.canCommit);
	}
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
	CHECK(!ServerKeyConfirmationRequired(CheckServerKey(nullptr, &accepted)));
	CHECK(CheckServerKey(&accepted, &same) == ServerKeyCheck::Match);
	CHECK(CheckServerKey(&accepted, &changed) == ServerKeyCheck::Confirm);
	CHECK(ServerKeyConfirmationRequired(CheckServerKey(&accepted, &changed)));
	CHECK(!ServerKeyConfirmationRequired(CheckServerKey(&accepted, &same)));
	CHECK(CheckServerKey(nullptr, nullptr) == ServerKeyCheck::InvalidPresented);
	CHECK(!ServerKeyConfirmationRequired(CheckServerKey(nullptr, nullptr)));
}

TEST_CASE(ReenrollmentAsksAgainForAKeyTheUserDidNotAccept) {
	const auto accepted = MakeServerTestKey();
	auto changedModulus = accepted.getN();
	changedModulus.back() = bytes::type(
		gsl::to_integer<unsigned char>(changedModulus.back()) ^ 0x01);
	const auto changed
		= MTP::details::RSAPublicKey(changedModulus, accepted.getE());
	const auto fingerprint = accepted.fingerprint();

	CHECK(CheckServerKey(nullptr, &accepted, fingerprint)
		  == ServerKeyCheck::Enroll);
	CHECK(CheckServerKey(nullptr, &changed, fingerprint)
		  == ServerKeyCheck::Confirm);
	CHECK(CheckServerKey(&changed, &changed, fingerprint)
		  == ServerKeyCheck::Match);
}

// A refused server's pin stays in the slot while another one is selected.
TEST_CASE(HeldServerKeyCountsOnlyForItsOwnHostAndPort) {
	using RSAPublicKey = MTP::details::RSAPublicKey;
	const auto first = MakeServerTestKey();
	const auto otherKey = [&](unsigned char bit) {
		auto modulus = first.getN();
		modulus.back()
			= bytes::type(gsl::to_integer<unsigned char>(modulus.back()) ^ bit);
		return std::make_shared<RSAPublicKey>(modulus, first.getE());
	};
	const auto server
		= [](const char *selection, std::shared_ptr<RSAPublicKey> key) {
			  return MTP::CustomServer{
				  .dcId = 2,
				  .ip = "10.4.1.7",
				  .port = 443,
				  .key = std::move(key),
				  .serverSelection = selection,
			  };
		  };
	const auto heldKey = std::make_shared<RSAPublicKey>(first);
	const auto presented = otherKey(0x01);
	const auto confirmedBefore = otherKey(0x02);
	const auto held = server("alpha.tailaa4918.ts.net", heldKey);
	const auto selected = server("beta.tailaa4918.ts.net", presented);
	const auto check
		= [&](const MTP::CustomServer &target, std::optional<uint64> recorded) {
			  return CheckSelectedServerKey(nullptr, held, target, recorded);
		  };

	const auto firstUse = check(selected, uint64(0));
	CHECK(firstUse.accepted == nullptr);
	CHECK(firstUse.check == ServerKeyCheck::Enroll);

	const auto unchanged = check(selected, presented->fingerprint());
	CHECK(unchanged.accepted == nullptr);
	CHECK(unchanged.check == ServerKeyCheck::Enroll);

	const auto changed = check(selected, confirmedBefore->fingerprint());
	CHECK(changed.accepted == nullptr);
	CHECK(changed.check == ServerKeyCheck::Confirm);

	CHECK(check(selected, std::nullopt).check == ServerKeyCheck::InvalidPinned);

	const auto otherPort = server("alpha.tailaa4918.ts.net:8443", presented);
	CHECK(check(otherPort, uint64(0)).accepted == nullptr);

	const auto sameServer = server("Alpha.tailaa4918.ts.net:443", presented);
	const auto pinned = check(sameServer, presented->fingerprint());
	CHECK(pinned.accepted == heldKey.get());
	CHECK(pinned.check == ServerKeyCheck::Confirm);

	const auto confirmed
		= CheckSelectedServerKey(presented.get(), held, sameServer, uint64(0));
	CHECK(confirmed.accepted == presented.get());
	CHECK(confirmed.check == ServerKeyCheck::Match);
}

TEST_CASE(InvalidStoredServerKeyIsDistinctFromInvalidPresentedKey) {
	const auto invalidPinned = MTP::details::RSAPublicKey();
	const auto presented = MakeServerTestKey();

	CHECK(!invalidPinned.valid());
	CHECK(CheckServerKey(&invalidPinned, &presented)
		  == ServerKeyCheck::InvalidPinned);
	CHECK(CheckServerKey(nullptr, &invalidPinned)
		  == ServerKeyCheck::InvalidPresented);
}

TEST_CASE(ServerFingerprintConfirmationRejectsInactiveAndSupersededAttempts) {
	CHECK(CanConfirmServerFingerprint(true, 7, 7));
	CHECK(!CanConfirmServerFingerprint(false, 7, 7));
	CHECK(!CanConfirmServerFingerprint(true, 8, 7));
}

TEST_CASE(ReenrollmentMarkerBlocksSavedResumeAndServerBinding) {
	const auto pending = ServerStepMode::ReenrollmentPending;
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
	const auto refused = ServerStepMode::BrowserOnlyRefused;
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
