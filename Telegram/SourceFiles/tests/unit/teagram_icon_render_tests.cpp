/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "core/teagram_icon_choice.h"

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtGui/QColor>
#include <QtGui/QImage>

using namespace Core;

namespace {

struct TeagramIconPreferences {
	std::optional<int> savedChoice;
	std::optional<bool> legacyIsT;
	bool fileIconOwned = false;
	QByteArray fileIconDigest;
	int fileIconChoice = -1;

	template <typename Type>
	Type readPref(std::string_view key, Type fallback = Type{}) const {
		if constexpr (std::is_same_v<Type, int>) {
			if (key == kTeagramIconChoicePreference) {
				return savedChoice.value_or(fallback);
			} else if (key == kTeagramIconFileChoicePreference) {
				return fileIconChoice;
			}
		} else if constexpr (std::is_same_v<Type, bool>) {
			if (key == kLegacyTeagramIconChoicePreference) {
				return legacyIsT.value_or(fallback);
			} else if (key == kTeagramIconFileOwnedPreference) {
				return fileIconOwned;
			}
		} else if constexpr (std::is_same_v<Type, QByteArray>) {
			if (key == kTeagramIconFileDigestPreference) {
				return fileIconDigest;
			}
		}
		return fallback;
	}
	void clearPref(std::string_view key) {
		if (key == kTeagramIconFileOwnedPreference) {
			fileIconOwned = false;
		}
	}
	template <typename Type>
	void writePref(std::string_view key, Type value) {
		if constexpr (std::is_same_v<Type, int>) {
			if (key == kTeagramIconChoicePreference) {
				savedChoice = value;
			} else if (key == kTeagramIconFileChoicePreference) {
				fileIconChoice = value;
			}
		} else if constexpr (std::is_same_v<Type, bool>) {
			if (key == kLegacyTeagramIconChoicePreference) {
				legacyIsT = value;
			} else if (key == kTeagramIconFileOwnedPreference) {
				fileIconOwned = value;
			}
		} else if constexpr (std::is_same_v<Type, QByteArray>) {
			if (key == kTeagramIconFileDigestPreference) {
				fileIconDigest = value;
			}
		}
	}
};

[[nodiscard]] int Value(TeagramIconChoice choice) {
	return static_cast<int>(choice);
}

[[nodiscard]] int Value(TeagramIconFileAction action) {
	return static_cast<int>(action);
}

[[nodiscard]] int Value(FileIconOwnership ownership) {
	return static_cast<int>(ownership);
}

constexpr auto Present = TeagramIconDigest::Present;
constexpr auto kNoIcon = TeagramIconDigest::Absent();
constexpr auto kUnreadable = TeagramIconDigest::Unreadable();

[[nodiscard]] bool Written(TeagramIconFileState state) {
	return state.verification() != TeagramIconFileVerification::NothingWritten;
}

struct FakeTeagramIconPreview {
	std::function<void()> click;
	bool selected = false;

	void setClickedCallback(std::function<void()> callback) {
		click = std::move(callback);
	}
	void setSelected(bool value) { selected = value; }
};

} // namespace

TEST_CASE(TeagramIconPickerListsTPrimaryFirst) {
	const auto expected = std::array{
		TeagramIconChoice::TPrimary,  TeagramIconChoice::TNavy,
		TeagramIconChoice::TNight,	  TeagramIconChoice::TPaper,
		TeagramIconChoice::TCrimson,  TeagramIconChoice::TBrown,
		TeagramIconChoice::MugSignal, TeagramIconChoice::MugGreen,
		TeagramIconChoice::MugSky,	  TeagramIconChoice::MugCrimson,
		TeagramIconChoice::MugBrown,
	};
	CHECK_EQ(static_cast<int>(kTeagramIconPickerOrder.size()), 11);
	for (auto index = 0; index != static_cast<int>(expected.size()); ++index) {
		CHECK_EQ(Value(kTeagramIconPickerOrder[index]), Value(expected[index]));
	}
}

TEST_CASE(TeagramIconWithoutStoredChoiceIsTPrimary) {
	auto settings = TeagramIconPreferences();
	CHECK(!ReadStoredTeagramIconChoice(settings));
	CHECK_EQ(Value(ReadTeagramIconChoice(settings)),
			 Value(TeagramIconChoice::TPrimary));
}

