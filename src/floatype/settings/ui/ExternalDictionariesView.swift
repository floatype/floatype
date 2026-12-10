// floatype: the external dictionaries (#59): the .tsv files of the
// dictionaries folder, which give candidates to conversions (#58). A file kept
// elsewhere is registered by a link in the folder, so the folder stays the one
// place the converter reads; a file is turned off by its name (.tsv.off).

import AppKit
import SwiftUI

private let note = """
  1 行に、読み、タブ、候補の順で書いた .tsv ファイルです。読みの全体が合う変換（Space）で、1 番目の下に候補が出ます。
  足したファイルは元の場所に置いたままで、dictionaries フォルダにリンクを作ります。フォルダに直接置いたファイルも同じように使われます。外すとリンクだけが消え、元のファイルは残ります。
  ファイルは名前の順に 64 個、合わせて 8 MiB まで読みます。変えた内容は、1 秒ほどあとの変換から効きます。
  """

public struct ExternalDictionariesView: View {
  let actions: SettingsActions
  @Environment(\.dismiss) private var dismiss
  @State private var files: [ExternalDictionaryFile]
  @State private var selection = Set<String>()
  @State private var message: String?

  public init(actions: SettingsActions) {
    self.actions = actions
    _files = State(initialValue: actions.externalDictionaries())
  }

  private var selected: [ExternalDictionaryFile] { files.filter { selection.contains($0.id) } }

  public var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      Text("外部辞書").font(.headline)
      if let message {
        Text(message).foregroundColor(.red).fixedSize(horizontal: false, vertical: true)
      }
      Table(files, selection: $selection) {
        TableColumn("使う") { file in
          Toggle("\(file.name) を使う", isOn: Binding(
            get: { file.on },
            set: { run(actions.setExternalDictionaryOn(file.name, $0)) }))
            .labelsHidden()
        }
        .width(36)
        TableColumn("名前") { Text(shownName($0)) }
          .width(min: 110, ideal: 140, max: 200)
        TableColumn("状態") { file in
          Text(state(file)).foregroundColor(file.trouble.isEmpty ? .primary : .red)
        }
        .width(min: 140, ideal: 180, max: 240)
        TableColumn("場所") { file in
          Text(file.target.isEmpty ? "フォルダの中" : file.target)
            .foregroundColor(.secondary).lineLimit(1).truncationMode(.head)
            .help(file.target)
        }
      }
      .frame(minHeight: 220)
      HStack {
        Button("足す…", action: add)
        Button("外す") {
          run(selected.filter { !$0.target.isEmpty }.compactMap {
            actions.removeExternalDictionary($0.name)
          }.first)
        }
        .disabled(!selected.contains { !$0.target.isEmpty })
        Button("Finder で表示") {
          NSWorkspace.shared.open(URL(fileURLWithPath: actions.externalDictionaryDirectory()))
        }
        Spacer()
        Text("\(files.count) 個").foregroundColor(.secondary).monospacedDigit()
        Button("閉じる") { dismiss() }.keyboardShortcut(.cancelAction)
      }
      Text(note).font(.system(size: 11)).foregroundColor(.secondary)
        .fixedSize(horizontal: false, vertical: true)
    }
    .padding(20)
    .frame(width: 660)
    // A file edited or put in the folder while another app was in front.
    .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) {
      _ in reload()
    }
  }

  /// The name without the ending that turns a file off.
  private func shownName(_ file: ExternalDictionaryFile) -> String {
    file.on ? file.name : String(file.name.dropLast(".off".count))
  }

  private func state(_ file: ExternalDictionaryFile) -> String {
    if !file.trouble.isEmpty { return file.trouble }
    if !file.on { return "オフ" }
    return file.leftOut == 0
      ? "\(file.entries) 行" : "\(file.entries) 行（使えない行が \(file.leftOut)）"
  }

  private func add() {
    let panel = NSOpenPanel()
    panel.allowedContentTypes = [.tabSeparatedText]
    panel.allowsMultipleSelection = true
    guard panel.runModal() == .OK else { return }
    run(panel.urls.compactMap { actions.addExternalDictionary($0.path) }.first)
  }

  /// Shows why an action was not done, if it was not, and reads the folder
  /// again either way.
  private func run(_ trouble: String?) {
    message = trouble
    reload()
  }

  private func reload() {
    files = actions.externalDictionaries()
    selection = selection.intersection(files.map(\.id))
  }
}
