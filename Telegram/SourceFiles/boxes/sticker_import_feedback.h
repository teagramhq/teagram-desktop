/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_telegram_sticker_pack.h"
#include "core/sticker_import.h"

#include <QtCore/QString>

namespace Ui::StickerImport {

enum class TelegramDownloadFailureMessage {
	InvalidToken,
	InvalidLink,
	UnsupportedPackType,
	PackNotFound,
	ApiError,
	NetworkError,
	InvalidResponse,
	UnsafeFilePath,
	TooManyFiles,
	FileTooLarge,
	TotalTooLarge,
	UnsupportedFormat,
};

enum class TelegramDownloadFailureLine {
	Status,
	Error,
};

enum class TelegramDownloadFailureColor {
	Normal,
	Error,
};

struct TelegramDownloadFailure final {
	TelegramDownloadFailureMessage message;
	TelegramDownloadFailureLine line;
	TelegramDownloadFailureColor color;
};

using TelegramDownloadFailureSetPending = Fn<void(bool)>;
using TelegramDownloadFailureFormatText
	= Fn<QString(TelegramDownloadFailureMessage, const QString &)>;
using TelegramDownloadFailureSetText
	= Fn<void(TelegramDownloadFailureColor, QString)>;
using TelegramDownloadFailureIsAlive = Fn<bool()>;
using TelegramDownloadFailureScrollToLine
	= Fn<void(TelegramDownloadFailureLine)>;

using StickerImportStartFeedbackFormatText
	= Fn<QString(Core::StickerImportValidation)>;
using StickerImportStartFeedbackSetText = Fn<void(QString)>;
using StickerImportFeedbackAction = Fn<void()>;

using StickerSetImportFailureFormatText = Fn<QString(const QString &)>;
using StickerSetImportFailureSetPending = Fn<void(bool)>;
using StickerSetImportFailureIsAlive = Fn<bool()>;
using StickerSetImportFailureSetText = Fn<void(QString)>;

[[nodiscard]] TelegramDownloadFailure
TelegramDownloadFailureFeedback(Api::TelegramStickerPackDownloadError error,
								const QString &detail, bool &scanPending);

[[nodiscard]] Api::TelegramStickerPackDownloader::Fail
MakeTelegramDownloadFailureCallback(
	Core::StickerImportScan &scan, bool &scanPending,
	TelegramDownloadFailureIsAlive isAlive,
	TelegramDownloadFailureSetPending setPending,
	TelegramDownloadFailureFormatText formatText,
	TelegramDownloadFailureSetText setStatusText,
	TelegramDownloadFailureSetText setErrorText,
	TelegramDownloadFailureScrollToLine scrollToLine);

[[nodiscard]] bool PresentStickerImportStartFeedback(
	Core::StickerImportValidation validation,
	StickerImportStartFeedbackFormatText formatText,
	StickerImportFeedbackAction showRightsError,
	StickerImportStartFeedbackSetText setErrorText,
	StickerImportFeedbackAction scrollToRights,
	StickerImportFeedbackAction scrollToError);

[[nodiscard]] Fn<void(QString)> MakeStickerSetImportFailureCallback(
	StickerSetImportFailureIsAlive isAlive,
	StickerSetImportFailureSetPending setPending,
	StickerSetImportFailureFormatText formatText,
	StickerSetImportFailureSetText setErrorText,
	StickerImportFeedbackAction scrollToError);

} // namespace Ui::StickerImport
