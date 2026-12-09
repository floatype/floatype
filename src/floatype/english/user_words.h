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
//   - `words`: the words it adds, kept in letters even where their keys spell
//     a Japanese word. A line with a capital is also how its word is written
//     ("GitHub": typed github, written GitHub).
//   - `offered`: the spellings it only offers among the candidates ("?Apple",
//     a line starting with ?). The line says nothing of whether the word is
//     kept in letters: that is as its other line says ("apache" beside
//     "?Apache": kept in letters as typed, Apache offered), and without one,
//     as for a word of the general list.
//   - `removed`: the words it takes out of the lists ("-time", a line
//     starting with -). The spelling the presets offer goes with the word; a
//     ? line of the file's own beside it is offered ("-youtube" and
//     "?YouTube": Japanese where the keys read so, YouTube to pick).
//   - `left_out`: the lines it cannot use ("N 行目「go」"), those not 3 to 32
//     ASCII letters, which no span takes.
// A word that several lines add or take out is in once, as the first of them
// says, and so for the lines that offer it. Lines starting with # and blank
// lines are comments.
struct UserEnglishWords {
  std::string words;    // One a line, as written.
  std::string offered;  // One a line, as written.
  std::string removed;  // One a line.
  std::vector<std::string> left_out;
};
UserEnglishWords ParseUserEnglishWords(absl::string_view text);

// The preset words (preset_words.txt): kept in letters as if the user had
// added them (page, time, json; GitHub, written so), and spellings offered
// (Apple; Apache, beside apache).
const UserEnglishWords& PresetEnglishWords();

// `user`'s words, and before them the preset ones as the user's lines leave
// them:
//   - A line that adds a word or takes it out stands in for the preset
//     lines of that word.
//   - A line that offers a spelling ("?GitHub") stands in for the spelling
//     the presets give: a word they keep in letters stays so, as typed.
UserEnglishWords WithPresetEnglishWords(const UserEnglishWords& user);

enum class EnglishWordEdit {
  kKeep,     // "Word": kept in letters, written so.
  kTakeOut,  // "-word": in no list.
  kForget,   // No line: as the built-in lists say.
  kOffer,    // "?Word": its spelling is offered.
};

// `text` with the lines of `word` (compared without case, with or without -
// or ?) made the one line `edit` says, in the case `word` is written in: the
// first such line is changed in place, others go, and a new line goes at the
// end. Comments, blank lines and other words stay as they were.
std::string EditUserEnglishWords(absl::string_view text, absl::string_view word,
                                 EnglishWordEdit edit);

// A word of english_words.txt's lines as a list shows it: `word` as written
// (the spelling, where a line gives one), and what its lines make of it:
// kKeep (kept in letters, written so), kOffer (its spelling is offered) or
// kTakeOut.
struct EnglishWordRow {
  std::string word;
  EnglishWordEdit edit;
};
// The words of `text`, each once, in the order of their first lines.
std::vector<EnglishWordRow> EnglishWordRows(absl::string_view text);
// Those of the preset words.
const std::vector<EnglishWordRow>& PresetEnglishWordRows();

}  // namespace mozc::floatype

#endif  // MOZC_FLOATYPE_ENGLISH_USER_WORDS_H_
