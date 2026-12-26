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
#include <utility>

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

enum class TeagramIconDigestKind : int {
	Absent,
	Present,
	Unreadable,
};

class TeagramIconDigest {
  public:
	constexpr TeagramIconDigest() = default;

	[[nodiscard]] static constexpr TeagramIconDigest Absent() {
		return {TeagramIconDigestKind::Absent, 0};
	}
	[[nodiscard]] static constexpr TeagramIconDigest Unreadable() { return {}; }
	// Zero is what a failed read gives, so it is never a present digest.
	[[nodiscard]] static constexpr TeagramIconDigest
	Present(unsigned long long value) {
		return value ? TeagramIconDigest{TeagramIconDigestKind::Present, value}
					 : Unreadable();
	}

	[[nodiscard]] constexpr TeagramIconDigestKind kind() const { return _kind; }
	[[nodiscard]] constexpr std::optional<unsigned long long> value() const {
		return (_kind == TeagramIconDigestKind::Present)
				   ? std::make_optional(_value)
				   : std::nullopt;
	}

  private:
	constexpr TeagramIconDigest(TeagramIconDigestKind kind,
								unsigned long long value)
		: _kind(kind), _value(value) {}

	TeagramIconDigestKind _kind = TeagramIconDigestKind::Unreadable;
	unsigned long long _value = 0;
};

enum class FileIconOwnership : int {
	Teagram,
	Foreign,
	Unknown,
};

// The icon the app bundle itself carries.
inline constexpr auto kDefaultTeagramIconChoice = TeagramIconChoice::TPrimary;

inline constexpr auto kTeagramIconFileOwnedPreference
	= std::string_view("teagram-icon-file-owned");
inline constexpr auto kTeagramIconFileDigestPreference
	= std::string_view("teagram-icon-file-digest");
inline constexpr auto kTeagramIconFileChoicePreference
	= std::string_view("teagram-icon-file-choice");

enum class TeagramIconFileVerification : int {
	NothingWritten,
	// Written, but the digest of the icon was not read back.
	Unverified,
	Verified,
};

// What Teagram last wrote as the bundle's custom Finder icon.
class TeagramIconFileState {
  public:
	constexpr TeagramIconFileState() = default;

	[[nodiscard]] constexpr TeagramIconFileVerification verification() const {
		return _verification;
	}
	// Set only for a verified write.
	[[nodiscard]] constexpr std::optional<unsigned long long> digest() const {
		return _digest;
	}
	// The choice the icon was drawn for, empty when that was not recorded.
	[[nodiscard]] constexpr std::optional<TeagramIconChoice> choice() const {
		return _choice;
	}

  private:
	friend constexpr TeagramIconFileState
	TeagramIconFileStateAfterWrite(TeagramIconDigest digest,
								   std::optional<TeagramIconChoice> choice);

	TeagramIconFileVerification _verification
		= TeagramIconFileVerification::NothingWritten;
	std::optional<unsigned long long> _digest;
	std::optional<TeagramIconChoice> _choice;
};

// Claimed even without a digest, so that a new pick can still replace it.
[[nodiscard]] constexpr TeagramIconFileState
TeagramIconFileStateAfterWrite(TeagramIconDigest digest,
							   std::optional<TeagramIconChoice> choice
							   = std::nullopt) {
	auto result = TeagramIconFileState();
	result._digest = digest.value();
	result._verification = result._digest
							   ? TeagramIconFileVerification::Verified
							   : TeagramIconFileVerification::Unverified;
	result._choice = choice;
	return result;
}

// Whether the bundle already carries the icon written for this choice.
[[nodiscard]] constexpr bool
IsTeagramFileIconUpToDate(TeagramIconDigest current, TeagramIconFileState state,
						  TeagramIconChoice choice) {
	return (state.verification() == TeagramIconFileVerification::Verified)
		   && (current.value() == state.digest()) && (state.choice() == choice);
}

