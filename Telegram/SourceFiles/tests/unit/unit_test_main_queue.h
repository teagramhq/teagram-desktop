/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/main_queue_processor.h"

namespace Tests {

// crl::on_main drops its callable until a main queue processor exists, and
// only one processor may exist per process. Every unit test that needs
// crl::on_main to run on the Qt event loop shares this one instance.
inline void EnsureUnitTestMainQueue() {
	static auto mainQueue = Ui::MainQueueProcessor();
}

} // namespace Tests
