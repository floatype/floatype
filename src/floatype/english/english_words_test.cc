#include "floatype/english/english_words.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/functional/function_ref.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "base/clock_mock.h"
#include "base/file/temp_dir.h"
#include "base/file_util.h"
#include "floatype/config/settings_file.h"
#include "floatype/english/user_words.h"
#include "testing/gmock.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc::floatype {
namespace {

class EnglishWordsTest : public ::testing::Test {
 protected:
  static EnglishWords Words() {
    return EnglishWords("Macbook\nhello\nupdate\nkoto\n");
  }
};

TEST_F(EnglishWordsTest, AWordWithLettersLeftOverIsEnglish) {
  const EnglishWords words = Words();
  EXPECT_TRUE(LooksEnglish("macbook", "まcぼおk", words));
  EXPECT_TRUE(LooksEnglish("update", "うｐだて", words)) << "full width too";
}

TEST_F(EnglishWordsTest, KanaThatReadsWellStaysJapanese) {
  const EnglishWords words = Words();
  EXPECT_FALSE(LooksEnglish("hello", "へっぉ", words)) << "no letters left";
  EXPECT_FALSE(LooksEnglish("koto", "こと", words));
}

TEST_F(EnglishWordsTest, ATypoIsNotAWord) {
  const EnglishWords words = Words();
  EXPECT_FALSE(LooksEnglish("wtasi", "wたし", words));
  EXPECT_FALSE(LooksEnglish("ab", "あb", words)) << "too short";
}

// One composed character per element: what was typed, read and shown.
std::vector<EnglishSpan> Spans(
    const std::vector<std::vector<std::string>>& chars,
    const EnglishWords& words) {
  std::vector<std::string> raws, query, preedit;
  for (const std::vector<std::string>& c : chars) {
    raws.push_back(c[0]);
    query.push_back(c[1]);
    preedit.push_back(c.size() > 2 ? c[2] : c[1]);
  }
  return EnglishSpans(raws, query, preedit, words);
}

using Spans_ = std::vector<EnglishSpan>;

// A dictionary with words of these readings, for ReadsAsJapanese().
ReadingLookup ReadingsOf(std::vector<std::string> readings) {
  return [readings = std::move(readings)](
             absl::string_view key,
             absl::FunctionRef<void(absl::string_view)> reading) {
    for (const std::string& r : readings) {
      if (key.starts_with(r)) {
        reading(r);
      }
    }
  };
}

TEST_F(EnglishWordsTest, KanaReadAsJapaneseByWordsAndParticles) {
  const ReadingLookup lookup =
      ReadingsOf({"まで", "ぺん", "おん", "べ", "れ", "お", "せ", "ば"});
  EXPECT_TRUE(ReadsAsJapanese("まで", lookup));    // made
  EXPECT_TRUE(ReadsAsJapanese("わね", lookup));    // wane: two particles
  EXPECT_TRUE(ReadsAsJapanese("もおん", lookup));  // moon: も + おん
  // Single kana are words of the dictionary too, but nearly any kana is.
  EXPECT_FALSE(ReadsAsJapanese("べふぉれ", lookup));  // before
  EXPECT_FALSE(ReadsAsJapanese("おぺん", lookup));    // open
  EXPECT_FALSE(ReadsAsJapanese("ばせ", lookup));      // base
  EXPECT_TRUE(ReadsAsJapanese("", lookup));
  EXPECT_TRUE(ReadsAsJapanese("べふぉれ", nullptr)) << "no dictionary to ask";
}

TEST_F(EnglishWordsTest, FindsAWordTypedWhollyIntoKana) {
  const EnglishWords words("before\nmade\nafter\ntime\nopen\n", "time\n");
  const auto japanese = [](absl::string_view kana) {
    return kana == "まで" || kana == "ちめ";
  };
  const auto spans = [&](const std::vector<std::vector<std::string>>& chars) {
    std::vector<std::string> raws, query, preedit;
    for (const std::vector<std::string>& c : chars) {
      raws.push_back(c[0]);
      query.push_back(c[1]);
      preedit.push_back(c.size() > 2 ? c[2] : c[1]);
    }
    return EnglishSpans(raws, query, preedit, words, japanese);
  };
  // before, alone and before a symbol.
  EXPECT_EQ(spans({{"be", "べ"}, {"fo", "ふぉ"}, {"re", "れ"}}),
            (Spans_{{0, 3, "before", ""}}));
  EXPECT_EQ(spans({{"be", "べ"}, {"fo", "ふぉ"}, {"re", "れ"}, {"/", "/"},
                   {"a", "あ"}, {"f", "f", "ｆ"}, {"te", "て"},
                   {"r", "r", "ｒ"}}),
            (Spans_{{0, 3, "before", ""}, {4, 8, "after", ""}}));
  // A trailing n is ん in the query.
  EXPECT_EQ(spans({{"o", "お"}, {"pe", "ぺ"}, {"n", "ん", "ｎ"}}),
            (Spans_{{0, 3, "open", ""}}));
  // made reads as Japanese; time does too, but the user added it.
  EXPECT_EQ(spans({{"ma", "ま"}, {"de", "で"}}), Spans_{});
  EXPECT_EQ(spans({{"ti", "ち"}, {"me", "め"}}), (Spans_{{0, 2, "time", ""}}));
  // Inside a longer run of kana the keys are no word.
  EXPECT_EQ(spans({{"be", "べ"}, {"fo", "ふぉ"}, {"re", "れ"}, {"ni", "に"}}),
            Spans_{});
  // Without a way to tell Japanese, kana stay kana.
  EXPECT_EQ(Spans({{"be", "べ"}, {"fo", "ふぉ"}, {"re", "れ"}}, words), Spans_{});
}

TEST_F(EnglishWordsTest, FindsAWordInsideJapanese) {
  const EnglishWords words = Words();
  // きょうは update する
  EXPECT_EQ(Spans({{"kyo", "きょ"}, {"u", "う"}, {"ha", "は"}, {"u", "う"},
                   {"p", "ｐ"}, {"da", "だ"}, {"te", "て"}, {"su", "す"},
                   {"ru", "る"}},
                  words),
            (Spans_{{3, 7, "update", ""}}));
  // update を
  EXPECT_EQ(Spans({{"u", "う"}, {"p", "ｐ"}, {"da", "だ"}, {"te", "て"},
                   {"wo", "を"}},
                  words),
            (Spans_{{0, 4, "update", ""}}));
}

TEST_F(EnglishWordsTest, LeavesAWordAlreadyInLettersAndJapaneseAlone) {
  const EnglishWords words = Words();
  EXPECT_EQ(Spans({{"u", "u"}, {"p", "p"}, {"d", "d"}, {"a", "a"}, {"t", "t"},
                   {"e", "e"}, {"wo", "を"}},
                  words),
            Spans_{});
  EXPECT_EQ(Spans({{"ko", "こ"}, {"to", "と"}}, words), Spans_{});
  EXPECT_EQ(Spans({{"he", "へ"}, {"llo", "っぉ"}}, words), Spans_{});
}

TEST_F(EnglishWordsTest, DoesNotCutAWordShort) {
  const EnglishWords words = Words();
  // "updatex" is no word, and "update" would cut it.
  EXPECT_EQ(Spans({{"u", "う"}, {"p", "ｐ"}, {"da", "だ"}, {"te", "て"},
                   {"x", "ｘ"}},
                  words),
            Spans_{});
}

TEST_F(EnglishWordsTest, ExtendsAWordKeptInLetters) {
  const EnglishWords words = EnglishWords("update\nupdates\n");
  EXPECT_EQ(Spans({{"u", "u"}, {"p", "p"}, {"d", "d"}, {"a", "a"}, {"t", "t"},
                   {"e", "e"}, {"s", "s", "ｓ"}},
                  words),
            (Spans_{{0, 7, "updates", ""}}));
}

TEST_F(EnglishWordsTest, RetypesLettersTheNextKanaTook) {
  const EnglishWords words = EnglishWords("email\n");
  // email を: the romaji held l and w together (lw starts ゎ).
  EXPECT_EQ(Spans({{"e", "え"}, {"ma", "ま"}, {"i", "い"}, {"l", "ｌ"},
                   {"w", "ｗ"}, {"o", "お"}},
                  words),
            (Spans_{{0, 6, "email", "wo"}}));
  // Letters still pending at the end may yet make a longer word.
  EXPECT_EQ(Spans({{"e", "え"}, {"ma", "ま"}, {"i", "い"}, {"l", "ｌ"},
                   {"w", "ｗ"}},
                  words),
            Spans_{});
}

TEST_F(EnglishWordsTest, EndsAWordInsideTheKanaAfterIt) {
  const EnglishWords words = EnglishWords("test\n");
  // test する: t and su made つ.
  EXPECT_EQ(Spans({{"te", "て"}, {"s", "ｓ"}, {"tsu", "つ"}, {"ru", "る"}},
                  words),
            (Spans_{{0, 3, "test", "su"}}));
}

TEST_F(EnglishWordsTest, AWordEndsBeforeACapitalTypedWithShift) {
  const EnglishWords words = EnglishWords("camel\n");
  // camelCase: Shift+C goes on in letters.
  EXPECT_EQ(Spans({{"ca", "か"}, {"me", "め"}, {"l", "ｌ"}, {"C", "C"},
                   {"a", "a"}, {"s", "s"}, {"e", "e"}},
                  words),
            (Spans_{{0, 3, "camel", ""}}));
  // Lower-case letters kept as typed are the word's own: no camel in camels.
  EXPECT_EQ(Spans({{"ca", "か"}, {"me", "め"}, {"l", "ｌ"}, {"s", "s"}},
                  words),
            Spans_{});
}

TEST_F(EnglishWordsTest, ALongerWordWins) {
  const EnglishWords words = EnglishWords("has\nslack\nlack\n");
  // は slack: "has" would take the s and leave ck over.
  EXPECT_EQ(Spans({{"ha", "は"}, {"s", "ｓ"}, {"la", "ぁ"}, {"c", "ｃ"},
                   {"k", "ｋ"}, {"su", "す"}},
                  words),
            (Spans_{{1, 5, "slack", ""}}));
}

TEST_F(EnglishWordsTest, DoesNotCutAKanaInTwo) {
  const EnglishWords words = EnglishWords("keyboard\n");
  // keyboard を: dwo made どぉ, its keys split as d|wo.
  EXPECT_EQ(Spans({{"ke", "け"}, {"y", "ｙ"}, {"bo", "ぼ"}, {"a", "あ"},
                   {"r", "ｒ"}, {"d", "ど"}, {"wo", "ぉ"}},
                  words),
            (Spans_{{0, 7, "keyboard", "wo"}}));
}

// Words inside Japanese, typed wholly into kana (KanaSearch).
class KanaSearchTest : public ::testing::Test {
 protected:
  // The spans of `chars` with a dictionary of `readings`.
  static std::vector<EnglishSpan> Spans(
      const std::vector<std::vector<std::string>>& chars,
      const EnglishWords& words, std::vector<std::string> readings) {
    const ReadingLookup lookup = ReadingsOf(readings);
    const KanaSearch search = {
        .lookup = lookup,
        .starts_word =
            [readings](absl::string_view kana) {
              return std::any_of(
                  readings.begin(), readings.end(),
                  [&](const std::string& r) { return r.starts_with(kana); });
            },
        .kana_of_keys =
            [](absl::string_view keys) {
              return std::string(keys == "wo"    ? "を"
                                 : keys == "yo"  ? "よ"
                                 : keys == "hi"  ? "ひ"
                                 : keys == "shi" ? "し"
                                 : keys == "two" ? "とぉ"
                                                 : "");
            },
    };
    std::vector<std::string> raws, query, preedit;
    for (const std::vector<std::string>& c : chars) {
      raws.push_back(c[0]);
      query.push_back(c[1]);
      preedit.push_back(c.size() > 2 ? c[2] : c[1]);
    }
    return EnglishSpans(
        raws, query, preedit, words,
        [&](absl::string_view kana) { return ReadsAsJapanese(kana, lookup); },
        &search);
  }
};

TEST_F(KanaSearchTest, FindsAWordInsideJapanese) {
  const EnglishWords words("file\nsite\n");
  // filewohiraku: ふぃぇ is no Japanese; を and ひらく are.
  EXPECT_EQ(Spans({{"f", "ふ"},
                   {"i", "ぃ"},
                   {"le", "ぇ"},
                   {"wo", "を"},
                   {"hi", "ひ"},
                   {"ra", "ら"},
                   {"ku", "く"}},
                  words, {"ひらく"}),
            (Spans_{{0, 3, "file", ""}}));
  // atarasiisitewotukuru: all of it reads as Japanese (し and て too), so
  // site stays して.
  EXPECT_EQ(Spans({{"a", "あ"},
                   {"ta", "た"},
                   {"ra", "ら"},
                   {"si", "し"},
                   {"i", "い"},
                   {"si", "し"},
                   {"te", "て"},
                   {"wo", "を"},
                   {"tu", "つ"},
                   {"ku", "く"},
                   {"ru", "る"}},
                  words, {"あたらしい", "つくる"}),
            Spans_());
  // What is left must read as Japanese: べふぉ does not.
  EXPECT_EQ(Spans({{"f", "ふ"},
                   {"i", "ぃ"},
                   {"le", "ぇ"},
                   {"be", "べ"},
                   {"f", "ふ"},
                   {"o", "ぉ"}},
                  words, {}),
            Spans_());
}

TEST_F(KanaSearchTest, TakesTheFewestAndThenTheLongestWords) {
  const EnglishWords words("online\nline\n");
  // onlinede: online, not お + ん + line.
  EXPECT_EQ(
      Spans(
          {{"o", "お"}, {"n", "ん"}, {"li", "ぃ"}, {"ne", "ね"}, {"de", "で"}},
          words, {}),
      (Spans_{{0, 4, "online", ""}}));
}

TEST_F(KanaSearchTest, AWordMayEndInTheKanaAfterIt) {
  const EnglishWords words("event\ntwo\n");
  // eventwomiru: two made とぉ, split t|wo; wo is typed again as を.
  EXPECT_EQ(Spans({{"e", "え"},
                   {"v", "ゔ"},
                   {"e", "ぇ"},
                   {"n", "ん"},
                   {"t", "と"},
                   {"wo", "ぉ"},
                   {"mi", "み"},
                   {"ru", "る"}},
                  words, {"みる"}),
            (Spans_{{0, 6, "event", "wo"}}));
}

TEST_F(KanaSearchTest, AWordStillBeingTypedIsJapanese) {
  const EnglishWords words("sore\n");
  // sorehabe may go on to べんり: nothing yet.
  EXPECT_EQ(Spans({{"so", "そ"}, {"re", "れ"}, {"ha", "は"}, {"be", "べ"}},
                  words, {"それ", "べんり"}),
            Spans_());
}

TEST_F(KanaSearchTest, LeavesKanaBesideALooseLetterAlone) {
  const EnglishWords words("file\n");
  // filewohoz: z may still make a kana.
  EXPECT_EQ(Spans({{"f", "ふ"},
                   {"i", "ぃ"},
                   {"le", "ぇ"},
                   {"wo", "を"},
                   {"ho", "ほ"},
                   {"z", "z", "ｚ"}},
                  words, {}),
            Spans_());
}

TEST_F(KanaSearchTest, FindsAWordAfterOneKeptAsTyped) {
  const EnglishWords words("file\ndelete\ntwo\n");
  // file was kept at a pause; then wodeletesuru.
  EXPECT_EQ(Spans({{"f", "f"},
                   {"i", "i"},
                   {"l", "l"},
                   {"e", "e"},
                   {"wo", "を"},
                   {"de", "で"},
                   {"le", "ぇ"},
                   {"te", "て"},
                   {"su", "す"},
                   {"ru", "る"}},
                  words, {}),
            (Spans_{{5, 8, "delete", ""}}));
  // Letters do not run on unspaced: no two right after file.
  EXPECT_EQ(Spans({{"f", "f"},
                   {"i", "i"},
                   {"l", "l"},
                   {"e", "e"},
                   {"t", "と"},
                   {"wo", "ぉ"},
                   {"mi", "み"},
                   {"ru", "る"}},
                  words, {"みる"}),
            Spans_());
}

TEST_F(KanaSearchTest, FindsAWordBesideOneWithLooseLetters) {
  const EnglishWords words("file\nupdate\n");
  // konofilewoupdatesuru.
  EXPECT_EQ(Spans({{"ko", "こ"},
                   {"no", "の"},
                   {"f", "ふ"},
                   {"i", "ぃ"},
                   {"le", "ぇ"},
                   {"wo", "を"},
                   {"u", "う"},
                   {"p", "p", "ｐ"},
                   {"da", "だ"},
                   {"te", "て"},
                   {"su", "す"},
                   {"ru", "る"}},
                  words, {"この"}),
            (Spans_{{2, 5, "file", ""}, {6, 10, "update", ""}}));
}

TEST_F(KanaSearchTest, ARunThatIsAWordIsLookedAtAsAWhole) {
  const EnglishWords words("made\ncha\n");
  EXPECT_EQ(Spans({{"ma", "ま"}, {"de", "で"}}, words, {"まで"}), Spans_());
  // てぇ is a word of the dictionary, though of one mora.
  EXPECT_EQ(Spans({{"th", "て"}, {"e", "ぇ"}}, EnglishWords("the\n"), {"てぇ"}),
            Spans_());
}

TEST_F(KanaSearchTest, AKanaWithASmallYaYuYoIsAWord) {
  const EnglishWords words("six\nsave\n");
  // しょをえる (書を得る), typed si + xyo: not six + よ.
  EXPECT_EQ(Spans({{"si", "し"},
                   {"xyo", "ょ"},
                   {"wo", "を"},
                   {"e", "え"},
                   {"ru", "る"}},
                  words, {"しょ"}),
            Spans_());
  // ゔぇ is in the dictionary too, but is no word: さゔぇする keeps save.
  EXPECT_EQ(
      Spans(
          {{"sa", "さ"}, {"v", "ゔ"}, {"e", "ぇ"}, {"su", "す"}, {"ru", "る"}},
          words, {"ゔぇ"}),
      (Spans_{{0, 3, "save", ""}}));
}

TEST_F(KanaSearchTest, ALongVowelCountsInAWord) {
  const EnglishWords words("save\n");
  // きーをさゔぇする (キーをsaveする): きー is two morae, so what is left of
  // save reads as Japanese.
  EXPECT_EQ(Spans({{"ki", "き"},
                   {"-", "ー"},
                   {"wo", "を"},
                   {"sa", "さ"},
                   {"v", "ゔ"},
                   {"e", "ぇ"},
                   {"su", "す"},
                   {"ru", "る"}},
                  words, {"きー"}),
            (Spans_{{3, 6, "save", ""}}));
}

TEST_F(KanaSearchTest, TheKanaBesideAWordReadAsJapanese) {
  const EnglishWords words("test\nhates\n");
  // kyouhatestwokakimasu: 今日は + test + を書きます. "hates" is longer, but
  // would leave きょう and とぉかきます.
  EXPECT_EQ(Spans({{"k", "き"},
                   {"yo", "ょ"},
                   {"u", "う"},
                   {"ha", "は"},
                   {"te", "て"},
                   {"s", "ｓ"},
                   {"t", "と"},
                   {"wo", "ぉ"},
                   {"ka", "か"},
                   {"ki", "き"},
                   {"ma", "ま"},
                   {"su", "す"}},
                  words, {"きょう", "かき", "ます"}),
            (Spans_{{4, 8, "test", "wo"}}));
}

TEST_F(KanaSearchTest, TheSOfShiIsNotTheWords) {
  const EnglishWords words("commit\ncommits\n");
  // nicommitshimasu: ts starts つ, so the romaji leaves t and s letters and
  // reads ひ. commits + ひます was typed as commit + します.
  EXPECT_EQ(Spans({{"ni", "に"},
                   {"co", "こ"},
                   {"m", "っ"},
                   {"mi", "み"},
                   {"t", "ｔ"},
                   {"s", "ｓ"},
                   {"hi", "ひ"},
                   {"ma", "ま"},
                   {"su", "す"}},
                  words, {"ます", "ひま"}),
            (Spans_{{1, 7, "commit", "shi"}}));
  // commits が: nothing to read as し.
  EXPECT_EQ(Spans({{"co", "こ"},
                   {"m", "っ"},
                   {"mi", "み"},
                   {"t", "ｔ"},
                   {"s", "ｓ"},
                   {"ga", "が"}},
                  words, {}),
            (Spans_{{0, 5, "commits", ""}}));
}

// The symbols typed again as they were typed (SymbolsAsTyped()).
std::vector<EnglishSpan> Symbols(
    const std::vector<std::vector<std::string>>& chars,
    const std::vector<EnglishSpan>& spans, bool prose = false) {
  std::vector<std::string> raws, query, preedit;
  for (const std::vector<std::string>& c : chars) {
    raws.push_back(c[0]);
    query.push_back(c[1]);
    preedit.push_back(c.size() > 2 ? c[2] : c[1]);
  }
  return SymbolsAsTyped(raws, query, preedit, spans, prose);
}

TEST(SymbolsAsTypedTest, SymbolsBetweenWordsStayAsTyped) {
  // foo_bar, its letters kept as typed.
  EXPECT_EQ(Symbols({{"f", "f"}, {"o", "o"}, {"o", "o"}, {"_", "_", "＿"},
                     {"b", "b"}, {"a", "a"}, {"r", "r"}},
                    {}),
            (Spans_{{3, 4, "_", ""}}));
  // config.toml, its words found in kana and loose letters.
  EXPECT_EQ(Symbols({{"co", "こ"}, {"n", "ん"}, {"fi", "ふ"}, {"g", "ｇ"},
                     {".", ".", "．"}, {"to", "と"}, {"m", "ｍ"}, {"l", "ｌ"}},
                    {{0, 4, "config", ""}, {5, 8, "toml", ""}}),
            (Spans_{{4, 5, ".", ""}}));
  // --help: ー is the - key's.
  EXPECT_EQ(Symbols({{"-", "ー"}, {"-", "ー"}, {"h", "h"}, {"e", "e"},
                     {"l", "l"}, {"p", "p"}},
                    {}),
            (Spans_{{0, 1, "-", ""}, {1, 2, "-", ""}}));
  // localhost:3000: digits too.
  EXPECT_EQ(Symbols({{"a", "a"}, {":", ":", "："}, {"3", "3", "３"}}, {}),
            (Spans_{{1, 2, ":", ""}, {2, 3, "3", ""}}));
}

TEST(SymbolsAsTypedTest, SymbolsThatMayBeJapaneseStay) {
  const std::vector<std::vector<std::string>> test = {
      {"t", "t"}, {"e", "e"}, {"s", "s"}, {"t", "t"}};
  // test。 may close a Japanese sentence; in English prose it is a period.
  std::vector<std::vector<std::string>> closed = test;
  closed.push_back({".", "。"});
  EXPECT_EQ(Symbols(closed, {}), Spans_{});
  EXPECT_EQ(Symbols(closed, {}, true), (Spans_{{4, 5, ".", ""}}));
  // 「test」 keeps its brackets.
  std::vector<std::vector<std::string>> quoted = {{"[", "「"}};
  quoted.insert(quoted.end(), test.begin(), test.end());
  quoted.push_back({"]", "」"});
  EXPECT_EQ(Symbols(quoted, {}), Spans_{});
  EXPECT_EQ(Symbols(quoted, {}, true), Spans_{});
}

TEST(SymbolsAsTypedTest, NeedsEnglishAndNoKana) {
  // か_a: kana are left.
  EXPECT_EQ(Symbols({{"ka", "か"}, {"_", "_", "＿"}, {"a", "a"}}, {}),
            Spans_{});
  // b.c in loose letters: not kept as typed.
  EXPECT_EQ(Symbols({{"b", "ｂ"}, {".", ".", "．"}, {"c", "ｃ"}}, {}),
            Spans_{});
  // 1.2: no English.
  EXPECT_EQ(Symbols({{"1", "1", "１"}, {".", ".", "．"}, {"2", "2", "２"}},
                    {}),
            Spans_{});
  // A word that goes on in kana: event + を.
  EXPECT_EQ(Symbols({{"e", "え"}, {"ve", "ゔ"}, {"n", "ん"}, {"t", "と"},
                     {"wo", "ぉ"}, {"_", "_", "＿"}, {"a", "a"}},
                    {{0, 5, "event", "wo"}}),
            Spans_{});
}

// Words told by the cost of converting (KanaSearch's cost).
class CostSearchTest : public ::testing::Test {
 protected:
  // The spans of `chars`, where every kana reads as Japanese on its own and
  // converting `text` costs `costs[text]`.
  static std::vector<EnglishSpan> Spans(
      const std::vector<std::vector<std::string>>& chars,
      std::map<std::string, int> costs, bool after_japanese = false,
      std::vector<std::string> readings = {}) {
    const EnglishWords words("size\nmake\nare\n", "time\nnote\n");
    const ReadingLookup lookup = ReadingsOf(readings);
    const KanaSearch search = {
        .lookup = lookup,
        .starts_word =
            [readings](absl::string_view kana) {
              return std::any_of(
                  readings.begin(), readings.end(),
                  [&](const std::string& r) { return r.starts_with(kana); });
            },
        .kana_of_keys = [](absl::string_view) { return std::string(); },
        .cost =
            [costs](absl::string_view text) {
              const auto it = costs.find(std::string(text));
              return it == costs.end() ? -1 : it->second;
            },
        .after_japanese = after_japanese,
    };
    std::vector<std::string> raws, query, preedit;
    for (const std::vector<std::string>& c : chars) {
      raws.push_back(c[0]);
      query.push_back(c[1]);
      preedit.push_back(c[1]);
    }
    return EnglishSpans(
        raws, query, preedit, words,
        [&](absl::string_view kana) { return ReadsAsJapanese(kana, lookup); },
        &search);
  }
};

TEST_F(CostSearchTest, AWordThatConvertsDearlyAsKanaIsEnglish) {
  // sizegaii: し, ぜ, が and い are all pieces of Japanese, so the stretch
  // reads; converting it costs far more than with size in letters.
  const std::vector<std::vector<std::string>> size = {
      {"si", "し"}, {"ze", "ぜ"}, {"ga", "が"}, {"i", "い"}, {"i", "い"}};
  EXPECT_EQ(Spans(size, {{"しぜがいい", 24000}, {"sizeがいい", 29000}}),
            (Spans_{{0, 2, "size", "", true}}));
  // Not where the kana are nearly as cheap: the margin is 7,000.
  EXPECT_EQ(Spans(size, {{"しぜがいい", 21000}, {"sizeがいい", 29000}}),
            Spans_{});
  // No telling without a cost.
  EXPECT_EQ(Spans(size, {}), Spans_{});
}

TEST_F(CostSearchTest, AWordTheUserAddedNeedsLess) {
  // timewo: ちめ is a word of the dictionary, time one the user added.
  const std::vector<std::vector<std::string>> time = {
      {"ti", "ち"}, {"me", "め"}, {"wo", "を"}};
  EXPECT_EQ(Spans(time, {{"ちめを", 15000}, {"timeを", 25000}}),
            (Spans_{{0, 2, "time", "", true}}));
  EXPECT_EQ(Spans(time, {{"ちめを", 12000}, {"timeを", 25000}}), Spans_{});
  // makewo: the same costs do not do for a word of the general list.
  const std::vector<std::vector<std::string>> make = {
      {"ma", "ま"}, {"ke", "け"}, {"wo", "を"}};
  EXPECT_EQ(Spans(make, {{"まけを", 15000}, {"makeを", 25000}}), Spans_{});
}

TEST_F(CostSearchTest, LeavesWhatMayGoOnAsJapanese) {
  const std::vector<std::vector<std::string>> time = {
      {"ti", "ち"}, {"me", "め"}, {"wo", "を"}};
  const std::map<std::string, int> costs = {{"ちめを", 15000},
                                            {"timeを", 25000}};
  // After Japanese, a particle at the start goes on with it (猫 + の手を is
  // no note); other kana start afresh (今日は + timeを).
  EXPECT_EQ(Spans({{"no", "の"}, {"te", "て"}, {"wo", "を"}},
                  {{"のてを", 15000}, {"noteを", 25000}}, true),
            Spans_{});
  EXPECT_EQ(Spans({{"no", "の"}, {"te", "て"}, {"wo", "を"}},
                  {{"のてを", 15000}, {"noteを", 25000}}, false),
            (Spans_{{0, 2, "note", "", true}}));
  EXPECT_EQ(Spans(time, costs, true), (Spans_{{0, 2, "time", "", true}}));
  // A word still being typed may start inside the word's kana: ちめつ may go
  // on to めつぼう. Not where what follows reads as Japanese already: ちめを
  // is time + を, though めを starts a word too.
  EXPECT_EQ(Spans({{"ti", "ち"}, {"me", "め"}, {"tu", "つ"}},
                  {{"ちめつ", 15000}, {"timeつ", 25000}}, false, {"めつぼう"}),
            Spans_{});
  EXPECT_EQ(Spans(time, costs, false, {"めをと"}),
            (Spans_{{0, 2, "time", "", true}}));
  // Letters still being typed after it do not take the word away: ちめをk.
  EXPECT_EQ(Spans({{"ti", "ち"}, {"me", "め"}, {"wo", "を"}, {"k", "ｋ"}},
                  costs),
            (Spans_{{0, 2, "time", "", true}}));
  // A word of the general list whose kana are a word of the dictionary is
  // that word: まけ is 負け.
  EXPECT_EQ(Spans({{"ma", "ま"}, {"ke", "け"}, {"ga", "が"}, {"i", "い"}},
                  {{"まけがい", 24000}, {"makeがい", 25000}}, false, {"まけ"}),
            Spans_{});
  EXPECT_EQ(Spans({{"ma", "ま"}, {"ke", "け"}, {"ga", "が"}, {"i", "い"}},
                  {{"まけがい", 24000}, {"makeがい", 25000}}),
            (Spans_{{0, 2, "make", "", true}}));
  // Words of three letters of the general list are left: あれ is no are.
  EXPECT_EQ(Spans({{"a", "あ"}, {"re", "れ"}, {"wo", "を"}},
                  {{"あれを", 24000}, {"areを", 25000}}),
            Spans_{});
}

// The composed characters as the three lists the functions take.
struct Typed {
  std::vector<std::string> raws, query, preedit;
};
Typed TypedAs(const std::vector<std::vector<std::string>>& chars) {
  Typed typed;
  for (const std::vector<std::string>& c : chars) {
    typed.raws.push_back(c[0]);
    typed.query.push_back(c[1]);
    typed.preedit.push_back(c.size() > 2 ? c[2] : c[1]);
  }
  return typed;
}

std::optional<EnglishSpan> Whole(
    const std::vector<std::vector<std::string>>& chars, bool run, bool space) {
  const EnglishWords words("you\nare\nmade\ncourse\n");
  const Typed typed = TypedAs(chars);
  return WholeEnglishWord(typed.raws, typed.query, typed.preedit, words, run,
                          space);
}

TEST(WholeEnglishWordTest, InARunOfEnglishAWordsKeysAreTheWord) {
  // you is よう, are is あれ, a is あ: Japanese, but for the run.
  EXPECT_EQ(Whole({{"yo", "よ"}, {"u", "う"}}, true, false),
            (EnglishSpan{0, 2, "you", ""}));
  EXPECT_EQ(Whole({{"a", "あ"}, {"re", "れ"}}, true, true),
            (EnglishSpan{0, 2, "are", ""}));
  EXPECT_EQ(Whole({{"a", "あ"}}, true, false), (EnglishSpan{0, 1, "a", ""}));
  EXPECT_EQ(Whole({{"yo", "よ"}, {"u", "う"}}, false, false), std::nullopt);
  EXPECT_EQ(Whole({{"yo", "よ"}, {"u", "う"}}, false, true), std::nullopt)
      << "Space converts よう";
  // The marks of prose after it are not the word's.
  EXPECT_EQ(Whole({{"yo", "よ"}, {"u", "う"}, {".", "。"}}, true, true),
            (EnglishSpan{0, 2, "you", ""}));
  // No word, and a word already shown as typed.
  EXPECT_EQ(Whole({{"ka", "か"}, {"i", "い"}}, true, true), std::nullopt);
  EXPECT_EQ(Whole({{"y", "y"}, {"o", "o"}, {"u", "u"}}, true, true),
            std::nullopt);
  // -m and --help after a command.
  EXPECT_EQ(Whole({{"-", "ー"}, {"m", "ｍ"}}, true, true),
            (EnglishSpan{0, 2, "-m", ""}));
  EXPECT_EQ(Whole({{"-", "ー"}, {"m", "ｍ"}}, false, true), std::nullopt);
}

TEST(WholeEnglishWordTest, AtSpaceKeysThatAreNoJapaneseAreTheWord) {
  // of is おf: a short word with a letter no kana took.
  EXPECT_EQ(Whole({{"o", "お"}, {"f", "ｆ"}}, false, true),
            (EnglishSpan{0, 2, "of", ""}));
  EXPECT_EQ(Whole({{"o", "お"}, {"f", "ｆ"}}, false, false), std::nullopt)
      << "a pause: おf may go on to おふ";
  // ls typed no kana at all.
  EXPECT_EQ(Whole({{"l", "ｌ"}, {"s", "ｓ"}}, false, true),
            (EnglishSpan{0, 2, "ls", ""}));
  EXPECT_EQ(Whole({{"k", "ｋ"}}, false, true), std::nullopt) << "one letter";
  // おk is no word.
  EXPECT_EQ(Whole({{"o", "お"}, {"x", "ｘ"}}, false, true), std::nullopt);
}

std::optional<EnglishSpan> Together(
    const std::vector<std::vector<std::string>>& chars,
    const std::vector<EnglishSpan>& spans) {
  const EnglishWords words(
      "time\nmoney\npush\nsite\nfront\npull\nquest\nrequest\n", "page\n");
  const ReadingLookup lookup = ReadingsOf({"して", "ぱげ"});
  const Typed typed = TypedAs(chars);
  return WordsRunTogether(
      typed.raws, typed.query, typed.preedit, words, spans,
      [&](absl::string_view kana) { return ReadsAsJapanese(kana, lookup); });
}

TEST(WordsRunTogetherTest, KeysThatAreAllWordsAreEnglish) {
  // timeismoney: ちめいsもねy, with a letter no kana took.
  EXPECT_EQ(Together({{"ti", "ち"}, {"me", "め"}, {"i", "い"}, {"s", "ｓ"},
                      {"mo", "も"}, {"ne", "ね"}, {"y", "ｙ"}},
                     {}),
            (EnglishSpan{0, 7, "timeismoney", ""}));
  // frontpage: page is ぱげ, which reads, but the user added the word.
  EXPECT_EQ(Together({{"f", "ｆ"}, {"ro", "ろ"}, {"n", "ん"}, {"t", "ｔ"},
                      {"pa", "ぱ"}, {"ge", "げ"}},
                     {{0, 4, "front", ""}}),
            (EnglishSpan{0, 6, "frontpage", ""}));
}

TEST(WordsRunTogetherTest, JoinsTwoWordsOverKanaThatAreNoJapanese) {
  // pullれquestが: れ between pull and quest is no Japanese, so the three
  // are pull + request; が after them is left alone.
  EXPECT_EQ(Together({{"pu", "ぷ"}, {"l", "ｌ"}, {"l", "ｌ"}, {"re", "れ"},
                      {"qu", "く"}, {"e", "え"}, {"s", "ｓ"}, {"t", "ｔ"},
                      {"ga", "が"}},
                     {{0, 3, "pull", ""}, {4, 8, "quest", ""}}),
            (EnglishSpan{0, 8, "pullrequest", ""}));
  // pullれquestを: the last word ends in the kana after it (t + wo).
  EXPECT_EQ(Together({{"pu", "ぷ"}, {"l", "ｌ"}, {"l", "ｌ"}, {"re", "れ"},
                      {"qu", "く"}, {"e", "え"}, {"s", "ｓ"}, {"t", "と"},
                      {"wo", "ぉ"}},
                     {{0, 3, "pull", ""}, {4, 9, "quest", "wo"}}),
            (EnglishSpan{0, 9, "pullrequest", "wo"}));
  // pushしてfront: して between them is Japanese.
  EXPECT_EQ(Together({{"pu", "ぷ"}, {"s", "ｓ"}, {"h", "ｈ"}, {"si", "し"},
                      {"te", "て"}, {"fu", "ふ"}, {"ro", "ろ"}, {"n", "ん"},
                      {"t", "ｔ"}, {"ga", "が"}},
                     {{0, 3, "push", ""}, {5, 9, "front", ""}}),
            std::nullopt);
}

TEST(WordsRunTogetherTest, JapaneseBesideAWordStaysJapanese) {
  // pushして: site is a word, but して reads as Japanese.
  EXPECT_EQ(Together({{"pu", "ぷ"}, {"s", "ｓ"}, {"h", "ｈ"}, {"si", "し"},
                      {"te", "て"}},
                     {{0, 3, "push", ""}}),
            std::nullopt);
  // timeisも: not all words.
  EXPECT_EQ(Together({{"ti", "ち"}, {"me", "め"}, {"i", "い"}, {"s", "ｓ"},
                      {"mo", "も"}},
                     {}),
            std::nullopt);
  // One word is no run.
  EXPECT_EQ(Together({{"mo", "も"}, {"ne", "ね"}, {"y", "ｙ"}, {"s", "ｓ"}},
                     {}),
            std::nullopt);
  // Kana alone are Japanese, though their keys are words: ちめもね is no
  // time + mone, and no letter is left over to say so.
  EXPECT_EQ(Together({{"ti", "ち"}, {"me", "め"}, {"si", "し"}, {"te", "て"}},
                     {}),
            std::nullopt);
}

std::vector<EnglishSpan> Names(
    const std::vector<std::vector<std::string>>& chars,
    const std::vector<EnglishSpan>& spans) {
  const EnglishWords words("node\nmain\nmodules\nexample\nlocal\nbin\n"
                           "sore\ntest\nera\nlog\n");
  const Typed typed = TypedAs(chars);
  return JoinedNames(typed.raws, typed.query, typed.preedit, words, spans);
}

TEST(JoinedNamesTest, APieceBesideAnEnglishOneIsEnglish) {
  // node_modules: ので reads as Japanese, modules does not.
  EXPECT_EQ(Names({{"no", "の"}, {"de", "で"}, {"_", "_", "＿"}, {"mo", "も"},
                   {"du", "づ"}, {"le", "ぇ"}, {"s", "ｓ"}},
                  {{3, 7, "modules", ""}}),
            (Spans_{{0, 2, "node", ""}}));
  // main.cc: the ending tells, and main is a name with it.
  EXPECT_EQ(Names({{"ma", "ま"}, {"i", "い"}, {"n", "ん"}, {".", ".", "．"},
                   {"c", "っ"}, {"c", "ｃ"}},
                  {}),
            (Spans_{{0, 3, "main", ""}, {4, 6, "cc", ""}}));
  // taro@example.com: what comes before @.
  EXPECT_EQ(Names({{"ta", "た"}, {"ro", "ろ"}, {"@", "@", "＠"}, {"e", "え"},
                   {"x", "ｘ"}},
                  {{3, 5, "example", ""}}),
            (Spans_{{0, 2, "taro", ""}}));
  // usr/local/bin: usr typed no kana to speak of, bin follows local.
  EXPECT_EQ(Names({{"u", "う"}, {"s", "ｓ"}, {"r", "ｒ"}, {"/", "/"},
                   {"lo", "ぉ"}, {"ca", "か"}, {"l", "ｌ"}, {"/", "/"},
                   {"bi", "び"}, {"n", "ん"}},
                  {{4, 7, "local", ""}}),
            (Spans_{{0, 3, "usr", ""}, {8, 10, "bin", ""}}));
  // a.b.c
  EXPECT_EQ(Names({{"a", "あ"}, {".", "。"}, {"b", "ｂ"}, {".", ".", "．"},
                   {"c", "ｃ"}},
                  {}),
            (Spans_{{0, 1, "a", ""}, {2, 3, "b", ""}, {4, 5, "c", ""}}));
}

TEST(JoinedNamesTest, JapaneseBesideAMarkStaysJapanese) {
  // それ。test may be two sentences.
  EXPECT_EQ(Names({{"so", "そ"}, {"re", "れ"}, {".", "。"}, {"te", "て"},
                   {"s", "ｓ"}, {"t", "ｔ"}},
                  {{3, 6, "test", ""}}),
            Spans_{});
  // まで。それ: two words of the list, neither told to be English.
  EXPECT_EQ(Names({{"ma", "ま"}, {"de", "で"}, {".", "。"}, {"so", "そ"},
                   {"re", "れ"}},
                  {}),
            Spans_{});
  // そうです。ts: the ending alone names nothing.
  EXPECT_EQ(Names({{"so", "そ"}, {"u", "う"}, {".", "。"}, {"t", "ｔ"},
                   {"s", "ｓ"}},
                  {}),
            Spans_{});
  // test。それ and 3。して: a word after a period, and digits before a word.
  EXPECT_EQ(Names({{"te", "て"}, {"s", "ｓ"}, {"t", "ｔ"}, {".", "。"},
                   {"so", "そ"}, {"re", "れ"}},
                  {{0, 3, "test", ""}}),
            Spans_{});
  EXPECT_EQ(Names({{"3", "3"}, {"_", "_", "＿"}, {"so", "そ"}, {"re", "れ"}},
                  {}),
            Spans_{});
  // えらーlog: era is a word, but ー after kana is a long vowel (エラーlog).
  EXPECT_EQ(Names({{"e", "え"}, {"ra", "ら"}, {"-", "ー"}, {"lo", "ぉ"},
                   {"g", "ｇ"}},
                  {{3, 5, "log", ""}}),
            Spans_{});
  // No mark: one piece.
  EXPECT_EQ(Names({{"no", "の"}, {"de", "で"}}, {}), Spans_{});
}

TEST(EnglishWordsDefaultTest, HasSCOWLsWords) {
  EXPECT_GT(EnglishWords::Default().size(), 80000);
  EXPECT_TRUE(EnglishWords::Default().Contains("keyboard"));
  EXPECT_TRUE(EnglishWords::Default().Contains("email"))
      << "newer than macOS's 1934 list";
}

TEST(EnglishWordsDefaultTest, HasThePresetWordsAsWordsAUserAdded) {
  const EnglishWords& words = EnglishWords::Default();
  EXPECT_TRUE(words.Contains("json")) << "not in SCOWL";
  EXPECT_TRUE(words.ContainsUser("json"));
  EXPECT_TRUE(words.ContainsUser("page")) << "ぱげ";
  EXPECT_TRUE(words.ContainsUser("time")) << "ちめ";
  EXPECT_FALSE(words.ContainsUser("keyboard")) << "SCOWL's";
  EXPECT_FALSE(words.ContainsUser("site")) << "して is typed for Japanese";
  EXPECT_FALSE(words.ContainsUser("made")) << "まで";
}

TEST(EnglishWordsDefaultTest, EveryPresetLineIsAWord) {
  const absl::StatusOr<std::string> text = FileUtil::GetContents(
      testing::GetSourceFileOrDie({"floatype", "english", "preset_words.txt"}));
  ASSERT_OK(text);
  const UserEnglishWords preset = ParseUserEnglishWords(*text);
  EXPECT_THAT(preset.left_out, ::testing::IsEmpty());
  EXPECT_EQ(preset.removed, "");
  const std::vector<std::string> lines =
      absl::StrSplit(preset.words, '\n', absl::SkipEmpty());
  EXPECT_GT(lines.size(), 100);
  const EnglishWords& words = EnglishWords::Default();
  for (const std::string& word : lines) {
    EXPECT_TRUE(words.ContainsUser(word)) << word;
    // A line with a capital is how the word is written.
    EXPECT_EQ(words.Spelling(word),
              word == absl::AsciiStrToLower(word) ? "" : word);
  }
  const std::vector<std::string> offered =
      absl::StrSplit(preset.offered, '\n', absl::SkipEmpty());
  for (const std::string& word : offered) {
    EXPECT_NE(word, absl::AsciiStrToLower(word)) << "offers nothing";
    EXPECT_TRUE(words.Contains(word)) << word;
    // Kept in letters only by a line of its own, which leaves the spelling
    // to this one (apache beside ?Apache).
    EXPECT_EQ(words.ContainsUser(word),
              absl::StrContains(absl::StrCat("\n", preset.words),
                                absl::StrCat("\n", absl::AsciiStrToLower(word),
                                             "\n")))
        << word;
    EXPECT_EQ(words.Spelling(word), "") << word;
    EXPECT_EQ(words.OfferedSpelling(word), word);
  }
  // The file names a word once in each way: the parser would drop a second
  // line.
  size_t named = 0;
  for (const absl::string_view line : absl::StrSplit(*text, '\n')) {
    const absl::string_view stripped = absl::StripAsciiWhitespace(line);
    named += !stripped.empty() && !stripped.starts_with('#');
  }
  EXPECT_EQ(named, lines.size() + offered.size()) << "a word twice";
}

TEST(EnglishWordsSpellingTest, ALineWithACapitalIsHowTheWordIsWritten) {
  const EnglishWords words("keyboard\napple\n", "GitHub\njson\nSQLite\n", "",
                           "Apple\nToyota\n");
  EXPECT_EQ(words.Spelling("github"), "GitHub");
  EXPECT_EQ(words.Spelling("GITHUB"), "GitHub") << "looked up without case";
  EXPECT_EQ(words.Spelling("sqlite"), "SQLite");
  EXPECT_EQ(words.Spelling("json"), "") << "as typed";
  EXPECT_EQ(words.Spelling("keyboard"), "");
  EXPECT_EQ(words.Spelling("apple"), "") << "only offered";
  EXPECT_EQ(words.OfferedSpelling("apple"), "Apple");
  EXPECT_EQ(words.OfferedSpelling("github"), "GitHub");
  EXPECT_EQ(words.OfferedSpelling("json"), "");
  // An offered word is a word of the general list, not one the user added.
  EXPECT_TRUE(words.Contains("toyota"));
  EXPECT_FALSE(words.ContainsUser("toyota"));
  EXPECT_TRUE(words.ContainsUser("github"));
}

TEST(EnglishWordsSpellingTest, AWordTakenOutIsNotWrittenButMayOffer) {
  const EnglishWords words("apple\n", "GitHub\n", "github\nApple\n",
                           "Apple\n");
  EXPECT_EQ(words.Spelling("github"), "");
  EXPECT_EQ(words.OfferedSpelling("github"), "");
  EXPECT_FALSE(words.Contains("apple"));
  // The line that offers a spelling says nothing of the word's place.
  EXPECT_EQ(words.OfferedSpelling("apple"), "Apple");
}

// One composed character per element: what was typed and what shows.
struct Shown {
  std::vector<std::string> raws, preedit;
};
Shown ShownAs(const std::vector<std::vector<std::string>>& chars) {
  Shown shown;
  for (const std::vector<std::string>& c : chars) {
    shown.raws.push_back(c[0]);
    shown.preedit.push_back(c.size() > 1 ? c[1] : c[0]);
  }
  return shown;
}

class WordAsWrittenTest : public ::testing::Test {
 protected:
  // ぎてゅb, the kana and the letter the keys of github type.
  static std::vector<std::vector<std::string>> Github() {
    return {{"gi", "ぎ"}, {"t", "て"}, {"hu", "ゅ"}, {"b", "ｂ"}};
  }
  static std::vector<std::vector<std::string>> With(
      std::vector<std::vector<std::string>> before,
      const std::vector<std::vector<std::string>>& after) {
    before.insert(before.end(), after.begin(), after.end());
    return before;
  }
  std::string Written(const std::vector<std::vector<std::string>>& chars,
                      const std::vector<EnglishSpan>& spans, size_t index) {
    const Shown shown = ShownAs(chars);
    return WordAsWritten(shown.raws, shown.preedit, spans, index, words_);
  }
  const EnglishWords words_{"keyboard\nactions\n", "GitHub\njson\n"};
};

TEST_F(WordAsWrittenTest, AWordOnItsOwnIsSpelled) {
  EXPECT_EQ(Written(Github(), {{0, 4, "github", ""}}, 0), "GitHub");
  // Between kana, and before the kana its last keys start.
  EXPECT_EQ(Written(With({{"ha", "は"}}, With(Github(), {{"de", "で"}})),
                    {{1, 5, "github", ""}}, 0),
            "GitHub");
  EXPECT_EQ(Written(With(Github(), {{"wo", "を"}}), {{0, 5, "github", "wo"}},
                    0),
            "GitHub");
  // A word with no spelling, and one that is no word of its own.
  EXPECT_EQ(Written({{"j", "ｊ"}, {"so", "そ"}, {"n", "ｎ"}},
                    {{0, 3, "json", ""}}, 0),
            "json");
  EXPECT_EQ(Written(Github(), {{0, 4, "githubactions", ""}}, 0),
            "githubactions");
}

TEST_F(WordAsWrittenTest, ACapitalTypedWithShiftStaysAsTyped) {
  EXPECT_EQ(Written(Github(), {{0, 4, "Github", ""}}, 0), "Github");
  EXPECT_EQ(Written(Github(), {{0, 4, "GITHUB", ""}}, 0), "GITHUB");
}

TEST_F(WordAsWrittenTest, AWordInANameStaysAsTyped) {
  // githubClient: the capital typed with Shift shows as typed.
  EXPECT_EQ(Written(With(Github(), {{"C"}, {"l", "ｌ"}}),
                    {{0, 4, "github", ""}}, 0),
            "github");
  // github.com and github-actions: the symbol and the next word are spans.
  EXPECT_EQ(Written(With(Github(), {{".", "。"}, {"co", "こ"}, {"m", "ｍ"}}),
                    {{0, 4, "github", ""}, {4, 5, ".", ""}, {5, 7, "com", ""}},
                    0),
            "github");
  EXPECT_EQ(Written(With(Github(), {{"-", "ー"}, {"a", "あ"}}),
                    {{0, 4, "github", ""}, {4, 5, "-", ""}, {5, 6, "actions", ""}},
                    0),
            "github");
  // .github and user@github: a symbol kept as typed before the word.
  EXPECT_EQ(Written(With({{"."}}, Github()), {{1, 5, "github", ""}}, 0),
            "github");
  EXPECT_EQ(Written(With({{"u"}, {"s"}, {"e"}, {"r"}, {"@"}}, Github()),
                    {{5, 9, "github", ""}}, 0),
            "github");
  // Right after another word.
  EXPECT_EQ(Written(With({{"m"}, {"y"}}, Github()), {{2, 6, "github", ""}}, 0),
            "github");
}

TEST_F(WordAsWrittenTest, KanaAndDigitsBesideAWordAreNoName) {
  // A symbol's key that typed a kana or a mark of prose is no symbol.
  EXPECT_EQ(Written(With({{"sa", "さ"}, {"-", "ー"}, {"ba", "ば"}, {"-", "ー"}},
                         Github()),
                    {{4, 8, "github", ""}}, 0),
            "GitHub");
  EXPECT_EQ(Written(With(Github(), {{".", "。"}, {"R"}, {"e"}}),
                    {{0, 4, "github", ""}}, 0),
            "GitHub")
      << "a sentence ends; the next starts with a word typed with Shift";
  // A symbol at the very end joins nothing.
  EXPECT_EQ(Written(With(Github(), {{"."}}), {{0, 4, "github", ""}}, 0),
            "GitHub");
  EXPECT_EQ(Written(With(Github(), {{"."}}),
                    {{0, 4, "github", ""}, {4, 5, ".", ""}}, 0),
            "GitHub");
  // A version number.
  EXPECT_EQ(Written(With(Github(), {{"1"}, {"1"}}), {{0, 4, "github", ""}}, 0),
            "GitHub");
  EXPECT_EQ(Written(With(Github(), {{"1", "１"}}), {{0, 4, "github", ""}}, 0),
            "GitHub");
  // The kana a word before it ends in, its keys typed again.
  EXPECT_EQ(Written(With({{"no", "の"}, {"te", "て"}, {"wo", "を"}}, Github()),
                    {{0, 3, "note", "wo"}, {3, 7, "github", ""}}, 1),
            "GitHub");
}

TEST_F(WordAsWrittenTest, ASpellingInANameIsUndone) {
  const auto undone = [&](const std::vector<std::vector<std::string>>& chars,
                          const std::vector<EnglishSpan>& spans) {
    const Shown shown = ShownAs(chars);
    return SpellingsToCorrect(shown.raws, shown.preedit, spans, words_,
                              [](absl::string_view) { return false; });
  };
  const std::vector<std::vector<std::string>> spelled = {
      {"G"}, {"i"}, {"t"}, {"H"}, {"u"}, {"b"}};
  // On its own, and while the next kana is being typed.
  EXPECT_THAT(undone(spelled, {}), ::testing::IsEmpty());
  EXPECT_THAT(undone(With(spelled, {{"de", "で"}}), {}), ::testing::IsEmpty());
  EXPECT_THAT(undone(With(spelled, {{"k", "ｋ"}}), {}), ::testing::IsEmpty());
  EXPECT_THAT(undone(With(spelled, {{".", "。"}}), {}), ::testing::IsEmpty());
  // GitHub + .com typed after the pause that spelled it.
  EXPECT_EQ(undone(With(spelled, {{".", "。"}, {"co", "こ"}, {"m", "ｍ"}}),
                   {{6, 7, ".", ""}, {7, 9, "com", ""}}),
            (Spans_{{0, 6, "github", ""}}));
  EXPECT_EQ(undone(With(spelled, {{"."}, {"c"}, {"o"}, {"m"}}), {}),
            (Spans_{{0, 6, "github", ""}}));
  EXPECT_EQ(undone(With({{"@"}}, spelled), {}), (Spans_{{1, 7, "github", ""}}));
  // Letters that are no spelling of the list stay.
  EXPECT_THAT(undone({{"G"}, {"i"}, {"t"}, {"."}, {"c"}}, {}),
              ::testing::IsEmpty());
  EXPECT_THAT(undone({{"j"}, {"s"}, {"o"}, {"n"}, {"."}, {"c"}}, {}),
              ::testing::IsEmpty());
}

TEST_F(WordAsWrittenTest, AWordThatShowsInLettersIsSpelled) {
  const auto correct = [&](const std::vector<std::vector<std::string>>& chars,
                           const std::vector<EnglishSpan>& spans,
                           bool by_mozc = true) {
    const Shown shown = ShownAs(chars);
    return SpellingsToCorrect(
        shown.raws, shown.preedit, spans, words_,
        [by_mozc](absl::string_view word) {
          return by_mozc && word == "github";
        });
  };
  // Mozc shows android in letters as soon as it is typed: no span takes it.
  const std::vector<std::vector<std::string>> typed = {
      {"g"}, {"i"}, {"t"}, {"h"}, {"u"}, {"b"}};
  EXPECT_EQ(correct(typed, {}), (Spans_{{0, 6, "github", ""}}));
  EXPECT_EQ(correct(With(typed, {{"wo", "を"}}), {}),
            (Spans_{{0, 6, "github", ""}}));
  // In a name it is as it should be, and so is a span's own word.
  EXPECT_THAT(correct(With(typed, {{"."}, {"c"}, {"o"}, {"m"}}), {}),
              ::testing::IsEmpty());
  EXPECT_THAT(correct(typed, {{0, 6, "github", ""}}), ::testing::IsEmpty());
  // A capital typed with Shift is the user's.
  EXPECT_THAT(correct({{"G"}, {"i"}, {"t"}, {"h"}, {"u"}, {"b"}}, {}),
              ::testing::IsEmpty());
  // A word Mozc does not show so was typed to be as it is, or written so by
  // a pause; a spelling in a name is undone all the same.
  EXPECT_THAT(correct(typed, {}, /*by_mozc=*/false), ::testing::IsEmpty());
  EXPECT_EQ(correct({{"G"}, {"i"}, {"t"}, {"H"}, {"u"}, {"b"}, {"."}, {"c"}},
                    {}, /*by_mozc=*/false),
            (Spans_{{0, 6, "github", ""}}));
}

TEST(EnglishWordsRemovedTest, TakesWordsOutOfBothLists) {
  const EnglishWords words("keyboard\ntime\nemail\n", "time\nFigma\n",
                           "Time\nkeyboard\n");
  EXPECT_FALSE(words.Contains("time"));
  EXPECT_FALSE(words.ContainsUser("time"));
  EXPECT_FALSE(words.Contains("keyboard"));
  EXPECT_TRUE(words.Contains("email"));
  EXPECT_TRUE(words.ContainsUser("figma"));
  EXPECT_EQ(words.size(), 2);
}

TEST(UserEnglishWordsTest, LeavesOutWhatNoSpanTakes) {
  const UserEnglishWords user = ParseUserEnglishWords(
      "# mine\r\n"
      "Figma\r\n"
      "\n"
      "  json  \n"
      "go\n"
      "e-mail\n"
      "abcdefghijklmnopqrstuvwxyzabcdefg\n");
  EXPECT_EQ(user.words, "Figma\njson\n");
  EXPECT_EQ(user.left_out, (std::vector<std::string>{
                               "5 行目「go」", "6 行目「e-mail」",
                               "7 行目「abcdefghijklmnopqrstuvwxyzabcdefg」"}));
}

TEST(UserEnglishWordsTest, ALineStartingWithAHyphenTakesAWordOut) {
  const UserEnglishWords user = ParseUserEnglishWords(
      "figma\n"
      "-time\n"
      "  - Page  \n"
      "-go\n"
      "-\n");
  EXPECT_EQ(user.words, "figma\n");
  EXPECT_EQ(user.removed, "time\nPage\n");
  EXPECT_EQ(user.left_out,
            (std::vector<std::string>{"4 行目「-go」", "5 行目「-」"}));
}

TEST(UserEnglishWordsTest, ALineStartingWithAQuestionMarkOffersASpelling) {
  const UserEnglishWords user = ParseUserEnglishWords(
      "GitHub\n"
      "?Apple\n"
      "  ? Toyota  \n"
      "?go\n"
      "?\n");
  EXPECT_EQ(user.words, "GitHub\n");
  EXPECT_EQ(user.offered, "Apple\nToyota\n");
  EXPECT_EQ(user.removed, "");
  EXPECT_EQ(user.left_out,
            (std::vector<std::string>{"4 行目「?go」", "5 行目「?」"}));
}

TEST(UserEnglishWordsTest, TheFirstLineOfAKindSaysWhatAWordIs) {
  const UserEnglishWords user = ParseUserEnglishWords(
      "GitHub\n"
      "-GITHUB\n"
      "github\n"
      "-time\n"
      "Time\n"
      "?Apple\n"
      "?APPLE\n");
  EXPECT_EQ(user.words, "GitHub\n");
  EXPECT_EQ(user.removed, "time\n");
  EXPECT_EQ(user.offered, "Apple\n");
}

TEST(UserEnglishWordsTest, AWordMayBeKeptAndOfferItsSpelling) {
  const UserEnglishWords user = ParseUserEnglishWords(
      "apache\n"
      "?Apache\n"
      "GitHub\n"
      "?GITHUB\n"
      "-time\n"
      "?Time\n");
  EXPECT_EQ(user.words, "apache\nGitHub\n");
  EXPECT_EQ(user.offered, "Apache\nGITHUB\nTime\n");
  EXPECT_EQ(user.removed, "time\n");
  const EnglishWords words("time\n", user.words, user.removed, user.offered);
  // Kept in letters as typed, and the spelling is there to pick.
  EXPECT_TRUE(words.ContainsUser("apache"));
  EXPECT_EQ(words.Spelling("apache"), "");
  EXPECT_EQ(words.OfferedSpelling("apache"), "Apache");
  // The line that writes the word says how.
  EXPECT_EQ(words.Spelling("github"), "GitHub");
  EXPECT_EQ(words.OfferedSpelling("github"), "GitHub");
  // A word taken out stays out, and the spelling its own line offers is
  // there to pick.
  EXPECT_FALSE(words.Contains("time"));
  EXPECT_FALSE(words.ContainsUser("time"));
  EXPECT_EQ(words.Spelling("time"), "");
  EXPECT_EQ(words.OfferedSpelling("time"), "Time");
}

TEST(UserEnglishWordsTest, AUsersLineStandsInForThePresetWords) {
  const auto lines = [](const std::string& text) {
    return std::vector<std::string>(
        absl::StrSplit(text, '\n', absl::SkipEmpty()));
  };
  using ::testing::Contains;
  using ::testing::Not;
  // The spelling the presets offer goes with a word taken out.
  const UserEnglishWords out =
      WithPresetEnglishWords(ParseUserEnglishWords("-apple\n-youtube\n"));
  EXPECT_THAT(lines(out.offered), Not(Contains("Apple")));
  EXPECT_THAT(lines(out.words), Not(Contains("YouTube")));
  // With a ? line of the user's beside it, a preset word reads as Japanese
  // again and still offers its spelling.
  const UserEnglishWords both = WithPresetEnglishWords(
      ParseUserEnglishWords("-youtube\n?YouTube\n"));
  const EnglishWords offered("", both.words, both.removed, both.offered);
  EXPECT_FALSE(offered.Contains("youtube"));
  EXPECT_EQ(offered.Spelling("youtube"), "");
  EXPECT_EQ(offered.OfferedSpelling("youtube"), "YouTube");

  const UserEnglishWords preset = WithPresetEnglishWords({});
  EXPECT_THAT(lines(preset.words), Contains("page"));
  EXPECT_THAT(lines(preset.words), Contains("figma"));

  const UserEnglishWords all =
      WithPresetEnglishWords(ParseUserEnglishWords("-page\nFigma\n"));
  EXPECT_THAT(lines(all.words), Not(Contains("page")));
  EXPECT_THAT(lines(all.words), Not(Contains("figma")));
  EXPECT_THAT(lines(all.words), Contains("time"));
  EXPECT_EQ(lines(all.words).back(), "Figma");
  EXPECT_EQ(all.removed, "page\n");
}

TEST(UserEnglishWordsTest, ASpellingOnlyOfferedLeavesAPresetWordInLetters) {
  const auto lines = [](const std::string& text) {
    return std::vector<std::string>(
        absl::StrSplit(text, '\n', absl::SkipEmpty()));
  };
  using ::testing::Contains;
  using ::testing::Not;
  const UserEnglishWords preset = WithPresetEnglishWords({});
  // GitHub is written so, and apache offers Apache.
  EXPECT_THAT(lines(preset.words), Contains("GitHub"));
  EXPECT_THAT(lines(preset.words), Contains("apache"));
  EXPECT_THAT(lines(preset.offered), Contains("Apache"));

  const UserEnglishWords all = WithPresetEnglishWords(
      ParseUserEnglishWords("?GITHUB\n?APACHE\n?Quokka\n"));
  // Still kept in letters, now as typed; the spelling is the user's.
  EXPECT_THAT(lines(all.words), Contains("github"));
  EXPECT_THAT(lines(all.words), Not(Contains("GitHub")));
  EXPECT_THAT(lines(all.words), Contains("apache"));
  EXPECT_THAT(lines(all.offered), Not(Contains("Apache")));
  EXPECT_THAT(lines(all.offered), Contains("APACHE"));
  EXPECT_THAT(lines(all.offered), Contains("GITHUB"));
  // A word of no list is offered, and not one the user added.
  EXPECT_THAT(lines(all.offered), Contains("Quokka"));
  EXPECT_THAT(lines(all.words), Not(Contains("quokka")));

  // A line that keeps the word stands in for the spelling offered too.
  const UserEnglishWords kept =
      WithPresetEnglishWords(ParseUserEnglishWords("apache\n"));
  EXPECT_THAT(lines(kept.words), Contains("apache"));
  EXPECT_THAT(lines(kept.offered), Not(Contains("Apache")));
}

TEST(UserEnglishWordsTest, AListShowsAWordOnce) {
  const std::vector<EnglishWordRow> rows = EnglishWordRows(
      "# words\n"
      "apache\n"
      "?Apache\n"
      "-time\n"
      "GitHub\n"
      "?GITHUB\n"
      "?Apple\n"
      "?go\n"
      "figma\n"
      "Apache\n");
  ASSERT_EQ(rows.size(), 5);
  const auto is = [&](size_t i, absl::string_view word, EnglishWordEdit edit) {
    return rows[i].word == word && rows[i].edit == edit;
  };
  EXPECT_TRUE(is(0, "Apache", EnglishWordEdit::kOffer)) << rows[0].word;
  EXPECT_TRUE(is(1, "time", EnglishWordEdit::kTakeOut)) << rows[1].word;
  EXPECT_TRUE(is(2, "GitHub", EnglishWordEdit::kKeep)) << rows[2].word;
  EXPECT_TRUE(is(3, "Apple", EnglishWordEdit::kOffer)) << rows[3].word;
  EXPECT_TRUE(is(4, "figma", EnglishWordEdit::kKeep)) << rows[4].word;
}

class CurrentEnglishWordsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    Clock::SetClockForUnitTest(&clock_);
    SetUserFilesDir(dir_.path(), /*report_errors=*/false);
  }
  void TearDown() override {
    SetUserFilesDir("", false);
    Clock::SetClockForUnitTest(nullptr);
  }

  void Write(const std::string& text) {
    ASSERT_OK(FileUtil::SetContents(
        FileUtil::JoinPath(dir_.path(), kEnglishWordsFile), text));
  }

  ClockMock clock_{absl::FromUnixSeconds(1000)};
  TempDirectory dir_ = TempDirectory::Default().CreateTempDirectory().value();
};

