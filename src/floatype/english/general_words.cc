#include "floatype/english/general_words.h"

#include "absl/strings/string_view.h"

namespace mozc::floatype {

namespace {
#include "floatype/english/english_words.inc"
}  // namespace

absl::string_view GeneralEnglishWordsText() { return kEnglishWords; }

}  // namespace mozc::floatype
