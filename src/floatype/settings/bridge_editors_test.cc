#include <sys/stat.h>

#include <string>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "floatype/config/settings_file.h"
#include "floatype/settings/bridge.h"
#include "floatype/zenz/zenz_memory.h"
#include "testing/gmock.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc::floatype {
namespace {

std::string Take(char* text) {
  std::string out = text;
  FloatypeSettingsFree(text);
  return out;
}

class BridgeZenzMemoryTest : public testing::TestWithTempUserProfile {};

TEST_F(BridgeZenzMemoryTest, ListsAndForgetsTheLearningData) {
  ZenzMemory::TurnedDown().Add("かんじ", "完治");
  ZenzMemory::Accepted().Add("きかい", "機械");
  ZenzMemory::Accepted().Add("よい", "良い");
  EXPECT_EQ(Take(FloatypeSettingsZenzMemory()),
            "0\tかんじ\t完治\n2\tよい\t良い\n2\tきかい\t機械\n")
      << "by kind, the newest first";

  FloatypeSettingsZenzForget(2, "きかい", "機械");
  EXPECT_FALSE(ZenzMemory::Accepted().Contains("きかい", "機械"));
  EXPECT_TRUE(ZenzMemory::Accepted().Contains("よい", "良い"));
  FloatypeSettingsZenzForget(9, "よい", "良い");  // No such kind.

  ZenzMemory::Pinned().Add("さいとう", "齋藤");
  ZenzMemory::Hidden().Add("きかい", "器械");
  FloatypeSettingsZenzForgetAll();
  EXPECT_EQ(Take(FloatypeSettingsZenzMemory()),
            "4\tさいとう\t齋藤\n5\tきかい\t器械\n")
      << "pinned and hidden words stay";
  FloatypeSettingsZenzForget(4, "さいとう", "齋藤");
  FloatypeSettingsZenzForget(5, "きかい", "器械");
  EXPECT_EQ(Take(FloatypeSettingsZenzMemory()), "");
}

TEST(BridgeCharacterFormsTest, ReadsAndWritesTheTable) {
  const std::string rows = Take(FloatypeSettingsCharacterForms(""));
  EXPECT_TRUE(absl::StartsWith(rows, "ア\tFULL_WIDTH\tFULL_WIDTH\n"))
      << "the default table for none: " << rows;
  EXPECT_TRUE(absl::StrContains(rows, "0\tHALF_WIDTH\tHALF_WIDTH\n"));

  const std::string value = Take(FloatypeSettingsWithCharacterForms(
      "ア\tFULL_WIDTH\tHALF_WIDTH\n0\tFULL_WIDTH\tLAST_FORM\n"));
  EXPECT_EQ(value,
            "[{group = \"ア\", preedit_character_form = \"FULL_WIDTH\", "
            "conversion_character_form = \"HALF_WIDTH\"}, {group = \"0\", "
            "preedit_character_form = \"FULL_WIDTH\", "
            "conversion_character_form = \"LAST_FORM\"}]");
  EXPECT_EQ(Take(FloatypeSettingsCharacterForms(
                absl::StrCat("character_form_rules = ", value).c_str())),
            "ア\tFULL_WIDTH\tHALF_WIDTH\n0\tFULL_WIDTH\tLAST_FORM\n");
  EXPECT_EQ(FloatypeSettingsWithCharacterForms("ア\tWIDE\tHALF_WIDTH\n"),
            nullptr);
  EXPECT_EQ(FloatypeSettingsWithCharacterForms(""), nullptr);
}

TEST(BridgeRomanTableTest, ReadsEditsAndKeepsTheDefaultAsNone) {
  const std::string defaults = Take(FloatypeSettingsRomanRows(nullptr));
  EXPECT_TRUE(absl::StrContains(defaults, "ka\tか\t\n")) << "Mozc's table";
  EXPECT_EQ(Take(FloatypeSettingsRomanTable("")), defaults)
      << "the default when the settings have none";
  EXPECT_EQ(Take(FloatypeSettingsRomanTableValue(defaults.c_str())), "\"\"")
      << "the default table is saved as none";

  EXPECT_EQ(Take(FloatypeSettingsRomanRows("a\tあ\n\nkk\tっ\tk\nx\r\n")),
            "a\tあ\t\nkk\tっ\tk\n")
      << "a blank line and a line of one field left out";
  const char kRows[] = "a\tあ\t\nkk\tっ\tk\n\tい\t\nq\t\t\n";
  EXPECT_EQ(Take(FloatypeSettingsRomanTableText(kRows)), "a\tあ\nkk\tっ\tk\n")
      << "rows without an input, or without output and next, left out";
  const std::string value = Take(FloatypeSettingsRomanTableValue(kRows));
  EXPECT_EQ(value, "\"a\\tあ\\nkk\\tっ\\tk\\n\"");
  EXPECT_EQ(Take(FloatypeSettingsRomanTable(
                absl::StrCat("custom_roman_table = ", value).c_str())),
            "a\tあ\t\nkk\tっ\tk\n");
  EXPECT_EQ(FloatypeSettingsRomanTableValue("\tい\t\n"), nullptr);
}

TEST(BridgeKeymapTest, NamesEveryModeAndCommandInJapanese) {
  const std::string names = Take(FloatypeSettingsKeymapNames());
  int commands = 0;
  for (const absl::string_view line :
       absl::StrSplit(names, '\n', absl::SkipEmpty())) {
    const std::vector<absl::string_view> fields = absl::StrSplit(line, '\t');
    ASSERT_EQ(fields.size(), 3);
    EXPECT_NE(fields[1], fields[2]) << "no Japanese name: " << fields[1];
    commands += fields[0] == "command";
  }
  EXPECT_GT(commands, 30);
  EXPECT_FALSE(absl::StrContains(names, "\tIMEOn\t")) << "not on a Mac";
}

TEST(BridgeKeymapTest, KeepsTheRowsItDoesNotShow) {
  const char kTable[] =
      "status\tkey\tcommand\n"
      "Composition\tCtrl a\tMoveCursorToBeginning\n"
      "# a comment\n"
      "Precomposition\tKanji\tIMEOn\n"
      "Composition\tShift Space\tCommit|IMEOff\n"
      "Conversion\tSpace\tSegmentFocusRight\n";
  const std::string rows = Take(FloatypeSettingsKeymapRows(kTable));
  EXPECT_EQ(rows,
            "Composition\tCtrl a\tMoveCursorToBeginning\t1\n"
            "Conversion\tSpace\tSegmentFocusRight\t1\n"
            "Precomposition\tKanji\tIMEOn\t0\n"
            "Composition\tShift Space\tCommit|IMEOff\t0\n");
  EXPECT_EQ(Take(FloatypeSettingsKeymapText(rows.c_str())),
            "status\tkey\tcommand\n"
            "Composition\tCtrl a\tMoveCursorToBeginning\n"
            "Conversion\tSpace\tSegmentFocusRight\n"
            "Precomposition\tKanji\tIMEOn\n"
            "Composition\tShift Space\tCommit|IMEOff\n");
  const std::string value = Take(FloatypeSettingsKeymapValue(rows.c_str()));
  EXPECT_EQ(Take(FloatypeSettingsKeymap(
                absl::StrCat("session_keymap = \"CUSTOM\"\n"
                             "custom_keymap_table = ",
                             value, "\n")
                    .c_str())),
            rows)
      << "read back as written";
  EXPECT_EQ(FloatypeSettingsKeymapValue(
                "Precomposition\tKanji\tIMEOn\t0\n"),
            nullptr)
      << "no row shown: an empty table to Mozc";
}

TEST(BridgeKeymapTest, OpensAPresetAsItsFile) {
  const std::string msime = Take(FloatypeSettingsKeymapPreset("MSIME"));
  EXPECT_TRUE(absl::StrContains(msime, "\t1\n"));
  EXPECT_EQ(Take(FloatypeSettingsKeymap("session_keymap = \"MSIME\"\n")),
            msime);
  EXPECT_EQ(Take(FloatypeSettingsKeymapPreset("CUSTOM")), "");
}

TEST(BridgeKeymapTest, ChecksAKey) {
  EXPECT_EQ(FloatypeSettingsKeymapKeyIsValid("Ctrl Shift a"), 1);
  EXPECT_EQ(FloatypeSettingsKeymapKeyIsValid("Henkan"), 1);
  EXPECT_EQ(FloatypeSettingsKeymapKeyIsValid("Kanji"), 0);
  EXPECT_EQ(FloatypeSettingsKeymapKeyIsValid("NoSuchKey"), 0);
}

class BridgeEnglishWordsTest : public testing::TestWithTempUserProfile {
 protected:
  void SetUp() override {
    // A folder of its own, never the user's ~/.config/floatype.
    SetUserFilesDir(SystemUtil::GetUserProfileDirectory(),
                    /*report_errors=*/false);
    path_ = UserFilePath(kEnglishWordsFile);
  }
  void TearDown() override { SetUserFilesDir("", false); }

