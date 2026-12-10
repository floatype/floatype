// floatype's external dictionaries (#58): the .tsv files in
// ~/.config/floatype/dictionaries. A line is a reading, a tab and a candidate;
// a conversion of exactly that reading offers the candidates below its first
// one. A file is read again a second or so after it changes, is added or is
// taken away, so a list kept outside the input method (part numbers, set
// phrases, a script's output) is typed from without importing it.

#ifndef MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_
#define MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"

namespace mozc::floatype {

// The folder, next to config.toml.
inline constexpr absl::string_view kExternalDictionaryDir = "dictionaries";

// The lines of one file that a conversion can use: one text and a small
// record a line, so that a large list is about as large in memory as it is on
// disk.
class ExternalDictionaryEntries {
 public:
  // Room for `lines` lines of `bytes` in all.
  void Reserve(size_t bytes, size_t lines);
  // A line: `reading` of 256 bytes at most and `candidate` of 1,024.
  void Add(absl::string_view reading, absl::string_view candidate);
  // Sorts the lines by reading; those of one reading stay in their order.
  void Sort();

  size_t size() const { return lines_.size(); }
  bool empty() const { return lines_.empty(); }
  absl::string_view reading(size_t i) const {
    return absl::string_view(text_).substr(lines_[i].offset,
                                           lines_[i].reading_size);
  }
  absl::string_view candidate(size_t i) const {
    return absl::string_view(text_).substr(
        lines_[i].offset + lines_[i].reading_size, lines_[i].candidate_size);
  }
  // After Sort(): the first line of `reading`, or the line where it would be.
  size_t Find(absl::string_view reading) const;

 private:
  struct Line {
    uint32_t offset;
    uint16_t reading_size;
    uint16_t candidate_size;
  };
  std::string text_;  // Each line's reading and then its candidate.
  std::vector<Line> lines_;
};

// What a file's text says, a reading and a candidate a line with a tab
// between them:
//   - `entries`: the lines it can use, in order. A reading is as a
//     conversion's key is: its letters and digits half width.
//   - `left_out`: the lines it cannot ("N 行目"): not two fields, an empty
//     field, a reading over 256 bytes or a candidate over 1,024.
// Blank lines and lines starting with # are comments.
struct ExternalDictionaryLines {
  ExternalDictionaryEntries entries;
  std::vector<std::string> left_out;
};
ExternalDictionaryLines ParseExternalDictionary(absl::string_view text);

// The dictionaries as they were when asked for.
class ExternalDictionary {
 public:
  ExternalDictionary() = default;
  // The files that give a line, sorted each, in the order of their names.
  explicit ExternalDictionary(
      std::vector<std::shared_ptr<const ExternalDictionaryEntries>> files)
      : files_(std::move(files)) {}

  // No file gives a line.
  bool empty() const { return files_.empty(); }
  // The candidates of `reading`, each once and 64 at most: those of the files
  // in the order of their names, and of a file in the order of its lines.
  std::vector<std::string> Candidates(absl::string_view reading) const;

 private:
  std::vector<std::shared_ptr<const ExternalDictionaryEntries>> files_;
};

// A file of the folder as the settings screen lists it (#59).
struct ExternalDictionaryFile {
  // Its name there. One that ends in .tsv.off is kept but not used.
  std::string name;
  bool on = true;
  // Where it is, for a link to a file kept elsewhere; "" for a file of the
  // folder.
  std::string target;
  // For a file that is on and read: the lines it gives and those left out.
  size_t entries = 0;
  size_t left_out = 0;
  // Why it gives nothing, as CurrentExternalDictionary() reports it; "" when
  // it is read or off.
  std::string trouble;
};
inline constexpr absl::string_view kExternalDictionaryOff = ".off";
// The .tsv and .tsv.off files of `dir`, sorted by name, read now by the
// rules of CurrentExternalDictionary(): the first 64 that are on, 8 MiB in
// all.
std::vector<ExternalDictionaryFile> ExternalDictionaryFiles(
    const std::string& dir);

// The dictionaries of the folder as it is now; empty without the folder.
// Looks at the folder at most once a second, and reads only the files that
// changed: the first 64 by name, 8 MiB in all. A file that cannot be read
// (past that size, not UTF-8, an error) keeps what it last gave and is
// reported once, as are lines left out; a file taken away gives nothing.
std::shared_ptr<const ExternalDictionary> CurrentExternalDictionary();

}  // namespace mozc::floatype

#endif  // MOZC_FLOATYPE_CONFIG_EXTERNAL_DICTIONARY_H_
