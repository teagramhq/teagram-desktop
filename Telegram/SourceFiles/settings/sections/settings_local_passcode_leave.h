/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Settings::details {

template <typename Weak, typename GoBack, typename HideLayer>
void LeavePasscodeSection(const Weak &section, GoBack &&goBack,
						  HideLayer &&hideLayer) {
	if (section) {
		goBack();
	}
	// Going back can destroy the section before this returns.
	if (section) {
		hideLayer();
	}
}

} // namespace Settings::details