  std::string Contents() { return FileUtil::GetContents(path_).value_or(""); }

  std::string path_;
};

TEST_F(BridgeEnglishWordsTest, StartsANewFileWithItsHeader) {
  const std::string listed = Take(FloatypeSettingsEnglishWords());
  EXPECT_TRUE(absl::StrContains(listed, "page\t1\t0\n")) << "a preset word";
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("quokka", 0), nullptr);
  EXPECT_TRUE(absl::StartsWith(Contents(), "# floatype: "));
  EXPECT_TRUE(absl::EndsWith(Contents(), "\nquokka\n"));
  EXPECT_TRUE(absl::StartsWith(Take(FloatypeSettingsEnglishWords()),
                               "quokka\t1\t2\n"))
      << "the file's words first, from the file alone";
}

TEST_F(BridgeEnglishWordsTest, ListsTheGeneralWordsWithTheirRows) {
  // All of them, counted, and no more than asked for.
  const std::string all = Take(FloatypeSettingsGeneralEnglishWords("", 3));
  EXPECT_EQ(all, "88678\naaa\t3\t3\naachen\t3\t3\naah\t3\t3\n");
  // Those with the letters in them, in any case and anywhere in the word.
  const std::string tabl = Take(FloatypeSettingsGeneralEnglishWords(" TABL ", 500));
  EXPECT_TRUE(absl::StrContains(tabl, "\ntable\t3\t3\n")) << tabl;
  EXPECT_TRUE(absl::StrContains(tabl, "\nvegetable\t3\t3\n")) << tabl;
  EXPECT_EQ(Take(FloatypeSettingsGeneralEnglishWords("zzzzqq", 500)), "0\n");
  // The word itself first, then those that begin with the letters, then the
  // rest: ranked before the cut.
  EXPECT_EQ(Take(FloatypeSettingsGeneralEnglishWords("table", 1)),
            "187\ntable\t3\t3\n");
  EXPECT_TRUE(absl::StartsWith(
      Take(FloatypeSettingsGeneralEnglishWords("table", 500)),
      "187\ntable\t3\t3\ntableau\t3\t3\n"));
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsGeneralEnglishWords("table", 500)),
      "\ntableware\t3\t3\nacceptable\t3\t3\n"));
  // A preset word of the list is as its row has it, written so, and a word
  // the file changes as the file has it.
  EXPECT_EQ(Take(FloatypeSettingsGeneralEnglishWords("github", 500)),
            "1\nGitHub\t1\t0\n");
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsGeneralEnglishWords("page", 500)), "\npage\t1\t0\n"));
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("table\npage", 1), nullptr);
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Vegetable", 0), nullptr);
  const std::string changed =
      Take(FloatypeSettingsGeneralEnglishWords("tabl", 500));
  EXPECT_TRUE(absl::StrContains(changed, "\ntable\t0\t2\n")) << changed;
  EXPECT_TRUE(absl::StrContains(changed, "\nVegetable\t1\t2\n")) << changed;
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsGeneralEnglishWords("page", 500)), "\npage\t0\t1\n"));
  // Its line removed, a word is the general list's alone again.
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("table", 2), nullptr);
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsGeneralEnglishWords("tabl", 500)),
      "\ntable\t3\t3\n"));
}