TEST_CASE(TeagramIconKeepsEveryStoredChoice) {
	for (auto index = 0; index != kTeagramIconChoiceCount; ++index) {
		const auto choice = static_cast<TeagramIconChoice>(index);
		if (choice == TeagramIconChoice::MugTea) {
			continue;
		}
		for (const auto legacy : {
				 std::optional<bool>(),
				 std::optional(true),
				 std::optional(false),
			 }) {
			auto settings = TeagramIconPreferences{
				.savedChoice = index,
				.legacyIsT = legacy,
			};
			CHECK(ReadStoredTeagramIconChoice(settings) == choice);
			CHECK_EQ(Value(ReadTeagramIconChoice(settings)), index);
		}
	}
}

TEST_CASE(TeagramIconOlderSettingStoredAsTrueIsTPrimary) {
	auto settings = TeagramIconPreferences{.legacyIsT = true};
	CHECK(ReadStoredTeagramIconChoice(settings) == TeagramIconChoice::TPrimary);
}

TEST_CASE(TeagramIconOlderSettingStoredAsFalseKeepsMugSignal) {
	auto settings = TeagramIconPreferences{.legacyIsT = false};
	CHECK(ReadStoredTeagramIconChoice(settings)
		  == TeagramIconChoice::MugSignal);
}

TEST_CASE(TeagramIconWrittenChoiceReadsBack) {
	for (const auto choice : kTeagramIconPickerOrder) {
		auto settings = TeagramIconPreferences();
		WriteTeagramIconChoice(settings, choice);
		CHECK(ReadStoredTeagramIconChoice(settings) == choice);
	}
}

TEST_CASE(PreviouslySavedMugTeaLoadsAsMugSignal) {
	auto settings = TeagramIconPreferences{ .savedChoice = 1 };
	CHECK_EQ(Value(ReadTeagramIconChoice(settings)),
			 Value(TeagramIconChoice::MugSignal));
}

TEST_CASE(TeagramFileIconWritesEveryStoredNonDefaultChoice) {
	for (const auto choice : kTeagramIconPickerOrder) {
		if (choice == kDefaultTeagramIconChoice) {
			continue;
		}
		CHECK_EQ(
			Value(TeagramIconFileActionForChoice(
				choice, true, false, false, FileIconOwnership::Teagram, false)),
			Value(TeagramIconFileAction::Set));
	}
}

TEST_CASE(TeagramFileIconIsRemovedWhenTheDefaultIsPickedAgain) {
	auto settings = TeagramIconPreferences();
	const auto run = [&](TeagramIconDigest current, bool picked) {
		const auto stored = ReadStoredTeagramIconChoice(settings);
		const auto state = ReadTeagramIconFileState(settings);
		return Value(TeagramIconFileActionForChoice(
			stored, true, Written(state), false,
			TeagramFileIconOwnership(current, state), picked));
	};

	WriteTeagramIconChoice(settings, TeagramIconChoice::MugSignal);
	CHECK_EQ(run(kNoIcon, true), Value(TeagramIconFileAction::Set));
	WriteTeagramIconFileState(
		settings, TeagramIconFileStateAfterWrite(Present(7),
												 TeagramIconChoice::MugSignal));

	WriteTeagramIconChoice(settings, TeagramIconChoice::TPrimary);
	CHECK_EQ(run(Present(7), true), Value(TeagramIconFileAction::Clear));
	WriteTeagramIconFileState(settings, {});

	// A clean restart.
	CHECK(ReadStoredTeagramIconChoice(settings) == TeagramIconChoice::TPrimary);
	CHECK_EQ(run(kNoIcon, false), Value(TeagramIconFileAction::Skip));
}

TEST_CASE(TeagramFileIconWrittenForTheDefaultIsRemovedAtStartup) {
	const auto state
		= TeagramIconFileStateAfterWrite(Present(7), kDefaultTeagramIconChoice);
	CHECK_EQ(Value(TeagramIconFileActionForChoice(
				 kDefaultTeagramIconChoice, true, true, false,
				 TeagramFileIconOwnership(Present(7), state), false,
				 IsTeagramFileIconUpToDate(Present(7), state,
										   kDefaultTeagramIconChoice))),
			 Value(TeagramIconFileAction::Clear));
}

