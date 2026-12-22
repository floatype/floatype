// replay_main: replays Space conversions through Mozc's session handler with
// the real engine and the real scorer, calling back the way the macOS client
// does, and reports what the user would see and when.
//
// Input (stdin): "<left context>\t<hiragana reading>" per line.
// With --live, see the flag for the output.
// Output (stdout), one line each:
//   <mozc>\t<final>\t<space ms>\t<final ms>\t<polls>
// <mozc> is shown right after Space and <final> once the session stops asking
// to be called back. <space ms> is the Space key's own latency, <final ms> the
// time from pressing Space to <final>. With --not_this N, each of N presses of
// the zenz key that follow adds <shown>\t<ms>.
//
// Run from src/ after building the scorer (floatype/scorer/CMakeLists.txt).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/strings/ascii.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "base/file/temp_dir.h"
#include "base/init_mozc.h"
#include "base/strings/japanese.h"
#include "base/strings/unicode.h"
#include "base/system_util.h"
#include "base/util.h"
#include "config/config_handler.h"
#include "engine/engine.h"
#include "engine/engine_converter_interface.h"
#include "engine/eval_engine_factory.h"
#include "floatype/config/settings_file.h"
#include "floatype/zenz/scorer_client.h"
#include "floatype/zenz/zenz_corrector.h"
#include "protocol/commands.pb.h"
#include "session/session_handler.h"

ABSL_FLAG(std::string, data_file, "bazel-bin/data_manager/oss/mozc.data",
          "Mozc's data file");
ABSL_FLAG(std::string, data_type, "oss", "type of the data file");
ABSL_FLAG(std::string, scorer, "floatype/scorer/build/floatype_scorer",
          "the scorer process");
ABSL_FLAG(std::string, model,
          "floatype/scorer/build/zenz-v3.2-small-Q5_K_M.gguf",
          "the zenz model");
ABSL_FLAG(std::string, repacked,
          "floatype/scorer/build/zenz-v3.2-small-Q5_K_M.repacked",
          "the model's repacked weights, which the scorer maps as the app's "
          "does (empty: it repacks them in memory)");
ABSL_FLAG(bool, zenz, true, "correct conversions with zenz");
ABSL_FLAG(int, not_this, 0,
          "press the zenz key (Ctrl+z) this many times after each Space "
          "conversion settles");
ABSL_FLAG(bool, live, false,
          "type each reading key by key with live conversion on, pausing "
          "after 、 and 。 and at the end, and commit it with Enter; prints "
          "<committed>\t<reading committed>\t<polls>\t<changes>\t<words>, "
          "or SKIP for a reading with characters that have no key here. "
          "<changes> counts how often the text on screen changed while the "
          "user paused, <words> the pauses at which it showed three letters "
          "or more in a row");
ABSL_FLAG(int, pause_every, 0,
          "live mode: also pause after every this many kana (0: only at 、, 。 "
          "and the end)");
ABSL_FLAG(bool, pause_every_key, false,
          "live mode: pause after every key, inside syllables too");
ABSL_FLAG(int, wait_for_zenz, 0,
          "live mode: live_conversion_waits_for_zenz_millisec");
ABSL_FLAG(bool, suggest, false,
          "type each reading key by key and print the suggestions shown "
          "after the last key, separated by |; with --live, after the pause "
          "that follows it");
ABSL_FLAG(bool, mixed_english, false, "live mode: turn mixed English input on");
ABSL_FLAG(bool, mixed_english_space_commits, false,
          "the setting mixed_english_space_commits: Space after an English "
          "word commits it and types a space");
ABSL_FLAG(bool, mixed_english_enter_commits, true,
          "the setting mixed_english_enter_commits: Enter before the pause "
          "commits an English word in letters");
ABSL_FLAG(bool, mixed_english_leading_symbols, true,
          "the setting mixed_english_leading_symbols: symbols before the "
          "first word of a composition with no kana stay as typed");
