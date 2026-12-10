// floatype: the bridge's part for the settings screen's editor windows
// (issue #9): what they show and change, read and written here, so that the
// Swift side only draws.

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <istream>
#include <map>
#include <memory>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_format.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "base/config_file_stream.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "floatype/config/external_dictionary.h"
#include "floatype/config/settings_file.h"
#include "floatype/english/general_words.h"
#include "floatype/english/user_words.h"
#include "floatype/settings/config_lines.h"
#include "protocol/config.pb.h"
#include "config/config_handler.h"
#include "floatype/settings/bridge.h"
#include "floatype/zenz/zenz_memory.h"

namespace {

using ::mozc::floatype::ZenzMemory;

char* Copy(absl::string_view text) {
  char* out = static_cast<char*>(std::malloc(text.size() + 1));
  std::memcpy(out, text.data(), text.size());
  out[text.size()] = '\0';
  return out;
}

// In the order they are listed, as FloatypeSettingsZenzMemory numbers them.
// The last, the words the user pinned (#28), is the user's own choice:
// forgetting everything keeps it, as clearing the history does.
ZenzMemory& (*const kMemories[])() = {
    &ZenzMemory::TurnedDown, &ZenzMemory::RefusedOnce, &ZenzMemory::Accepted,
    &ZenzMemory::Stopped, &ZenzMemory::Pinned, &ZenzMemory::Hidden};

// english_words.txt as read, so that an edit never writes over a file changed
// or unreadable since.
struct EnglishFile {
  std::string path;
  std::string text;
  mozc::floatype::FileStamp stamp;
  // There but not read: never written over, which would lose its lines.
  bool unreadable = false;
};

EnglishFile& English() {
  static EnglishFile* file = new EnglishFile();
  return *file;
}

// The first lines of a file the window makes.
constexpr absl::string_view kEnglishHeader =
    "# floatype: かなの入力中でも英字のまま残す英単語。1 行に 1 語。\n"
    "# 大文字のある語は、その表記で書く（GitHub）。\n"
    "# ?Word と書いた語は、表記を候補に出すだけ。"
    "-word と書いた語は、英字にしない。\n";

void ReadEnglish() {
  EnglishFile& file = English();
  file = EnglishFile{.path = mozc::floatype::UserFilePath(
                         mozc::floatype::kEnglishWordsFile)};
  file.stamp = mozc::floatype::StampOf(file.path);
  if (absl::StatusOr<std::string> text = mozc::FileUtil::GetContents(file.path);
      text.ok()) {
    file.text = *std::move(text);
  } else {
    file.unreadable = file.stamp.size >= 0;
  }
}

// A table's lines as the Qt editors take them in: blank lines and lines of
// fewer than two fields left out, at most 10,000 rows, each as
// "<input>\t<output>\t<next>\n" (next may be empty).
std::string RomanRows(absl::string_view text) {
  std::string out;
  int rows = 0;
  for (absl::string_view line : absl::StrSplit(text, '\n')) {
    line = absl::StripSuffix(line, "\r");
    const std::vector<absl::string_view> fields =
        absl::StrSplit(line, '\t', absl::AllowEmpty());
    if (line.empty() || fields.size() < 2) {
      continue;
    }
    absl::StrAppend(&out, fields[0], "\t", fields[1], "\t",
                    fields.size() >= 3 ? fields[2] : "", "\n");
    if (++rows >= 10000) {
      break;
    }
  }
  return out;
}

const std::string& DefaultRomanRows() {
  static const std::string* rows = [] {
    std::unique_ptr<std::istream> in = mozc::ConfigFileStream::LegacyOpen(
        "system://romanji-hiragana.tsv");
    std::string text((std::istreambuf_iterator<char>(*in)),
                     std::istreambuf_iterator<char>());
    return new std::string(RomanRows(text));
  }();
  return *rows;
}

// The table Mozc takes from rows: rows with no input, or with neither output
// nor next, left out; the next input only when there is one.
std::string RomanTableText(absl::string_view rows) {
  std::string out;
  for (const absl::string_view row :
       absl::StrSplit(rows, '\n', absl::SkipEmpty())) {
    const std::vector<absl::string_view> fields =
        absl::StrSplit(row, absl::MaxSplits('\t', 2));
    const absl::string_view input = fields[0];
    const absl::string_view output = fields.size() > 1 ? fields[1] : "";
    const absl::string_view next = fields.size() > 2 ? fields[2] : "";
    if (input.empty() || (output.empty() && next.empty())) {
      continue;
    }
    absl::StrAppend(&out, input, "\t", output, next.empty() ? "" : "\t",
                    next, "\n");
  }
  return out;
}

}  // namespace