TEST_CASE(TeagramIconPreferencesSurviveTheLastLogout) {
	const auto key = [](std::string_view name) {
		return QByteArray(name.data(), name.size());
	};
	auto prefs = std::map<QByteArray, QByteArray>{
		{key(kTeagramIconChoicePreference), "0"},
		{key(kLegacyTeagramIconChoicePreference), ""},
		{key(kTeagramIconFileOwnedPreference), "\x1"},
		{key(kTeagramIconFileDigestPreference), "7"},
		{key(kTeagramIconFileChoicePreference), "0"},
	};
	const auto icon = prefs;
	prefs.emplace("account-preference", "1");
	CHECK(TeagramIconPreferencesToKeep(prefs) == icon);
	// Nothing appears that was not stored.
	CHECK(TeagramIconPreferencesToKeep(std::map<QByteArray, QByteArray>())
			  .empty());
}

TEST_CASE(TeagramFileIconLeavesTheBundleWithoutStoredChoice) {
	CHECK_EQ(Value(TeagramIconFileActionForChoice(
				 std::nullopt, true, false, false, FileIconOwnership::Teagram,
				 false)),
			 Value(TeagramIconFileAction::Skip));
	CHECK_EQ(Value(TeagramIconFileActionForChoice(
				 std::nullopt, true, true, false, FileIconOwnership::Teagram,
				 false)),
			 Value(TeagramIconFileAction::Clear));
}

TEST_CASE(TeagramFileIconReplacedByHandIsLeftAloneForEveryChoice) {
	const auto foreign = TeagramFileIconOwnership(
		Present(8), TeagramIconFileStateAfterWrite(Present(7)));
	CHECK_EQ(Value(foreign), Value(FileIconOwnership::Foreign));
	CHECK_EQ(Value(TeagramIconFileActionForChoice(std::nullopt, true, true,
												  false, foreign, false)),
			 Value(TeagramIconFileAction::Skip));
	for (const auto choice : kTeagramIconPickerOrder) {
		CHECK_EQ(Value(TeagramIconFileActionForChoice(choice, true, true, false,
													  foreign, false)),
				 Value(TeagramIconFileAction::Skip));
		CHECK(!TeagramDockIconChoice(choice, false, foreign));
		CHECK_EQ(Value(TeagramIconFileActionForChoice(choice, true, true, false,
													  foreign, true)),
				 Value((choice == kDefaultTeagramIconChoice)
						   ? TeagramIconFileAction::Clear
						   : TeagramIconFileAction::Set));
	}
}

TEST_CASE(TeagramFileIconReplacedByHandComesBackWithOneClickOnItsChoice) {
	auto settings = TeagramIconPreferences{
		.savedChoice = Value(TeagramIconChoice::TPrimary),
		.fileIconOwned = true,
		.fileIconDigest = QByteArray("7"),
	};
	const auto replaced = TeagramFileIconOwnership(
		Present(8), ReadTeagramIconFileState(settings));
	const auto action = [&](TeagramIconChoice choice, bool picked) {
		return Value(TeagramIconFileActionForChoice(choice, true, true, false,
													replaced, picked));
	};
	// Start-up leaves it alone.
	CHECK_EQ(action(ReadTeagramIconChoice(settings), false),
			 Value(TeagramIconFileAction::Skip));

	auto previews
		= std::array<FakeTeagramIconPreview, kTeagramIconPickerChoiceCount>();
	auto pointers
		= std::array<FakeTeagramIconPreview *, kTeagramIconPickerChoiceCount>();
	for (auto index = 0; index != kTeagramIconPickerChoiceCount; ++index) {
		pointers[index] = &previews[index];
	}
	previews[0].selected = true;
	auto actions = std::vector<int>();
	ConnectTeagramIconPreviews(pointers, [&](TeagramIconChoice choice) {
		WriteTeagramIconChoice(settings, choice);
		actions.push_back(action(choice, true));
	});

	previews[0].click();
	CHECK_EQ(static_cast<int>(actions.size()), 1);
	CHECK_EQ(actions.back(), Value(TeagramIconFileAction::Clear));
	CHECK(previews[0].selected);

	previews[1].click();
	CHECK_EQ(static_cast<int>(actions.size()), 2);
	CHECK_EQ(actions.back(), Value(TeagramIconFileAction::Set));
	CHECK(!previews[0].selected);
	CHECK(previews[1].selected);
	CHECK(ReadStoredTeagramIconChoice(settings) == kTeagramIconPickerOrder[1]);
}