ABSL_FLAG(bool, keys, false,
          "live mode: each reading is the keys to type, so a space is the "
          "Space key, a carriage return the Enter key, a shift-out character "
          "(0x0E) the Down key, a backspace character (0x08) the Backspace "
          "key, 0x10 and 0x11 the Right and Left keys, 0x12 Shift+Right (a "
          "longer segment), 0x13 Tab (the predictions), 0x1a Ctrl+z (the "
          "zenz key), a vertical tab a pause after the key before it, and an "
          "upper-case letter is typed as it is; the text committed is "
          "everything the keys commit, not only the last Enter");
ABSL_FLAG(std::string, commit, "",
          "replay (not live): commit with Enter instead of reverting, so that "
          "what is learned carries on to the lines after it: \"all\" commits "
          "every conversion, \"right\" only one that equals an expected text "
          "(a third field of the line, alternatives separated by U+001F), as "
          "a user who mends the others by hand would teach nothing wrong");
ABSL_FLAG(bool, zenz_teaches_mozc, false,
          "the setting zenz_teaches_mozc: committing a correction of zenz's "
          "teaches Mozc's conversion ranking its words, and zenz may change "
          "what the user's history ranked first");
ABSL_FLAG(bool, learn_chosen_words_everywhere, false,
          "the setting learn_chosen_words_everywhere: a candidate chosen over "
          "the first one is learned for every phrase");
ABSL_FLAG(bool, chosen_words_next_to_same_words, false,
          "the setting chosen_words_next_to_same_words: a candidate chosen "
          "over the first one comes first only next to the same words");
ABSL_FLAG(int, zenz_remembered_min_chars, 1,
          "the setting zenz_remembered_min_chars: a correction committed "
          "before shows at once only for a reading of this many characters "
          "or more");
ABSL_FLAG(bool, show_pauses, false,
          "live mode: print to stderr what the screen shows at each pause "
          "that has three letters or more in a row");
ABSL_FLAG(std::string, profile_dir, "",
          "a user profile to start from, as a copy of one that converts "
          "wrongly; it is copied, so it stays as it was; empty starts from "
          "none");
ABSL_FLAG(std::string, user_files_dir, "",
          "a directory with the user's files (user_dictionary.tsv, "
          "english_words.txt) to use, as next to config.toml; empty uses none");
ABSL_FLAG(bool, trace_keys, false,
          "live mode with --keys: print to stderr, after each key and after a "
          "pause's callbacks, what the screen shows, what was committed, and "
          "the candidates listed (the focused one in brackets)");
ABSL_FLAG(bool, enter_after_commit, false,
          "replay (not live), with --commit: Enter once more after the "
          "commit, as a user who ends the line after each sentence");
ABSL_FLAG(bool, zenz_context_from_commits, true,
          "the setting zenz_context_from_commits: where the app does not tell "
          "what precedes the caret (--unknown_context), what was committed "
          "last stands in for it");
ABSL_FLAG(bool, zenz_after_live_conversion, true,
          "the setting zenz_after_live_conversion: zenz corrects a live "
          "conversion without its key");
ABSL_FLAG(bool, zenz_on_convert, true,
          "the setting zenz_on_convert: zenz corrects a conversion (Space) "
          "without its key");
ABSL_FLAG(bool, zenz_keeps_user_dictionary_words, true,
          "the setting zenz_keeps_user_dictionary_words: zenz keeps a word "
          "of the user dictionary that Mozc shows");
ABSL_FLAG(int, zenz_context_chars, -1,
          "for measuring: zenz sees no more than this many characters, the "
          "last ones, of the text before the composition; 0 is none, -1 the "
          "app (all of it, of which the scorer reads the last 40)");
ABSL_FLAG(bool, no_learning, false,
          "for measuring what the text before a composition does, with "
          "--commit: nothing committed is learned (the history is read-only "
          "and zenz remembers no correction), so that only the text carries "
          "on from line to line");
