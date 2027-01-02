/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mac/specific_mac_p.h"

#include "base/debug_log.h"
#include "base/platform/base_platform_info.h"
#include "base/platform/mac/base_utilities_mac.h"
#include "base/timer.h"
#include "calls/calls_instance.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/teagram_icon_choice.h"
#include "core/crash_reports.h"
#include "core/mac_protected_path_access.h"
#include "core/mac_protected_path_runtime.h"
#include "core/sandbox.h"
#include "core/version.h"
#include "media/audio/media_audio.h"
#include "menu/menu_dock.h"
#include "platform/platform_specific.h"
#include "storage/localstorage.h"
#include "window/window_controller.h"
#include "mainwidget.h"
#include "mainwindow.h"

#include "styles/style_window.h"

#include <QtGui/QImage>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QMenu>
#if __has_include(<QtCore/QOperatingSystemVersion>)
#include <QtCore/QOperatingSystemVersion>
#endif // __has_include(<QtCore/QOperatingSystemVersion>)
#include <Cocoa/Cocoa.h>
#include <CoreFoundation/CFURL.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hidsystem/ev_keymap.h>

// Needs QImage, so it goes after the Qt headers.
#include "base/platform/base_platform_custom_app_icon.h"

using Platform::Q2NSString;
using Platform::NS2QString;

namespace {

constexpr auto kIgnoreActivationTimeoutMs = 500;
constexpr auto kIgnoreNextActivationTimeoutMs = 1500;

void SetupDockMenu() {
	static const auto DockMenu = std::make_unique<QMenu>();
	QObject::connect(DockMenu.get(), &QMenu::aboutToShow, [] {
		Menu::RefreshDockMenu(DockMenu.get());
	});
	DockMenu->setAsDockMenu();
}

} // namespace

@interface qVisualize : NSObject {
}

+ (id)str:(const QString &)str;
- (id)initWithString:(const QString &)str;

+ (id)bytearr:(const QByteArray &)arr;
- (id)initWithByteArray:(const QByteArray &)arr;

- (id)debugQuickLookObject;

@end // @interface qVisualize

@implementation qVisualize {
	NSString *value;

}

+ (id)bytearr:(const QByteArray &)arr {
	return [[qVisualize alloc] initWithByteArray:arr];
}
- (id)initWithByteArray:(const QByteArray &)arr {
	if (self = [super init]) {
		value = [NSString stringWithUTF8String:arr.constData()];
	}
	return self;
}

+ (id)str:(const QString &)str {
	return [[qVisualize alloc] initWithString:str];
}
- (id)initWithString:(const QString &)str {
	if (self = [super init]) {
		value = [NSString stringWithUTF8String:str.toUtf8().constData()];
	}
	return self;
}

- (id)debugQuickLookObject {
	return value;
}

@end // @implementation qVisualize

@interface ApplicationDelegate : NSObject<NSApplicationDelegate> {
}

- (BOOL) applicationShouldHandleReopen:(NSApplication *)theApplication hasVisibleWindows:(BOOL)flag;
- (void) applicationDidBecomeActive:(NSNotification *)aNotification;
- (void) applicationDidResignActive:(NSNotification *)aNotification;
- (void) receiveWakeNote:(NSNotification*)note;
- (void) receiveSleepNote:(NSNotification*)note;

- (void) ignoreApplicationActivationRightNow;
- (void)ignoreNextApplicationActivation;

@end // @interface ApplicationDelegate

ApplicationDelegate *_sharedDelegate = nil;

@implementation ApplicationDelegate {
	bool _ignoreActivation;
	bool _ignoreNextActivation;
	base::Timer _ignoreActivationStop;
	base::Timer _ignoreNextActivationStop;
}

- (instancetype)init {
	_ignoreActivation = false;
	_ignoreNextActivation = false;
	_ignoreActivationStop.setCallback([self] { _ignoreActivation = false; });
	_ignoreNextActivationStop.setCallback(
		[self] { _ignoreNextActivation = false; });
	return [super init];
}