TEST_CASE(TeagramFileIconThatCannotBeVerifiedIsNotRewritten) {
	// The digest read failed after a write, then the icon was replaced by hand.
	const auto foreign = TeagramFileIconOwnership(
		Present(8), TeagramIconFileStateAfterWrite(kUnreadable));
	CHECK_EQ(Value(foreign), Value(FileIconOwnership::Unknown));
	for (const auto choice : kTeagramIconPickerOrder) {
		CHECK_EQ(Value(TeagramIconFileActionForChoice(choice, true, true, false,
													  foreign, false)),
				 Value(TeagramIconFileAction::Skip));
		CHECK(TeagramDockIconChoice(choice, false, foreign) == choice);
	}
}

TEST_CASE(TeagramFileIconSkipsWhenRoundIconOwnsBundle) {
	for (const auto choice : {
			 std::optional<TeagramIconChoice>(),
			 std::optional(TeagramIconChoice::MugSignal),
			 std::optional(TeagramIconChoice::MugGreen),
		 }) {
		CHECK_EQ(
			Value(TeagramIconFileActionForChoice(
				choice, true, true, true, FileIconOwnership::Teagram, true)),
			Value(TeagramIconFileAction::Skip));
	}
}

TEST_CASE(TeagramRoundIconMissingFromTheBundleRestoresTheMug) {
	const auto stored = std::make_optional(TeagramIconChoice::MugSignal);
	const auto state = TeagramIconFileStateAfterWrite(
		Present(7), TeagramIconChoice::MugSignal);
	const auto round = IsTeagramRoundIconActive(9, kNoIcon);
	CHECK(!round);
	const auto ownership = TeagramFileIconOwnership(kNoIcon, state);
	for (const auto picked : {false, true}) {
		CHECK_EQ(Value(TeagramIconFileActionForChoice(stored, true, true, round,
													  ownership, picked)),
				 Value(TeagramIconFileAction::Set));
	}
	CHECK(TeagramDockIconChoice(stored, round, ownership) == stored);
}

TEST_CASE(TeagramRoundIconOnTheBundleStaysUntouched) {
	const auto round = IsTeagramRoundIconActive(9, Present(9));
	CHECK(round);
	for (const auto picked : {false, true}) {
		CHECK_EQ(Value(TeagramIconFileActionForChoice(
					 TeagramIconChoice::MugSignal, true, true, round,
					 FileIconOwnership::Foreign, picked)),
				 Value(TeagramIconFileAction::Skip));
	}
}

TEST_CASE(TeagramRoundIconIsActiveOnlyWhileTheBundleMayCarryIt) {
	CHECK(!IsTeagramRoundIconActive(9, Present(8)));
	CHECK(IsTeagramRoundIconActive(9, kUnreadable));
	for (const auto current : {kNoIcon, kUnreadable, Present(9)}) {
		CHECK(!IsTeagramRoundIconActive(std::nullopt, current));
	}
}

TEST_CASE(TeagramIconIsReadForAStoredRoundIconEvenOnAPick) {
	const auto nothing = TeagramIconFileState();
	const auto written = TeagramIconFileStateAfterWrite(Present(7));
	const auto mug = std::make_optional(TeagramIconChoice::MugSignal);
	for (const auto picked : {false, true}) {
		CHECK(NeedsTeagramIconRead(std::nullopt, nothing, true, picked));
	}
	CHECK(NeedsTeagramIconRead(mug, nothing, false, false));
	CHECK(NeedsTeagramIconRead(std::nullopt, written, false, false));
	CHECK(!NeedsTeagramIconRead(std::nullopt, nothing, false, false));
	CHECK(!NeedsTeagramIconRead(mug, written, false, true));
}

TEST_CASE(TeagramFileIconSkipsWhenBundleIsNotWritable) {
	CHECK_EQ(Value(TeagramIconFileActionForChoice(
				 TeagramIconChoice::MugSignal, false, false, false,
				 FileIconOwnership::Teagram, true)),
			 Value(TeagramIconFileAction::Skip));
}

TEST_CASE(TeagramFileIconTellsForeignIconsFromItsOwn) {
	const auto none = TeagramIconFileState();
	const auto written = TeagramIconFileStateAfterWrite(Present(7));
	const auto writtenBefore = TeagramIconFileStateAfterWrite(kUnreadable);
	const auto check = [](TeagramIconDigest current, TeagramIconFileState state,
						  FileIconOwnership expected) {
		CHECK_EQ(Value(TeagramFileIconOwnership(current, state)),
				 Value(expected));
	};
	check(kNoIcon, none, FileIconOwnership::Teagram);
	check(kNoIcon, written, FileIconOwnership::Teagram);
	check(Present(7), none, FileIconOwnership::Foreign);
	check(Present(7), written, FileIconOwnership::Teagram);
	check(Present(8), written, FileIconOwnership::Foreign);
	check(Present(8), writtenBefore, FileIconOwnership::Unknown);
	check(kUnreadable, written, FileIconOwnership::Unknown);
}