ABSL_FLAG(int, zenz_learning_rules, -1,
          "for measuring: which rules about a segment the user's history "
          "ranked are on, as a sum: 1, zenz may not go back to the candidate "
          "the learning displaced; 2, the segment is not merged into a run "
          "cut again; 4, no cutting as zenz cuts where there is one. -1 is "
          "the app: all of them (7), or none (0) where zenz teaches Mozc");
ABSL_FLAG(bool, unknown_context, false,
          "live mode: tell the session nothing of the text before the caret, "
          "as an app that does not report it (a terminal, a long document)");
ABSL_FLAG(bool, cost, false,
          "print each line's conversion cost (EngineConverter's "
          "ConversionCost()) and nothing else");
ABSL_FLAG(bool, suggest_added_words, false,
          "suggest the words of the added dictionaries too");
ABSL_FLAG(bool, display_ambiguous, false,
          "live mode: show ambiguous romaji as kana");

namespace mozc {
namespace {

std::string Preedit(const commands::Output& output) {
  std::string text;
  for (const commands::Preedit::Segment& segment : output.preedit().segment()) {
    text += segment.value();
  }
  return text;
}

double MillisecondsSince(absl::Time start) {
  return absl::ToDoubleMilliseconds(absl::Now() - start);
}

class Replayer {
 public:
  explicit Replayer(std::unique_ptr<Engine> engine)
      : handler_(std::move(engine)) {
    commands::Input input;
    input.set_type(commands::Input::CREATE_SESSION);
    id_ = Eval(std::move(input)).id();
    CHECK_NE(id_, 0);
  }

  // Converts `reading` with Space after `left_context` and calls back until the
  // session stops asking, then reverts the conversion so nothing is learned.
  std::string Replay(absl::string_view left_context, absl::string_view reading,
                     absl::string_view expected = "") {
    // The first key carries the context, which the session keeps as the
    // client's; then the composition becomes exactly the reading.
    commands::Input first;
    first.set_type(commands::Input::SEND_KEY);
    first.mutable_key()->set_key_code('a');
    // A context with the field set, even to nothing, tells the session what
    // precedes the caret, and what was committed before is dropped where it
    // does not end so.
    if (!absl::GetFlag(FLAGS_unknown_context)) {
      first.mutable_context()->set_preceding_text(left_context);
    }
    Eval(std::move(first));
    commands::Input compose;
    compose.set_type(commands::Input::SEND_COMMAND);
    compose.mutable_command()->set_type(
        commands::SessionCommand::UPDATE_COMPOSITION);
    commands::SessionCommand::CompositionEvent* event =
        compose.mutable_command()->add_composition_events();
    event->set_composition_string(reading);
    event->set_probability(1.0);
    Eval(std::move(compose));

    commands::Input space;
    space.set_type(commands::Input::SEND_KEY);
    space.mutable_key()->set_special_key(commands::KeyEvent::SPACE);
    const absl::Time start = absl::Now();
    commands::Output output = Eval(std::move(space));
    const double space_ms = MillisecondsSince(start);
    const std::string mozc = Preedit(output);
    int polls = 0;
    const auto call_back = [&] {
      while (output.has_callback()) {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(output.callback().delay_millisec()));
        commands::Input poll;
        poll.set_type(commands::Input::SEND_COMMAND);
        *poll.mutable_command() = output.callback().session_command();
        output = Eval(std::move(poll));
        ++polls;
      }
    };
    call_back();
    const double final_ms = MillisecondsSince(start);
    const std::string final = Preedit(output);
    const int final_polls = polls;
    std::string not_this;
    for (int i = 0; i < absl::GetFlag(FLAGS_not_this); ++i) {
      commands::Input key;
      key.set_type(commands::Input::SEND_KEY);
      key.mutable_key()->set_key_code('z');
      key.mutable_key()->add_modifier_keys(commands::KeyEvent::CTRL);
      const absl::Time pressed = absl::Now();
      output = Eval(std::move(key));
      CHECK(output.consumed()) << "Ctrl+z is not the zenz key";
      call_back();
      absl::StrAppend(&not_this, "\t", Preedit(output), "\t",
                      MillisecondsSince(pressed));
    }

