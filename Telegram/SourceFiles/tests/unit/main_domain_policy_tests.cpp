/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "main/main_domain_policy.h"

#include <vector>

TEST_CASE(SignupInviteSlotSelectionSkipsSessionedAccounts) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
}

TEST_CASE(SignupInviteSlotSelectionFailsWhenAllSlotsAreUnavailable) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = false},
	};
	CHECK(!SelectSignupInviteSlot(slots).has_value());
}

TEST_CASE(SignupInviteSlotSelectionRequiresAnUnsessionedDefaultOriginSlot) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	const auto slots = std::vector<SignupInviteSlot>{
		{.sameEnvironment = false, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = false},
		{.sameEnvironment = true, .defaultServer = true, .blocked = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 3U);
	}
}

TEST_CASE(SignupInviteSlotSelectionSkipsPendingSessions) {
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	auto slots = std::vector<SignupInviteSlot>{
		{.sessionPending = true,
		 .sameEnvironment = true,
		 .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
	slots.pop_back();
	CHECK(!SelectSignupInviteSlot(slots).has_value());
}

TEST_CASE(SignupInviteAccountFallsBackToPendingPrimary) {
	using Main::details::SelectSignupInviteAccount;
	struct AccountStub {
		bool pending = false;
		bool wipe = false;
		bool sessionPending() const { return pending; }
		bool serverWipeExpected() const { return wipe; }
	};
	auto controller = AccountStub();
	auto authed = AccountStub();
	auto primary = AccountStub{.pending = true};
	auto authedLookups = 0;
	auto primaryLookups = 0;
	const auto select = [&](AccountStub *fromController,
							AccountStub *fromAuthed, AccountStub *fromPrimary) {
		return SelectSignupInviteAccount(
			fromController,
			[&] {
				++authedLookups;
				return fromAuthed;
			},
			[&] {
				++primaryLookups;
				return fromPrimary;
			});
	};

	CHECK(select(&controller, &authed, &primary) == &controller);
	CHECK_EQ(authedLookups, 0);
	CHECK_EQ(primaryLookups, 0);
	CHECK(select(nullptr, &authed, &primary) == &authed);
	CHECK_EQ(primaryLookups, 0);
	CHECK(select(nullptr, nullptr, &primary) == &primary);
	CHECK(select(nullptr, nullptr, nullptr) == nullptr);
	primary.pending = false;
	CHECK(select(nullptr, nullptr, &primary) == nullptr);
	primary.wipe = true;
	CHECK(select(nullptr, nullptr, &primary) == &primary);
}

TEST_CASE(AddingAccountDoesNotReusePendingSession) {
	using Main::details::CanReuseAccountForAdding;

	CHECK(CanReuseAccountForAdding(false, false, false, true, false));
	CHECK(!CanReuseAccountForAdding(false, true, false, true, false));
	CHECK(!CanReuseAccountForAdding(true, false, false, true, false));
	CHECK(!CanReuseAccountForAdding(false, false, false, false, false));
	CHECK(!CanReuseAccountForAdding(false, false, false, true, true));
}

TEST_CASE(NeitherSelectorPicksSlotWithExpectedServerWipe) {
	using Main::details::CanReuseAccountForAdding;
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SignupInviteSlot;

	CHECK(!CanReuseAccountForAdding(false, false, true, true, false));

	auto slots = std::vector<SignupInviteSlot>{
		{.wipeExpected = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	if (selected) {
		CHECK(*selected == 1U);
	}
	slots.pop_back();
	CHECK(!SelectSignupInviteSlot(slots).has_value());
}

TEST_CASE(SignupInviteMayBeRetainedOnlyBeforeEnrollmentOrOnDefaultOrigin) {
	using Main::details::CanReceiveDefaultServerSignupInvite;

	CHECK(CanReceiveDefaultServerSignupInvite(false, false, false));
	CHECK(CanReceiveDefaultServerSignupInvite(true, true, false));
	CHECK(!CanReceiveDefaultServerSignupInvite(true, false, false));
	CHECK(!CanReceiveDefaultServerSignupInvite(false, false, true));
}

TEST_CASE(SignupInviteSlotReuseDeliversSecretToOpenPrimaryIntro) {
	using Main::details::DeliverSignupInviteToIntro;
	using Main::details::SelectSignupInviteSlot;
	using Main::details::SelectSignupInviteWindow;
	using Main::details::SignupInviteSlot;
	struct IntroStub {
		QString secret;
		bool hasIntro() const { return true; }
		bool setSignupInviteSecret(const QString &value) {
			secret = value;
			return true;
		}
	};
	struct AccountStub {
		QString pendingInvite;
		void setPendingSignupInvite(const QString &value) {
			pendingInvite = value;
		}
	};

	const auto slots = std::vector<SignupInviteSlot>{
		{.hasSession = true, .sameEnvironment = true, .defaultServer = true},
		{.sameEnvironment = true, .defaultServer = true},
	};
	const auto selected = SelectSignupInviteSlot(slots);
	CHECK(selected.has_value());
	auto primaryWindow = IntroStub();
	auto primaryWindowLookups = 0;
	const auto window = SelectSignupInviteWindow(
		static_cast<IntroStub *>(nullptr), true, [&] {
			++primaryWindowLookups;
			return &primaryWindow;
		});
	CHECK(window == &primaryWindow);
	CHECK_EQ(primaryWindowLookups, 1);
	const auto secret = u"signup-secret"_q;
	auto account = AccountStub();
	if (selected && window) {
		CHECK(*selected == 1U);
		DeliverSignupInviteToIntro(
			false, window->hasIntro(),
			[&] { return window->setSignupInviteSecret(secret); },
			[&] { account.setPendingSignupInvite(secret); });
	}
	CHECK_EQ(primaryWindow.secret, secret);
	CHECK(account.pendingInvite.isEmpty());
}

TEST_CASE(SignupInviteQueuesWhenNoIntroIsOpen) {
	using Main::details::DeliverSignupInviteToIntro;

	auto liveIntroCalled = false;
	auto pendingInvite = QString();
	DeliverSignupInviteToIntro(
		false, false,
		[&] {
			liveIntroCalled = true;
			return false;
		},
		[&] { pendingInvite = u"signup-secret"_q; });
	CHECK(!liveIntroCalled);
	CHECK_EQ(pendingInvite, u"signup-secret"_q);
}