TEST_F(BridgeEnglishWordsTest, TakesOutAndForgets) {
  Take(FloatypeSettingsEnglishWords());
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("page\nquokka", 1), nullptr);
  const std::string listed = Take(FloatypeSettingsEnglishWords());
  EXPECT_TRUE(absl::StrContains(listed, "page\t0\t1\n")) << listed;
  EXPECT_TRUE(absl::StrContains(listed, "quokka\t0\t2\n")) << listed;
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("page", 2), nullptr);
  EXPECT_TRUE(absl::StrContains(Take(FloatypeSettingsEnglishWords()),
                                "page\t1\t0\n"))
      << "as the presets say again";
  EXPECT_FALSE(absl::StrContains(Contents(), "page"));
}

TEST_F(BridgeEnglishWordsTest, ListsAndWritesSpellingsAndWordsOnlyOffered) {
  Take(FloatypeSettingsEnglishWords());
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Quokka", 0), nullptr);
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Wombat", 3), nullptr);
  EXPECT_TRUE(absl::EndsWith(Contents(), "\nQuokka\n?Wombat\n")) << Contents();
  EXPECT_TRUE(absl::StartsWith(Take(FloatypeSettingsEnglishWords()),
                               "Quokka\t1\t2\nWombat\t2\t2\n"));
  // A preset word only offered: the file's line stands in for the preset's.
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Page", 3), nullptr);
  const std::string listed = Take(FloatypeSettingsEnglishWords());
  EXPECT_TRUE(absl::StrContains(listed, "Page\t2\t1\n")) << listed;
  EXPECT_FALSE(absl::StrContains(listed, "page\t1\t0\n")) << listed;
  // Written so again, in place.
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Wombat", 0), nullptr);
  EXPECT_TRUE(absl::StrContains(Contents(), "\nQuokka\nWombat\n?Page\n"))
      << Contents();
  EXPECT_NE(FloatypeSettingsEditEnglishWords("Wombat", 4), nullptr)
      << "no such way";
  char* why = FloatypeSettingsEditEnglishWords("numbat", 3);
  ASSERT_NE(why, nullptr) << "offers nothing";
  EXPECT_TRUE(absl::StrContains(why, "小文字だけ")) << why;
  FloatypeSettingsFree(why);
  EXPECT_FALSE(absl::StrContains(Contents(), "numbat"));
}

