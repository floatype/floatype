// floatype: the user's english_words.txt, read and edited line by line (spec
// section 2, mixed Japanese and English input). Apart from the word lists, so
// that the settings screen edits the file without linking them.

#ifndef MOZC_FLOATYPE_ENGLISH_USER_WORDS_H_
#define MOZC_FLOATYPE_ENGLISH_USER_WORDS_H_

#include <string>
#include <vector>

#include "absl/strings/string_view.h"

namespace mozc::floatype {

// What a user's english_words.txt says, a word a line:
//   - `words`: the words it adds, kept in letters. A line with a capital is
//     also how its word is written ("GitHub": typed github, written GitHub).
//   - `offered`: the spellings it only offers among the candidates ("?Apple",
//     a line starting with ?); the word is no word the user added.
//   - `removed`: the words it takes out of the lists ("-time", a line
//     starting with -).
//   - `left_out`: the lines it cannot use ("N 行目「go」"), those not 3 to 32
//     ASCII letters, which no span takes.
// A word that several lines name is in once, as the first of them says. Lines
// starting with # and blank lines are comments.
struct UserEnglishWords {
  std::string words;    // One a line, as written.
  std::string offered;  // One a line, as written.
  std::string removed;  // One a line.
  std::vector<std::string> left_out;
};
UserEnglishWords ParseUserEnglishWords(absl::string_view text);

// The preset words (preset_words.txt): kept in letters as if the user had
// added them (page, time, json; GitHub, written so), and spellings offered
// (Apple).
const UserEnglishWords& PresetEnglishWords();

// `user`'s words, and before them the preset ones that no line of `user`
// names: a line of the user's file stands in for the preset word's.
UserEnglishWords WithPresetEnglishWords(const UserEnglishWords& user);

enum class EnglishWordEdit {
  kKeep,     // "Word": kept in letters, written so.
  kTakeOut,  // "-word": in no list.
  kForget,   // No line: as the built-in lists say.
  kOffer,    // "?Word": its spelling is offered.
};

// `text` with the line of `word` (compared without case, with or without -
// or ?) made what `edit` says, in the case `word` is written in: the first
// such line is changed in place, others go, and a new line goes at the end.
// Comments, blank lines and other words stay as they were.
std::string EditUserEnglishWords(absl::string_view text, absl::string_view word,
                                 EnglishWordEdit edit);

}  // namespace mozc::floatype

#endif  // MOZC_FLOATYPE_ENGLISH_USER_WORDS_H_
