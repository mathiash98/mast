// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import AppKit
import MastKit
import SwiftUI

/// Logs: what is written down of the next game, a report for somebody who can help, and the files themselves.
struct LogsPage: View {
    @Environment(Model.self) private var model
    var body: some View {
        Page(title: L("section.logs"), text: L("logs.text")) {
            WatchPart()
            ReportPart()
            LogFiles()
        }
    }
}

/// What the next game writes down. It is off again after one game, as a trace makes a game slower and its files are large.
private struct WatchPart: View {
    @Environment(Model.self) private var model
    var body: some View {
        let watch = model.settings.nextWatch
        Part(title: L("watch.title"), text: L("watch.text")) {
            if model.framework?.watches == false { Note(title: L("honest.engine"), text: L("honest.options.text")) }
            Table {
                Toggle(isOn: Binding(get: { watch != nil }, set: { model.settings.nextWatch = $0 ? Watch(calls: .usual) : nil })) {
                    Words(title: L("watch.on"), text: L("watch.on.text"))
                }
                .padding(14)
                if let watch {
                    VStack(alignment: .leading, spacing: 10) {
                        Words(title: L("watch.calls"), text: L("watch.calls.\(watch.calls.rawValue).text"))
                        Chips(label: L("watch.calls"), options: Watch.Calls.allCases.map { .init(id: $0.rawValue, title: L("watch.calls.\($0.rawValue)")) }, selected: watch.calls.rawValue) { id in
                            change { $0.calls = Watch.Calls(rawValue: id) ?? .none }
                        }
                    }
                    .padding(14).frame(maxWidth: .infinity, alignment: .leading)
                    Toggle(isOn: Binding(get: { watch.engine }, set: { on in change { $0.engine = on } })) { Words(title: L("watch.engine"), text: L("watch.engine.text")) }.padding(14)
                    Toggle(isOn: Bindable(model).settings.metalHUD) { Words(title: L("hud.title"), text: L("hud.text")) }.padding(14)
                }
            }
            .toggleStyle(SkeletonToggle())
            if watch != nil { Note(title: L("watch.waits"), text: L("watch.waits.text")) }
        }
    }
    private func change(_ work: (inout Watch) -> Void) {
        var watch = model.settings.nextWatch ?? Watch()
        work(&watch)
        model.settings.nextWatch = watch
    }
}

private struct ReportPart: View {
    @Environment(\.paint) private var paint
    @Environment(Model.self) private var model
    @Held private var words = ""
    @Held private var program: URL?

    var body: some View {
        let chosen = program ?? model.lastGame.map { URL(filePath: $0.program) }
        Part(title: L("report.title"), text: L("report.text")) {
            Table {
                Row(title: L("report.program"), text: chosen?.lastPathComponent ?? L("report.program.none")) {
                    Button(L("choose")) { if let picked = model.pickProgram() { program = picked } }.buttonStyle(SkeletonButton())
                }
                VStack(alignment: .leading, spacing: 10) {
                    Words(title: L("report.words"), text: L("report.words.text"))
                    TextField("", text: $words, axis: .vertical).lineLimit(3...10).textFieldStyle(.plain).font(Face.text).padding(10).framed(paint.line)
                        .accessibilityLabel(Text(verbatim: L("report.words")))
                }
                .padding(14)
            }
            if model.reporting { Loading(text: L("report.making")) } else {
                Buttons {
                    Button(L("report.button")) { model.saveReport(program: chosen, words: words) }.buttonStyle(SkeletonButton(kind: .main))
                    Button(L("report.look")) { model.lookIntoProgram(chosen) }.buttonStyle(SkeletonButton()).disabled(chosen == nil || model.framework == nil)
                }
            }
            if let made = model.report {
                StateCard(title: L("report.made", made.zip.lastPathComponent), text: L("report.made.text", made.names.count.asNumber), sign: .mark(.full)) {
                    Button(L("folder.open")) { NSWorkspace.shared.activateFileViewerSelecting([made.zip]) }.buttonStyle(SkeletonButton())
                    Button(L("report.issue")) { NSWorkspace.shared.open(EarlyNote.newIssue) }.buttonStyle(SkeletonButton())
                }
            }
            if let needs = model.needs { LogText(lines: needs, copies: needs.joined(separator: "\n")) }
        }
    }
}

