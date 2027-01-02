/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/sticker_import.h"

#include <QtCore/QString>

#include <optional>
#include <vector>

namespace Core {

struct StickerSetInstallTarget {
	QString shortName;
	StickerImportType type = StickerImportType::Stickers;
};

[[nodiscard]] QString TryConvertUrlToLocal(QString url);
[[nodiscard]] QString TryConvertUrlToLocal(QString url,
										   const QString &internalLinksDomain,
										   bool hasPinnedServer);
[[nodiscard]] std::optional<StickerSetInstallTarget>
StickerSetInstallTargetFromLocalUrl(const QString &url);
// The value of the acc= parameter, empty when there is none.
[[nodiscard]] QString AccountIndexParam(const QString &url);
// positions[N - 1] is where the account of acc=N is now, or zero when
// it left. Empty when the link named such an account.
[[nodiscard]] std::optional<QString>
MoveAccountIndex(const QString &url, const std::vector<int> &positions);

} // namespace Core