    const std::string commit = absl::GetFlag(FLAGS_commit);
    const std::vector<absl::string_view> right =
        absl::StrSplit(expected, '\x1f', absl::SkipEmpty());
    if (commit == "all" ||
        (commit == "right" &&
         std::find(right.begin(), right.end(), final) != right.end())) {
      commands::Input enter;
      enter.set_type(commands::Input::SEND_KEY);
      enter.mutable_key()->set_special_key(commands::KeyEvent::ENTER);
      Eval(enter);
      if (absl::GetFlag(FLAGS_enter_after_commit)) {
        Eval(enter);
      }
    } else {
      commands::Input revert;
      revert.set_type(commands::Input::SEND_COMMAND);
      revert.mutable_command()->set_type(commands::SessionCommand::REVERT);
      Eval(std::move(revert));
    }

    return mozc + '\t' + final + '\t' + std::to_string(space_ms) + '\t' +
           std::to_string(final_ms) + '\t' + std::to_string(final_polls) +
           not_this;
  }

  // What the client sends when the field loses the focus: nothing committed
  // before stands in for the text before the caret any more.
  void ResetContext() {
    commands::Input reset;
    reset.set_type(commands::Input::SEND_COMMAND);
    reset.mutable_command()->set_type(commands::SessionCommand::RESET_CONTEXT);
    Eval(std::move(reset));
  }

  // Types `reading` key by key as romaji and lists what the suggestion window
  // shows after the last key; Escape then drops the composition unlearned.
  std::string Suggest(absl::string_view reading) {
    const std::optional<std::vector<std::pair<char, bool>>> keys =
        Keys(reading);
    if (!keys.has_value()) {
      return "SKIP";
    }
    commands::Output output;
    for (const auto& [key_code, pause] : *keys) {
      commands::Input input;
      input.set_type(commands::Input::SEND_KEY);
      input.mutable_key()->set_key_code(key_code);
      output = Eval(std::move(input));
    }
    if (absl::GetFlag(FLAGS_live)) {
      int changes = 0;
      RunCallbacks(output, changes);
    }
    std::vector<std::string> values;
    for (const commands::CandidateWindow::Candidate& candidate :
         output.candidate_window().candidate()) {
      values.push_back(candidate.value());
    }
    for (int i = 0; i < 2; ++i) {
      commands::Input escape;
      escape.set_type(commands::Input::SEND_KEY);
      escape.mutable_key()->set_special_key(commands::KeyEvent::ESCAPE);
      Eval(std::move(escape));
    }
    return absl::StrJoin(values, "|");
  }

  // With --trace_keys, prints what `output` shows after the key `key_code`.
  static void Trace(char key_code, absl::string_view when,
                    const commands::Output& output) {
    if (!absl::GetFlag(FLAGS_trace_keys)) {
      return;
    }
    const std::string key = key_code == ' '      ? "Space"
                            : key_code == '\r'   ? "Enter"
                            : key_code == '\x0e' ? "Down"
                            : key_code == '\b'   ? "Backspace"
                            : key_code == '\x10' ? "Right"
                            : key_code == '\x11' ? "Left"
                            : key_code == '\x12' ? "Shift+Right"
                            : key_code == '\x13' ? "Tab"
                            : key_code == '\x1a' ? "Ctrl+z"
                                                 : std::string(1, key_code);
    std::string candidates;
    const commands::CandidateWindow& window = output.candidate_window();
    for (const commands::CandidateWindow::Candidate& c : window.candidate()) {
      const bool focused =
          window.has_focused_index() && c.index() == window.focused_index();
      absl::StrAppend(&candidates, focused ? "[" : "", c.value(),
                      focused ? "]" : "", " ");
    }
    std::cerr << "TRACE\t" << key << when << "\t" << Preedit(output) << "\t"
              << (output.has_result() ? output.result().value() : "") << "\t"
              << candidates << std::endl;
  }

