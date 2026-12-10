// floatype: the general English word list (SCOWL's size-60 American list,
// english_words.txt), as the converter and the settings screen read it.

#ifndef MOZC_FLOATYPE_ENGLISH_GENERAL_WORDS_H_
#define MOZC_FLOATYPE_ENGLISH_GENERAL_WORDS_H_

#include "absl/strings/string_view.h"

namespace mozc::floatype {

// One word a line, in lower case, sorted.
absl::string_view GeneralEnglishWordsText();

}  // namespace mozc::floatype

#endif  // MOZC_FLOATYPE_ENGLISH_GENERAL_WORDS_H_