TEST_CASE(TeagramFileIconIsClaimedWhenItsDigestCannotBeRead) {
	for (const auto digest : {kUnreadable, kNoIcon}) {
		const auto state = TeagramIconFileStateAfterWrite(digest);
		CHECK(state.verification() == TeagramIconFileVerification::Unverified);
		CHECK(!state.digest());
	}
	CHECK(TeagramIconFileStateAfterWrite(Present(7)).digest() == 7ULL);
}

TEST_CASE(TeagramDockIconFollowsTheStoredChoice) {
	CHECK(!TeagramDockIconChoice(std::nullopt, false,
								 FileIconOwnership::Teagram));
	for (const auto choice : kTeagramIconPickerOrder) {
		CHECK(TeagramDockIconChoice(choice, false, FileIconOwnership::Teagram)
			  == choice);
		CHECK(TeagramDockIconChoice(choice, false, FileIconOwnership::Unknown)
			  == choice);
	}
	CHECK(!TeagramDockIconChoice(TeagramIconChoice::MugSignal, true,
								 FileIconOwnership::Teagram));
	CHECK(TeagramDockIconChoice(TeagramIconChoice::TNavy, true,
								FileIconOwnership::Teagram)
		  == TeagramIconChoice::TNavy);
}

TEST_CASE(TeagramFileIconAlreadyWrittenForTheChoiceIsNotRewritten) {
	for (const auto choice : kTeagramIconPickerOrder) {
		const auto state = TeagramIconFileStateAfterWrite(Present(7), choice);
		const auto upToDate
			= IsTeagramFileIconUpToDate(Present(7), state, choice);
		CHECK(upToDate);
		// The default is never left written, see the test for its removal.
		if (choice != kDefaultTeagramIconChoice) {
			CHECK_EQ(Value(TeagramIconFileActionForChoice(
						 choice, true, true, false, FileIconOwnership::Teagram,
						 false, upToDate)),
					 Value(TeagramIconFileAction::Skip));
		}
		CHECK(TeagramDockIconChoice(choice, false, FileIconOwnership::Teagram)
			  == choice);
	}
}

TEST_CASE(TeagramFileIconIsWrittenWhenItIsNotTheOneForTheChoice) {
	const auto state
		= TeagramIconFileStateAfterWrite(Present(7), TeagramIconChoice::TNavy);
	// A pick whose write failed leaves the icon of the previous choice.
	CHECK(!IsTeagramFileIconUpToDate(Present(7), state,
									 TeagramIconChoice::MugSignal));
	// The app was replaced, so the bundle carries no custom icon.
	CHECK(!IsTeagramFileIconUpToDate(kNoIcon, state, TeagramIconChoice::TNavy));
	CHECK(!IsTeagramFileIconUpToDate(kUnreadable, state,
									 TeagramIconChoice::TNavy));
	CHECK(!IsTeagramFileIconUpToDate(Present(7),
									 TeagramIconFileStateAfterWrite(Present(7)),
									 TeagramIconChoice::TNavy));
}

TEST_CASE(TeagramFileIconSetWhileItsReadIsPendingIsNotOverwritten) {
	const auto read = TeagramIconFileStamp{.size = 1};
	auto writes = 0;
	const auto written = WriteTeagramFileIconIfUnchanged(
		std::make_optional(read),
		[] { return TeagramIconFileStamp{.size = 2}; }, [&] { ++writes; });
	CHECK(!written);
	CHECK_EQ(writes, 0);
}

TEST_CASE(TeagramFileIconChangedBeforeItsWriteIsReadAgain) {
	for (const auto choice : kTeagramIconPickerOrder) {
		auto dock = std::make_optional(choice);
		auto rereads = 0;
		UpdateTeagramDockIcon(dock, choice, false,
							  {.change = TeagramIconBundleChange::Reread,
							   .fileIcon = FileIconOwnership::Teagram},
							  [&] {
								  CHECK(!dock);
								  ++rereads;
							  });
		CHECK_EQ(rereads, 1);
		CHECK(!dock);
	}
}