  // Adds what `output` commits to `text`.
  static void AppendCommitted(const commands::Output& output,
                              std::string* text) {
    text->append(output.result().value());
  }

  // Types `reading` key by key as romaji after `left_context`, lets the timer
  // callbacks run where the user pauses, and commits with Enter.
  std::string ReplayLive(absl::string_view left_context,
                         absl::string_view reading) {
    const std::optional<std::vector<std::pair<char, bool>>> keys =
        Keys(reading);
    if (!keys.has_value()) {
      return "SKIP";
    }
    int polls = 0;
    int changes = 0;
    // The pauses at which the screen showed a word in letters.
    int words = 0;
    // What the keys before Enter commit (with --keys, Space may commit).
    std::string before;
    for (const auto& [key_code, pause] : *keys) {
      commands::Input input;
      input.set_type(commands::Input::SEND_KEY);
      if (key_code == ' ') {
        input.mutable_key()->set_special_key(commands::KeyEvent::SPACE);
      } else if (key_code == '\r') {
        input.mutable_key()->set_special_key(commands::KeyEvent::ENTER);
      } else if (key_code == '\x0e') {
        input.mutable_key()->set_special_key(commands::KeyEvent::DOWN);
      } else if (key_code == '\b') {
        input.mutable_key()->set_special_key(commands::KeyEvent::BACKSPACE);
      } else if (key_code == '\x10') {
        input.mutable_key()->set_special_key(commands::KeyEvent::RIGHT);
      } else if (key_code == '\x11') {
        input.mutable_key()->set_special_key(commands::KeyEvent::LEFT);
      } else if (key_code == '\x12') {
        input.mutable_key()->set_special_key(commands::KeyEvent::RIGHT);
        input.mutable_key()->add_modifier_keys(commands::KeyEvent::SHIFT);
      } else if (key_code == '\x13') {
        input.mutable_key()->set_special_key(commands::KeyEvent::TAB);
      } else if (key_code == '\x1a') {
        input.mutable_key()->set_key_code('z');
        input.mutable_key()->add_modifier_keys(commands::KeyEvent::CTRL);
      } else {
        input.mutable_key()->set_key_code(key_code);
      }
      // What was committed on the way comes before the caret too.
      if (!absl::GetFlag(FLAGS_unknown_context)) {
        input.mutable_context()->set_preceding_text(
            absl::StrCat(left_context, before));
      }
      commands::Output output = Eval(std::move(input));
      AppendCommitted(output, &before);
      Trace(key_code, "", output);
      if (pause && output.has_callback()) {
        polls += RunCallbacks(output, changes);
        // A callback may commit too (a direct commit that waited for zenz).
        AppendCommitted(output, &before);
        Trace(key_code, " (pause)", output);
        // Three in a row: one or two may be a syllable still being typed.
        int run = 0, longest = 0;
        for (const char c : Preedit(output)) {
          run = absl::ascii_isalpha(static_cast<unsigned char>(c)) ? run + 1 : 0;
          longest = std::max(longest, run);
        }
        words += longest >= 3;
        if (longest >= 3 && absl::GetFlag(FLAGS_show_pauses)) {
          std::cerr << reading << "\t" << Preedit(output) << std::endl;
        }
      }
    }
    commands::Input enter;
    enter.set_type(commands::Input::SEND_KEY);
    enter.mutable_key()->set_special_key(commands::KeyEvent::ENTER);
    const commands::Output committed = Eval(std::move(enter));
    // Takes back what the commit taught, so items stay independent.
    commands::Input undo;
    undo.set_type(commands::Input::SEND_KEY);
    undo.mutable_key()->set_special_key(commands::KeyEvent::BACKSPACE);
    Eval(std::move(undo));
    // Nor does the commit stand in for the next item's context.
    commands::Input reset;
    reset.set_type(commands::Input::SEND_COMMAND);
    reset.mutable_command()->set_type(commands::SessionCommand::RESET_CONTEXT);
    Eval(std::move(reset));
    // Nor does what the item taught on the way reach the next: the width a
    // symbol was last committed in, and with --keys the words that Space
    // committed before Enter.
    commands::Input clear;
    clear.set_type(commands::Input::CLEAR_USER_HISTORY);
    Eval(std::move(clear));
    if (absl::GetFlag(FLAGS_keys)) {
      commands::Input clear_prediction;
      clear_prediction.set_type(commands::Input::CLEAR_USER_PREDICTION);
      Eval(std::move(clear_prediction));
    }
    AppendCommitted(committed, &before);
    return before + '\t' + committed.result().key() + '\t' +
           std::to_string(polls) + '\t' + std::to_string(changes) + '\t' +
           std::to_string(words);
  }

