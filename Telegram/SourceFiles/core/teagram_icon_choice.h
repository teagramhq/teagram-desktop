/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <array>
#include <optional>
#include <string_view>

#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>

class QImage;

namespace Core {

enum class TeagramIconChoice : int {
	MugSignal = 0,
	MugTea = 1,
	MugGreen = 2,
	MugSky = 3,
	TPrimary = 4,
	TNavy = 5,
	TNight = 6,
	TPaper = 7,
	MugCrimson = 8,
	TCrimson = 9,
	MugBrown = 10,
	TBrown = 11,
};

enum class TeagramIconFileAction : int {
	Skip,
	Set,
	Clear,
};

// The icon the app bundle itself carries.
inline constexpr auto kDefaultTeagramIconChoice = TeagramIconChoice::TPrimary;

inline constexpr auto kTeagramIconFileOwnedPreference
	= std::string_view("teagram-icon-file-owned");
inline constexpr auto kTeagramIconFileDigestPreference
	= std::string_view("teagram-icon-file-digest");
inline constexpr auto kTeagramIconFileChoicePreference
	= std::string_view("teagram-icon-file-choice");

struct TeagramIconFileWrite {
	// Empty when the digest was not recorded: an earlier build wrote the icon,
	// or the digest could not be read or parsed.
	std::optional<unsigned long long> digest;
	// The choice the icon was drawn for, empty when that was not recorded.
	std::optional<TeagramIconChoice> choice;
};

// What Teagram last wrote as the bundle's custom Finder icon.
struct TeagramIconFileState {
	std::optional<TeagramIconFileWrite> written;
};

// A write is claimed even when its digest can't be read. That icon can't be
// verified later, so only a new pick replaces it.
[[nodiscard]] constexpr TeagramIconFileState
TeagramIconFileStateAfterWrite(std::optional<unsigned long long> digest,
							   std::optional<TeagramIconChoice> choice
							   = std::nullopt) {
	if (!digest || !*digest) {
		return {TeagramIconFileWrite{std::nullopt, choice}};
	}
	return {TeagramIconFileWrite{digest, choice}};
}

// Whether the bundle already carries the icon written for this choice.
[[nodiscard]] constexpr bool
IsTeagramFileIconUpToDate(std::optional<unsigned long long> current,
						  TeagramIconFileState state,
						  TeagramIconChoice choice) {
	return current && state.written && (state.written->digest == current)
		   && (state.written->choice == choice);
}

struct TeagramIconBundleUpdate {
	// Empty when nothing was written to or removed from the bundle.
	std::optional<TeagramIconFileState> written;
	// Whether the bundle carries an icon that Teagram did not write, empty when
	// that can't be verified.
	std::optional<bool> foreignIcon;
};

// The current digest is zero without a custom icon and empty when one is
// there but can't be read. The answer is empty when ownership can't be
// verified: the icon can't be read or its digest was never recorded.
[[nodiscard]] constexpr std::optional<bool>
IsForeignTeagramFileIcon(std::optional<unsigned long long> current,
						 TeagramIconFileState state) {
	if (!current) {
		return std::nullopt;
	} else if (!*current) {
		return false;
	} else if (!state.written) {
		return true;
	}
	const auto &digest = state.written->digest;
	if (!digest) {
		return std::nullopt;
	}
	return *digest != *current;
}

// An empty choice means that nobody ever chose one. On its own Teagram only
// writes over or removes an icon that it can tell is not someone else's. A
// pick in the settings replaces any icon but the rounded one.
[[nodiscard]] constexpr TeagramIconFileAction TeagramIconFileActionForChoice(
	std::optional<TeagramIconChoice> stored, bool bundleWritable,
	bool fileIconOwned, bool roundIconActive,
	std::optional<bool> foreignFileIcon, bool picked, bool upToDate = false) {
	if (!bundleWritable || roundIconActive) {
		return TeagramIconFileAction::Skip;
	} else if (!picked && (upToDate || foreignFileIcon.value_or(true))) {
		return TeagramIconFileAction::Skip;
	} else if (!stored) {
		return fileIconOwned ? TeagramIconFileAction::Clear
							 : TeagramIconFileAction::Skip;
	}
	return TeagramIconFileAction::Set;
}

// Changes when the icon file is rewritten, replaced or removed. Unlike reading
// the icon, taking it is cheap enough for the main thread.
struct TeagramIconFileStamp {
	QDateTime modified;
	QDateTime changed;
	qint64 size = 0;