TEST_CASE(TeagramDockIconIsSetWithoutAnotherRead) {
	for (const auto ownership : {
			 FileIconOwnership::Teagram,
			 FileIconOwnership::Unknown,
			 FileIconOwnership::Foreign,
		 }) {
		auto dock = std::optional<TeagramIconChoice>();
		auto rereads = 0;
		UpdateTeagramDockIcon(dock, TeagramIconChoice::TNavy, false,
							  {.fileIcon = ownership}, [&] { ++rereads; });
		CHECK_EQ(rereads, 0);
		CHECK(dock
			  == TeagramDockIconChoice(TeagramIconChoice::TNavy, false,
									   ownership));
	}
}

TEST_CASE(TeagramFileIconUnchangedSinceItsReadIsWritten) {
	const auto read = TeagramIconFileStamp{.size = 1};
	auto writes = 0;
	CHECK(WriteTeagramFileIconIfUnchanged(
		std::make_optional(read), [&] { return read; }, [&] { ++writes; }));
	CHECK_EQ(writes, 1);
}

TEST_CASE(TeagramFileIconPickIsWrittenWithoutAComparison) {
	auto stamps = 0;
	auto writes = 0;
	CHECK(WriteTeagramFileIconIfUnchanged(
		std::nullopt,
		[&] {
			++stamps;
			return TeagramIconFileStamp();
		},
		[&] { ++writes; }));
	CHECK_EQ(stamps, 0);
	CHECK_EQ(writes, 1);
}

TEST_CASE(TeagramIconReadOfAReplacedRequestIsDropped) {
	auto stamps = 0;
	const auto result = CheckTeagramIconRead(1, 2, {.size = 1}, [&] {
		++stamps;
		return TeagramIconFileStamp{.size = 2};
	});
	CHECK(result == TeagramIconReadResult::Superseded);
	CHECK_EQ(stamps, 0);
}

TEST_CASE(TeagramIconChangedDuringItsReadIsReadAgain) {
	CHECK(CheckTeagramIconRead(2, 2, {.size = 1},
							   [] { return TeagramIconFileStamp{.size = 2}; })
		  == TeagramIconReadResult::Changed);
}

TEST_CASE(TeagramIconUnchangedDuringItsReadIsUsed) {
	CHECK(CheckTeagramIconRead(2, 2, {.size = 1},
							   [] { return TeagramIconFileStamp{.size = 1}; })
		  == TeagramIconReadResult::Current);
}

TEST_CASE(TeagramIconIsCheckedAndReadOnlyByTheWorker) {
	for (const auto allowed : {true, false}) {
		auto calls = std::string();
		auto worker = std::function<void()>();
		auto result = std::optional<TeagramIconRead>();
		ReadTeagramIconAsync([&](auto task) { worker = std::move(task); },
							 [&] {
								 calls += 'c';
								 return allowed;
							 },
							 [&] {
								 calls += 's';
								 return TeagramIconFileStamp{.size = 1};
							 },
							 [&] {
								 calls += 'd';
								 return Present(7);
							 },
							 [&](TeagramIconRead read) { result = read; });
		CHECK(calls.empty());

		worker();
		CHECK(calls == (allowed ? "csd" : "c"));
		CHECK(result.has_value());
		CHECK(result->stamp.has_value() == allowed);
		CHECK(result->digest.kind()
			  == (allowed ? TeagramIconDigestKind::Present
						  : TeagramIconDigestKind::Unreadable));
	}
}

TEST_CASE(TeagramFileIconDigestReadLaterVerifiesTheWrite) {
	const auto claimed = TeagramIconFileStateAfterWrite(
		kUnreadable, TeagramIconChoice::MugSignal);
	const auto stamp = TeagramIconFileStamp{.size = 1};
	const auto state
		= TeagramIconFileStateWithDigest(claimed, stamp, stamp, Present(7));
	CHECK(state.has_value());
	CHECK(IsTeagramFileIconUpToDate(Present(7), *state,
									TeagramIconChoice::MugSignal));
}

TEST_CASE(TeagramFileIconReplacedBeforeItsDigestReadStaysUnverified) {
	const auto claimed = TeagramIconFileStateAfterWrite(
		kUnreadable, TeagramIconChoice::MugSignal);
	CHECK(!TeagramIconFileStateWithDigest(claimed, {.size = 1}, {.size = 2},
										  Present(8)));
	CHECK(!TeagramIconFileStateWithDigest({}, {}, {}, Present(8)));
}