TEST_F(BridgeEnglishWordsTest, ListsAWordWithTwoLinesOnce) {
  // Kept in letters as typed, with a spelling to pick: one row, 候補のみ.
  ASSERT_TRUE(FileUtil::SetContents(path_, "quokka\n?Quokka\n").ok());
  const std::string listed = Take(FloatypeSettingsEnglishWords());
  EXPECT_TRUE(absl::StartsWith(listed, "Quokka\t2\t2\n")) << listed;
  EXPECT_FALSE(absl::StrContains(listed, "quokka\t")) << listed;
  // The presets' too.
  EXPECT_TRUE(absl::StrContains(listed, "\nApache\t2\t0\n")) << listed;
  EXPECT_FALSE(absl::StrContains(listed, "\napache\t")) << listed;
  // Written so: one line takes the place of both.
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("Quokka", 0), nullptr);
  EXPECT_EQ(Contents(), "Quokka\n");
}

TEST_F(BridgeEnglishWordsTest, RefusesAWordTheFileWouldLeaveOut) {
  Take(FloatypeSettingsEnglishWords());
  char* why = FloatypeSettingsEditEnglishWords("ab", 0);
  ASSERT_NE(why, nullptr);
  EXPECT_TRUE(absl::StrContains(Take(why), "「ab」は使えません"));
  EXPECT_FALSE(FileUtil::FileExists(path_).ok()) << "nothing written";
}

TEST_F(BridgeEnglishWordsTest, NeverWritesOverAFileChangedSinceRead) {
  ASSERT_TRUE(FileUtil::SetContents(path_, "quokka\n").ok());
  Take(FloatypeSettingsEnglishWords());
  ASSERT_TRUE(FileUtil::SetContents(path_, "quokka\nslack\n").ok());
  char* why = FloatypeSettingsEditEnglishWords("zoom", 0);
  ASSERT_NE(why, nullptr);
  EXPECT_TRUE(absl::StrContains(Take(why), "書き換えられた"));
  EXPECT_EQ(Contents(), "quokka\nslack\n");
  EXPECT_EQ(FloatypeSettingsEditEnglishWords("zoom", 0), nullptr)
      << "read again, so the next edit goes through";
  EXPECT_EQ(Contents(), "quokka\nslack\nzoom\n");
}

TEST_F(BridgeEnglishWordsTest, NeverWritesOverAFileItCannotRead) {
  ASSERT_TRUE(FileUtil::SetContents(path_, "quokka\n").ok());
  ASSERT_EQ(chmod(path_.c_str(), 0), 0);
  Take(FloatypeSettingsEnglishWords());
  char* why = FloatypeSettingsEditEnglishWords("zoom", 0);
  chmod(path_.c_str(), 0600);
  ASSERT_NE(why, nullptr);
  EXPECT_TRUE(absl::StrContains(Take(why), "読めない"));
  EXPECT_EQ(Contents(), "quokka\n");
}

}  // namespace
class BridgeExternalDictionariesTest : public testing::TestWithTempUserProfile {
 protected:
  void SetUp() override {
    // A folder of its own, never the user's ~/.config/floatype.
    SetUserFilesDir(SystemUtil::GetUserProfileDirectory(),
                    /*report_errors=*/false);
    dir_ = UserFilePath("dictionaries");
    elsewhere_ = FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                                    "elsewhere");
    ASSERT_OK(FileUtil::CreateDirectory(elsewhere_));
  }
  void TearDown() override { SetUserFilesDir("", false); }

  // A file kept outside the folder.
  std::string Elsewhere(absl::string_view name, absl::string_view text) {
    const std::string path = FileUtil::JoinPath(elsewhere_, name);
    EXPECT_OK(FileUtil::SetContents(path, text));
    return path;
  }

  std::string dir_, elsewhere_;
};

