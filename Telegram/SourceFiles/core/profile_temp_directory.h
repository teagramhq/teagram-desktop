/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

namespace Core::details {

[[nodiscard]] inline bool ensureProfileTempDirectory(const QString &path) {
	const auto initial = QFileInfo(path);
	if (initial.isSymLink() || (initial.exists() && !initial.isDir())) {
		return false;
	}
	if (!initial.exists() && !QDir().mkpath(path)) {
		return false;
	}
	const auto verified = QFileInfo(path);
	return verified.exists() && verified.isDir() && !verified.isSymLink();
}

[[nodiscard]] inline bool removeStaleProfileTempFiles(const QString &path,
													  const QDateTime &stale) {
	const auto directory = QFileInfo(path);
	if (!directory.exists() || !directory.isDir() || directory.isSymLink()) {
		return false;
	}
	const auto entries
		= QDir(path).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
	for (const auto &entry : entries) {
		if (entry.lastModified() < stale) {
			QFile::remove(entry.absoluteFilePath());
		}
	}
	return true;
}

} // namespace Core::details
