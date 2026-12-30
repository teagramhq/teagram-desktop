/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace Main::details {

struct SignupInviteSlot {
	bool hasSession = false;
	bool sessionPending = false;
	bool wipeExpected = false;
	bool sameEnvironment = false;
	bool defaultServer = false;
	bool blocked = false;
};

template <typename ApplyToOpenIntro, typename QueueForIntro>
void DeliverSignupInviteToIntro(bool newWindow, bool hasOpenIntro,
								ApplyToOpenIntro &&applyToOpenIntro,
								QueueForIntro &&queueForIntro) {
	if (newWindow || !hasOpenIntro || !applyToOpenIntro()) {
		queueForIntro();
	}
}

template <typename Window, typename ActivePrimaryWindow>
[[nodiscard]] Window *
SelectSignupInviteWindow(Window *separateWindow, bool isActiveAccount,
						 ActivePrimaryWindow &&activePrimaryWindow) {
	if (separateWindow) {
		return separateWindow;
	}
	return isActiveAccount ? activePrimaryWindow() : nullptr;
}

template <typename Account, typename LastOrSomeAuthedAccount,
		  typename PrimaryAccount>
[[nodiscard]] Account *
SelectSignupInviteAccount(Account *controllerAccount,
						  LastOrSomeAuthedAccount &&lastOrSomeAuthedAccount,
						  PrimaryAccount &&primaryAccount) {
	if (controllerAccount) {
		return controllerAccount;
	} else if (Account *authed = lastOrSomeAuthedAccount()) {
		return authed;
	}
	Account *primary = primaryAccount();
	return (primary
			&& (primary->sessionPending() || primary->serverWipeExpected()))
			   ? primary
			   : nullptr;
}

// A slot with an expected server wipe is erased by the next restart, together
// with anything handed to it.
[[nodiscard]] constexpr bool CanReuseAccountForAdding(bool hasSession,
													  bool sessionPending,
													  bool wipeExpected,
													  bool sameEnvironment,
													  bool blocked) {
	return !hasSession && !sessionPending && !wipeExpected && sameEnvironment
		   && !blocked;
}

[[nodiscard]] constexpr bool
CanReceiveDefaultServerSignupInvite(bool hasCustomServer, bool defaultServer,
									bool blocked) {
	return !blocked && (!hasCustomServer || defaultServer);
}

[[nodiscard]] inline std::optional<std::size_t>
SelectSignupInviteSlot(const std::vector<SignupInviteSlot> &slots) {
	for (auto i = std::size_t(0); i != slots.size(); ++i) {
		const auto &slot = slots[i];
		if (CanReuseAccountForAdding(slot.hasSession, slot.sessionPending,
									 slot.wipeExpected, slot.sameEnvironment,
									 slot.blocked)
			&& slot.defaultServer) {
			return i;
		}
	}
	return std::nullopt;
}

} // namespace Main::details
