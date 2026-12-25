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

// A pending primary account has no session yet, so neither of the earlier
// sources returns it.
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
	return (primary && primary->sessionPending()) ? primary : nullptr;
}

[[nodiscard]] constexpr bool CanReuseAccountForAdding(bool hasSession,
													  bool sessionPending,
													  bool sameEnvironment) {
	return !hasSession && !sessionPending && sameEnvironment;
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
		if (!slot.hasSession && !slot.sessionPending && slot.sameEnvironment
			&& slot.defaultServer && !slot.blocked) {
			return i;
		}
	}
	return std::nullopt;
}

} // namespace Main::details