extern "C" {

char* FloatypeSettingsRomanTable(const char* lines) {
  const absl::StatusOr<mozc::config::Config> config =
      mozc::floatype::ApplyConfigLines(mozc::config::Config(), lines);
  return Copy(config.ok() && !config->custom_roman_table().empty()
                  ? RomanRows(config->custom_roman_table())
                  : DefaultRomanRows());
}

char* FloatypeSettingsRomanRows(const char* text) {
  return Copy(text == nullptr ? DefaultRomanRows() : RomanRows(text));
}

char* FloatypeSettingsRomanTableText(const char* rows) {
  return Copy(RomanTableText(rows));
}

char* FloatypeSettingsRomanTableValue(const char* rows) {
  const std::string table = RomanTableText(rows);
  if (table.empty()) {
    return nullptr;
  }
  // The default table is kept as none, as the Qt editor does, so that a
  // later default applies.
  mozc::config::Config config;
  config.set_custom_roman_table(
      table == RomanTableText(DefaultRomanRows()) ? "" : table);
  constexpr absl::string_view kKey = "custom_roman_table = ";
  for (const absl::string_view line : absl::StrSplit(
           mozc::floatype::ConfigLines(config), '\n', absl::SkipEmpty())) {
    if (absl::StartsWith(line, kKey)) {
      return Copy(line.substr(kKey.size()));
    }
  }
  return nullptr;
}

void FloatypeSettingsStart(void) {
  // This app starts on its own, not through mozc_tool: the files it edits sit
  // next to config.toml, as the converter has them.
  mozc::floatype::SetUserFilesDir(
      mozc::FileUtil::Dirname(mozc::floatype::DefaultSettingsPath()),
      /*report_errors=*/true);
}

char* FloatypeSettingsEnglishWords(void) {
  using ::mozc::floatype::EnglishWordEdit;
  using ::mozc::floatype::EnglishWordRow;
  ReadEnglish();
  // "<word as written>\t<how>\t<from>\n".
  const auto line = [](const EnglishWordRow& row, int from) {
    return absl::StrCat(row.word, "\t",
                        row.edit == EnglishWordEdit::kKeep    ? 1
                        : row.edit == EnglishWordEdit::kOffer ? 2
                                                              : 0,
                        "\t", from, "\n");
  };
  const std::vector<EnglishWordRow>& presets =
      mozc::floatype::PresetEnglishWordRows();
  std::set<std::string> preset;
  for (const EnglishWordRow& row : presets) {
    preset.insert(absl::AsciiStrToLower(row.word));
  }
  std::set<std::string> shown;
  std::string out;
  for (const EnglishWordRow& row :
       mozc::floatype::EnglishWordRows(English().text)) {
    const std::string word = absl::AsciiStrToLower(row.word);
    shown.insert(word);
    absl::StrAppend(&out, line(row, preset.contains(word) ? 1 : 2));
  }
  for (const EnglishWordRow& row : presets) {
    if (!shown.contains(absl::AsciiStrToLower(row.word))) {
      absl::StrAppend(&out, line(row, 0));
    }
  }
  return Copy(out);
}

char* FloatypeSettingsGeneralEnglishWords(const char* filter, int limit) {
  using ::mozc::floatype::EnglishWordEdit;
  using ::mozc::floatype::EnglishWordRow;
  ReadEnglish();
  // The rows the other list shows, which say how their words are treated:
  // the file's before the presets'.
  struct Row {
    std::string word;
    int how, from;
  };
  const auto how = [](EnglishWordEdit edit) {
    return edit == EnglishWordEdit::kKeep ? 1
           : edit == EnglishWordEdit::kOffer ? 2
                                             : 0;
  };
  std::map<std::string, Row, std::less<>> rows;
  for (const EnglishWordRow& row : mozc::floatype::PresetEnglishWordRows()) {
    rows[absl::AsciiStrToLower(row.word)] = {row.word, how(row.edit), 0};
  }
  for (const EnglishWordRow& row :
       mozc::floatype::EnglishWordRows(English().text)) {
    const std::string word = absl::AsciiStrToLower(row.word);
    rows[word] = {row.word, how(row.edit), rows.contains(word) ? 1 : 2};
  }
  const std::string part = absl::AsciiStrToLower(
      absl::StripAsciiWhitespace(filter == nullptr ? "" : filter));
  // The word itself, then those that begin with the letters, then the rest:
  // ranked before the cut, so that `limit` does not drop the word looked for.
  int total = 0;
  std::vector<absl::string_view> found[3];
  for (const absl::string_view word :
       absl::StrSplit(mozc::floatype::GeneralEnglishWordsText(), '\n',
                      absl::SkipEmpty())) {
    if (!absl::StrContains(word, part)) {
      continue;
    }
    ++total;
    std::vector<absl::string_view>& group =
        found[word == part ? 0 : absl::StartsWith(word, part) ? 1 : 2];
    if (static_cast<int>(group.size()) < limit) {
      group.push_back(word);
    }
  }
  int listed = 0;
  std::string out;
  for (const std::vector<absl::string_view>& group : found) {
    for (const absl::string_view word : group) {
      if (++listed > limit) {
        break;
      }
      if (const auto row = rows.find(word); row != rows.end()) {
        absl::StrAppend(&out, row->second.word, "\t", row->second.how, "\t",
                        row->second.from, "\n");
      } else {
        absl::StrAppend(&out, word, "\t3\t3\n");
      }
    }
  }
  return Copy(absl::StrCat(total, "\n", out));
}

char* FloatypeSettingsEditEnglishWords(const char* words, int how) {
  if (how < 0 || how > 3) {
    return Copy("扱いの指定が違います。");
  }
  const std::vector<std::string> list =
      absl::StrSplit(words, '\n', absl::SkipEmpty());
  for (const std::string& word : list) {
    // The file's own rule, so that the window never writes a line left out.
    if (mozc::floatype::ParseUserEnglishWords(word).words !=
        absl::StrCat(word, "\n")) {
      return Copy(absl::StrFormat(
          "「%s」は使えません。英字だけの 3〜32 文字の語が使えます。", word));
    }
    // A line that offers nothing would only puzzle.
    if (how == 3 && word == absl::AsciiStrToLower(word)) {
      return Copy(absl::StrFormat(
          "「%s」は小文字だけなので、候補に出す表記がありません。"
          "出したい表記（大文字を含む）で書いてください。",
          word));
    }
  }
  EnglishFile& file = English();
  if (file.path.empty()) {
    ReadEnglish();
  }
  if (!(mozc::floatype::StampOf(file.path) == file.stamp)) {
    ReadEnglish();
    return Copy(
        "開いたあとに english_words.txt が書き換えられたので、変えずに読み直し"
        "ました。もう一度操作してください。");
  }
  if (file.unreadable) {
    return Copy("english_words.txt を読めないので、変えませんでした。");
  }
  std::string text =
      file.stamp.size < 0 ? std::string(kEnglishHeader) : file.text;
  for (const std::string& word : list) {
    text = mozc::floatype::EditUserEnglishWords(
        text, word, static_cast<mozc::floatype::EnglishWordEdit>(how));
  }
  if (const absl::Status status =
          mozc::floatype::WriteAtomically(file.path, text);
      !status.ok()) {
    return Copy(absl::StrFormat("保存できませんでした（%s）", status.message()));
  }
  ReadEnglish();
  return nullptr;
}

char* FloatypeSettingsCharacterForms(const char* lines) {
  using ::mozc::config::Config;
  const absl::StatusOr<Config> read =
      mozc::floatype::ApplyConfigLines(Config(), lines);
  // As the Qt table: an empty list shows the default one.
  const Config& config = read.ok() && read->character_form_rules_size() > 0
                             ? *read
                             : mozc::config::ConfigHandler::DefaultConfig();
  std::string out;
  for (const Config::CharacterFormRule& rule : config.character_form_rules()) {
    absl::StrAppend(
        &out, rule.group(), "\t",
        Config::CharacterForm_Name(rule.preedit_character_form()), "\t",
        Config::CharacterForm_Name(rule.conversion_character_form()), "\n");
  }
  return Copy(out);
}

char* FloatypeSettingsWithCharacterForms(const char* rows) {
  using ::mozc::config::Config;
  Config config;
  for (const absl::string_view row :
       absl::StrSplit(rows, '\n', absl::SkipEmpty())) {
    const std::vector<std::string> parts = absl::StrSplit(row, '\t');
    Config::CharacterForm preedit, conversion;
    if (parts.size() != 3 || parts[0].empty() ||
        !Config::CharacterForm_Parse(parts[1], &preedit) ||
        !Config::CharacterForm_Parse(parts[2], &conversion)) {
      return nullptr;
    }
    Config::CharacterFormRule* rule = config.add_character_form_rules();
    rule->set_group(parts[0]);
    rule->set_preedit_character_form(preedit);
    rule->set_conversion_character_form(conversion);
  }
  if (config.character_form_rules_size() == 0) {
    return nullptr;
  }
  // The rules' line as the screen's other lines are written.
  constexpr absl::string_view kKey = "character_form_rules = ";
  for (const absl::string_view line : absl::StrSplit(
           mozc::floatype::ConfigLines(config), '\n', absl::SkipEmpty())) {
    if (absl::StartsWith(line, kKey)) {
      return Copy(line.substr(kKey.size()));
    }
  }
  return nullptr;
}

char* FloatypeSettingsUserFilesDirectory(void) {
  if (English().path.empty()) {
    ReadEnglish();
  }
  return Copy(mozc::FileUtil::Dirname(English().path));
}

char* FloatypeSettingsZenzMemory(void) {
  std::string out;
  for (int kind = 0; kind < std::ssize(kMemories); ++kind) {
    const auto entries = kMemories[kind]().Entries();
    for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry) {
      absl::StrAppend(&out, kind, "\t", entry->first, "\t", entry->second,
                      "\n");
    }
  }
  return Copy(out);
}

