/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/integration.h"
#include "ui/main_queue_processor.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QResource>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QtPlugin>
#ifdef Q_OS_LINUX
#include <QtWidgets/QApplication>
#endif // Q_OS_LINUX

#include <cstdio>
#include <mutex>
#include <string_view>
#include <vector>

#ifdef Q_OS_LINUX
Q_IMPORT_PLUGIN(QOffscreenIntegrationPlugin)
#endif // Q_OS_LINUX

namespace Test::Unit {
namespace {

struct Case {
	const char *name = nullptr;
	std::function<void()> body;
};

// Function-local so registration from another translation unit cannot
// run before the container is constructed.
std::vector<Case> &Cases() {
	static auto result = std::vector<Case>();
	return result;
}

int CurrentFailures = 0;
int TotalFailures = 0;
std::mutex CapturedLogMutex;
bool CaptureLogs = false;
QStringList CapturedLogMessages;

class Integration final : public base::Integration {
public:
	using base::Integration::Integration;

	void enterFromEventLoop(FnMut<void()> &&method) override {
		method();
	}
	bool logSkipDebug() override {
		const auto lock = std::lock_guard(CapturedLogMutex);
		return !CaptureLogs;
	}
	void logMessageDebug(const QString &message) override {
		const auto lock = std::lock_guard(CapturedLogMutex);
		if (CaptureLogs) {
			CapturedLogMessages.push_back(message);
		}
	}
	void logMessage(const QString &message) override {
		const auto lock = std::lock_guard(CapturedLogMutex);
		if (CaptureLogs) {
			CapturedLogMessages.push_back(message);
		}
	}
};

} // namespace

Registrar::Registrar(const char *name, std::function<void()> body) {
	Cases().push_back({ name, std::move(body) });
}

void Fail(const char *file, int line, const QString &what) {
	++CurrentFailures;
	++TotalFailures;
	std::fprintf(
		stderr,
		"    %s:%d: %s\n",
		file,
		line,
		what.toUtf8().constData());
}

void ClearCapturedLogs() {
	const auto lock = std::lock_guard(CapturedLogMutex);
	CapturedLogMessages.clear();
	CaptureLogs = true;
}

QString TakeCapturedLogs() {
	const auto lock = std::lock_guard(CapturedLogMutex);
	const auto result = CapturedLogMessages.join(u'\n');
	CapturedLogMessages.clear();
	CaptureLogs = false;
	return result;
}

QString Describe(qint64 value) {
	return QString::number(value);
}

QString Describe(quint64 value) {
	return QString::number(value);
}

QString Describe(int value) {
	return QString::number(value);
}

QString Describe(bool value) {
	return value ? u"true"_q : u"false"_q;
}

QString Describe(const QString &value) {
	return '"' + value + '"';
}

QString Describe(const std::string &value) {
	return Describe(QString::fromStdString(value));
}

QString Describe(const QByteArray &value) {
	return u"%1 bytes: %2"_q
		.arg(value.size())
		.arg(QString::fromLatin1(value.toHex()));
}

} // namespace Test::Unit

int main(int argc, char *argv[]) {
	auto selectedCase = std::string_view();
	if (argc != 1) {
		if (argc != 3
			|| std::string_view(argv[1]) != "--case"
			|| argv[2][0] == '\0') {
			std::fprintf(stderr, "Usage: %s [--case <exact-name>]\n", argv[0]);
			return 2;
		}
		selectedCase = argv[2];
	}
#ifdef Q_OS_LINUX
	qputenv("QT_QPA_PLATFORM", "offscreen");
	auto app = QApplication(argc, argv);
#else
	auto app = QCoreApplication(argc, argv);
#endif // Q_OS_LINUX

#ifdef Q_OS_MAC
	const auto resources = QCoreApplication::applicationDirPath()
		+ QStringLiteral("/test_unit.rcc");
	const auto resourcesBytes = resources.toLocal8Bit();
	if (!QResource::registerResource(resources)) {
		std::fprintf(
			stderr,
			"Could not register unit test resources at %s\n",
			resourcesBytes.constData());
		return 1;
	}
#endif // Q_OS_MAC

	auto integration = Test::Unit::Integration(argc, argv);
	base::Integration::Set(&integration);

	// crl::on_main callbacks (storage write completions, for one) only run
	// once a processor drains the main queue, and only one may exist.
	auto mainQueue = Ui::MainQueueProcessor();

	auto failed = 0;
	auto &cases = Test::Unit::Cases();

	// Registration is a side effect of a file being in the target's source
	// list, so dropping that file — an edit, a bad conflict resolution —
	// leaves a binary that builds, runs nothing and exits 0. That is a
	// green tick with no coverage behind it, which is worse than no
	// harness at all, so having no cases is itself a failure.
	if (cases.empty()) {
		std::fprintf(
			stderr,
			"No test cases registered. The binary built but covers "
			"nothing — check the source list in tests_unit.cmake.\n");
		return 1;
	}

	auto selectedCases = 0;
	for (const auto &entry : cases) {
		if (!selectedCase.empty() && selectedCase != entry.name) {
			continue;
		}
		++selectedCases;
		Test::Unit::CurrentFailures = 0;
		// Named before it runs rather than after it returns: an Expects or
		// Assert inside the code under test aborts the process, and that
		// is precisely when the log has to say which case was in flight.
		std::fprintf(stderr, "run  %s\n", entry.name);
		entry.body();
		if (Test::Unit::CurrentFailures) {
			++failed;
			std::fprintf(stderr, "FAIL %s\n", entry.name);
		} else {
			std::fprintf(stderr, "ok   %s\n", entry.name);
		}
	}
	if (!selectedCases) {
		std::fprintf(
			stderr,
			"No test case named %s is registered.\n",
			selectedCase.data());
	}
	std::fprintf(
		stderr,
		"\n%d case(s), %d failed, %d failed check(s).\n",
		selectedCases,
		failed,
		Test::Unit::TotalFailures);
	return (failed || !selectedCases) ? 1 : 0;
}