TEST_F(BridgeExternalDictionariesTest, AddsALinkAndListsWhatItGives) {
  EXPECT_EQ(Take(FloatypeSettingsExternalDictionaries()), "");
  const std::string parts =
      Elsewhere("parts.tsv", "せいひんえー\tABC-1234\nだめ\tA\tB\nめーる\tよろしく\n");
  // The folder is made with the first dictionary.
  EXPECT_EQ(FloatypeSettingsAddExternalDictionary(parts.c_str()), nullptr);
  EXPECT_EQ(Take(FloatypeSettingsExternalDictionaries()),
            absl::StrCat("parts.tsv\t1\t", parts, "\t2\t1\t\n"));
  // A file of the folder itself is listed with no target.
  ASSERT_OK(FileUtil::SetContents(FileUtil::JoinPath(dir_, "own.tsv"),
                                  "あ\tA\n"));
  EXPECT_TRUE(absl::StartsWith(Take(FloatypeSettingsExternalDictionaries()),
                               "own.tsv\t1\t\t1\t0\t\n"));
  // What cannot be added says why, and nothing changes.
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsAddExternalDictionary(parts.c_str())), "もうあります"));
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsAddExternalDictionary(
          Elsewhere("notes.txt", "あ\tA\n").c_str())),
      ".tsv"));
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsAddExternalDictionary(
          FileUtil::JoinPath(elsewhere_, "none.tsv").c_str())),
      "読めません"));
}

TEST_F(BridgeExternalDictionariesTest, TurnsOffAndOnAndRemovesALinkOnly) {
  const std::string parts = Elsewhere("parts.tsv", "あ\tA\n");
  ASSERT_EQ(FloatypeSettingsAddExternalDictionary(parts.c_str()), nullptr);
  ASSERT_OK(FileUtil::SetContents(FileUtil::JoinPath(dir_, "own.tsv"),
                                  "あ\tA\n"));
  // Off, a file keeps its place under another name and gives nothing.
  EXPECT_EQ(FloatypeSettingsSetExternalDictionaryOn("parts.tsv", 0), nullptr);
  EXPECT_EQ(Take(FloatypeSettingsExternalDictionaries()),
            absl::StrCat("own.tsv\t1\t\t1\t0\t\nparts.tsv.off\t0\t", parts,
                         "\t0\t0\t\n"));
  // A name taken, on or off, is not added again.
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsAddExternalDictionary(parts.c_str())), "もうあります"));
  EXPECT_EQ(FloatypeSettingsSetExternalDictionaryOn("parts.tsv.off", 1),
            nullptr);
  EXPECT_TRUE(absl::StrContains(Take(FloatypeSettingsExternalDictionaries()),
                                "parts.tsv\t1\t"));
  // Removing takes the link away and leaves the file it pointed to.
  EXPECT_EQ(FloatypeSettingsRemoveExternalDictionary("parts.tsv"), nullptr);
  EXPECT_OK(FileUtil::FileExists(parts));
  EXPECT_EQ(Take(FloatypeSettingsExternalDictionaries()),
            "own.tsv\t1\t\t1\t0\t\n");
  // A file of the folder is the user's own: not removed from here.
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsRemoveExternalDictionary("own.tsv")), "Finder"));
  EXPECT_OK(FileUtil::FileExists(FileUtil::JoinPath(dir_, "own.tsv")));
  // A name with a path in it is no file of the folder.
  EXPECT_TRUE(absl::StrContains(
      Take(FloatypeSettingsRemoveExternalDictionary("../elsewhere/parts.tsv")),
      "見つかりません"));
}

TEST_F(BridgeExternalDictionariesTest, SaysWhyAFileGivesNothing) {
  const std::string gone = Elsewhere("gone.tsv", "あ\tA\n");
  ASSERT_EQ(FloatypeSettingsAddExternalDictionary(gone.c_str()), nullptr);
  ASSERT_OK(FileUtil::Unlink(gone));
  ASSERT_OK(FileUtil::SetContents(FileUtil::JoinPath(dir_, "latin.tsv"),
                                  "\xff\tA\n"));
  EXPECT_EQ(Take(FloatypeSettingsExternalDictionaries()),
            absl::StrCat("gone.tsv\t1\t", gone,
                         "\t0\t0\t読めません\n"
                         "latin.tsv\t1\t\t0\t0\tUTF-8 ではないので読みません\n"));
}

}  // namespace mozc::floatype
