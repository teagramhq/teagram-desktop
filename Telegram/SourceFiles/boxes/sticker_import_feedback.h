/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_telegram_sticker_pack.h"
#include "base/object_ptr.h"
#include "core/sticker_import.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QString>

namespace Ui::StickerImport {

struct RightsSection final {
	object_ptr<Ui::VerticalLayout> section;
	not_null<Ui::Checkbox *> rights;
	not_null<Ui::FlatLabel *> error;
	// The widget to scroll to, so the checkbox and its error stay in view.
	not_null<QWidget *> scrollTarget;
};

[[nodiscard]] RightsSection MakeRightsSection(not_null<QWidget *> parent,
											  const QString &rightsText);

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
using TelegramDownloadFailureResetStatusText = Fn<void()>;
using TelegramDownloadFailureScrollToLine
	= Fn<void(TelegramDownloadFailureLine)>;

using StickerImportStartFeedbackFormatText
	= Fn<QString(Core::StickerImportValidation)>;
using StickerImportStartFeedbackSetText = Fn<void(QString)>;
using StickerImportFeedbackAction = Fn<void()>;

using StickerSetImportProgressFormatText = Fn<QString(int)>;
using StickerSetImportProgressIsAlive = Fn<bool()>;
using StickerSetImportProgressSetAvailabilityText = Fn<void(QString)>;

using StickerSetImportFailureFormatText = Fn<QString(const QString &)>;
using StickerSetImportFailureSetPending = Fn<void(bool)>;
using StickerSetImportFailureIsAlive = Fn<bool()>;
using StickerSetImportFailureSetAvailabilityText = Fn<void(QString)>;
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
	TelegramDownloadFailureResetStatusText resetStatusText,
	TelegramDownloadFailureScrollToLine scrollToLine);

void PresentStickerImportStartFeedback(
	Core::StickerImportValidation validation,
	StickerImportStartFeedbackFormatText formatText,
	StickerImportFeedbackAction showRightsError,
	StickerImportStartFeedbackSetText setErrorText,
	StickerImportFeedbackAction scrollToRights,
	StickerImportFeedbackAction scrollToError,
	StickerImportFeedbackAction cancelPendingLookups,
	StickerImportFeedbackAction startImport);

// Invalidates the short-name suggestion in flight: its reply is ignored from
// now on, and cancelRequest drops its network request.
void InvalidateSuggestion(Core::StickerImportSuggestionGuard &guard,
						  Fn<void()> cancelRequest);

// Whether a suggestion reply still belongs to the current lookup.
[[nodiscard]] bool SuggestionReplyIsCurrent(
	const Core::StickerImportSuggestionGuard &guard,
	const Core::StickerImportSuggestionGuard::Request &request,
	const QString &title, const QString &shortName);

// The text for an invalid scan: the problem text when files were rejected,
// the scan description otherwise, and a no-files message when both are empty.
[[nodiscard]] QString
InvalidScanFeedbackText(const Core::StickerImportScan &scan,
						const QString &description, const QString &problemText,
						const QString &noFilesText);

[[nodiscard]] Fn<void(int)> MakeStickerSetImportProgressCallback(
	StickerSetImportProgressIsAlive isAlive,
	StickerSetImportProgressFormatText formatText,
	StickerSetImportProgressSetAvailabilityText setAvailabilityText);

[[nodiscard]] Fn<void(QString)> MakeStickerSetImportFailureCallback(
	StickerSetImportFailureIsAlive isAlive,
	StickerSetImportFailureSetPending setPending,
	StickerSetImportFailureSetAvailabilityText setAvailabilityText,
	StickerSetImportFailureFormatText formatText,
	StickerSetImportFailureSetText setErrorText,
	StickerImportFeedbackAction scrollToError);

} // namespace Ui::StickerImport
