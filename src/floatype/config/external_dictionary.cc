#include "floatype/config/external_dictionary.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/synchronization/mutex.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "base/file_util.h"
#include "base/japanese_util.h"
#include "base/strings/unicode.h"
#include "floatype/config/settings_file.h"

namespace mozc::floatype {
namespace {

// shortcut: the files are read where a conversion asks for them, so their
// size has a limit that keeps that to a moment; to upgrade to reading in
// another thread when larger lists are wanted.
constexpr int64_t kMaxTotalSize = 8 * 1024 * 1024;
constexpr size_t kMaxFiles = 64;
constexpr size_t kMaxReadingSize = 256;
constexpr size_t kMaxCandidateSize = 1024;
// The candidates one reading gives; the rest of its lines are not offered.
constexpr size_t kMaxCandidates = 64;

struct File {
  // As it was when last looked at, and whether it fitted in the size then.
  FileStamp stamp;
  bool fitted = false;
  std::shared_ptr<const ExternalDictionaryEntries> entries =
      std::make_shared<const ExternalDictionaryEntries>();
  // What was last reported of it, so that a file written again and again
  // (a script's output) reports the same trouble once.
  std::string reported;
};

struct State {
  absl::Mutex mutex;
  std::string dir;
  absl::Time last_check = absl::InfinitePast();
  std::map<std::string, File> files;  // By name: the order they count in.
  bool too_many_reported = false;
  std::shared_ptr<const ExternalDictionary> dictionary =
      std::make_shared<const ExternalDictionary>();
};

// The names of the .tsv files in `dir`, sorted. Not those starting with a
// dot, which editors and file systems make beside a file.
std::vector<std::string> FilesIn(const std::string& dir) {
  std::vector<std::string> names;
  if (dir.empty()) {
    return names;
  }
  std::error_code error;
  for (std::filesystem::directory_iterator it(dir, error), end;
       !error && it != end; it.increment(error)) {
    std::error_code ignored;
    std::string name = it->path().filename().string();
    if (!name.starts_with('.') && name.ends_with(".tsv") &&
        it->is_regular_file(ignored)) {
      names.push_back(std::move(name));
    }
  }
  std::sort(names.begin(), names.end());
  return names;
}

// Whether `text` has a control character (U+0000 to U+001F, U+007F to
// U+009F, the latter C2 80 to C2 9F in UTF-8). Committed, one would reach the
// application as a key (a carriage return is Enter in a terminal), and the
// candidate window does not show it.
bool HasControl(absl::string_view text) {
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char byte = text[i];
    if (byte < 0x20 || byte == 0x7F ||
        (byte == 0xC2 && i + 1 < text.size() &&
         static_cast<unsigned char>(text[i + 1]) < 0xA0)) {
      return true;
    }
  }
  return false;
}

}  // namespace

void ExternalDictionaryEntries::Reserve(size_t bytes, size_t lines) {
  text_.reserve(bytes);
  lines_.reserve(lines);
}

void ExternalDictionaryEntries::Add(absl::string_view reading,
                                    absl::string_view candidate) {
  lines_.push_back({static_cast<uint32_t>(text_.size()),
                    static_cast<uint16_t>(reading.size()),
                    static_cast<uint16_t>(candidate.size())});
  text_.append(reading);
  text_.append(candidate);
}

void ExternalDictionaryEntries::Sort() {
  const absl::string_view text = text_;
  std::stable_sort(lines_.begin(), lines_.end(),
                   [text](const Line& a, const Line& b) {
                     return text.substr(a.offset, a.reading_size) <
                            text.substr(b.offset, b.reading_size);
                   });
}

size_t ExternalDictionaryEntries::Find(absl::string_view reading) const {
  const absl::string_view text = text_;
  return std::lower_bound(lines_.begin(), lines_.end(), reading,
                          [text](const Line& line, absl::string_view reading) {
                            return text.substr(line.offset,
                                               line.reading_size) < reading;
                          }) -
         lines_.begin();
}