- (BOOL)applicationShouldHandleReopen:(NSApplication *)theApplication
					hasVisibleWindows:(BOOL)flag {
	_ignoreNextActivation = false;
	Core::Sandbox::Instance().customEnterFromEventLoop([&] {
		if (Core::IsAppLaunched()) {
			if (const auto window = Core::App().activeWindow()) {
				if (window->widget()->isHidden()) {
					window->widget()->showFromTray();
				}
			}
		}
	});
	return YES;
}

- (void)applicationDidBecomeActive:(NSNotification *)aNotification {
	Core::Sandbox::Instance().customEnterFromEventLoop([&] {
		if (Core::IsAppLaunched() && _ignoreNextActivation) {
			_ignoreNextActivation = false;
			return;
		}
		if (Core::IsAppLaunched() && !_ignoreActivation) {
			Core::App().handleAppActivated();
			if (const auto window = Core::App().activeWindow()) {
				if (window->widget()->isHidden()) {
					if (Core::App().calls().hasVisiblePanel()) {
						Core::App().calls().activateCurrentCall();
					} else {
						window->widget()->showFromTray();
					}
				}
			}
		}
	});
}

- (void) applicationDidResignActive:(NSNotification *)aNotification {
}

- (void) receiveWakeNote:(NSNotification*)aNotification {
	if (!Core::IsAppLaunched()) {
		return;
	}
	Core::Sandbox::Instance().customEnterFromEventLoop([&] {
		Core::App().notifySystemSleep();
		Core::App().checkLocalTime();

		LOG(("Audio Info: "
			"-receiveWakeNote: received, scheduling detach from audio device"));
		Media::Audio::ScheduleDetachFromDeviceSafe();

#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
		Core::App().settings().setSystemDarkMode(Platform::IsDarkMode());
#endif // Qt < 6.5.0
	});
}

- (void) receiveSleepNote:(NSNotification*)aNotification {
	if (!Core::IsAppLaunched()) {
		return;
	}
	Core::Sandbox::Instance().customEnterFromEventLoop([&] {
		Core::App().notifySystemSleep();
	});
}

- (void) ignoreApplicationActivationRightNow {
	_ignoreActivation = true;
	_ignoreActivationStop.callOnce(kIgnoreActivationTimeoutMs);
}

- (void)ignoreNextApplicationActivation {
	_ignoreNextActivation = true;
	_ignoreNextActivationStop.callOnce(kIgnoreNextActivationTimeoutMs);
}

@end // @implementation ApplicationDelegate

