#include "floatype/config/external_dictionary.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "base/clock_mock.h"
#include "base/file/temp_dir.h"
#include "base/file_util.h"
#include "floatype/config/settings_file.h"
#include "testing/gmock.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc::floatype {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Pair;

std::vector<std::pair<std::string, std::string>> Pairs(
    const ExternalDictionaryEntries& entries) {
  std::vector<std::pair<std::string, std::string>> pairs;
  for (size_t i = 0; i < entries.size(); ++i) {
    pairs.emplace_back(entries.reading(i), entries.candidate(i));
  }
  return pairs;
}

TEST(ParseExternalDictionaryTest, ALineIsAReadingATabAndACandidate) {
  const ExternalDictionaryLines lines = ParseExternalDictionary(
      "\xEF\xBB\xBF# 型番\n"
      "せいひんえー\tABC-1234\r\n"
      "\n"
      "  \n"
      "あいさつ\tお世話になっております。 \n"
      "せいひんえー\tABC-1234 (旧)");
  EXPECT_THAT(Pairs(lines.entries),
              ElementsAre(Pair("せいひんえー", "ABC-1234"),
                          Pair("あいさつ", "お世話になっております。 "),
                          Pair("せいひんえー", "ABC-1234 (旧)")));
  EXPECT_THAT(lines.left_out, IsEmpty());
}

TEST(ParseExternalDictionaryTest, LinesItCannotUseAreLeftOut) {
  const ExternalDictionaryLines lines = ParseExternalDictionary(absl::StrCat(
      "よみだけ\n",                          // 1: no tab.
      "よみ\tかな\t品詞\n",                  // 2: three fields.
      "\t候補\n",                            // 3: no reading.
      "よみ\t\n",                            // 4: no candidate.
      std::string(257, 'a'), "\t長い読み\n",  // 5
      "よみ\t", std::string(1025, 'a'), "\n",  // 6
      // A control character would be typed as a key where it is committed.
      "よみ\tls\rwhoami\n",        // 7: a carriage return, Enter in a terminal.
      "よみ\t\x1b[2J\n",           // 8: an escape.
      "よみ\tdel\x7F\n",           // 9
      "よみ\tあ\xC2\x9Bい\n",      // 10: U+009B.
      "よ\x01み\tかな\n",          // 11: in the reading.
      "つかえる\t使える\n",
      "かふぇ\tcaf\xC3\xA9\xC2\xA0\n"));  // U+00E9 and U+00A0 are not controls.
  EXPECT_THAT(Pairs(lines.entries),
              ElementsAre(Pair("つかえる", "使える"),
                          Pair("かふぇ", "caf\xC3\xA9\xC2\xA0")));
  EXPECT_THAT(lines.left_out,
              ElementsAre("1 行目", "2 行目", "3 行目", "4 行目", "5 行目",
                          "6 行目", "7 行目", "8 行目", "9 行目", "10 行目",
                          "11 行目"));
}

TEST(ParseExternalDictionaryTest, AReadingIsAsAConversionsKey) {
  // The key of a conversion has its letters and digits half width.
  const ExternalDictionaryLines lines =
      ParseExternalDictionary("２０２６ねん\t令和8年\nＡｐｉきー\tAPI_KEY\n");
  EXPECT_THAT(Pairs(lines.entries), ElementsAre(Pair("2026ねん", "令和8年"),
                                                Pair("Apiきー", "API_KEY")));
}

class ExternalDictionaryTest : public ::testing::Test {
 protected:
  void SetUp() override {
    Clock::SetClockForUnitTest(&clock_);
    SetUserFilesDir(dir_.path(), /*report_errors=*/false);
  }
  void TearDown() override {
    SetUserFilesDir("", false);
    Clock::SetClockForUnitTest(nullptr);
  }

  std::string Folder() const {
    return FileUtil::JoinPath(dir_.path(), kExternalDictionaryDir);
  }
  void Write(const std::string& name, const std::string& text) {
    if (!FileUtil::DirectoryExists(Folder()).ok()) {
      ASSERT_OK(FileUtil::CreateDirectory(Folder()));
    }
    ASSERT_OK(FileUtil::SetContents(FileUtil::JoinPath(Folder(), name), text));
  }
  // The candidates of `reading` a second later, when the folder is looked at
  // again.
  std::vector<std::string> Later(const std::string& reading) {
    clock_.Advance(absl::Seconds(1));
    return Now(reading);
  }
  static std::vector<std::string> Now(const std::string& reading) {
    return CurrentExternalDictionary()->Candidates(reading);
  }

  ClockMock clock_{absl::FromUnixSeconds(1000)};
  TempDirectory dir_ = TempDirectory::Default().CreateTempDirectory().value();
};

TEST_F(ExternalDictionaryTest, WithoutTheFolderThereIsNothing) {
  EXPECT_TRUE(CurrentExternalDictionary()->empty());
}

TEST_F(ExternalDictionaryTest, TheFilesCountInTheOrderOfTheirNames) {
  Write("b.tsv", "かいぎ\tB-1\nかいぎ\tA-1\nほか\t他\n");
  Write("a.tsv", "かいぎ\tA-1\nかいぎ\tA-2\n");
  // Not dictionaries: another extension, a file an editor leaves, a folder.
  Write("notes.txt", "かいぎ\tTXT\n");
  Write(".a.tsv", "かいぎ\tDOT\n");
  ASSERT_OK(FileUtil::CreateDirectory(FileUtil::JoinPath(Folder(), "d.tsv")));
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1", "A-2", "B-1"));
  EXPECT_THAT(Now("ほか"), ElementsAre("他"));
  EXPECT_THAT(Now("かい"), IsEmpty());
}