  void SetConfig(int wait_for_zenz, bool zenz_teaches_mozc = false) {
    commands::Input input;
    input.set_type(commands::Input::SET_CONFIG);
    *input.mutable_config() = config::ConfigHandler::DefaultConfig();
    input.mutable_config()->set_live_conversion_waits_for_zenz_millisec(
        wait_for_zenz);
    input.mutable_config()->set_mixed_english(
        absl::GetFlag(FLAGS_mixed_english));
    input.mutable_config()->set_mixed_english_space_commits(
        absl::GetFlag(FLAGS_mixed_english_space_commits));
    input.mutable_config()->set_mixed_english_enter_commits(
        absl::GetFlag(FLAGS_mixed_english_enter_commits));
    input.mutable_config()->set_mixed_english_leading_symbols(
        absl::GetFlag(FLAGS_mixed_english_leading_symbols));
    input.mutable_config()->set_display_ambiguous_romaji(
        absl::GetFlag(FLAGS_display_ambiguous));
    input.mutable_config()->set_suggest_added_words(
        absl::GetFlag(FLAGS_suggest_added_words));
    input.mutable_config()->set_zenz_teaches_mozc(zenz_teaches_mozc);
    input.mutable_config()->set_zenz_remembered_min_chars(
        absl::GetFlag(FLAGS_zenz_remembered_min_chars));
    input.mutable_config()->set_zenz_context_from_commits(
        absl::GetFlag(FLAGS_zenz_context_from_commits));
    input.mutable_config()->set_zenz_after_live_conversion(
        absl::GetFlag(FLAGS_zenz_after_live_conversion));
    input.mutable_config()->set_zenz_on_convert(
        absl::GetFlag(FLAGS_zenz_on_convert));
    input.mutable_config()->set_zenz_keeps_user_dictionary_words(
        absl::GetFlag(FLAGS_zenz_keeps_user_dictionary_words));
    input.mutable_config()->set_learn_chosen_words_everywhere(
        absl::GetFlag(FLAGS_learn_chosen_words_everywhere));
    input.mutable_config()->set_chosen_words_next_to_same_words(
        absl::GetFlag(FLAGS_chosen_words_next_to_same_words));
    if (absl::GetFlag(FLAGS_no_learning)) {
      input.mutable_config()->set_history_learning_level(
          config::Config::READ_ONLY);
      input.mutable_config()->set_zenz_learning(false);
    }
    Eval(std::move(input));
  }

