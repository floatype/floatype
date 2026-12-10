// floatype: the settings screen's actions done through the bridge (issue #9),
// for the app, and for settings_capture's previews of 外観.

import FloatypeSettingsBridge
import FloatypeSettingsUI
import Foundation

/// Text the bridge made, freed once read; nil stays nil.
public func take(_ text: UnsafeMutablePointer<CChar>?) -> String? {
  guard let text else { return nil }
  defer { FloatypeSettingsFree(text) }
  return String(cString: text)
}

/// Rows as the bridge writes them, "<input>\t<output>\t<next>\n" each.
func romanRows(_ text: String?) -> [RomanRow] {
  (text ?? "").split(separator: "\n").compactMap { line in
    let parts = line.split(separator: "\t", omittingEmptySubsequences: false)
    guard parts.count == 3 else { return nil }
    return RomanRow(input: String(parts[0]), output: String(parts[1]), next: String(parts[2]))
  }
}

func romanText(_ rows: [RomanRow]) -> String {
  rows.map { "\($0.input)\t\($0.output)\t\($0.next)\n" }.joined()
}

/// Rows as the bridge writes them, "<mode>\t<key>\t<command>\t<shown>\n".
func keymapRows(_ text: String?) -> [KeymapRow] {
  (text ?? "").split(separator: "\n").compactMap { line in
    let parts = line.split(separator: "\t", omittingEmptySubsequences: false)
    guard parts.count == 4 else { return nil }
    return KeymapRow(mode: String(parts[0]), key: String(parts[1]), command: String(parts[2]),
                     shown: parts[3] == "1")
  }
}

func keymapText(_ rows: [KeymapRow]) -> String {
  rows.map { "\($0.mode)\t\($0.key)\t\($0.command)\t\($0.shown ? 1 : 0)\n" }.joined()
}