// WHY: a clean copy of the app replaces the rounded icon and leaves its stored
// digest behind. An unreadable icon may still be the rounded one.
[[nodiscard]] constexpr bool
IsTeagramRoundIconActive(std::optional<unsigned long long> round,
						 TeagramIconDigest current) {
	return round
		   && (current.kind() == TeagramIconDigestKind::Unreadable
			   || current.value() == round);
}

// A pick replaces any icon but the rounded one, so it reads only to find that.
[[nodiscard]] constexpr bool
NeedsTeagramIconRead(std::optional<TeagramIconChoice> stored,
					 TeagramIconFileState written, bool roundStored,
					 bool picked) {
	const auto wrote
		= written.verification() != TeagramIconFileVerification::NothingWritten;
	return roundStored || (!picked && (stored || wrote));
}

enum class TeagramIconBundleChange : int {
	None,
	Written,
	Cleared,
	// Nothing was written, as the icon was replaced since it was read, so it
	// has to be read again.
	Reread,
};

struct TeagramIconBundleUpdate {
	TeagramIconBundleChange change = TeagramIconBundleChange::None;
	FileIconOwnership fileIcon = FileIconOwnership::Unknown;
};

[[nodiscard]] constexpr FileIconOwnership
TeagramFileIconOwnership(TeagramIconDigest current,
						 TeagramIconFileState state) {
	switch (current.kind()) {
	case TeagramIconDigestKind::Absent:
		return FileIconOwnership::Teagram;
	case TeagramIconDigestKind::Unreadable:
		return FileIconOwnership::Unknown;
	case TeagramIconDigestKind::Present:
		break;
	}
	switch (state.verification()) {
	case TeagramIconFileVerification::NothingWritten:
		return FileIconOwnership::Foreign;
	case TeagramIconFileVerification::Unverified:
		return FileIconOwnership::Unknown;
	case TeagramIconFileVerification::Verified:
		break;
	}
	return (state.digest() == current.value()) ? FileIconOwnership::Teagram
											   : FileIconOwnership::Foreign;
}

// WHY: nobody chose an icon when the choice is empty. On its own Teagram only
// touches an icon it can tell is its own, while a pick in the settings
// replaces any icon but the rounded one. The default is the bundle's own icon,
// so it takes no custom one, which would break the bundle's strict signature.
[[nodiscard]] constexpr TeagramIconFileAction
TeagramIconFileActionForChoice(std::optional<TeagramIconChoice> stored,
							   bool bundleWritable, bool fileIconOwned,
							   bool roundIconActive, FileIconOwnership fileIcon,
							   bool picked, bool upToDate = false) {
	const auto bundled = !stored || (*stored == kDefaultTeagramIconChoice);
	if (!bundleWritable || roundIconActive) {
		return TeagramIconFileAction::Skip;
	} else if (!picked) {
		switch (fileIcon) {
		case FileIconOwnership::Foreign:
		case FileIconOwnership::Unknown:
			return TeagramIconFileAction::Skip;
		case FileIconOwnership::Teagram:
			if (upToDate && !bundled) {
				return TeagramIconFileAction::Skip;
			}
			break;
		}
	}
	if (bundled) {
		return (picked || fileIconOwned) ? TeagramIconFileAction::Clear
										 : TeagramIconFileAction::Skip;
	}
	return TeagramIconFileAction::Set;
}

enum class TeagramIconWriteOutcome : int {
	// Nothing was tried, or the write failed.
	NotApplied,
	Applied,
	// The icon was replaced since it was read, so it was not written.
	Changed,
};