ExternalDictionaryLines ParseExternalDictionary(absl::string_view text) {
  ExternalDictionaryLines out;
  // A byte order mark, as a spreadsheet's export starts with.
  if (text.starts_with("\xEF\xBB\xBF")) {
    text.remove_prefix(3);
  }
  // At once, since a large file would otherwise be copied as it grows.
  out.entries.Reserve(text.size(),
                      std::count(text.begin(), text.end(), '\n') + 1);
  size_t number = 0;
  for (absl::string_view line : absl::StrSplit(text, '\n')) {
    ++number;
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (absl::StripAsciiWhitespace(line).empty() || line.starts_with('#')) {
      continue;
    }
    const std::vector<absl::string_view> fields = absl::StrSplit(line, '\t');
    const absl::string_view reading =
        absl::StripAsciiWhitespace(fields.front());
    if (fields.size() != 2 || reading.empty() || fields[1].empty() ||
        reading.size() > kMaxReadingSize ||
        fields[1].size() > kMaxCandidateSize || HasControl(reading) ||
        HasControl(fields[1])) {
      out.left_out.push_back(absl::StrCat(number, " 行目"));
      continue;
    }
    out.entries.Add(japanese_util::FullWidthAsciiToHalfWidthAscii(reading),
                    fields[1]);
  }
  return out;
}

std::vector<std::string> ExternalDictionary::Candidates(
    absl::string_view reading) const {
  std::vector<std::string> values;
  for (const std::shared_ptr<const ExternalDictionaryEntries>& file : files_) {
    for (size_t i = file->Find(reading);
         i < file->size() && file->reading(i) == reading &&
         values.size() < kMaxCandidates;
         ++i) {
      const absl::string_view candidate = file->candidate(i);
      if (std::find(values.begin(), values.end(), candidate) == values.end()) {
        values.emplace_back(candidate);
      }
    }
  }
  return values;
}

std::vector<ExternalDictionaryFile> ExternalDictionaryFiles(
    const std::string& dir) {
  std::vector<ExternalDictionaryFile> files;
  std::error_code error;
  for (std::filesystem::directory_iterator it(dir, error), end;
       !error && it != end; it.increment(error)) {
    ExternalDictionaryFile file;
    file.name = it->path().filename().string();
    const absl::string_view name = file.name;
    file.on = !name.ends_with(kExternalDictionaryOff);
    if (name.starts_with('.') ||
        !(file.on ? name : absl::StripSuffix(name, kExternalDictionaryOff))
             .ends_with(".tsv")) {
      continue;
    }
    std::error_code ignored;
    if (it->is_symlink(ignored)) {
      file.target = std::filesystem::read_symlink(it->path(), ignored).string();
    } else if (!it->is_regular_file(ignored)) {
      continue;  // A folder of that name.
    }
    files.push_back(std::move(file));
  }
  std::sort(files.begin(), files.end(),
            [](const ExternalDictionaryFile& a,
               const ExternalDictionaryFile& b) { return a.name < b.name; });
  // What FilesIn() gives is counted, as the converter counts it.
  const std::vector<std::string> counted = FilesIn(dir);
  int64_t total = 0;
  for (ExternalDictionaryFile& file : files) {
    const std::string path = FileUtil::JoinPath(dir, file.name);
    const auto place =
        std::lower_bound(counted.begin(), counted.end(), file.name);
    if (!file.on) {
      std::error_code ignored;
      if (!std::filesystem::is_regular_file(path, ignored)) {
        file.trouble = "読めません";
      }
      continue;
    }
    if (place == counted.end() || *place != file.name) {
      file.trouble = "読めません";  // A link to nothing.
      continue;
    }
    if (static_cast<size_t>(place - counted.begin()) >= kMaxFiles) {
      file.trouble = absl::StrCat("名前の順に ", kMaxFiles, " 個までなので読みません");
      continue;
    }
    const FileStamp stamp = StampOf(path);
    if (stamp.size < 0) {
      file.trouble = "読めません";
      continue;
    }
    if (total + stamp.size > kMaxTotalSize) {
      file.trouble = "外部辞書は合わせて 8 MiB までなので読みません";
      continue;
    }
    total += stamp.size;
    if (absl::StatusOr<std::string> text = FileUtil::GetContents(path);
        !text.ok()) {
      file.trouble = "読めません";
    } else if (!strings::IsValidUtf8(*text)) {
      file.trouble = "UTF-8 ではないので読みません";
    } else {
      const ExternalDictionaryLines lines = ParseExternalDictionary(*text);
      file.entries = lines.entries.size();
      file.left_out = lines.left_out.size();
    }
  }
  return files;
}