 private:
  // The romaji keys for `reading`, each marked when the user pauses after it.
  static std::optional<std::vector<std::pair<char, bool>>> Keys(
      absl::string_view reading) {
    std::vector<std::pair<char, bool>> keys;
    std::string kana;
    int typed = 0;
    auto flush = [&]() -> bool {
      // ん before a vowel or y needs nn; HiraganaToRomanji writes n.
      const int pause_every = absl::GetFlag(FLAGS_pause_every);
      for (const char32_t c : Utf8AsChars32(kana)) {
        std::string romaji =
            japanese::HiraganaToRomanji(Util::CodepointToUtf8(c));
        if (c == U'ん') romaji = "nn";
        for (const char key : romaji) {
          if (!absl::ascii_islower(static_cast<unsigned char>(key))) {
            return false;
          }
          keys.emplace_back(key, false);
        }
        // Small kana join the kana before them, so the count skips them.
        if (pause_every > 0 && !romaji.starts_with('x') &&
            ++typed % pause_every == 0) {
          keys.back().second = true;
        }
      }
      kana.clear();
      return true;
    };
    for (const char32_t c : Utf8AsChars32(reading)) {
      // With --keys, a vertical tab is a pause after the key before it.
      if (absl::GetFlag(FLAGS_keys) && c == U'\v') {
        if (!flush()) return std::nullopt;
        if (!keys.empty()) keys.back().second = true;
        continue;
      }
      // Lower-case letters, digits and ASCII symbols are typed as they are:
      // an English word, 2026, before/after.
      if (c < 0x7F &&
          (absl::GetFlag(FLAGS_keys)
               ? c >= U' ' || c == U'\r' || c == U'\x0e' || c == U'\b' ||
                     (c >= U'\x10' && c <= U'\x13') || c == U'\x1a'
               : c > U' ' && !(c >= U'A' && c <= U'Z'))) {
        if (!flush()) return std::nullopt;
        keys.emplace_back(static_cast<char>(c), false);
        continue;
      }
      // 、 and 。 end a phrase, where the user pauses; ー is its own key.
      const char key = c == U'、'   ? ','
                       : c == U'。' ? '.'
                       : c == U'ー' ? '-'
                                    : 0;
      if (key == 0) {
        Util::CodepointToUtf8Append(c, &kana);
        continue;
      }
      if (!flush()) return std::nullopt;
      keys.emplace_back(key, key != '-');
    }
    if (!flush() || keys.empty()) return std::nullopt;
    keys.back().second = true;
    if (absl::GetFlag(FLAGS_pause_every_key)) {
      for (auto& key : keys) key.second = true;
    }
    return keys;
  }

  // Calls back the way the client's timer does until the session stops
  // asking, leaving the last output in `output`. Only polls wait: they wait
  // for the scorer.
  int RunCallbacks(commands::Output& output, int& changes) {
    int polls = 0;
    std::string shown = Preedit(output);
    while (output.has_callback()) {
      if (output.callback().session_command().type() ==
          commands::SessionCommand::POLL_ZENZ) {
        std::this_thread::sleep_for(
            std::chrono::milliseconds(output.callback().delay_millisec()));
        ++polls;
      }
      commands::Input input;
      input.set_type(commands::Input::SEND_COMMAND);
      *input.mutable_command() = output.callback().session_command();
      output = Eval(std::move(input));
      if (std::string now = Preedit(output); now != shown) {
        ++changes;
        shown = std::move(now);
      }
    }
    return polls;
  }

  commands::Output Eval(commands::Input input) {
    commands::Command command;
    *command.mutable_input() = std::move(input);
    command.mutable_input()->set_id(id_);
    CHECK(handler_.EvalCommand(&command));
    return command.output();
  }

  SessionHandler handler_;
  uint64_t id_ = 0;
};

}  // namespace
}  // namespace mozc

