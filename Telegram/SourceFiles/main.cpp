/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "core/launcher.h"
#include "core/mac_protected_path_runtime.h"

#if defined(TDESKTOP_TEST_QPA_OFFSCREEN)
#include <QtCore/QtPlugin>
#endif // TDESKTOP_TEST_QPA_OFFSCREEN

#include <cstring>

#if defined(TDESKTOP_TEST_QPA_OFFSCREEN)
Q_IMPORT_PLUGIN(QOffscreenIntegrationPlugin)
#endif // TDESKTOP_TEST_QPA_OFFSCREEN

extern "C" {
#include <openssl/crypto.h>
} // extern "C"

int main(int argc, char *argv[]) {
	// OpenSSL's own atexit handler runs OPENSSL_cleanup() on the main thread
	// and frees the library globals while detached background tasks can still
	// be inside OpenSSL, so an ordinary quit can fault on a worker thread.
	// Suppressing that registration leaves the library state alive until the
	// process exits, which is the trade we want: the OS reclaims it anyway.
	OPENSSL_init_crypto(OPENSSL_INIT_NO_ATEXIT, nullptr);

	if (!Core::MacProtectedPath::InitializeProfile()) {
		return 1;
	}
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
	if (Core::MacProtectedPath::IntegrationTestActive() && argc == 2
		&& !std::strcmp(argv[1], "--mac-notification-sound-probe")) {
		return Core::MacProtectedPath::RunNotificationSoundProbe();
	}
	if (Core::MacProtectedPath::IntegrationTestActive() && argc == 3) {
		if (!std::strcmp(argv[1], "--mac-seatbelt-parent-open-probe")) {
			return Core::MacProtectedPath::RunSeatbeltOpenProbe(argv[2], true,
																false);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-parent-open-allow-probe")) {
			return Core::MacProtectedPath::RunSeatbeltOpenProbe(argv[2], false,
																false);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-fork-open-probe")) {
			return Core::MacProtectedPath::RunSeatbeltOpenProbe(argv[2], true,
																true);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-fork-open-allow-probe")) {
			return Core::MacProtectedPath::RunSeatbeltOpenProbe(argv[2], false,
																true);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-fork-exec-cat-probe")) {
			return Core::MacProtectedPath::RunSeatbeltForkExecCatProbe(argv[2],
																	   true);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-fork-exec-cat-allow-probe")) {
			return Core::MacProtectedPath::RunSeatbeltForkExecCatProbe(argv[2],
																	   false);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-cat-probe")) {
			return Core::MacProtectedPath::RunSeatbeltCatProbe(argv[2], true);
		}
		if (!std::strcmp(argv[1], "--mac-seatbelt-cat-allow-probe")) {
			return Core::MacProtectedPath::RunSeatbeltCatProbe(argv[2], false);
		}
	}
#endif
	const auto launcher = Core::Launcher::Create(argc, argv);
	return launcher ? launcher->exec() : 1;
}