void FloatypeSettingsZenzForget(int kind, const char* reading,
                                const char* text) {
  if (kind >= 0 && kind < std::ssize(kMemories)) {
    kMemories[kind]().Remove(reading, text);
  }
}

void FloatypeSettingsZenzForgetAll(void) {
  for (ZenzMemory& (*memory)() : kMemories) {
    // The user's own choices stay, as the user dictionary does.
    if (memory != &ZenzMemory::Pinned && memory != &ZenzMemory::Hidden) {
      memory().Clear();
    }
  }
}

namespace {

std::string ExternalDir() {
  return mozc::floatype::UserFilePath(mozc::floatype::kExternalDictionaryDir);
}

// The path of `name` in the folder, or "" for what is no file listed there.
std::string ExternalPath(absl::string_view name) {
  for (const mozc::floatype::ExternalDictionaryFile& file :
       mozc::floatype::ExternalDictionaryFiles(ExternalDir())) {
    if (file.name == name) {
      return mozc::FileUtil::JoinPath(ExternalDir(), name);
    }
  }
  return "";
}

}  // namespace

char* FloatypeSettingsExternalDictionaries(void) {
  std::string out;
  for (const mozc::floatype::ExternalDictionaryFile& file :
       mozc::floatype::ExternalDictionaryFiles(ExternalDir())) {
    absl::StrAppend(&out, file.name, "\t", file.on ? 1 : 0, "\t", file.target,
                    "\t", file.entries, "\t", file.left_out, "\t",
                    file.trouble, "\n");
  }
  return Copy(out);
}

