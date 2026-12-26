/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <optional>

namespace Core {
enum class QuitReason;
enum class TeagramIconChoice : int;
struct TeagramIconFileState;
struct TeagramIconFileStamp;
struct TeagramIconBundleUpdate;
} // namespace Core

namespace Data {
class LocationPoint;
} // namespace Data

#if defined Q_OS_MAC && !defined OS_MAC_STORE
class QImage;
#endif

namespace Platform {

void start();
void finish();

// Passed to the instance relaunched from its original location after an
// App Translocation fix, so a relaunch that is still translocated stops
// instead of trying again.
inline constexpr auto kUntranslocatedArgument = "-untranslocated";

// Returns false when startup must stop right away: the process was
// started by macOS from a read-only translocated copy of the bundle and
// either relaunched itself from the original location or told the user.
[[nodiscard]] bool CheckAppTranslocation();

enum class PermissionStatus {
	Granted,
	CanRequest,
	Denied,
};

enum class PermissionType {
	Microphone,
	Camera,
};

enum class SystemSettingsType {
	Audio,
};

void SetApplicationIcon(const QIcon &icon);
#if defined Q_OS_MAC && !defined OS_MAC_STORE
[[nodiscard]] bool SetApplicationIcon(const QImage &image);
// The file that holds the bundle's custom icon, there or not.
[[nodiscard]] QString ApplicationBundleIconPath();
// Reads and hashes the bundle's custom icon, so call it off the main thread.
// Zero without one, empty when it can't be read.
[[nodiscard]] std::optional<uint64> ApplicationBundleIconDigest();
// False when the protected path policy keeps Teagram from the bundle's icon.
[[nodiscard]] bool ApplicationBundleIconAccessAllowed();
// A pick replaces whatever icon the bundle carries, except the rounded one.
// Otherwise `current` decides, and is empty when the icon was not read.
// `read` is the icon file as it was when `current` was read. A written icon
// comes back without a digest, which the caller reads off the main thread.
[[nodiscard]] Core::TeagramIconBundleUpdate
UpdateApplicationBundleIcon(std::optional<Core::TeagramIconChoice> stored,
							Core::TeagramIconFileState written,
							bool roundIconActive, bool picked,
							std::optional<uint64> current,
							std::optional<Core::TeagramIconFileStamp> read);
#endif
[[nodiscard]] QString SingleInstanceLocalServerName(const QString &hash,
													QString *errorMessage
													= nullptr);
[[nodiscard]] PermissionStatus GetPermissionStatus(PermissionType type);
void RequestPermission(PermissionType type, Fn<void(PermissionStatus)> resultCallback);
void OpenSystemSettingsForPermission(PermissionType type);
bool OpenSystemSettings(SystemSettingsType type);
void IgnoreApplicationActivationRightNow();
[[nodiscard]] bool AutostartSupported();
void AutostartRequestStateFromSystem(Fn<void(bool)> callback);
void AutostartToggle(bool enabled, Fn<void(bool)> done = nullptr);
[[nodiscard]] bool AutostartSkip();
[[nodiscard]] bool TrayIconSupported();
[[nodiscard]] bool SkipTaskbarSupported();
[[nodiscard]] bool ScreenshotProtectionSupported();
[[nodiscard]] bool AmbientScreenshotProtectionSupported();
void SetWindowScreenshotProtection(not_null<QWidget*> window, bool enabled);
void WriteCrashDumpDetails();
void NewVersionLaunched(int oldVersion);
[[nodiscard]] QImage DefaultApplicationIcon();
[[nodiscard]] QString ApplicationIconName();
[[nodiscard]] bool PreventsQuit(Core::QuitReason reason);
[[nodiscard]] QString ExecutablePathForShortcuts();
void LaunchMaps(const Data::LocationPoint &point, Fn<void()> fail);

#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
[[nodiscard]] std::optional<bool> IsDarkMode();
#endif // Qt < 6.5.0

namespace ThirdParty {

void start();
void finish();

} // namespace ThirdParty
} // namespace Platform

#ifdef Q_OS_WIN
#include "platform/win/specific_win.h"
#elif defined Q_OS_MAC // Q_OS_WIN
#include "platform/mac/specific_mac.h"
#else // Q_OS_WIN || Q_OS_MAC
#include "platform/linux/specific_linux.h"
#endif // else for Q_OS_WIN || Q_OS_MAC