[[nodiscard]] constexpr TeagramIconBundleUpdate
TeagramIconBundleUpdateAfter(TeagramIconFileAction action,
							 TeagramIconWriteOutcome outcome,
							 FileIconOwnership fileIcon) {
	auto change = TeagramIconBundleChange::None;
	if (outcome == TeagramIconWriteOutcome::Applied) {
		switch (action) {
		case TeagramIconFileAction::Set:
			change = TeagramIconBundleChange::Written;
			break;
		case TeagramIconFileAction::Clear:
			change = TeagramIconBundleChange::Cleared;
			break;
		case TeagramIconFileAction::Skip:
			break;
		}
	} else if (outcome == TeagramIconWriteOutcome::Changed) {
		change = TeagramIconBundleChange::Reread;
	}
	return {change, fileIcon};
}

// Cheap enough for the main thread, unlike reading the icon.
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

// WHY: the digest an automatic write was decided on can be old by then, so the
// icon file is checked again right before it. A pick has read nothing to
// compare.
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

enum class TeagramIconReadResult : int {
	Superseded,
	Changed,
	Current,
};

// A newer request reads the icon for itself, so an older read never retries.
template <typename Stamp>
[[nodiscard]] TeagramIconReadResult
CheckTeagramIconRead(int request, int latest, const TeagramIconFileStamp &read,
					 Stamp &&stamp) {
	if (request != latest) {
		return TeagramIconReadResult::Superseded;
	}
	return (read == stamp()) ? TeagramIconReadResult::Current
							 : TeagramIconReadResult::Changed;
}

struct TeagramIconRead {
	// Empty when the protected path policy refused the read.
	std::optional<TeagramIconFileStamp> stamp;
	TeagramIconDigest digest;
};

// WHY: the path check walks to the bundle, and a slow volume can stall it, so
// it runs where the icon is read.
template <typename Async, typename Allowed, typename Stamp, typename Digest,
		  typename Done>
void ReadTeagramIconAsync(Async &&async, Allowed allowed, Stamp stamp,
						  Digest digest, Done done) {
	async([=, done = std::move(done)]() mutable {
		auto read = TeagramIconRead();
		if (allowed()) {
			read.stamp = stamp();
			read.digest = digest();
		}
		done(read);
	});
}

[[nodiscard]] inline std::optional<TeagramIconFileState>
TeagramIconFileStateWithDigest(TeagramIconFileState state,
							   const TeagramIconFileStamp &written,
							   const TeagramIconFileStamp &now,
							   TeagramIconDigest digest) {
	if (state.verification() == TeagramIconFileVerification::NothingWritten
		|| written != now) {
		return std::nullopt;
	}
	return TeagramIconFileStateAfterWrite(digest, state.choice());
}

[[nodiscard]] constexpr std::optional<TeagramIconChoice>
TeagramDockIconChoice(std::optional<TeagramIconChoice> stored,
					  bool roundIconActive, FileIconOwnership fileIcon) {
	if (roundIconActive) {
		// The rounded icon is Teagram's own, and the mug never replaces it.
		return (stored == TeagramIconChoice::MugSignal) ? std::nullopt : stored;
	}
	switch (fileIcon) {
	case FileIconOwnership::Foreign:
		return std::nullopt;
	case FileIconOwnership::Teagram:
	case FileIconOwnership::Unknown:
		break;
	}
	return stored;
}

// WHY: a replaced icon leaves the Dock without a choice until it is read again.
template <typename Reread>
void UpdateTeagramDockIcon(std::optional<TeagramIconChoice> &dock,
						   std::optional<TeagramIconChoice> stored,
						   bool roundIconActive,
						   const TeagramIconBundleUpdate &update,
						   Reread &&reread) {
	if (update.change == TeagramIconBundleChange::Reread) {
		dock = std::nullopt;
		reread();
	} else {
		dock = TeagramDockIconChoice(stored, roundIconActive, update.fileIcon);
	}
}

inline constexpr auto kTeagramIconChoicePreference
	= std::string_view("teagram-icon-choice");
inline constexpr auto kLegacyTeagramIconChoicePreference
	= std::string_view("teagram-icon-is-t");

