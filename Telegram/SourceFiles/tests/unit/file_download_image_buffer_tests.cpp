/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "storage/file_download_image_buffer.h"

#include <QtCore/QByteArray>

TEST_CASE(ImageReadBufferKeepsDataShorterThanLoadSize) {
	const auto data = QByteArray("abc");
	CHECK_EQ(Storage::details::ImageReadBuffer(data, 10), data);
}

TEST_CASE(ImageReadBufferKeepsDataEqualToLoadSize) {
	const auto data = QByteArray("abc");
	CHECK_EQ(Storage::details::ImageReadBuffer(data, 3), data);
}

TEST_CASE(ImageReadBufferCutsDataLongerThanLoadSize) {
	const auto data = QByteArray("abcdef");
	CHECK_EQ(Storage::details::ImageReadBuffer(data, 3), QByteArray("abc"));
	CHECK_EQ(Storage::details::ImageReadBuffer(data, 0), data);
}