TEST_F(CurrentEnglishWordsTest, WithoutAFileIsTheBuiltInList) {
  EXPECT_EQ(CurrentEnglishWords().get(), &EnglishWords::Default());
}

TEST_F(CurrentEnglishWordsTest, AddsTheUsersWordsAndReadsEdits) {
  Write("floatype\n");
  std::shared_ptr<const EnglishWords> words = CurrentEnglishWords();
  EXPECT_TRUE(words->Contains("Floatype"));
  EXPECT_TRUE(words->Contains("keyboard"));
  EXPECT_TRUE(words->ContainsUser("page")) << "the preset words stay";
  EXPECT_FALSE(words->Contains("kanakanji"));

  Write("kanakanji\nmore\n");
  EXPECT_FALSE(CurrentEnglishWords()->Contains("kanakanji"))
      << "looks once a second";
  clock_.Advance(absl::Seconds(1));
  EXPECT_TRUE(CurrentEnglishWords()->Contains("kanakanji"));
  EXPECT_FALSE(CurrentEnglishWords()->Contains("floatype"));

  ASSERT_OK(
      FileUtil::Unlink(FileUtil::JoinPath(dir_.path(), kEnglishWordsFile)));
  clock_.Advance(absl::Seconds(1));
  EXPECT_EQ(CurrentEnglishWords().get(), &EnglishWords::Default());
}

