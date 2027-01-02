/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "storage/storage_domain.h"

#include <string>

TEST_CASE(StartupKeepsSameUserAcrossServers) {
	using Storage::details::AccountStartupSelector;

	auto selector = AccountStartupSelector();
	CHECK(selector.keep(7, std::string(), false, false));
	CHECK(selector.keep(7, std::string("a.example|443|1"), false, false));
	CHECK(!selector.keep(7, std::string("a.example|443|1"), false, false));
	CHECK(selector.keep(7, std::string("b.example|443|2"), false, true));
	CHECK(!selector.empty());
}

TEST_CASE(StartupKeepsEveryAccountWhoseServerIsUnknown) {
	using Storage::details::AccountStartupSelector;

	auto selector = AccountStartupSelector();
	CHECK(selector.keep(7, std::string(), false, false));
	CHECK(selector.keep(7, std::string(), false, true));
}

TEST_CASE(StartupKeepsPendingReenrollmentWhateverItsServer) {
	using Storage::details::AccountStartupSelector;

	auto selector = AccountStartupSelector();
	CHECK(selector.keep(7, std::string("a.example|443|1"), true, false));
	CHECK(selector.keep(7, std::string("a.example|443|1"), true, true));
	CHECK(!selector.keep(7, std::string("a.example|443|1"), false, true));
}