	bool operator==(const TeagramIconFileStamp &) const = default;
};

[[nodiscard]] inline TeagramIconFileStamp
ReadTeagramIconFileStamp(const QString &path) {
	const auto info = QFileInfo(path);
	return info.exists()
			   ? TeagramIconFileStamp{info.lastModified(),
									  info.metadataChangeTime(), info.size()}
			   : TeagramIconFileStamp();
}

// The digest an automatic write was decided on can be old by then, so the icon
// file is checked again right before it. A pick has read nothing to compare.
template <typename Stamp, typename Write>
[[nodiscard]] bool
WriteTeagramFileIconIfUnchanged(const std::optional<TeagramIconFileStamp> &read,
								Stamp &&stamp, Write &&write) {
	if (read && *read != stamp()) {
		return false;
	}
	write();
	return true;
}

// The digest of a write is read later. An icon that changed since the write
// may not be the written one, so it is left unverified.
[[nodiscard]] inline std::optional<TeagramIconFileState>
TeagramIconFileStateWithDigest(TeagramIconFileState state,
							   const TeagramIconFileStamp &written,
							   const TeagramIconFileStamp &now,
							   std::optional<unsigned long long> digest) {
	if (!state.written || written != now) {
		return std::nullopt;
	}
	return TeagramIconFileStateAfterWrite(digest, state.written->choice);
}

// The choice to show in the Dock while running, empty to leave the Dock with
// the icon of the bundle.
[[nodiscard]] constexpr std::optional<TeagramIconChoice>
TeagramDockIconChoice(std::optional<TeagramIconChoice> stored,
					  bool roundIconActive,
					  std::optional<bool> foreignFileIcon) {
	if (roundIconActive) {
		// The rounded icon is Teagram's own, and the mug never replaces it.
		return (stored == TeagramIconChoice::MugSignal) ? std::nullopt : stored;
	} else if (foreignFileIcon.value_or(false)) {
		return std::nullopt;
	}
	return stored;
}

inline constexpr auto kTeagramIconChoicePreference
	= std::string_view("teagram-icon-choice");
inline constexpr auto kLegacyTeagramIconChoicePreference
	= std::string_view("teagram-icon-is-t");

inline constexpr auto kTeagramIconSvgResources = std::array{
	std::string_view(":/gui/art/teagram-app-icon-mug-signal.svg"),
	std::string_view(":/gui/art/teagram-app-icon-mug-tea.svg"),
	std::string_view(":/gui/art/teagram-app-icon-mug-green.svg"),
	std::string_view(":/gui/art/teagram-app-icon-mug-sky.svg"),
	std::string_view(":/gui/art/teagram-icon.svg"),
	std::string_view(":/gui/art/teagram-app-icon-t-navy.svg"),
	std::string_view(":/gui/art/teagram-app-icon-t-night.svg"),
	std::string_view(":/gui/art/teagram-app-icon-t-paper.svg"),
	std::string_view(":/gui/art/teagram-app-icon-mug-crimson.svg"),
	std::string_view(":/gui/art/teagram-app-icon-t-crimson.svg"),
	std::string_view(":/gui/art/teagram-app-icon-mug-brown.svg"),
	std::string_view(":/gui/art/teagram-app-icon-t-brown.svg"),
};
inline constexpr auto kTeagramIconChoiceCount = static_cast<int>(
	kTeagramIconSvgResources.size());

inline constexpr auto kTeagramIconPickerOrder = std::array{
	TeagramIconChoice::TPrimary,  TeagramIconChoice::TNavy,
	TeagramIconChoice::TNight,	  TeagramIconChoice::TPaper,
	TeagramIconChoice::TCrimson,  TeagramIconChoice::TBrown,
	TeagramIconChoice::MugSignal, TeagramIconChoice::MugGreen,
	TeagramIconChoice::MugSky,	  TeagramIconChoice::MugCrimson,
	TeagramIconChoice::MugBrown,
};
inline constexpr auto kTeagramIconPickerChoiceCount = static_cast<int>(
	kTeagramIconPickerOrder.size());

[[nodiscard]] constexpr std::string_view TeagramIconSvgResource(
		TeagramIconChoice choice) {
	const auto index = static_cast<int>(choice);
	return (index >= 0 && index < kTeagramIconChoiceCount)
			   ? kTeagramIconSvgResources[index]
			   : kTeagramIconSvgResources[static_cast<int>(
					 kDefaultTeagramIconChoice)];
}

[[nodiscard]] QImage RenderTeagramIconImage(TeagramIconChoice choice);

// Empty when neither this setting nor the older "T or not" one was stored.
template <typename Settings>
[[nodiscard]] std::optional<TeagramIconChoice>
ReadStoredTeagramIconChoice(Settings &settings) {
	const auto choice = settings.template readPref<int>(
		kTeagramIconChoicePreference,
		-1);
	if (choice >= 0 && choice < kTeagramIconChoiceCount) {
		const auto result = static_cast<TeagramIconChoice>(choice);
		return (result == TeagramIconChoice::MugTea)
			? TeagramIconChoice::MugSignal
			: result;
	}
	// Only a stored value reads the same with both fallbacks.
	const auto legacy = settings.template readPref<bool>(
		kLegacyTeagramIconChoicePreference, false);
	if (legacy
		!= settings.template readPref<bool>(kLegacyTeagramIconChoicePreference,
											true)) {
		return std::nullopt;
	}
	return legacy ? TeagramIconChoice::TPrimary : TeagramIconChoice::MugSignal;
}

template <typename Settings>
[[nodiscard]] TeagramIconChoice ReadTeagramIconChoice(Settings &settings) {
	return ReadStoredTeagramIconChoice(settings).value_or(
		kDefaultTeagramIconChoice);
}

template <typename Settings>
void WriteTeagramIconChoice(
		Settings &settings,
		TeagramIconChoice choice) {
	settings.template writePref<int>(
		kTeagramIconChoicePreference,
		static_cast<int>(choice));
	settings.template writePref<bool>(
		kLegacyTeagramIconChoicePreference,
		choice == TeagramIconChoice::TPrimary);
}

template <typename Settings>
[[nodiscard]] TeagramIconFileState
ReadTeagramIconFileState(Settings &settings) {
	if (!settings.template readPref<bool>(kTeagramIconFileOwnedPreference,
										  false)) {
		return {};
	}
	auto ok = false;
	const auto digest
		= settings
			  .template readPref<QByteArray>(kTeagramIconFileDigestPreference)
			  .toULongLong(&ok);
	const auto choice
		= settings.template readPref<int>(kTeagramIconFileChoicePreference, -1);
	return TeagramIconFileStateAfterWrite(
		ok ? std::make_optional(digest) : std::nullopt,
		(choice >= 0 && choice < kTeagramIconChoiceCount)
			? std::make_optional(static_cast<TeagramIconChoice>(choice))
			: std::nullopt);
}

template <typename Settings>
void WriteTeagramIconFileState(Settings &settings, TeagramIconFileState state) {
	const auto &written = state.written;
	settings.template writePref<bool>(kTeagramIconFileOwnedPreference,
									  written.has_value());
	settings.template writePref<QByteArray>(
		kTeagramIconFileDigestPreference,
		(written && written->digest) ? QByteArray::number(*written->digest)
									 : QByteArray());
	settings.template writePref<int>(
		kTeagramIconFileChoicePreference,
		(written && written->choice) ? static_cast<int>(*written->choice) : -1);
}

} // namespace Core