char* FloatypeSettingsAddExternalDictionary(const char* path) {
  namespace fs = std::filesystem;
  std::error_code error;
  const fs::path file = fs::absolute(fs::path(path), error).lexically_normal();
  const std::string name = file.filename().string();
  if (error || !fs::is_regular_file(file, error)) {
    return Copy(absl::StrCat(name, " を読めません。"));
  }
  if (name.starts_with('.') || !name.ends_with(".tsv")) {
    return Copy(absl::StrCat(
        name, " は足せません。名前が .tsv で終わるファイルを選んでください。"));
  }
  const fs::path dir = ExternalDir();
  fs::create_directories(dir, error);
  // The folder's own files are there already, and a link of the name, on or
  // off, is another dictionary's.
  const fs::path link = dir / name;
  for (const fs::path& taken :
       {link, fs::path(absl::StrCat(link.string(),
                                    mozc::floatype::kExternalDictionaryOff))}) {
    std::error_code ignored;
    if (fs::exists(fs::symlink_status(taken, ignored))) {
      return Copy(absl::StrCat(name, " という名前の辞書が、もうあります。"));
    }
  }
  fs::create_symlink(file, link, error);
  return error ? Copy(absl::StrCat(name, " を足せませんでした：",
                                   error.message()))
               : nullptr;
}

