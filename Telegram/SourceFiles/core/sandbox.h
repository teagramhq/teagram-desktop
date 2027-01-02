/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/mtproto_proxy_data.h"
#include "core/shutdown_loop.h"

#include <QtWidgets/QApplication>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <QtCore/QAbstractNativeEventFilter>

#ifdef Q_OS_MAC
#include <QtCore/QElapsedTimer>
#include <atomic>
#include <thread>
#endif // Q_OS_MAC

class QLockFile;
#ifdef Q_OS_MAC
class QWindow;
#endif // Q_OS_MAC

namespace Core {

extern const char kOptionDeadlockDetector[];

class UpdateChecker;
class Application;
class UiStallWatchdog;
class SingleInstanceLock;

class Sandbox final
	: public QApplication
	, private QAbstractNativeEventFilter {
private:
	auto createEventNestingLevel() {
		incrementEventNestingLevel();
		return gsl::finally([=] { decrementEventNestingLevel(); });
	}

public:
	Sandbox(int &argc, char **argv);

	Sandbox(const Sandbox &other) = delete;
	Sandbox &operator=(const Sandbox &other) = delete;

	int start();

	void refreshGlobalProxy();

	void postponeCall(FnMut<void()> &&callable);

	// Test-agent-only seam: runs every pending postponed call, and any
	// calls they queue, regardless of loop-nesting tags. No-op without
	// the -testagent switch. Call only from a top-level event context.
	void drainPostponedCalls();

	// Test-agent-only seam: while set, postponed calls queue but never
	// run at event unwinds. The harness brackets synthetic dispatch with
	// it and then drains explicitly. No-op without the -testagent switch.
	void setPostponedCallsDeferred(bool deferred);

	bool notify(QObject *receiver, QEvent *e) override;

	template <typename Callable>
	auto customEnterFromEventLoop(Callable &&callable) {
		registerEnterFromEventLoop();
		const auto wrap = createEventNestingLevel();
		return callable();
	}

	rpl::producer<> widgetUpdateRequests() const;

	MTP::ProxyData sandboxProxy() const;

	static Sandbox &Instance() {
		Expects(QCoreApplication::instance() != nullptr);

		return *static_cast<Sandbox*>(QCoreApplication::instance());
	}
	static void QuitWhenStarted();
	static void NotifySystemShuttingDown();

	~Sandbox();

protected:
	bool event(QEvent *e) override;

private:
	struct LocalClient {
		QLocalSocket *socket = nullptr;
		QByteArray buffer;
		bool externalUrlReceived = false;
	};
	typedef QList<LocalClient> LocalClients;

	struct PostponedCall {
		int loopNestingLevel = 0;
		FnMut<void()> callable;
	};

	void closeApplication(); // will be done in aboutToQuit()
	void finishCloseApplication();
	void checkForQuit(); // will be done in exec()
	void checkForEmptyLoopNestingLevel();
	void registerEnterFromEventLoop();
	void incrementEventNestingLevel();
	void decrementEventNestingLevel();
#ifdef Q_OS_MAC
	void startFontDatabaseWarmup();
#endif // Q_OS_MAC
	bool nativeEventFilter(
		const QByteArray &eventType,
		void *message,
		native_event_filter_result *result) override;
	void processPostponedCalls(int level);
	void singleInstanceChecked();
	void launchApplication();
	void setupScreenScale();

	// Return window id for activation.
	uint64 execExternal(const QString &cmd);

	// Single instance application
	void socketConnected();
	void socketError(QLocalSocket::LocalSocketError e);
	void afterSingleInstanceStarted();
	void socketDisconnected();
	void retrySingleInstance(bool immediate = false);
	void showSingleInstanceError(QString diagnostic = QString(),
								 QString refusedOperation = QString());
	void socketWritten(qint64 bytes);
	void socketReading();
	void newInstanceConnected();
	int stopRunningInstance();

	void readClients();
	void removeClients();

	QEventLoopLocker _eventLoopLocker;
	const Qt::HANDLE _mainThreadId = nullptr;
	int _eventNestingLevel = 0;
	int _loopNestingLevel = 0;
	std::vector<int> _previousLoopNestingLevels;
	std::vector<PostponedCall> _postponedCalls;
	bool _postponedCallsDeferred = false;

	std::unique_ptr<Application> _application;
	bool _closingApplication = false;
	ShutdownLoop _shutdownLoop;

	QString _localServerName, _localSocketReadData;
	// Destroy the listener before releasing ownership of its profile.
	std::unique_ptr<SingleInstanceLock> _singleInstanceLock;
#ifdef Q_OS_LINUX
	QString _singleInstanceProfileLockIdentity;
	bool _singleInstanceProfileLockSnap = false;
#endif // Q_OS_LINUX
	QLocalServer _localServer;
	QLocalSocket _localSocket;
	LocalClients _localClients;
	std::unique_ptr<QLockFile> _lockFile;
	bool _secondInstance = false;
	bool _retryingSingleInstance = false;
	bool _singleInstanceRetryScheduled = false;
	int _singleInstanceRetries = 0;
	int _unexpectedSingleInstanceErrors = 0;
	bool _started = false;
	static bool QuitOnStartRequested;
	static bool SystemShuttingDown;

	std::unique_ptr<UpdateChecker> _updateChecker;

	QByteArray _lastCrashDump;
	MTP::ProxyData _sandboxProxy;

	rpl::event_stream<> _widgetUpdateRequests;

	std::unique_ptr<QThread> _deadlockDetector;
	std::unique_ptr<UiStallWatchdog> _uiStallWatchdog;

	rpl::lifetime _lifetime;

#ifdef Q_OS_MAC
	QElapsedTimer _fontStartupTimer;
	bool _fontDatabaseWarmupStarted = false;
	bool _fontDatabaseWarmupDone = false;
	bool _fontDatabaseWarmupSucceeded = false;
	bool _launchAfterFontDatabaseWarmup = false;
	bool _applicationCreated = false;
	bool _profileWriteRequested = false;
	bool _profileWritable = false;
	std::atomic_bool _fontStartupQuitObserved = false;
	std::atomic_bool _fontEnumerationOverlapped = false;
	std::unique_ptr<QWindow> _fontStartupWindow;
	std::thread _fontDatabaseWarmupThread;
#endif // Q_OS_MAC
};

} // namespace Core
