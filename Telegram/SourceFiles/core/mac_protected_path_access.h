/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/mac_protected_path_runtime.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

#include <functional>
#include <optional>
#include <utility>

namespace Core::MacProtectedPath {

#ifdef TDESKTOP_UNIT_TESTS
using ExternalPathChecker
	= std::function<bool(Operation, const QString &, const char *)>;

inline const ExternalPathChecker *&ExternalPathCheckerForTesting() {
	static thread_local const ExternalPathChecker *checker = nullptr;
	return checker;
}

class ScopedExternalPathCheckerForTesting final {
  public:
	explicit ScopedExternalPathCheckerForTesting(ExternalPathChecker checker)
		: _checker(std::move(checker)),
		  _previous(ExternalPathCheckerForTesting()) {
		ExternalPathCheckerForTesting() = &_checker;
	}

	~ScopedExternalPathCheckerForTesting() {
		ExternalPathCheckerForTesting() = _previous;
	}

	ScopedExternalPathCheckerForTesting(
		const ScopedExternalPathCheckerForTesting &) = delete;
	ScopedExternalPathCheckerForTesting &
	operator=(const ScopedExternalPathCheckerForTesting &) = delete;

  private:
	ExternalPathChecker _checker;
	const ExternalPathChecker *_previous = nullptr;
};

inline const ExternalPathChecker *&PathCheckerForTesting() {
	static thread_local const ExternalPathChecker *checker = nullptr;
	return checker;
}

class ScopedPathCheckerForTesting final {
  public:
	explicit ScopedPathCheckerForTesting(ExternalPathChecker checker)
		: _checker(std::move(checker)), _previous(PathCheckerForTesting()) {
		PathCheckerForTesting() = &_checker;
	}

	~ScopedPathCheckerForTesting() { PathCheckerForTesting() = _previous; }

	ScopedPathCheckerForTesting(const ScopedPathCheckerForTesting &) = delete;
	ScopedPathCheckerForTesting &operator=(const ScopedPathCheckerForTesting &)
		= delete;

  private:
	ExternalPathChecker _checker;
	const ExternalPathChecker *_previous = nullptr;
};
#endif // TDESKTOP_UNIT_TESTS

[[nodiscard]] inline bool CheckExternalPathForUse(Operation operation,
												  const QString &path,
												  const char *callsite) {
#ifdef TDESKTOP_UNIT_TESTS
	if (const auto checker = ExternalPathCheckerForTesting()) {
		return (*checker)(operation, path, callsite);
	}
#endif // TDESKTOP_UNIT_TESTS
	return CheckExternalPath(operation, path, callsite);
}

[[nodiscard]] inline bool CheckPathForUse(Operation operation,
										  const QString &path,
										  const char *callsite) {
#ifdef TDESKTOP_UNIT_TESTS
	if (const auto checker = PathCheckerForTesting()) {
		return (*checker)(operation, path, callsite);
	}
#endif // TDESKTOP_UNIT_TESTS
	return CheckPath(operation, path, callsite);
}

[[nodiscard]] inline std::optional<QString>
LocalFilePathFromUrl(const QString &url) {
	const auto parsed = QUrl(url);
	if (!parsed.isLocalFile() || !parsed.host().isEmpty()) {
		return std::nullopt;
	}
	const auto path = parsed.toLocalFile();
	return path.isEmpty() || path.startsWith(u"//"_q)
			   ? std::nullopt
			   : std::make_optional(path);
}

enum class FileUrlDispatchResult {
	NotFileUrl,
	Refused,
	Dispatched,
};

template <typename Dispatch>
[[nodiscard]] bool
DispatchExternalPathIfAllowed(Operation operation, const QString &path,
							  const char *callsite, Dispatch &&dispatch) {
	if (!CheckExternalPathForUse(operation, path, callsite)) {
		return false;
	}
	std::forward<Dispatch>(dispatch)();
	return true;
}

template <typename Dispatch>
[[nodiscard]] FileUrlDispatchResult
DispatchFileUrlIfAllowed(const QString &url, const char *callsite,
						 bool rejectInvalidLocalFileUrl, Dispatch &&dispatch) {
	if (QUrl(url).scheme() != u"file"_q) {
		return FileUrlDispatchResult::NotFileUrl;
	}
	const auto path = LocalFilePathFromUrl(url);
	if (!path) {
		if (rejectInvalidLocalFileUrl) {
			return FileUrlDispatchResult::Refused;
		}
		std::forward<Dispatch>(dispatch)();
		return FileUrlDispatchResult::Dispatched;
	}
	if (!CheckExternalPathForUse(Operation::Open, *path, callsite)) {
		return FileUrlDispatchResult::Refused;
	}
	std::forward<Dispatch>(dispatch)();
	return FileUrlDispatchResult::Dispatched;
}

template <typename Checker, typename Prepare>
[[nodiscard]] bool
PrepareExternalDirectoryIfAllowed(const QString &path, const char *callsite,
								  Checker &&checker, Prepare &&prepare) {
	return !path.isEmpty() && checker(Operation::Mkdir, path, callsite)
		   && checker(Operation::OpenDir, path, callsite)
		   && std::forward<Prepare>(prepare)();
}

[[nodiscard]] inline bool
SameCleanPathAfterUnicodeNormalization(const QString &left,
									   const QString &right) {
	return QDir::cleanPath(left).normalized(QString::NormalizationForm_D)
		   == QDir::cleanPath(right).normalized(QString::NormalizationForm_D);
}

template <typename Checker, typename IsRegularFile, typename Completion>
[[nodiscard]] bool CompleteWebViewFileInputSelectionIfAllowed(
	const QStringList &paths, Checker &&checker, bool requireRegularFiles,
	IsRegularFile &&isRegularFile, Completion &&completion) {
	if (paths.isEmpty()) {
		return false;
	}
	auto allowed = true;
	for (const auto &path : paths) {
		const auto pathAllowed
			= !path.isEmpty() && checker(path)
			  && (!requireRegularFiles || isRegularFile(path));
		allowed = pathAllowed && allowed;
	}
	if (!allowed) {
		return false;
	}
	std::forward<Completion>(completion)(paths);
	return true;
}

template <typename Dispatch>
[[nodiscard]] bool DispatchCustomAppIconIfAllowed(const QString &source,
												  const char *callsite,
												  Dispatch &&dispatch) {
	const auto check = [&](Operation operation, const QString &path) {
		return CheckExternalPathForUse(operation, path, callsite);
	};
	if (!source.isEmpty() && !check(Operation::Read, source)) {
		return false;
	}
	const auto bundle
		= QDir::cleanPath(QCoreApplication::applicationDirPath() + u"/../.."_q);
	const auto icon = bundle + u"/Icon\r"_q;
	const auto temporary = QDir::tempPath();
	if (!check(Operation::Read, bundle) || !check(Operation::Write, bundle)
		|| !check(Operation::Read, icon) || !check(Operation::Write, icon)
		|| !check(Operation::OpenDir, temporary)
		|| !check(Operation::Write, temporary)) {
		return false;
	}
	std::forward<Dispatch>(dispatch)();
	return true;
}

class PersistedExternalPath final {
  public:
	explicit PersistedExternalPath(QString stored)
		: _stored(std::move(stored)) {}