/// The files, newest first, each with its end below it when it is opened. What is shown and copied has no names and no secrets, as in
/// a report; Finder shows the file as it is.
private struct LogFiles: View {
    @Environment(\.paint) private var paint
    @Environment(Model.self) private var model
    @Held private var kind = ""
    @Held private var count = 12
    @Held private var open: String?
    @Held private var lines: [String] = []

    var body: some View {
        let all = model.logs.filter { kind.isEmpty || $0.kind.rawValue == kind }
        Part(title: L("files.title"), text: L("files.text")) {
            Chips(label: L("files.title"), options: [.init(id: "", title: L("files.all"))] + Logs.Kind.allCases.map { .init(id: $0.rawValue, title: L("files.\($0.rawValue)")) }, selected: kind) { kind = $0; count = 12 }
            if all.isEmpty { Note(title: L("files.none"), text: L("files.none.text")) } else {
                Table {
                    ForEach(all.prefix(count)) { one in
                        VStack(alignment: .leading, spacing: 0) {
                            Row(title: one.name, text: "\(L("files.\(one.kind.rawValue)")) · \(one.date.formatted(Date.FormatStyle(date: .abbreviated, time: .shortened, locale: Language.locale))) · \(Int64(one.size).asSize)") {
                                Button(L("folder.open")) { NSWorkspace.shared.activateFileViewerSelecting([one.url]) }.buttonStyle(SkeletonButton(kind: .light))
                                Button(L(open == one.id ? "files.close" : "files.read")) { open = open == one.id ? nil : one.id; lines = [] }.buttonStyle(SkeletonButton())
                                    .accessibilityLabel(Text(verbatim: "\(L("files.read")) \(one.name)"))
                            }
                            if open == one.id { LogText(lines: lines, copies: lines.joined(separator: "\n")).padding(.horizontal, 14).padding(.bottom, 14) }
                        }
                    }
                }
            }
            Buttons {
                if all.count > count { Button(L("files.more")) { count += 40 }.buttonStyle(SkeletonButton()) }
                Button(L("folder.open")) { model.show(model.places.logs) }.buttonStyle(SkeletonButton())
                SureButton(title: L("files.clear"), sure: L("files.sure")) { open = nil; model.clearLogs() }.disabled(!model.logs.contains { $0.kind != .mac })
            }
        }
        // A game that runs goes on writing, so the page looks again for as long as it is in sight.
        .task(id: open) {
            while !Task.isCancelled {
                await model.lookForLogs()
                if let id = open, let one = model.logs.first(where: { $0.id == id }) {
                    let new = await model.end(of: one)
                    if !Task.isCancelled, new != lines { lines = new }
                }
                try? await Task.sleep(for: .seconds(2))
            }
        }
    }
}

/// A log's lines in a box that scrolls, and that stays at its end, where the newest are.
private struct LogText: View {
    @Environment(\.paint) private var paint
    let lines: [String]
    let copies: String
    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            ScrollView([.vertical, .horizontal]) {
                Text(verbatim: lines.isEmpty ? " " : lines.suffix(600).joined(separator: "\n"))
                    .font(Face.mono).foregroundStyle(paint.ink).lineSpacing(2).textSelection(.enabled).fixedSize()
                    .padding(12).frame(maxWidth: .infinity, alignment: .leading)
            }
            .defaultScrollAnchor(lines.count > 16 ? .bottomLeading : .topLeading)
            .frame(maxWidth: .infinity).frame(height: 300).framed(paint.line)
            // Logs are in English and their paths go from left to right in every language.
            .environment(\.layoutDirection, .leftToRight)
            Button(L("files.copy")) { NSPasteboard.general.clearContents(); NSPasteboard.general.setString(copies, forType: .string) }.buttonStyle(SkeletonButton())
        }
    }
}
