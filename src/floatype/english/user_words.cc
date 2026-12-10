#include "floatype/english/user_words.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"

namespace mozc::floatype {
namespace {
#include "floatype/english/preset_words.inc"

// The word a line keeps, offers or takes out, or "" for a comment.
absl::string_view WordOf(absl::string_view line) {
  line = absl::StripAsciiWhitespace(line);
  if (line.empty() || line.starts_with('#')) {
    return "";
  }
  return absl::StripAsciiWhitespace(
      line.substr(line.starts_with('-') || line.starts_with('?') ? 1 : 0));
}

// The lines of `text` (one word each) without the words in `named`, which
// are in lower case.
std::string Without(absl::string_view text, const std::set<std::string>& named) {
  std::string out;
  for (const absl::string_view word :
       absl::StrSplit(text, '\n', absl::SkipEmpty())) {
    if (!named.contains(absl::AsciiStrToLower(word))) {
      absl::StrAppend(&out, word, "\n");
    }
  }
  return out;
}
}  // namespace

UserEnglishWords ParseUserEnglishWords(absl::string_view text) {
  UserEnglishWords user;
  // In lower case: the words added or taken out, and those offered.
  std::set<std::string> seen, seen_offered;
  const std::vector<absl::string_view> lines = absl::StrSplit(text, '\n');
  for (size_t i = 0; i < lines.size(); ++i) {
    const absl::string_view line = absl::StripAsciiWhitespace(lines[i]);
    const absl::string_view word = WordOf(line);
    if (line.empty() || line.starts_with('#')) {
      continue;
    }
    // EnglishSpans takes 3 to 32 letters, LooksEnglish 3 or more.
    if (word.size() < 3 || word.size() > 32 ||
        !std::all_of(word.begin(), word.end(), [](char c) {
          return absl::ascii_isalpha(static_cast<unsigned char>(c));
        })) {
      user.left_out.push_back(absl::StrCat(i + 1, " 行目「", line, "」"));
      continue;
    }
    // The first line of its kind says what the word is.
    if (!(line.starts_with('?') ? seen_offered : seen)
             .insert(absl::AsciiStrToLower(word))
             .second) {
      continue;
    }
    absl::StrAppend(line.starts_with('-')   ? &user.removed
                    : line.starts_with('?') ? &user.offered
                                            : &user.words,
                    word, "\n");
  }
  return user;
}

const UserEnglishWords& PresetEnglishWords() {
  static absl::NoDestructor<UserEnglishWords> preset(
      ParseUserEnglishWords(kPresetWords));
  return *preset;
}

UserEnglishWords WithPresetEnglishWords(const UserEnglishWords& user) {
  // In lower case.
  const auto named = [](std::initializer_list<const std::string*> texts) {
    std::set<std::string> words;
    for (const std::string* text : texts) {
      for (const absl::string_view word :
           absl::StrSplit(*text, '\n', absl::SkipEmpty())) {
        words.insert(absl::AsciiStrToLower(word));
      }
    }
    return words;
  };
  const std::set<std::string> placed = named({&user.words, &user.removed});
  const std::set<std::string> offered = named({&user.offered});
  const UserEnglishWords& preset = PresetEnglishWords();
  UserEnglishWords all = user;
  all.words.clear();
  for (const absl::string_view word :
       absl::StrSplit(preset.words, '\n', absl::SkipEmpty())) {
    const std::string lower = absl::AsciiStrToLower(word);
    if (!placed.contains(lower)) {
      // The user's spelling to offer is in place of the preset one.
      absl::StrAppend(&all.words, offered.contains(lower) ? lower : word,
                      "\n");
    }
  }
  absl::StrAppend(&all.words, user.words);
  all.offered = absl::StrCat(
      Without(Without(preset.offered, placed), offered), user.offered);
  return all;
}

std::string EditUserEnglishWords(absl::string_view text, absl::string_view word,
                                 EnglishWordEdit edit) {
  const std::string line =
      absl::StrCat(edit == EnglishWordEdit::kTakeOut ? "-"
                   : edit == EnglishWordEdit::kOffer ? "?"
                                                     : "",
                   word);
  std::vector<std::string> lines = absl::StrSplit(text, '\n');
  // A file ending in a newline splits into a last empty piece.
  const bool ended = !lines.empty() && lines.back().empty();
  if (ended) {
    lines.pop_back();
  }
  bool placed = edit == EnglishWordEdit::kForget;
  std::vector<std::string> out;
  for (std::string& old : lines) {
    if (!absl::EqualsIgnoreCase(WordOf(old), word)) {
      out.push_back(std::move(old));
    } else if (!placed) {
      out.push_back(line);
      placed = true;
    }
  }
  if (!placed) {
    out.push_back(line);
  }
  if (out.empty()) {
    return "";
  }
  return absl::StrCat(absl::StrJoin(out, "\n"), "\n");
}

std::vector<EnglishWordRow> EnglishWordRows(absl::string_view text) {
  const UserEnglishWords all = ParseUserEnglishWords(text);
  // A word in lower case, and its line.
  const auto by_word = [](absl::string_view lines) {
    std::map<std::string, std::string> words;
    for (const absl::string_view word :
         absl::StrSplit(lines, '\n', absl::SkipEmpty())) {
      words.emplace(absl::AsciiStrToLower(word), word);
    }
    return words;
  };
  const std::map<std::string, std::string> kept = by_word(all.words),
                                           offered = by_word(all.offered),
                                           removed = by_word(all.removed);
  std::vector<EnglishWordRow> rows;
  std::set<std::string> shown;
  for (const absl::string_view line : absl::StrSplit(text, '\n')) {
    const std::string word = absl::AsciiStrToLower(WordOf(line));
    if (word.empty() || !shown.insert(word).second) {
      continue;
    }
    if (const auto it = removed.find(word); it != removed.end()) {
      rows.push_back({it->second, EnglishWordEdit::kTakeOut});
    } else if (const auto it = kept.find(word);
               it != kept.end() && it->second != word) {
      rows.push_back({it->second, EnglishWordEdit::kKeep});
    } else if (const auto it = offered.find(word); it != offered.end()) {
      rows.push_back({it->second, EnglishWordEdit::kOffer});
    } else if (kept.contains(word)) {
      rows.push_back({word, EnglishWordEdit::kKeep});
    }  // Or a line left out.
  }
  return rows;
}

const std::vector<EnglishWordRow>& PresetEnglishWordRows() {
  static absl::NoDestructor<std::vector<EnglishWordRow>> rows(
      EnglishWordRows(kPresetWords));
  return *rows;
}

}  // namespace mozc::floatype
