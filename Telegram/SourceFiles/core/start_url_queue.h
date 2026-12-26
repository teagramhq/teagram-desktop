/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QList>
#include <QtCore/QUrl>

#include <utility>

namespace Core {

namespace FragmentLinkV1 {
void CancelPendingConsentForStartUrls(const QList<QUrl> &urls);
} // namespace FragmentLinkV1

// Invalidate the previous prompt before a queued click can confirm it.
// Only the first event in a batch needs to schedule delivery.
[[nodiscard]] inline bool EnqueueFileOpenUrl(QList<QUrl> &pending,
											 const QUrl &url) {
	const auto first = pending.isEmpty();
	pending << url.toString(QUrl::FullyEncoded).mid(0, 8192);
	FragmentLinkV1::CancelPendingConsentForStartUrls(pending);
	return first;
}

template <typename Enumerate, typename Check>
void UnlockWindowsAndCheckStartUrls(Enumerate &&enumerateWindows,
									Check &&checkStartUrls) {
	enumerateWindows([](auto window) { window->clearPasscodeLock(); });
	checkStartUrls();
}

// The handler returns true when the URL must remain queued.
template <typename Process>
void ProcessStartUrlBatch(QList<QUrl> &pending, bool locked,
						  Process &&process) {
	if (locked) {
		FragmentLinkV1::CancelPendingConsentForStartUrls(pending);
		return;
	}
	auto batch = std::exchange(pending, QList<QUrl>());
	auto retained = QList<QUrl>();
	for (auto &url : batch) {
		FragmentLinkV1::CancelPendingConsentForStartUrls({url});
		if (process(url)) {
			retained.push_back(std::move(url));
		}
	}
	retained.append(std::exchange(pending, QList<QUrl>()));
	pending = std::move(retained);
}

} // namespace Core