	[[nodiscard]] const QString &stored() const { return _stored; }

	template <typename Checker>
	[[nodiscard]] bool allowed(Operation operation, const char *callsite,
							   Checker &&checker) const {
		return _stored.isEmpty()
			   || std::forward<Checker>(checker)(operation, _stored, callsite);
	}

	[[nodiscard]] bool allowed(Operation operation,
							   const char *callsite) const {
		return allowed(
			operation, callsite,
			[](Operation checkedOperation, const QString &checkedPath,
			   const char *checkedCallsite) {
				return CheckExternalPathForUse(checkedOperation, checkedPath,
											   checkedCallsite);
			});
	}

	template <typename Checker>
	[[nodiscard]] QString forUse(Operation operation, const char *callsite,
								 Checker &&checker) const {
		return allowed(operation, callsite, std::forward<Checker>(checker))
				   ? _stored
				   : QString();
	}

	[[nodiscard]] QString forUse(Operation operation,
								 const char *callsite) const {
		return allowed(operation, callsite) ? _stored : QString();
	}

  private:
	QString _stored;
};

template <typename Checker>
[[nodiscard]] bool OpenExternalFile(QFile &file, QIODevice::OpenMode mode,
									Operation operation, const char *callsite,
									Checker &&checker) {
	const auto path = file.fileName();
	return !path.isEmpty()
		   && PersistedExternalPath(path).allowed(
			   operation, callsite, std::forward<Checker>(checker))
		   && file.open(mode);
}

[[nodiscard]] inline bool OpenExternalFile(QFile &file,
										   QIODevice::OpenMode mode,
										   Operation operation,
										   const char *callsite) {
	return OpenExternalFile(
		file, mode, operation, callsite,
		[](Operation checkedOperation, const QString &checkedPath,
		   const char *checkedCallsite) {
			return CheckExternalPathForUse(checkedOperation, checkedPath,
										   checkedCallsite);
		});
}

template <typename Checker>
[[nodiscard]] bool RemoveExternalFile(QFile &file, const char *callsite,
									  Checker &&checker) {
	const auto path = file.fileName();
	return !path.isEmpty()
		   && PersistedExternalPath(path).allowed(
			   Operation::Unlink, callsite, std::forward<Checker>(checker))
		   && file.remove();
}

[[nodiscard]] inline bool RemoveExternalFile(QFile &file,
											 const char *callsite) {
	return RemoveExternalFile(
		file, callsite,
		[](Operation checkedOperation, const QString &checkedPath,
		   const char *checkedCallsite) {
			return CheckExternalPathForUse(checkedOperation, checkedPath,
										   checkedCallsite);
		});
}

} // namespace Core::MacProtectedPath
