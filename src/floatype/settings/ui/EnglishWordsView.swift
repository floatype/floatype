// floatype: the English words kept in letters while typing kana (英単語を編集…),
// as the Qt screen's window listed them: english_words.txt's lines and the
// preset words, to add to, take out of, and remove from the file. A word is
// listed as it is written (GitHub), with how it is treated (#57).

import AppKit
import SwiftUI

private let note = """
  自動：かなの入力中に打つと英字のまま残し、この表記で書く語（github → GitHub。小文字だけで書いた語は、打ったとおり）。名前の中（github.com）と、空白で区切って続ける英語（docker run ubuntu）では、打ったとおりです。
  候補のみ：自動では表記を変えず、予測候補の先頭に表記を出す語（Tab で選びます）。かなになる語（amazon）は、Space の変換の 2 番目にも出ます。英字のまま残る語（apple）のあとの Space は空白になるので、Tab で選びます。英字のまま残すかどうかは変わりません（初めから英字にする語は英字のまま、ほかは日本語として読めれば日本語のまま）。
  英字にしない：英単語として扱わない語。初めから → 自分で：初めから入っている語をファイルで変えたもの。一般の英単語（約 8 万 8 千語）は、ここには出ません。
  変えた内容は english_words.txt に書かれ、1 秒ほどあとのキーから効きます。
  """

private let sources = ["初めから", "初めから → 自分で", "自分で"]

/// How a word is treated: `how` as the list has it, `edit` as the file is
/// told to change.
private let ways: [(label: String, how: Int, edit: Int)] = [
  ("自動", 1, 0), ("候補のみ", 2, 3), ("英字にしない", 0, 1),
]

public struct EnglishWordsView: View {
  let actions: SettingsActions
  @Environment(\.dismiss) private var dismiss
  @State private var words: [EnglishWord] = []
  @State private var typed = ""
  @State private var way = 0
  @State private var filter = ""
  @State private var selection = Set<String>()
  @State private var message: String?

  public init(actions: SettingsActions) {
    self.actions = actions
    _words = State(initialValue: actions.englishWords())
  }

  private var shown: [EnglishWord] {
    filter.isEmpty ? words : words.filter { $0.word.localizedCaseInsensitiveContains(filter) }
  }

  private var selected: [EnglishWord] { words.filter { selection.contains($0.id) } }

  public var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      Text("英字のまま残す英単語と、その表記").font(.headline)
      HStack {
        TextField("足す語（書きたい表記で：GitHub）", text: $typed)
          .textFieldStyle(.roundedBorder)
          .onSubmit(add)
          .onChange(of: typed) { _ in message = nil }
        Picker("扱い", selection: $way) {
          ForEach(ways.indices, id: \.self) { Text(ways[$0].label).tag($0) }
        }
        .labelsHidden()
        .fixedSize()
        Button("足す", action: add)
          .disabled(typed.trimmingCharacters(in: .whitespaces).isEmpty)
      }
      if let message {
        Text(message).foregroundColor(.red).fixedSize(horizontal: false, vertical: true)
      }
      TextField("語で絞り込む", text: $filter).textFieldStyle(.roundedBorder)
      Table(shown, selection: $selection) {
        TableColumn("語", value: \.word)
        TableColumn("扱い") { word in
          Text(ways.first { $0.how == word.how }?.label ?? "")
        }
        .width(min: 90, ideal: 100, max: 110)
        TableColumn("どこから") { Text(sources.indices.contains($0.from) ? sources[$0.from] : "") }
          .width(min: 100, ideal: 120, max: 140)
      }
      .frame(minHeight: 260)
      HStack {
        Menu("選んだ語の扱い") {
          ForEach(ways.indices, id: \.self) { index in
            Button(ways[index].label) {
              edit(selected.filter { $0.how != ways[index].how }.map(\.word), ways[index].edit)
            }
          }
        }
        .fixedSize()
        .disabled(selected.isEmpty)
        Button("選んだ行をファイルから消す") {
          edit(selected.filter { $0.from != 0 }.map(\.word), 2)
        }
        .disabled(!selected.contains { $0.from != 0 })
        Button("Finder で表示") {
          NSWorkspace.shared.open(URL(fileURLWithPath: actions.userFilesDirectory()))
        }
        Spacer()
        Text("\(shown.count) 語").foregroundColor(.secondary).monospacedDigit()
        Button("閉じる") { dismiss() }.keyboardShortcut(.cancelAction)
      }
      Text(note).font(.system(size: 11)).foregroundColor(.secondary)
        .fixedSize(horizontal: false, vertical: true)
    }
    .padding(20)
    .frame(width: 660)
    // english_words.txt edited by hand.
    .onReceive(NotificationCenter.default.publisher(for: FileWatcher.changed)) { note in
      guard (note.object as? String)?.hasSuffix("/english_words.txt") == true else { return }
      words = actions.englishWords()
      selection = selection.intersection(words.map(\.id))
    }
  }

  private func add() {
    let word = typed.trimmingCharacters(in: .whitespaces)
    guard !word.isEmpty else { return }
    if edit([word], ways[way].edit) {
      typed = ""
    }
  }

  /// Writes the edit, or shows why it was not written; the list is read
  /// again either way (the file may have changed under it).
  @discardableResult
  private func edit(_ list: [String], _ how: Int) -> Bool {
    guard !list.isEmpty else { return false }
    message = actions.editEnglishWords(list, how)
    words = actions.englishWords()
    selection = selection.intersection(words.map(\.id))
    return message == nil
  }
}