TEST_F(ExternalDictionaryTest, AReadingGivesSixtyFourCandidatesAtMost) {
  std::string text;
  for (int i = 0; i < 70; ++i) {
    absl::StrAppend(&text, "ばんごう\tNo.", i, "\n");
  }
  Write("a.tsv", text);
  const std::vector<std::string> values = Later("ばんごう");
  ASSERT_EQ(values.size(), 64);
  EXPECT_EQ(values.front(), "No.0");
  EXPECT_EQ(values.back(), "No.63");
}

TEST_F(ExternalDictionaryTest, AChangedFileIsReadAgainASecondLater) {
  Write("a.tsv", "かいぎ\tA-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1"));
  Write("a.tsv", "かいぎ\tA-2 (new)\n");
  // Looked at once a second at most.
  EXPECT_THAT(Now("かいぎ"), ElementsAre("A-1"));
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-2 (new)"));
  // A file added, and one taken away.
  Write("b.tsv", "かいぎ\tB-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-2 (new)", "B-1"));
  ASSERT_OK(FileUtil::Unlink(FileUtil::JoinPath(Folder(), "a.tsv")));
  EXPECT_THAT(Later("かいぎ"), ElementsAre("B-1"));
}

TEST_F(ExternalDictionaryTest, ALinkIsReadAsTheFileItPointsTo) {
  // The settings window registers a file kept elsewhere by a link (#59).
  const std::string kept = FileUtil::JoinPath(dir_.path(), "kept.tsv");
  ASSERT_OK(FileUtil::SetContents(kept, "かいぎ\tK-1\n"));
  ASSERT_OK(FileUtil::CreateDirectory(Folder()));
  std::filesystem::create_symlink(kept,
                                  FileUtil::JoinPath(Folder(), "kept.tsv"));
  EXPECT_THAT(Later("かいぎ"), ElementsAre("K-1"));
  // The file changed where it is kept, the link as it was.
  ASSERT_OK(FileUtil::SetContents(kept, "かいぎ\tK-2 (new)\n"));
  EXPECT_THAT(Later("かいぎ"), ElementsAre("K-2 (new)"));
  // Listed with what it gives and where it is.
  const std::vector<ExternalDictionaryFile> files =
      ExternalDictionaryFiles(Folder());
  ASSERT_EQ(files.size(), 1);
  EXPECT_EQ(files[0].target, kept);
  EXPECT_EQ(files[0].entries, 1);
  // Its file gone, it gives nothing and says so.
  ASSERT_OK(FileUtil::Unlink(kept));
  EXPECT_THAT(Later("かいぎ"), ElementsAre());
  EXPECT_EQ(ExternalDictionaryFiles(Folder())[0].trouble, "読めません");
}

TEST_F(ExternalDictionaryTest, TheListSaysWhatTheConverterReads) {
  Write("a.tsv", "かいぎ\tA-1\n");
  Write("b.tsv", absl::StrCat("かいぎ\tB-1\n# ",
                              std::string(8 * 1024 * 1024, 'x'), "\n"));
  Write("c.tsv", "かいぎ\tC-1\nだめ\n");
  Write("d.tsv.off", "かいぎ\tD-1\n");
  Write("notes.txt", "かいぎ\tN-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1", "C-1"));
  const std::vector<ExternalDictionaryFile> files =
      ExternalDictionaryFiles(Folder());
  ASSERT_EQ(files.size(), 4);
  EXPECT_EQ(files[0].entries, 1);
  EXPECT_EQ(files[1].name, "b.tsv");
  EXPECT_EQ(files[1].entries, 0);
  EXPECT_TRUE(absl::StrContains(files[1].trouble, "8 MiB")) << files[1].trouble;
  // The file too large takes none of the size: the next one is read.
  EXPECT_EQ(files[2].entries, 1);
  EXPECT_EQ(files[2].left_out, 1);
  EXPECT_EQ(files[2].trouble, "");
  EXPECT_EQ(files[3].name, "d.tsv.off");
  EXPECT_FALSE(files[3].on);
  EXPECT_EQ(files[3].entries, 0);
  EXPECT_EQ(files[3].trouble, "");
}

TEST_F(ExternalDictionaryTest, AFileThatCannotBeReadKeepsWhatItLastGave) {
  Write("a.tsv", "かいぎ\tA-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1"));
  // Not UTF-8 (Shift_JIS's か).
  Write("a.tsv", "\x82\xA9\tA-2\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1"));
  Write("a.tsv", "かいぎ\tA-3\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-3"));
}

TEST_F(ExternalDictionaryTest, TheFilesAreEightMebibytesInAll) {
  Write("a.tsv", "かいぎ\tA-1\n");
  // Too large by itself: not read, and it takes none of the size.
  Write("b.tsv", absl::StrCat("かいぎ\tB-1\n# ",
                              std::string(8 * 1024 * 1024, 'x'), "\n"));
  Write("c.tsv", "かいぎ\tC-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1", "C-1"));
  // Made to fit, it is read.
  Write("b.tsv", "かいぎ\tB-2\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1", "B-2", "C-1"));
}

TEST_F(ExternalDictionaryTest, AnotherFolderStartsOver) {
  Write("a.tsv", "かいぎ\tA-1\n");
  EXPECT_THAT(Later("かいぎ"), ElementsAre("A-1"));
  const TempDirectory other =
      TempDirectory::Default().CreateTempDirectory().value();
  SetUserFilesDir(other.path(), /*report_errors=*/false);
  EXPECT_TRUE(CurrentExternalDictionary()->empty());
}

}  // namespace
}  // namespace mozc::floatype
