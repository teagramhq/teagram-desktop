/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QStringView>

#include <string_view>

namespace Core::details {

inline constexpr auto kWindowAutomationConsentPreference
	= std::string_view("automation.enabled");
inline constexpr auto kExpandedAutomationConsentPreference
	= std::string_view("automation.expanded.enabled");

struct ExternalControlConsent {
	bool window = false;
	bool expanded = false;
};

template <typename Settings>
[[nodiscard]] ExternalControlConsent
ReadExternalControlConsent(Settings &settings) {
	return {
		.window = settings.template readPref<bool>(
			kWindowAutomationConsentPreference, false),
		.expanded = settings.template readPref<bool>(
			kExpandedAutomationConsentPreference, false),
	};
}

[[nodiscard]] inline bool
RequiresExpandedAutomationConsent(QStringView command) {
	return (command == u"lock") || (command == u"proxies")
		   || command.startsWith(u"proxy-add:")
		   || command.startsWith(u"proxy-remove:")
		   || command.startsWith(u"proxy-use:") || (command == u"proxy-next")
		   || (command == u"proxy-toggle") || (command == u"theme")
		   || command.startsWith(u"theme-apply:")
		   || (command == u"theme-reset");
}

[[nodiscard]] inline bool
ExternalControlAllowed(QStringView command, ExternalControlConsent consent) {
	return (command == u"automation-off")
		   || (consent.window
			   && (!RequiresExpandedAutomationConsent(command)
				   || consent.expanded));
}

enum class ConsentPrompt {
	Window,
	Expanded,
};

// WHY: expanded access is only granted on top of window access.
[[nodiscard]] inline ConsentPrompt
NextConsentPrompt(ExternalControlConsent consent) {
	return consent.window ? ConsentPrompt::Expanded : ConsentPrompt::Window;
}

[[nodiscard]] inline QStringView
ExternalControlConsentError(ConsentPrompt prompt, bool promptShown) {
	if (!promptShown) {
		return u"no Teagram window is open; open one to enable automation";
	}
	return (prompt == ConsentPrompt::Window)
			   ? u"window automation is disabled; confirm in the Teagram "
				 u"window "
				 u"to enable"
			   : u"expanded local automation is disabled; confirm in the "
				 u"Teagram "
				 u"window to enable";
}

} // namespace Core::details
