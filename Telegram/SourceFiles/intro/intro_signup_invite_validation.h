/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

#include <optional>

namespace MTP {
struct CustomServer;
} // namespace MTP

namespace Intro::details {

enum class InviteSignInFailure {
	Unusable,
	UsernameCodeExpired,
	RegistrationClosed,
	FloodWait,
	Other,
};

[[nodiscard]] QString NormalizeInviteSecret(const QString &input);
[[nodiscard]] std::optional<QString> SignupInviteInputForServer(
	const QString &input, const std::optional<QString> &linkedServerSelection,
	const MTP::CustomServer &pin,
	const std::optional<QString> &signupInviteDestination,
	const QString &signupInviteOrigin);
[[nodiscard]] bool ShouldStartInviteStep(bool inviteMode, bool inviteRejected,
										 bool inviteProvided = false);
[[nodiscard]] InviteSignInFailure
ClassifyInviteSignInFailure(const QString &type, bool floodError);

} // namespace Intro::details