public let bridgeActions = SettingsActions(
  version: take(FloatypeSettingsVersion()) ?? "",
  load: { take(FloatypeSettingsLoad()) },
  reset: { take(FloatypeSettingsReset()) },
  clearHistory: { take(FloatypeSettingsClearHistory()) },
  openTool: { take(FloatypeSettingsLaunchTool($0)) },
  startsAtLogin: { FloatypeSettingsStartsAtLogin() != 0 },
  setStartsAtLogin: { FloatypeSettingsSetStartsAtLogin($0 ? 1 : 0) },
  latestReleaseURL: String(cString: FloatypeSettingsLatestReleaseUrl()),
  checkRelease: { status, tag, assets in
    let lines = assets.map { "\($0.0)\t\($0.1)\n" }.joined()
    var version: UnsafeMutablePointer<CChar>?
    var package: UnsafeMutablePointer<CChar>?
    var checksum: UnsafeMutablePointer<CChar>?
    switch FloatypeSettingsCheckRelease(Int32(status), tag, lines, &version, &package, &checksum) {
    case 0:
      guard let version = take(version), let package = take(package).flatMap(URL.init),
            let checksum = take(checksum).flatMap(URL.init) else { return .failed }
      return .newer(version: version, package: package, checksum: checksum)
    case 1: return .upToDate
    case 2: return .noRelease
    default: return .failed
    }
  },
  checksumMatches: { FloatypeSettingsChecksumMatches($0, $1) != 0 },
  windowLook: { lines, suggestion, dark in
    var look = FloatypeWindowLook()
    guard FloatypeSettingsWindowLook(lines, suggestion ? 1 : 0, dark ? 1 : 0, &look) != 0 else {
      return nil
    }
    let minimum = withUnsafeBytes(of: look.column_minimum_width) {
      String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self)
    }
    return WindowLook(
      dark: look.dark != 0, background: look.background, text: look.text,
      secondaryText: look.secondary_text, focusedBackground: look.focused_background,
      focusedText: look.focused_text, focusedSecondaryText: look.focused_secondary_text,
      focusedBorder: look.focused_border, focusedBorderAlpha: look.focused_border_alpha,
      border: look.border, borderAlpha: look.border_alpha,
      sizePercent: look.size_percent, windowPadding: look.window_padding, rowHeight: look.row_height,
      rowPadding: look.row_padding, rowCornerRadius: look.row_corner_radius,
      numberWidth: look.number_width, footerTopPadding: look.footer_top_padding,
      footerBottomPadding: look.footer_bottom_padding, cornerRadius: look.corner_radius,
      opacity: look.opacity, shadowRadius: look.shadow_radius,
      shadowOffsetY: look.shadow_offset_y, shadowOpacity: look.shadow_opacity,
      shadowColor: look.shadow_color, candidateFontSize: look.candidate_font_size,
      numberFontSize: look.number_font_size,
      descriptionFontSize: look.description_font_size,
      footerFontSize: look.footer_font_size, kindMarkColor: look.kind_mark_color,
      columnMinimumWidth: minimum)
  },
  indicatorLabel: { take(FloatypeSettingsIndicatorLabel(Int32($0), $1)) ?? "" },
  numberForm: { Int(FloatypeSettingsNumberForm($0)) },
  withNumberForm: { take(FloatypeSettingsWithNumberForm($0, Int32($1))) },
  learned: {
    (take(FloatypeSettingsZenzMemory()) ?? "").split(separator: "\n").compactMap { line in
      let parts = line.split(separator: "\t", omittingEmptySubsequences: false)
      guard parts.count == 3, let kind = Int(parts[0]) else { return nil }
      return LearnedEntry(kind: kind, reading: String(parts[1]), text: String(parts[2]))
    }
  },
  forget: { FloatypeSettingsZenzForget(Int32($0.kind), $0.reading, $0.text) },
  forgetAll: { FloatypeSettingsZenzForgetAll() },
  profileDirectory: { take(FloatypeSettingsProfileDirectory()) ?? "" },
  englishWords: { englishWordLines(take(FloatypeSettingsEnglishWords()) ?? "") },
  generalEnglishWords: { filter, limit in
    let text = take(FloatypeSettingsGeneralEnglishWords(filter, Int32(limit))) ?? ""
    let lines = text.split(separator: "\n", maxSplits: 1, omittingEmptySubsequences: false)
    return (Int(lines.first ?? "") ?? 0, englishWordLines(lines.count > 1 ? String(lines[1]) : ""))
  },
  editEnglishWords: { take(FloatypeSettingsEditEnglishWords($0.joined(separator: "\n"), Int32($1))) },
  userFilesDirectory: { take(FloatypeSettingsUserFilesDirectory()) ?? "" },
  externalDictionaries: {
    (take(FloatypeSettingsExternalDictionaries()) ?? "").split(separator: "\n").compactMap { line in
      let parts = line.split(separator: "\t", omittingEmptySubsequences: false).map(String.init)
      guard parts.count == 6, let entries = Int(parts[3]), let leftOut = Int(parts[4]) else {
        return nil
      }
      return ExternalDictionaryFile(
        name: parts[0], on: parts[1] == "1", target: parts[2], entries: entries, leftOut: leftOut,
        trouble: parts[5])
    }
  },
  addExternalDictionary: { take(FloatypeSettingsAddExternalDictionary($0)) },
  setExternalDictionaryOn: { take(FloatypeSettingsSetExternalDictionaryOn($0, $1 ? 1 : 0)) },
  removeExternalDictionary: { take(FloatypeSettingsRemoveExternalDictionary($0)) },
  externalDictionaryDirectory: { take(FloatypeSettingsExternalDictionaryDirectory()) ?? "" },
  characterForms: { lines in
    (take(FloatypeSettingsCharacterForms(lines)) ?? "").split(separator: "\n").compactMap { row in
      let parts = row.split(separator: "\t", omittingEmptySubsequences: false)
      guard parts.count == 3 else { return nil }
      return CharacterFormRule(group: String(parts[0]), typed: String(parts[1]),
                               converted: String(parts[2]))
    }
  },
  withCharacterForms: { rules in
    take(FloatypeSettingsWithCharacterForms(
      rules.map { "\($0.group)\t\($0.typed)\t\($0.converted)\n" }.joined()))
  },
  romanTable: { romanRows(take(FloatypeSettingsRomanTable($0))) },
  romanRows: { text in romanRows(take(FloatypeSettingsRomanRows(text))) },
  romanTableText: { take(FloatypeSettingsRomanTableText(romanText($0))) ?? "" },
  romanTableValue: { take(FloatypeSettingsRomanTableValue(romanText($0))) },
  keymap: { keymapRows(take(FloatypeSettingsKeymap($0))) },
  keymapPreset: { keymapRows(take(FloatypeSettingsKeymapPreset($0))) },
  keymapRows: { keymapRows(take(FloatypeSettingsKeymapRows($0))) },
  keymapText: { take(FloatypeSettingsKeymapText(keymapText($0))) ?? "" },
  keymapValue: { take(FloatypeSettingsKeymapValue(keymapText($0))) },
  keymapNames: {
    var names = KeymapNames(modes: [], commands: [])
    for line in (take(FloatypeSettingsKeymapNames()) ?? "").split(separator: "\n") {
      let parts = line.split(separator: "\t", omittingEmptySubsequences: false).map(String.init)
      guard parts.count == 3 else { continue }
      if parts[0] == "mode" { names.modes.append((parts[1], parts[2])) }
      else { names.commands.append((parts[1], parts[2])) }
    }
    return names
  },
  keymapKeyIsValid: { FloatypeSettingsKeymapKeyIsValid($0) != 0 })

/// The "<word>\t<how>\t<from>" lines of the English word lists.
private func englishWordLines(_ text: String) -> [EnglishWord] {
  text.split(separator: "\n").compactMap { line in
    let parts = line.split(separator: "\t", omittingEmptySubsequences: false)
    guard parts.count == 3, let how = Int(parts[1]), let from = Int(parts[2]) else { return nil }
    return EnglishWord(word: String(parts[0]), how: how, from: from)
  }
}