TEST_CASE(TeagramFileIconStampTellsThatTheIconChanged) {
	const auto directory = QTemporaryDir();
	const auto path = directory.filePath(QString::fromLatin1("Icon"));
	const auto write = [&](const QByteArray &content) {
		// Past the granularity of the file times.
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		auto file = QFile(path);
		CHECK(file.open(QIODevice::WriteOnly));
		CHECK_EQ(file.write(content), content.size());
	};
	const auto none = ReadTeagramIconFileStamp(path);
	write("teagram");
	const auto own = ReadTeagramIconFileStamp(path);
	CHECK(own != none);
	CHECK(own == ReadTeagramIconFileStamp(path));
	// The same size, as another icon can have.
	write("another");
	CHECK(own != ReadTeagramIconFileStamp(path));
	CHECK(QFile::remove(path));
	CHECK(ReadTeagramIconFileStamp(path) == none);
}

TEST_CASE(TeagramFileIconStatePersists) {
	auto settings = TeagramIconPreferences();
	CHECK(!Written(ReadTeagramIconFileState(settings)));
	WriteTeagramIconFileState(
		settings, TeagramIconFileStateAfterWrite(Present(0xFFFFFFFFFFFFFFFFULL),
												 TeagramIconChoice::MugSky));
	CHECK(ReadTeagramIconFileState(settings).digest() == 0xFFFFFFFFFFFFFFFFULL);
	CHECK(ReadTeagramIconFileState(settings).choice()
		  == TeagramIconChoice::MugSky);
	WriteTeagramIconFileState(settings, {});
	CHECK(!Written(ReadTeagramIconFileState(settings)));
}

TEST_CASE(TeagramFileIconWrittenBeforeDigestsStaysOwned) {
	auto settings = TeagramIconPreferences{.fileIconOwned = true};
	const auto state = ReadTeagramIconFileState(settings);
	CHECK(state.verification() == TeagramIconFileVerification::Unverified);
	CHECK(!state.digest());
}

TEST_CASE(TeagramFileIconWithCorruptDigestStaysOwnedWithoutIt) {
	auto settings = TeagramIconPreferences{
		.fileIconOwned = true,
		.fileIconDigest = QByteArray("12x"),
	};
	const auto state = ReadTeagramIconFileState(settings);
	CHECK(state.verification() == TeagramIconFileVerification::Unverified);
	CHECK(!state.digest());
}

TEST_CASE(TeagramFileIconOnlyAStoredDigestCanBeCorrupt) {
	const auto corrupt = [](bool owned, const char *digest) {
		auto settings = TeagramIconPreferences{
			.fileIconOwned = owned,
			.fileIconDigest = QByteArray(digest),
		};
		return IsTeagramIconFileDigestCorrupt(settings);
	};
	CHECK(corrupt(true, "12x"));
	CHECK(corrupt(true, "0"));
	CHECK(!corrupt(true, ""));
	CHECK(!corrupt(true, "7"));
	CHECK(corrupt(false, "12x"));
	CHECK(!corrupt(false, ""));
}

TEST_CASE(TeagramIconDigestOfZeroIsUnreadable) {
	CHECK(Present(0).kind() == TeagramIconDigestKind::Unreadable);
	CHECK(!Present(0).value());
}

TEST_CASE(TeagramFileIconBundleChangeFollowsTheWrite) {
	using Action = TeagramIconFileAction;
	using Outcome = TeagramIconWriteOutcome;
	using Change = TeagramIconBundleChange;
	const auto check = [](Action action, Outcome outcome, Change change) {
		const auto update = TeagramIconBundleUpdateAfter(
			action, outcome, FileIconOwnership::Foreign);
		CHECK(update.change == change);
		CHECK(update.fileIcon == FileIconOwnership::Foreign);
	};
	check(Action::Set, Outcome::Applied, Change::Written);
	check(Action::Clear, Outcome::Applied, Change::Cleared);
	check(Action::Skip, Outcome::NotApplied, Change::None);
	for (const auto action : {Action::Set, Action::Clear}) {
		check(action, Outcome::NotApplied, Change::None);
		check(action, Outcome::Changed, Change::Reread);
	}
}

