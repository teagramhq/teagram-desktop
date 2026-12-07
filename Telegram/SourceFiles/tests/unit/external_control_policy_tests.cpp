/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "core/external_control_policy.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace {

struct ExternalControlPreferences {
	std::map<std::string, bool> values;

	template <typename Type, typename Other = Type>
	Type readPref(std::string_view key, Other &&fallback = Type()) const {
		const auto i = values.find(std::string(key));
		return (i == values.end()) ? Type(std::forward<Other>(fallback))
								   : Type(i->second);
	}
};

} // namespace

TEST_CASE(ExistingWindowConsentDoesNotGrantExpandedExternalControl) {
	auto profile = ExternalControlPreferences();
	profile
		.values[std::string(Core::details::kWindowAutomationConsentPreference)]
		= true;
	const auto consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(consent.window);
	CHECK(!consent.expanded);
	CHECK(Core::details::ExternalControlAllowed(u"windows", consent));
	CHECK(!Core::details::ExternalControlAllowed(u"lock", consent));
	CHECK(!Core::details::ExternalControlAllowed(u"proxies", consent));
	CHECK(!Core::details::ExternalControlAllowed(u"theme-apply:/tmp/theme",
												 consent));
}

TEST_CASE(FreshProfileNeedsConsentAndCanAlwaysRevokeIt) {
	const auto profile = ExternalControlPreferences();
	const auto consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(!Core::details::ExternalControlAllowed(u"windows", consent));
	CHECK(!Core::details::ExternalControlAllowed(u"proxy-add:link", consent));
	CHECK(Core::details::ExternalControlAllowed(u"automation-off", consent));
}

TEST_CASE(FreshExpandedConsentAllowsProxyThemeAndLockCommands) {
	auto profile = ExternalControlPreferences();
	profile
		.values[std::string(Core::details::kWindowAutomationConsentPreference)]
		= true;
	profile.values[std::string(
		Core::details::kExpandedAutomationConsentPreference)] = true;
	const auto consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(Core::details::ExternalControlAllowed(u"proxy-next", consent));
	CHECK(Core::details::ExternalControlAllowed(u"theme-reset", consent));
	CHECK(Core::details::ExternalControlAllowed(u"lock", consent));
}
