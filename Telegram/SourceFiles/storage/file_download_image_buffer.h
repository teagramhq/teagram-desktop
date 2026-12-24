/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>

namespace Storage::details {

// The result may point into "data", so it must not outlive it.
[[nodiscard]] inline QByteArray ImageReadBuffer(const QByteArray &data,
												int64 loadSize) {
	return (loadSize > 0 && loadSize < data.size())
			   ? QByteArray::fromRawData(data.data(), loadSize)
			   : data;
}

} // namespace Storage::details