int main(int argc, char** argv) {
  mozc::InitMozc(argv[0], &argc, &argv);
  // Keep the user's own profile out of it.
  absl::StatusOr<mozc::TempDirectory> profile =
      mozc::TempDirectory::Default().CreateTempDirectory();
  CHECK_OK(profile);
  if (const std::string from = absl::GetFlag(FLAGS_profile_dir);
      !from.empty()) {
    std::filesystem::copy(
        from, profile->path(),
        std::filesystem::copy_options::recursive |
            std::filesystem::copy_options::overwrite_existing);
  }
  mozc::SystemUtil::SetUserProfileDirectory(profile->path());
  if (!absl::GetFlag(FLAGS_user_files_dir).empty()) {
    mozc::floatype::SetUserFilesDir(absl::GetFlag(FLAGS_user_files_dir),
                                    /*report_errors=*/false);
  }

  std::unique_ptr<mozc::floatype::ScorerClient> client;
  if (absl::GetFlag(FLAGS_zenz)) {
    std::vector<std::string> command = {absl::GetFlag(FLAGS_scorer), "--model",
                                        absl::GetFlag(FLAGS_model)};
    if (const std::string repacked = absl::GetFlag(FLAGS_repacked);
        !repacked.empty()) {
      command.insert(command.end(), {"--repacked", repacked});
    }
    client = std::make_unique<mozc::floatype::ScorerClient>(std::move(command));
  }
  // Sessions take the scorer when they are created, so set it first.
  mozc::floatype::ZenzCorrector::SetDefaultClientForTesting(client.get());
  // A locked screen turns secure input on; the measurement asks zenz anyway.
  mozc::floatype::ZenzCorrector::IgnoreSecureInputForTesting(true);

  absl::StatusOr<std::unique_ptr<mozc::Engine>> engine = mozc::CreateEvalEngine(
      absl::GetFlag(FLAGS_data_file), absl::GetFlag(FLAGS_data_type));
  CHECK_OK(engine);
  if (absl::GetFlag(FLAGS_cost)) {
    const std::unique_ptr<mozc::engine::EngineConverterInterface> converter =
        (*engine)->CreateEngineConverter();
    std::string line;
    while (std::getline(std::cin, line)) {
      std::cout << converter->ConversionCost(line) << std::endl;
    }
    return 0;
  }
  // Live conversion and the indicator run only where turned on, as in the
  // converter process.
  const bool live = absl::GetFlag(FLAGS_live);
  mozc::floatype::EnableSessionFeatures(live);
  mozc::Replayer replayer(*std::move(engine));
  // Without a config, CharacterFormManager falls back to Mozc's own rules,
  // not Floatype's defaults (half-width digits) that the converter reads.
  replayer.SetConfig(absl::GetFlag(FLAGS_wait_for_zenz));

  // The first conversion starts the scorer and loads the model.
  replayer.Replay("", "きょうはいしゃにいく");
  // After the conversion above, which is not one of the lines measured.
  if (absl::GetFlag(FLAGS_zenz_teaches_mozc)) {
    replayer.SetConfig(absl::GetFlag(FLAGS_wait_for_zenz), true);
  }
  if (const int rules = absl::GetFlag(FLAGS_zenz_learning_rules); rules >= 0) {
    mozc::floatype::ZenzCorrector::SetLearningRulesForMeasuring(rules);
  }
  if (const int chars = absl::GetFlag(FLAGS_zenz_context_chars); chars >= 0) {
    mozc::floatype::ZenzCorrector::SetContextCharsForMeasuring(chars);
  }

  std::string line;
  while (std::getline(std::cin, line)) {
    const size_t tab = line.find('\t');
    const absl::string_view context =
        tab == std::string::npos ? "" : absl::string_view(line).substr(0, tab);
    absl::string_view reading = tab == std::string::npos
                                    ? absl::string_view(line)
                                    : absl::string_view(line).substr(tab + 1);
    // A form feed for the reading leaves the field, as between two texts
    // that have nothing to do with each other.
    if (reading == "\f") {
      replayer.ResetContext();
      std::cout << std::endl;
      continue;
    }
    // An expected text may follow the reading (--commit=right).
    absl::string_view expected;
    if (const size_t end = reading.find('\t');
        !live && end != absl::string_view::npos) {
      expected = reading.substr(end + 1);
      reading = reading.substr(0, end);
    }
    std::cout << (absl::GetFlag(FLAGS_suggest) ? replayer.Suggest(reading)
                  : live ? replayer.ReplayLive(context, reading)
                         : replayer.Replay(context, reading, expected))
              << std::endl;
  }
  mozc::floatype::ZenzCorrector::SetDefaultClientForTesting(nullptr);
  return 0;
}
