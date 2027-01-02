/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "core/profile_temp_directory.h"

#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

TEST_CASE(ProfileTempCleanupDoesNotFollowRedirectedDirectories) {
	auto profile = QTemporaryDir();
	auto outside = QTemporaryDir();
	CHECK(profile.isValid());
	CHECK(outside.isValid());
	if (!profile.isValid() || !outside.isValid()) {
		return;
	}

	const auto stale = QDateTime::currentDateTime().addSecs(1);
	for (const auto &name : {u"tdarchive"_q, u"tdtranscode"_q}) {
		const auto redirected = profile.filePath(name);
		const auto oldFile = outside.filePath(name + u"-old.zip"_q);
		auto file = QFile(oldFile);
		const auto opened = file.open(QIODevice::WriteOnly);
		CHECK(opened);
		if (!opened) {
			return;
		}
		file.close();

		const auto linked = QFile::link(outside.path(), redirected);
		CHECK(linked);
		if (!linked) {
			return;
		}
		CHECK(QFileInfo(redirected).isSymLink());
		CHECK(!Core::details::ensureProfileTempDirectory(redirected));
		CHECK(!Core::details::removeStaleProfileTempFiles(redirected, stale));
		CHECK(QFile::exists(oldFile));
	}
}