namespace Platform {

void SetApplicationIcon(const QIcon &icon) {
	NSImage *image = nil;
	auto pixmap = QPixmap();
	if (!icon.isNull()) {
		pixmap = icon.pixmap(1024, 1024);
		pixmap.setDevicePixelRatio(style::DevicePixelRatio());
		image = Q2NSImage(pixmap.toImage());
	}
	auto *application = [NSApplication sharedApplication];
	[application setApplicationIconImage:image];
	[[application dockTile] display];
	auto *applied = [application applicationIconImage];
	const auto size = applied ? [applied size] : NSZeroSize;
	const auto representations = applied
		? [[applied representations] count]
		: 0;
	const auto same = (applied == image);
	LOG(("Application icon QIcon pixmap=%1x%2 dpr=%3 null=%4 "
		"AppKit=%5x%6 representations=%7 same=%8")
		.arg(pixmap.width())
		.arg(pixmap.height())
		.arg(pixmap.devicePixelRatioF())
		.arg(pixmap.isNull() ? 1 : 0)
		.arg(size.width)
		.arg(size.height)
		.arg(static_cast<qulonglong>(representations))
		.arg(same ? 1 : 0));
}

bool SetApplicationIcon(const QImage &image) {
	auto *native = Q2NSImage(image);
	if (!native) {
		LOG(("Teagram icon conversion failed: raster=%1x%2 dpr=%3 null=%4")
			.arg(image.width())
			.arg(image.height())
			.arg(image.devicePixelRatioF())
			.arg(image.isNull() ? 1 : 0));
		return false;
	}
	[native setSize:NSMakeSize(512, 512)];
	auto *application = [NSApplication sharedApplication];
	[application setApplicationIconImage:native];
	[[application dockTile] display];
	auto *applied = [application applicationIconImage];
	const auto size = applied ? [applied size] : NSZeroSize;
	const auto representations = applied
		? [[applied representations] count]
		: 0;
	const auto same = (applied == native);
	LOG(("Teagram icon raster=%1x%2 dpr=%3 null=%4 "
		"AppKit=%5x%6 representations=%7 same=%8")
		.arg(image.width())
		.arg(image.height())
		.arg(image.devicePixelRatioF())
		.arg(image.isNull() ? 1 : 0)
		.arg(size.width)
		.arg(size.height)
		.arg(static_cast<qulonglong>(representations))
		.arg(same ? 1 : 0));
	return applied
		&& (representations > 0)
		&& (size.width == 512)
		&& (size.height == 512);
}

#ifndef OS_MAC_STORE
namespace {

[[nodiscard]] NSString *BundleCustomIconPath() {
	return [[[NSBundle mainBundle] bundlePath]
		stringByAppendingPathComponent:@"Icon\r"];
}

[[nodiscard]] Core::TeagramIconDigest BundleCustomIconDigest() {
	NSString *icon = BundleCustomIconPath();
	if (![[NSFileManager defaultManager] fileExistsAtPath:icon]) {
		return Core::TeagramIconDigest::Absent();
	}
	const auto digest = base::Platform::CurrentCustomAppIconDigest();
	return Core::TeagramIconDigest::Present(digest.value_or(0));
}

} // namespace

QString ApplicationBundleIconPath() {
	@autoreleasepool {
		return NS2QString(BundleCustomIconPath());
	}
}

Core::TeagramIconDigest ApplicationBundleIconDigest() {
	@autoreleasepool {
		return BundleCustomIconDigest();
	}
}

bool ApplicationBundleIconAccessAllowed() {
	return Core::MacProtectedPath::DispatchCustomAppIconIfAllowed(
		QString(), "platform.teagram-icon.state", [] {});
}

Core::TeagramIconBundleUpdate
UpdateApplicationBundleIcon(std::optional<Core::TeagramIconChoice> stored,
							Core::TeagramIconFileState written,
							bool roundIconActive, bool picked,
							Core::TeagramIconDigest current,
							std::optional<Core::TeagramIconFileStamp> read) {
	const auto bundlePath = [[NSBundle mainBundle] bundlePath];
	const auto writable = [[NSFileManager defaultManager]
		isWritableFileAtPath:bundlePath];
	const auto choice = stored.value_or(Core::kDefaultTeagramIconChoice);
	const auto wrote = (written.verification()
						!= Core::TeagramIconFileVerification::NothingWritten);
	// Nothing to check without a choice or an earlier write.
	const auto check = !picked && !roundIconActive && (stored || wrote);
	auto ownership = check ? Core::TeagramFileIconOwnership(current, written)
						   : Core::FileIconOwnership::Teagram;
	const auto upToDate
		= check && stored
		  && Core::IsTeagramFileIconUpToDate(current, written, *stored);
	const auto action = Core::TeagramIconFileActionForChoice(
		stored, writable, wrote, roundIconActive, ownership, picked, upToDate);
	auto result = QString();
	auto outcome = Core::TeagramIconWriteOutcome::NotApplied;
	if (roundIconActive) {
		result = u"skipped-round-icon"_q;
	} else if (!writable) {
		result = u"skipped-unwritable"_q;
	} else if (action == Core::TeagramIconFileAction::Skip) {
		using Ownership = Core::FileIconOwnership;
		result = upToDate							 ? u"skipped-current"_q
				 : (ownership == Ownership::Unknown) ? u"skipped-unverified"_q
				 : (ownership == Ownership::Foreign) ? u"skipped-foreign"_q
													 : u"skipped-unowned"_q;
	} else {
		const auto write = [&] {
			if (action == Core::TeagramIconFileAction::Set) {
				const auto image = Core::RenderTeagramIconImage(choice);
				auto *native = Q2NSImage(image);
				if (!native) {
					result = u"image-conversion-failed"_q;
					return;
				}
				[native setSize:NSMakeSize(512, 512)];
				const auto applied =
					[[NSWorkspace sharedWorkspace] setIcon:native
												   forFile:bundlePath
												   options:0];
				result = applied ? u"set"_q : u"set-failed"_q;
				if (applied) {
					outcome = Core::TeagramIconWriteOutcome::Applied;
				}
			} else {
				const auto applied =
					[[NSWorkspace sharedWorkspace] setIcon:nil
												   forFile:bundlePath
												   options:0];
				result = applied ? u"cleared"_q : u"clear-failed"_q;
				if (applied) {
					outcome = Core::TeagramIconWriteOutcome::Applied;
				}
			}
		};
		const auto dispatched
			= Core::MacProtectedPath::DispatchCustomAppIconIfAllowed(
				QString(), "platform.teagram-icon", [&] {
					const auto stamp = [] {
						return Core::ReadTeagramIconFileStamp(
							NS2QString(BundleCustomIconPath()));
					};
					if (!Core::WriteTeagramFileIconIfUnchanged(read, stamp,
															   write)) {
						result = u"skipped-changed"_q;
						outcome = Core::TeagramIconWriteOutcome::Changed;
					}
				});
		if (!dispatched) {
			result = u"skipped-refused"_q;
		}
	}
	LOG(("Teagram icon file: choice=%1 result=%2")
		.arg(static_cast<int>(choice))
		.arg(result));
	return Core::TeagramIconBundleUpdateAfter(action, outcome, ownership);
}
#endif // OS_MAC_STORE

} // namespace Platform