TEST_CASE(TeagramFileIconBundleChangeIsStored) {
	auto settings = TeagramIconPreferences();
	auto reads = 0;
	const auto store = [&](TeagramIconBundleChange change) {
		StoreTeagramIconBundleChange(
			settings, change, TeagramIconChoice::TNavy, [&] {
				// The digest read finds the write already claimed.
				CHECK(Written(ReadTeagramIconFileState(settings)));
				++reads;
			});
	};

	store(TeagramIconBundleChange::Written);
	CHECK_EQ(reads, 1);
	CHECK(!ReadTeagramIconFileState(settings).digest());
	CHECK(ReadTeagramIconFileState(settings).choice()
		  == TeagramIconChoice::TNavy);

	store(TeagramIconBundleChange::None);
	store(TeagramIconBundleChange::Reread);
	CHECK(Written(ReadTeagramIconFileState(settings)));

	store(TeagramIconBundleChange::Cleared);
	CHECK(!Written(ReadTeagramIconFileState(settings)));
	CHECK_EQ(reads, 1);
}

TEST_CASE(TeagramFileIconFlagOfOlderInstallsGoesWithTheIcon) {
	auto settings = TeagramIconPreferences{.fileIconOwned = true};
	StoreTeagramIconBundleChange(settings, TeagramIconBundleChange::Cleared,
								 TeagramIconChoice::TPrimary, [] {});
	CHECK(!settings.fileIconOwned);
	CHECK(!Written(ReadTeagramIconFileState(settings)));
}

TEST_CASE(TeagramFileIconWriteDoesNotStoreTheFlagOfOlderInstalls) {
	auto settings = TeagramIconPreferences();
	WriteTeagramIconFileState(
		settings,
		TeagramIconFileStateAfterWrite(Present(7), TeagramIconChoice::TNavy));
	CHECK(!settings.fileIconOwned);
	CHECK(Written(ReadTeagramIconFileState(settings)));
}

TEST_CASE(EveryTeagramIconRendersInsideTheMacIconTemplate) {
	CHECK_EQ(kTeagramIconChoiceCount, 12);
	for (auto index = 0; index != kTeagramIconChoiceCount; ++index) {
		const auto choice = static_cast<TeagramIconChoice>(index);
		const auto image = RenderTeagramIconImage(choice);
		CHECK(!image.isNull());
		CHECK(image.size() == QSize(1024, 1024));
		CHECK(image.devicePixelRatioF() == 2.);
		CHECK_EQ(image.pixelColor(512, 512).alpha(), 255);
		CHECK_EQ(image.pixelColor(99, 512).alpha(), 0);
		CHECK_EQ(image.pixelColor(101, 512).alpha(), 255);

		// The outer signal arc peaks at SVG (494, 202), mapping to pixel
		// (497, 262) in the macOS icon template.
		auto expectedArcColor = QColor();
		auto expectedTColor = QColor();
		switch (choice) {
		case TeagramIconChoice::MugSignal:
		case TeagramIconChoice::MugTea:
		case TeagramIconChoice::MugCrimson:
		case TeagramIconChoice::MugBrown:
			expectedArcColor = QColor(Qt::white);
			break;
		case TeagramIconChoice::MugGreen:
			expectedArcColor = QColor(31, 167, 116);
			break;
		case TeagramIconChoice::MugSky:
			expectedArcColor = QColor(46, 139, 192);
			break;
		case TeagramIconChoice::TPrimary:
		case TeagramIconChoice::TCrimson:
		case TeagramIconChoice::TBrown:
			expectedTColor = QColor(Qt::white);
			break;
		case TeagramIconChoice::TNavy:
			expectedTColor = QColor(125, 211, 252);
			break;
		case TeagramIconChoice::TNight:
			expectedTColor = QColor(52, 211, 153);
			break;
		case TeagramIconChoice::TPaper:
			expectedTColor = QColor(15, 122, 87);
			break;
		}
		if (expectedArcColor.isValid()) {
			for (const auto y : std::array{ 262, 310, 359 }) {
				CHECK(image.pixelColor(497, y) == expectedArcColor);
			}
		} else {
			// T variants leave the signal arc area as smooth tile gradient.
			const auto arcPixel = image.pixelColor(497, 262);
			const auto left = image.pixelColor(300, 262);
			const auto right = image.pixelColor(700, 262);
			const auto IsBetween = [](int value, int first, int second) {
				return (value >= qMin(first, second) - 2)
					&& (value <= qMax(first, second) + 2);
			};
			CHECK(IsBetween(arcPixel.red(), left.red(), right.red()));
			CHECK(IsBetween(arcPixel.green(), left.green(), right.green()));
			CHECK(IsBetween(arcPixel.blue(), left.blue(), right.blue()));
			CHECK(image.pixelColor(497, 360) == expectedTColor);
		}
	}
}