char* FloatypeSettingsSetExternalDictionaryOn(const char* name, int on) {
  namespace fs = std::filesystem;
  const std::string path = ExternalPath(name);
  const absl::string_view off = mozc::floatype::kExternalDictionaryOff;
  if (path.empty()) {
    return Copy(absl::StrCat(name, " が見つかりません。"));
  }
  if (absl::EndsWith(path, off) != (on != 0)) {
    return nullptr;  // As asked already.
  }
  const std::string to = on != 0 ? std::string(absl::StripSuffix(path, off))
                                 : absl::StrCat(path, off);
  std::error_code error;
  if (fs::exists(fs::symlink_status(to, error))) {
    return Copy(absl::StrCat(fs::path(to).filename().string(),
                             " という名前の辞書が、もうあります。"));
  }
  fs::rename(path, to, error);
  return error ? Copy(absl::StrCat(name, " を変えられませんでした：",
                                   error.message()))
               : nullptr;
}

char* FloatypeSettingsRemoveExternalDictionary(const char* name) {
  namespace fs = std::filesystem;
  const std::string path = ExternalPath(name);
  std::error_code error;
  if (path.empty()) {
    return Copy(absl::StrCat(name, " が見つかりません。"));
  }
  if (!fs::is_symlink(path, error)) {
    return Copy(absl::StrCat(
        name, " はフォルダにあるファイルなので、ここからは消しません。"
              "Finder で消すか、オフにしてください。"));
  }
  fs::remove(path, error);
  return error ? Copy(absl::StrCat(name, " を外せませんでした：",
                                   error.message()))
               : nullptr;
}

char* FloatypeSettingsExternalDictionaryDirectory(void) {
  std::error_code ignored;
  std::filesystem::create_directories(ExternalDir(), ignored);
  return Copy(ExternalDir());
}

char* FloatypeSettingsProfileDirectory(void) {
  return Copy(mozc::SystemUtil::GetUserProfileDirectory());
}

}  // extern "C"