void objc_debugShowAlert(const QString &str) {
	@autoreleasepool {

	NSAlert *alert = [[NSAlert alloc] init];
	alert.messageText = @"Debug Message";
	alert.informativeText = Q2NSString(str);
	[alert runModal];

	}
}

void objc_outputDebugString(const QString &str) {
	@autoreleasepool {

	NSLog(@"%@", Q2NSString(str));

	}
}

void objc_start() {
	// Patch: Fix macOS regression. On 10.14.4, it crashes on GPU switches.
	// See https://bugreports.qt.io/browse/QTCREATORBUG-22215
	const auto version = QOperatingSystemVersion::current();
	if (version.majorVersion() == 10
		&& version.minorVersion() == 14
		&& version.microVersion() == 4) {
		qputenv("QT_MAC_PRO_WEBENGINE_WORKAROUND", "1");
	}

	_sharedDelegate = [[ApplicationDelegate alloc] init];
	[[NSApplication sharedApplication] setDelegate:_sharedDelegate];
	[[[NSWorkspace sharedWorkspace] notificationCenter]
		addObserver: _sharedDelegate
		selector: @selector(receiveWakeNote:)
		name: NSWorkspaceDidWakeNotification object: NULL];
	[[[NSWorkspace sharedWorkspace] notificationCenter]
		addObserver: _sharedDelegate
		selector: @selector(receiveSleepNote:)
		name: NSWorkspaceWillSleepNotification object: NULL];

	crl::on_main([=] { SetupDockMenu(); });
}

void objc_ignoreApplicationActivationRightNow() {
	if (_sharedDelegate) {
		[_sharedDelegate ignoreApplicationActivationRightNow];
	}
}

void objc_ignoreNextApplicationActivation() {
	if (_sharedDelegate) {
		[_sharedDelegate ignoreNextApplicationActivation];
	}
}

namespace {
	NSURL *_downloadPathUrl = nil;
}

void objc_finish() {
	[_sharedDelegate release];
	_sharedDelegate = nil;
	if (_downloadPathUrl) {
		[_downloadPathUrl stopAccessingSecurityScopedResource];
		_downloadPathUrl = nil;
	}
}

