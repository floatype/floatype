// floatype's external dictionaries (#58): the .tsv files in
// ~/.config/floatype/dictionaries. A line is a reading, a tab and a candidate;
// a conversion of exactly that reading offers the candidates below its first
// one. A file is read again a second or so after it changes, is added or is
// taken away, so a list kept outside the input method (part numbers, set
// phrases, a script's output) is typed from without importing it.

#ifndef MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_
#define MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/flat_hash_map.h"
#include "absl/strings/string_view.h"

namespace mozc::floatype {

// The folder, next to config.toml.
inline constexpr absl::string_view kExternalDictionaryDir = "dictionaries";

// What a file's text says, a reading and a candidate a line with a tab
// between them:
//   - `entries`: the lines it can use, in order. A reading is as a
//     conversion's key is: its letters and digits half width.
//   - `left_out`: the lines it cannot ("N 行目"): not two fields, an empty
//     field, a reading over 256 bytes or a candidate over 1,024.
// Blank lines and lines starting with # are comments.
struct ExternalDictionaryLines {
  std::vector<std::pair<std::string, std::string>> entries;
  std::vector<std::string> left_out;
};
ExternalDictionaryLines ParseExternalDictionary(absl::string_view text);

// A reading and its candidates, each once and 64 at most: those of the files
// in the order of their names, and of a file in the order of its lines.
using ExternalDictionary =
    absl::flat_hash_map<std::string, std::vector<std::string>>;

// The dictionaries of the folder as it is now; empty without the folder.
// Looks at the folder at most once a second, and reads only the files that
// changed: the first 64 by name, 8 MiB in all. A file that cannot be read
// (past that size, not UTF-8, an error) keeps what it last gave and is
// reported once, as are lines left out; a file taken away gives nothing.
std::shared_ptr<const ExternalDictionary> CurrentExternalDictionary();

}  // namespace mozc::floatype

#endif  // MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_
