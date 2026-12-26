/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "settings/sections/settings_local_passcode_leave.h"

#include "base/weak_qptr.h"

#include <QtCore/QObject>

#include <memory>

TEST_CASE(PasscodeSectionDestroyedByGoingBackKeepsLayerUntouched) {
	auto section = std::make_unique<QObject>();
	const auto weak = base::make_weak(section.get());
	auto hidden = 0;

	Settings::details::LeavePasscodeSection(
		weak, [&] { section = nullptr; }, [&] { ++hidden; });

	CHECK(section == nullptr);
	CHECK_EQ(hidden, 0);
}

TEST_CASE(PasscodeSectionSurvivingGoingBackHidesLayer) {
	const auto section = std::make_unique<QObject>();
	const auto weak = base::make_weak(section.get());
	auto wentBack = 0;
	auto hidden = 0;

	Settings::details::LeavePasscodeSection(
		weak, [&] { ++wentBack; }, [&] { ++hidden; });

	CHECK_EQ(wentBack, 1);
	CHECK_EQ(hidden, 1);
}
