/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/sticker_import_feedback.h"

#include "base/assertion.h"
#include "styles/style_layers.h"

#include <utility>

namespace Ui::StickerImport {

RightsSection MakeRightsSection(not_null<QWidget *> parent,
								const QString &rightsText) {
	auto section = object_ptr<Ui::VerticalLayout>(parent);
	const auto scrollTarget = not_null<QWidget *>(section.data());
	const auto rights
		= section->add(object_ptr<Ui::Checkbox>(parent, rightsText, false,
												st::defaultBoxCheckbox),
					   {
						   st::boxRowPadding.left(),
						   st::boxRowPadding.left(),
						   st::boxRowPadding.right(),
						   st::defaultBoxCheckbox.margin.bottom(),
					   });
	const auto error = section->add(
		object_ptr<Ui::FlatLabel>(parent, st::boxLabel), st::boxRowPadding);
	return {
		.section = std::move(section),
		.rights = rights,
		.error = error,
		.scrollTarget = scrollTarget,
	};
}

TelegramDownloadFailure
TelegramDownloadFailureFeedback(Api::TelegramStickerPackDownloadError error,
								const QString &detail, bool &scanPending) {
	scanPending = false;
	const auto message = [&] {
		switch (error) {
		case Api::TelegramStickerPackDownloadError::InvalidToken:
			return TelegramDownloadFailureMessage::InvalidToken;
		case Api::TelegramStickerPackDownloadError::InvalidLink:
			return TelegramDownloadFailureMessage::InvalidLink;
		case Api::TelegramStickerPackDownloadError::UnsupportedPackType:
			return TelegramDownloadFailureMessage::UnsupportedPackType;
		case Api::TelegramStickerPackDownloadError::PackNotFound:
			return TelegramDownloadFailureMessage::PackNotFound;
		case Api::TelegramStickerPackDownloadError::BotApi:
			return detail.isEmpty()
					   ? TelegramDownloadFailureMessage::InvalidResponse
					   : TelegramDownloadFailureMessage::ApiError;
		case Api::TelegramStickerPackDownloadError::Network:
			return detail.isEmpty()
					   ? TelegramDownloadFailureMessage::NetworkError
					   : TelegramDownloadFailureMessage::ApiError;
		case Api::TelegramStickerPackDownloadError::InvalidResponse:
			return TelegramDownloadFailureMessage::InvalidResponse;
		case Api::TelegramStickerPackDownloadError::UnsafeFilePath:
			return TelegramDownloadFailureMessage::UnsafeFilePath;
		case Api::TelegramStickerPackDownloadError::TooManyFiles:
			return TelegramDownloadFailureMessage::TooManyFiles;
		case Api::TelegramStickerPackDownloadError::FileTooLarge:
			return TelegramDownloadFailureMessage::FileTooLarge;
		case Api::TelegramStickerPackDownloadError::TotalTooLarge:
			return TelegramDownloadFailureMessage::TotalTooLarge;
		case Api::TelegramStickerPackDownloadError::UnsupportedFormat:
			return TelegramDownloadFailureMessage::UnsupportedFormat;
		}
		Unexpected("Telegram sticker download error.");
	}();
	const auto line = (message == TelegramDownloadFailureMessage::ApiError)
						  ? TelegramDownloadFailureLine::Error
						  : TelegramDownloadFailureLine::Status;
	return {
		.message = message,
		.line = line,
		.color = TelegramDownloadFailureColor::Error,
	};
}

Api::TelegramStickerPackDownloader::Fail MakeTelegramDownloadFailureCallback(
	Core::StickerImportScan &scan, bool &scanPending,
	TelegramDownloadFailureIsAlive isAlive,
	TelegramDownloadFailureSetPending setPending,
	TelegramDownloadFailureFormatText formatText,
	TelegramDownloadFailureSetText setStatusText,
	TelegramDownloadFailureSetText setErrorText,
	TelegramDownloadFailureResetStatusText resetStatusText,
	TelegramDownloadFailureScrollToLine scrollToLine) {
	Expects(!!resetStatusText);
	Expects(!!scrollToLine);
	const auto callback =
		[&scan, &scanPending, isAlive = std::move(isAlive),
		 setPending = std::move(setPending), formatText = std::move(formatText),
		 setStatusText = std::move(setStatusText),
		 setErrorText = std::move(setErrorText),
		 resetStatusText = std::move(resetStatusText),
		 scrollToLine = std::move(scrollToLine)](
			Api::TelegramStickerPackDownloadError error, QString detail) {
			if (!isAlive()) {
				return;
			}
			const auto feedback
				= TelegramDownloadFailureFeedback(error, detail, scanPending);
			scan = {};
			setPending(scanPending);
			if (feedback.line == TelegramDownloadFailureLine::Error) {
				resetStatusText();
			}
			const auto &setText
				= (feedback.line == TelegramDownloadFailureLine::Status)
					  ? setStatusText
					  : setErrorText;
			setText(feedback.color, formatText(feedback.message, detail));
			scrollToLine(feedback.line);
		};
	return callback;
}

SuggestionLookup::Request SuggestionLookup::begin(QString title,
												  QString shortName,
												  Fn<void()> cancelRequest) {
	Expects(!!cancelRequest);
	_cancelRequest = std::move(cancelRequest);
	return _guard.begin(std::move(title), std::move(shortName));
}

bool SuggestionLookup::isCurrent(const Request &request, const QString &title,
								 const QString &shortName) const {
	return _guard.isCurrent(request, title, shortName);
}

void SuggestionLookup::invalidate() {
	_guard.invalidate();
	if (_cancelRequest) {
		_cancelRequest();
	}
}

QString InvalidScanFeedbackText(const Core::StickerImportScan &scan,
								const QString &description,
								const QString &problemText,
								const QString &noFilesText) {
	if (!scan.files.empty()) {
		return problemText;
	}
	return description.isEmpty() ? noFilesText : description;
}

void PresentStickerImportStartFeedback(
	Core::StickerImportValidation validation,
	StickerImportStartFeedbackFormatText formatText,
	StickerImportFeedbackAction showRightsError,
	StickerImportStartFeedbackSetText setErrorText,
	StickerImportFeedbackAction scrollToRights,
	StickerImportFeedbackAction scrollToError, SuggestionLookup &suggestion,
	StickerImportFeedbackAction cancelNameCheck,
	StickerImportFeedbackAction startImport) {
	Expects(!!formatText);
	Expects(!!showRightsError);
	Expects(!!setErrorText);
	Expects(!!scrollToRights);
	Expects(!!scrollToError);
	Expects(!!cancelNameCheck);
	Expects(!!startImport);
	switch (validation) {
	case Core::StickerImportValidation::Ready:
		suggestion.invalidate();
		cancelNameCheck();
		startImport();
		return;
	case Core::StickerImportValidation::ScanPending:
		return;
	case Core::StickerImportValidation::RightsNotConfirmed:
		showRightsError();
		setErrorText(formatText(validation));
		scrollToRights();
		return;
	case Core::StickerImportValidation::InvalidTitle:
	case Core::StickerImportValidation::InvalidShortName:
	case Core::StickerImportValidation::InvalidSource:
	case Core::StickerImportValidation::InvalidScan:
		setErrorText(formatText(validation));
		scrollToError();
		return;
	}
	Unexpected("Sticker import validation feedback.");
}

Fn<void(int)> MakeStickerSetImportProgressCallback(
	StickerSetImportProgressIsAlive isAlive,
	StickerSetImportProgressFormatText formatText,
	StickerSetImportProgressSetAvailabilityText setAvailabilityText) {
	Expects(!!isAlive);
	Expects(!!formatText);
	Expects(!!setAvailabilityText);
	return [isAlive = std::move(isAlive), formatText = std::move(formatText),
			setAvailabilityText = std::move(setAvailabilityText)](int percent) {
		if (!isAlive()) {
			return;
		}
		setAvailabilityText(formatText(percent));
	};
}

Fn<void(QString)> MakeStickerSetImportFailureCallback(
	StickerSetImportFailureIsAlive isAlive,
	StickerSetImportFailureSetPending setPending,
	StickerSetImportFailureSetAvailabilityText setAvailabilityText,
	StickerSetImportFailureFormatText formatText,
	StickerSetImportFailureSetText setErrorText,
	StickerImportFeedbackAction scrollToError) {
	Expects(!!isAlive);
	Expects(!!setPending);
	Expects(!!setAvailabilityText);
	Expects(!!formatText);
	Expects(!!setErrorText);
	Expects(!!scrollToError);
	return [isAlive = std::move(isAlive), setPending = std::move(setPending),
			setAvailabilityText = std::move(setAvailabilityText),
			formatText = std::move(formatText),
			setErrorText = std::move(setErrorText),
			scrollToError = std::move(scrollToError)](QString error) {
		if (!isAlive()) {
			return;
		}
		setPending(false);
		setAvailabilityText(QString());
		setErrorText(formatText(error));
		scrollToError();
	};
}

} // namespace Ui::StickerImport
