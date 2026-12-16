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
	Type readPref(std::string_view key, Other &&fallback = Type()) {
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
	auto profile = ExternalControlPreferences();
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

TEST_CASE(FreshProfileAsksWindowConsentBeforeExpanded) {
	auto profile = ExternalControlPreferences();
	auto consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(Core::details::NextConsentPrompt(consent)
		  == Core::details::ConsentPrompt::Window);

	profile
		.values[std::string(Core::details::kWindowAutomationConsentPreference)]
		= true;
	consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(Core::details::NextConsentPrompt(consent)
		  == Core::details::ConsentPrompt::Expanded);
}

TEST_CASE(ExpandedConsentAloneStillAsksWindowConsentFirst) {
	auto profile = ExternalControlPreferences();
	profile.values[std::string(
		Core::details::kExpandedAutomationConsentPreference)] = true;
	const auto consent = Core::details::ReadExternalControlConsent(profile);
	CHECK(Core::details::NextConsentPrompt(consent)
		  == Core::details::ConsentPrompt::Window);
}

TEST_CASE(MissingWindowReportsWhyAutomationConsentWasNotShown) {
	using Core::details::ConsentPrompt;
	CHECK_EQ(
		Core::details::ExternalControlConsentError(ConsentPrompt::Window, false)
			.toString(),
		u"no Teagram window is open; open one to enable automation"_q);
	CHECK_EQ(Core::details::ExternalControlConsentError(ConsentPrompt::Expanded,
														false)
				 .toString(),
			 u"no Teagram window is open; open one to enable automation"_q);
}
