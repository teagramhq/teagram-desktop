/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/mtproto_dc_options.h"

#include <string>

namespace Intro::details {

template <typename UserIdentity>
[[nodiscard]] bool CanReuseExistingAccount(
	MTP::Environment currentEnvironment, const UserIdentity &currentUser,
	const std::string &currentServerIdentity,
	MTP::Environment existingEnvironment, const UserIdentity &existingUser,
	const std::string &existingServerIdentity) {
	return !currentServerIdentity.empty()
		   && (currentEnvironment == existingEnvironment)
		   && (currentUser == existingUser)
		   && (currentServerIdentity == existingServerIdentity);
}

} // namespace Intro::details