TEST_F(CurrentEnglishWordsTest, TakesOutTheWordsTheFileSays) {
  Write("-page\n-keyboard\nsite\n");
  const std::shared_ptr<const EnglishWords> words = CurrentEnglishWords();
  EXPECT_FALSE(words->Contains("page")) << "a preset word";
  EXPECT_FALSE(words->Contains("keyboard")) << "SCOWL's";
  EXPECT_TRUE(words->ContainsUser("time")) << "the other preset words stay";
  EXPECT_TRUE(words->ContainsUser("site"));
}

TEST(EditUserEnglishWordsTest, KeepsCommentsAndChangesTheWordsLine) {
  constexpr absl::string_view kText =
      "# mine\n"
      "\n"
      "figma\n"
      "-Page\n"
      "go\n";
  EXPECT_EQ(EditUserEnglishWords(kText, "page", EnglishWordEdit::kKeep),
            "# mine\n\nfigma\npage\ngo\n")
      << "in place, without case";
  EXPECT_EQ(EditUserEnglishWords(kText, "figma", EnglishWordEdit::kTakeOut),
            "# mine\n\n-figma\n-Page\ngo\n");
  EXPECT_EQ(EditUserEnglishWords(kText, "page", EnglishWordEdit::kForget),
            "# mine\n\nfigma\ngo\n");
  EXPECT_EQ(EditUserEnglishWords(kText, "json", EnglishWordEdit::kKeep),
            "# mine\n\nfigma\n-Page\ngo\njson\n")
      << "at the end";
  EXPECT_EQ(EditUserEnglishWords("time\n-time\n time \n", "time",
                                 EnglishWordEdit::kTakeOut),
            "-time\n")
      << "one line a word";
  EXPECT_EQ(EditUserEnglishWords("", "json", EnglishWordEdit::kKeep), "json\n");
  EXPECT_EQ(EditUserEnglishWords("figma", "json", EnglishWordEdit::kKeep),
            "figma\njson\n");
  EXPECT_EQ(EditUserEnglishWords("figma\n", "figma", EnglishWordEdit::kForget),
            "");
  EXPECT_EQ(EditUserEnglishWords("# json\n", "json", EnglishWordEdit::kForget),
            "# json\n")
      << "a comment is no word";
  // The line is written in the case given: how the word is spelled.
  EXPECT_EQ(EditUserEnglishWords(kText, "Figma", EnglishWordEdit::kKeep),
            "# mine\n\nFigma\n-Page\ngo\n");
  EXPECT_EQ(EditUserEnglishWords(kText, "Figma", EnglishWordEdit::kOffer),
            "# mine\n\n?Figma\n-Page\ngo\n");
  EXPECT_EQ(EditUserEnglishWords("?Apple\n", "apple", EnglishWordEdit::kForget),
            "");
  EXPECT_EQ(EditUserEnglishWords("?Apple\n", "Apple", EnglishWordEdit::kKeep),
            "Apple\n");
}

