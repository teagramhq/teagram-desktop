/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "intro/intro_server.h"

#include <functional>
#include <optional>
#include <utility>

namespace {

using Intro::details::AcceptedServerFingerprint;
using Intro::details::CanCommitServerSelection;
using Intro::details::CanResumeSavedServer;
using Intro::details::CheckServerFingerprint;
using Intro::details::ServerFingerprintCheck;
using Intro::details::ServerFingerprintConfirmationRequired;
using Intro::details::ServerStepIsReadOnly;
using Intro::details::ServerStepState;
using Intro::details::ShowServerReenrollmentFailure;
using Intro::details::SubmitSavedServer;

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

TEST_CASE(ConfirmedFingerprintRequiresFreshConfirmationWhenItChanges) {
	CHECK(CheckServerFingerprint(std::nullopt, 42)
		  == ServerFingerprintCheck::Enroll);
	CHECK(ServerFingerprintConfirmationRequired(
		CheckServerFingerprint(std::nullopt, 42)));
	CHECK(CheckServerFingerprint(42, 42) == ServerFingerprintCheck::Match);
	CHECK(CheckServerFingerprint(42, 43) == ServerFingerprintCheck::Confirm);
	CHECK(
		ServerFingerprintConfirmationRequired(CheckServerFingerprint(42, 43)));
	CHECK(
		!ServerFingerprintConfirmationRequired(CheckServerFingerprint(42, 42)));
	CHECK(CheckServerFingerprint(std::nullopt, std::nullopt)
		  == ServerFingerprintCheck::Refuse);
	CHECK(!ServerFingerprintConfirmationRequired(
		CheckServerFingerprint(std::nullopt, std::nullopt)));
	CHECK(CheckServerFingerprint(42, std::nullopt)
		  == ServerFingerprintCheck::Refuse);
	CHECK(CheckServerFingerprint(uint64(0), uint64(0))
		  == ServerFingerprintCheck::Match);
}

TEST_CASE(CopiedPinIsTheBaselineForARefusedServer) {
	const auto accepted = AcceptedServerFingerprint(std::nullopt, 42);
	CHECK(accepted == std::optional<uint64>(42));
	CHECK(CheckServerFingerprint(accepted, 43)
		  == ServerFingerprintCheck::Confirm);
	CHECK(CheckServerFingerprint(accepted, 42)
		  == ServerFingerprintCheck::Match);
	CHECK(AcceptedServerFingerprint(43, 42) == 43);
	CHECK(AcceptedServerFingerprint(std::nullopt, std::nullopt)
		  == std::nullopt);
	CHECK(CheckServerFingerprint(
			  AcceptedServerFingerprint(std::nullopt, std::nullopt), 43)
		  == ServerFingerprintCheck::Enroll);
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