inline constexpr auto kTeagramIconPreferences = std::array{
	kTeagramIconChoicePreference,	  kLegacyTeagramIconChoicePreference,
	kTeagramIconFileOwnedPreference,  kTeagramIconFileDigestPreference,
	kTeagramIconFileChoicePreference,
};

// WHY: the icon belongs to the app, not to an account, and its custom Finder
// icon stays on the bundle after the last logout.
template <typename Prefs>
[[nodiscard]] Prefs TeagramIconPreferencesToKeep(const Prefs &prefs) {
	auto result = Prefs();
	for (const auto key : kTeagramIconPreferences) {
		const auto i = prefs.find(QByteArray(key.data(), key.size()));
		if (i != prefs.end()) {
			result.emplace(i->first, i->second);
		}
	}
	return result;
}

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

// WHY: a click on the selected preview is a pick too, as the bundle's icon can
// have been replaced since it was picked.
template <typename Previews, typename Pick>
void ConnectTeagramIconPreviews(const Previews &previews, Pick pick) {
	for (auto index = 0; index != kTeagramIconPickerChoiceCount; ++index) {
		previews[index]->setClickedCallback([=] {
			for (auto other = 0; other != kTeagramIconPickerChoiceCount;
				 ++other) {
				previews[other]->setSelected(other == index);
			}
			pick(kTeagramIconPickerOrder[index]);
		});
	}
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
	const auto stored = settings.template readPref<QByteArray>(
		kTeagramIconFileDigestPreference);
	const auto choice
		= settings.template readPref<int>(kTeagramIconFileChoicePreference, -1);
	const auto chosen = (choice >= 0 && choice < kTeagramIconChoiceCount);
	// Older installs stored only this flag.
	const auto owned = settings.template readPref<bool>(
		kTeagramIconFileOwnedPreference, false);
	if (!owned && !chosen && stored.isEmpty()) {
		return {};
	}
	auto ok = false;
	const auto digest = stored.toULongLong(&ok);
	return TeagramIconFileStateAfterWrite(
		TeagramIconDigest::Present(ok ? digest : 0),
		chosen ? std::make_optional(static_cast<TeagramIconChoice>(choice))
			   : std::nullopt);
}

// Older builds stored no digest, so only a stored one can be corrupt.
template <typename Settings>
[[nodiscard]] bool IsTeagramIconFileDigestCorrupt(Settings &settings) {
	const auto stored = settings.template readPref<QByteArray>(
		kTeagramIconFileDigestPreference);
	const auto state = ReadTeagramIconFileState(settings);
	return !stored.isEmpty()
		   && (state.verification() == TeagramIconFileVerification::Unverified);
}

template <typename Settings>
void WriteTeagramIconFileState(Settings &settings, TeagramIconFileState state) {
	// WHY: the flag of older installs would claim an icon that is gone.
	if (state.verification() == TeagramIconFileVerification::NothingWritten) {
		settings.clearPref(kTeagramIconFileOwnedPreference);
	}
	settings.template writePref<QByteArray>(
		kTeagramIconFileDigestPreference,
		state.digest() ? QByteArray::number(*state.digest()) : QByteArray());
	settings.template writePref<int>(
		kTeagramIconFileChoicePreference,
		state.choice() ? static_cast<int>(*state.choice()) : -1);
}

// The digest of a new icon is read afterwards, off the main thread.
template <typename Settings, typename ReadDigest>
void StoreTeagramIconBundleChange(Settings &settings,
								  TeagramIconBundleChange change,
								  TeagramIconChoice choice,
								  ReadDigest &&readDigest) {
	switch (change) {
	case TeagramIconBundleChange::None:
	case TeagramIconBundleChange::Reread:
		return;
	case TeagramIconBundleChange::Written:
		WriteTeagramIconFileState(settings,
								  TeagramIconFileStateAfterWrite({}, choice));
		readDigest();
		return;
	case TeagramIconBundleChange::Cleared:
		WriteTeagramIconFileState(settings, {});
		return;
	}
}

} // namespace Core