TEST_F(CurrentEnglishWordsTest, ReadsSpellingsAndThoseOnlyOffered) {
  Write("Kanakanji\n?GITHUB\n?Toyota\n-ubuntu\n");
  const std::shared_ptr<const EnglishWords> words = CurrentEnglishWords();
  EXPECT_EQ(words->Spelling("kanakanji"), "Kanakanji");
  EXPECT_TRUE(words->ContainsUser("kanakanji"));
  // The user's line stands in for the preset spelling (GitHub, written so):
  // github is still kept in letters, as typed, and offers the user's.
  EXPECT_TRUE(words->ContainsUser("github"));
  EXPECT_EQ(words->Spelling("github"), "");
  EXPECT_EQ(words->OfferedSpelling("github"), "GITHUB");
  // A word of no list is one of the general list.
  EXPECT_TRUE(words->Contains("toyota"));
  EXPECT_FALSE(words->ContainsUser("toyota"));
  EXPECT_EQ(words->OfferedSpelling("toyota"), "Toyota");
  // Taken out, its preset spelling goes too.
  EXPECT_FALSE(words->Contains("ubuntu"));
  EXPECT_EQ(words->OfferedSpelling("ubuntu"), "");
  EXPECT_TRUE(words->ContainsUser("page")) << "the other preset words stay";
  EXPECT_EQ(words->Spelling("debian"), "Debian");
}

TEST_F(CurrentEnglishWordsTest, ReadsAnEditedFile) {
  Write(EditUserEnglishWords("# mine\n", "kanakanji", EnglishWordEdit::kKeep));
  EXPECT_TRUE(CurrentEnglishWords()->ContainsUser("kanakanji"));
  Write(EditUserEnglishWords("# mine\nkanakanji\n", "page",
                             EnglishWordEdit::kTakeOut));
  clock_.Advance(absl::Seconds(1));
  EXPECT_FALSE(CurrentEnglishWords()->Contains("page"));
  EXPECT_TRUE(CurrentEnglishWords()->ContainsUser("kanakanji"));
}

}  // namespace
}  // namespace mozc::floatype