void objc_activateProgram(WId winId) {
	[NSApp activateIgnoringOtherApps:YES];
	if (winId) {
		NSWindow *w = [reinterpret_cast<NSView*>(winId) window];
		[w makeKeyAndOrderFront:NSApp];
	}
}

bool objc_moveFile(const QString &from, const QString &to) {
	@autoreleasepool {

	NSString *f = Q2NSString(from), *t = Q2NSString(to);
	if ([[NSFileManager defaultManager] fileExistsAtPath:t]) {
		NSData *data = [NSData dataWithContentsOfFile:f];
		if (data) {
			if ([data writeToFile:t atomically:YES]) {
				if ([[NSFileManager defaultManager] removeItemAtPath:f error:nil]) {
					return true;
				}
			}
		}
	} else {
		if ([[NSFileManager defaultManager] moveItemAtPath:f toPath:t error:nil]) {
			return true;
		}
	}

	}
	return false;
}

double objc_appkitVersion() {
	return NSAppKitVersionNumber;
}

QString objc_documentsPath() {
	NSURL *url = [[NSFileManager defaultManager] URLForDirectory:NSDocumentDirectory inDomain:NSUserDomainMask appropriateForURL:nil create:YES error:nil];
	if (url) {
		return QString::fromUtf8([[url path] fileSystemRepresentation]) + '/';
	}
	return QString();
}

QString objc_appDataPath() {
#ifdef TDESKTOP_TEAGRAM
	const auto home = qEnvironmentVariable("HOME");
	if (!home.isEmpty()) {
		return home + u"/Library/Application Support/"_q
			+ MacSupportDirectoryName.utf16() + '/';
	}
#endif // TDESKTOP_TEAGRAM
	NSURL *url = [[NSFileManager defaultManager] URLForDirectory:NSApplicationSupportDirectory inDomain:NSUserDomainMask appropriateForURL:nil create:YES error:nil];
	if (url) {
		return QString::fromUtf8([[url path] fileSystemRepresentation]) + '/' + MacSupportDirectoryName.utf16() + '/';
	}
	return QString();
}

QByteArray objc_downloadPathBookmark(const QString &path) {
#ifndef OS_MAC_STORE
	return QByteArray();
#else // OS_MAC_STORE
	NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.toUtf8().constData()] isDirectory:YES];
	if (!url) return QByteArray();

	NSError *error = nil;
	NSData *data = [url bookmarkDataWithOptions:NSURLBookmarkCreationWithSecurityScope includingResourceValuesForKeys:nil relativeToURL:nil error:&error];
	return data ? QByteArray::fromNSData(data) : QByteArray();
#endif // OS_MAC_STORE
}

void objc_downloadPathEnableAccess(const QByteArray &bookmark) {
#ifdef OS_MAC_STORE
	if (bookmark.isEmpty()) return;

	BOOL isStale = NO;
	NSError *error = nil;
	NSURL *url = [NSURL URLByResolvingBookmarkData:bookmark.toNSData() options:NSURLBookmarkResolutionWithSecurityScope relativeToURL:nil bookmarkDataIsStale:&isStale error:&error];
	if (!url) return;
	const auto resolvedPath = NS2QString([url path]);
	if (!Core::MacProtectedPath::CheckExternalPath(
			Core::MacProtectedPath::Operation::OpenDir, resolvedPath,
			"settings.download-path.bookmark")) {
		return;
	}

	if ([url startAccessingSecurityScopedResource]) {
		if (_downloadPathUrl) {
			[_downloadPathUrl stopAccessingSecurityScopedResource];
		}
		_downloadPathUrl = [url retain];

		Core::App().settings().setDownloadPath(resolvedPath + '/');
		if (isStale) {
			NSData *data = [_downloadPathUrl bookmarkDataWithOptions:NSURLBookmarkCreationWithSecurityScope includingResourceValuesForKeys:nil relativeToURL:nil error:&error];
			if (data) {
				Core::App().settings().setDownloadPathBookmark(QByteArray::fromNSData(data));
				Local::writeSettings();
			}
		}
	}
#endif // OS_MAC_STORE
}