std::shared_ptr<const ExternalDictionary> CurrentExternalDictionary() {
  static absl::NoDestructor<State> state;
  const std::string dir = UserFilePath(kExternalDictionaryDir);
  const absl::Time now = Clock::GetAbslTime();
  absl::MutexLock lock(state->mutex);
  if (dir == state->dir && now - state->last_check < absl::Seconds(1)) {
    return state->dictionary;
  }
  bool changed = false;
  if (dir != state->dir) {
    changed = !state->files.empty();
    state->files.clear();
    state->too_many_reported = false;
    state->dir = dir;
  }
  state->last_check = now;

  std::vector<std::string> names = FilesIn(dir);
  if (names.size() > kMaxFiles) {
    names.resize(kMaxFiles);
    if (!std::exchange(state->too_many_reported, true)) {
      ReportUserFileError(
          "floatype の外部辞書が多すぎます",
          absl::StrCat(kExternalDictionaryDir, " の .tsv は、名前の順に ",
                       kMaxFiles, " 個まで使います"));
    }
  }
  // A file taken away gives nothing.
  changed = std::erase_if(state->files, [&names](const auto& file) {
              return !std::binary_search(names.begin(), names.end(),
                                         file.first);
            }) > 0 ||
            changed;
  int64_t total = 0;
  for (const std::string& name : names) {
    const std::string path = FileUtil::JoinPath(dir, name);
    const FileStamp stamp = StampOf(path);
    File& file = state->files[name];
    const bool fits = stamp.size >= 0 && total + stamp.size <= kMaxTotalSize;
    if (fits) {
      total += stamp.size;
    }
    if (stamp == file.stamp && fits == file.fitted) {
      continue;
    }
    file.stamp = stamp;
    file.fitted = fits;
    // What is wrong with it, shown once; a file that cannot be read keeps
    // the entries it last gave.
    std::string trouble;
    if (stamp.size < 0) {
      trouble = "読めません";
    } else if (!fits) {
      trouble = "外部辞書は合わせて 8 MiB までなので読みません";
    } else if (absl::StatusOr<std::string> text = FileUtil::GetContents(path);
               !text.ok()) {
      trouble = "読めません";
    } else if (!strings::IsValidUtf8(*text)) {
      trouble = "UTF-8 ではないので読みません";
    } else {
      ExternalDictionaryLines lines = ParseExternalDictionary(*text);
      lines.entries.Sort();
      file.entries = std::make_shared<const ExternalDictionaryEntries>(
          std::move(lines.entries));
      changed = true;
      if (!lines.left_out.empty()) {
        const size_t shown = std::min<size_t>(lines.left_out.size(), 5);
        trouble = absl::StrCat(
            absl::StrJoin(lines.left_out.begin(),
                          lines.left_out.begin() + shown, "、"),
            lines.left_out.size() > shown ? " など" : "",
            " が使えません（1 行に、読み、タブ、候補の順で書きます。"
            "制御文字は使えません）");
      }
    }
    if (trouble != file.reported) {
      file.reported = trouble;
      if (!trouble.empty()) {
        ReportUserFileError("floatype の外部辞書に使えないところがあります",
                            absl::StrCat(name, "：", trouble));
      }
    }
  }
  if (!changed) {
    return state->dictionary;
  }
  std::vector<std::shared_ptr<const ExternalDictionaryEntries>> files;
  for (const auto& [name, file] : state->files) {
    if (!file.entries->empty()) {
      files.push_back(file.entries);
    }
  }
  state->dictionary =
      std::make_shared<const ExternalDictionary>(std::move(files));
  return state->dictionary;
}

}  // namespace mozc::floatype
