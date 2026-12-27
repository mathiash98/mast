// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Foundation

/// What helps to find a problem, for the person to read and to give to somebody themself: a zip of texts. Nothing here sends it, and
/// each text goes through `Cleaner` first.
public enum Report {
    public static func text(app: String, framework: Framework?, places: Places, cleaner: Cleaner = Cleaner()) -> String {
        func run(_ program: String, _ arguments: [String]) -> String {
            guard let result = try? Command.run(program, arguments) else { return "-" }
            return (String(decoding: result.output, as: UTF8.self) + result.errors).trimmingCharacters(in: .whitespacesAndNewlines)
        }
        func file(_ url: URL) -> String { Files.data(url, limit: LineFile.limit).map { String(decoding: $0, as: UTF8.self).trimmingCharacters(in: .newlines) } ?? "-" }
        var parts = [("Mast.app", app), ("macOS", ProcessInfo.processInfo.operatingSystemVersionString), ("Mac", run("/usr/sbin/sysctl", ["-n", "machdep.cpu.brand_string", "hw.memsize"]))]
        if let framework {
            parts += [("mast.framework", framework.folder.path + "\n" + (framework.version() ?? "-")), ("mast doctor", run(framework.command.path, ["doctor"]))]
        } else { parts.append(("mast.framework", "-")) }
        parts += [("choices.conf", hidden(file(places.choices))), ("last-game.conf", file(places.lastGame))]
        for engine in OwnEngines(places: places).list() { parts.append(("engine.conf", file(places.engines.appending(path: "\(engine.id)/engine.conf")))) }
        return cleaner.clean(parts.map { "== \($0.0)\n\($0.1)\n" }.joined(separator: "\n"))
    }

    /// A program's own variable can be a secret, so only its name is told.
    static func hidden(_ choices: String) -> String { choices.replacing(/(?m)^(variable [^=\n]*=).+$/) { "\($0.output.1)…" } }

    /// The most of one file: its start, where a program says what it is, and its end, where the problem is.
    static let start = 256 << 10, end = 3 << 20
    /// How many of each kind of file, and how old they may be.
    static let most: [Logs.Kind: Int] = [.stopped: 6, .engine: 6, .mac: 3], days = 14.0

    /// Which files go into a report: the game that was watched last, whole, and the newest of the others. With a program, its own come first.
    static func chosen(_ all: [Logs.Entry], program: String?, now: Date = Date()) -> [Logs.Entry] {
        let new = all.filter { now.timeIntervalSince($0.date) < days * 86400 }
        let run = new.first { $0.kind == .watched }?.url.deletingLastPathComponent().path
        var chosen = Array(new.filter { $0.kind == .watched && $0.url.deletingLastPathComponent().path == run }.prefix(24))
        let own = { (e: Logs.Entry) in program.map { e.name.lowercased().hasPrefix($0.lowercased()) } ?? false }
        for kind in [Logs.Kind.stopped, .engine, .mac] {
            let of = new.filter { $0.kind == kind }
            chosen += (of.filter(own) + of.filter { !own($0) }).prefix(most[kind] ?? 0)
        }
        return chosen
    }

    /// Makes the zip and says what is in it. It runs programs, so it isn't for the main thread.
    @discardableResult
    public static func make(_ zip: URL, app: String, framework: Framework?, places: Places, program: URL?, words: String, cleaner: Cleaner) throws -> [String] {
        let work = FileManager.default.temporaryDirectory.appending(path: "mast-report-\(UUID().uuidString)")
        let folder = work.appending(path: zip.deletingPathExtension().lastPathComponent)
        defer { try? FileManager.default.removeItem(at: work) }
        var names: [String] = []
        func write(_ text: String, _ name: String) throws {
            // Two games' files, or a crash's in two folders, can have one name.
            var free = name, n = 2
            while names.contains(free) { free = "\(n) \(name)"; n += 1 }
            try Files.write(Data(text.utf8), to: folder.appending(path: free))
            names.append(free)
        }
        let said = words.trimmingCharacters(in: .whitespacesAndNewlines)
        if !said.isEmpty { try write(cleaner.clean(said) + "\n", "What happened.txt") }
        try write(text(app: app, framework: framework, places: places, cleaner: cleaner), "Mast and this Mac.txt")
        if let program, let framework, let check = try? Command.run(framework.command.path, ["check", program.path]) {
            try write(cleaner.clean("mast check \(program.path)\n\n" + String(decoding: check.output, as: UTF8.self) + check.errors), "What the program needs.txt")
        }
        for one in chosen(Logs(places: places).list(), program: program?.lastPathComponent) {
            guard let (text, _) = Logs.read(one.url, start: start, end: end) else { continue }
            let place = switch one.kind { case .watched: "Watched"; case .stopped: "Stopped"; case .engine: "Engines"; case .mac: "macOS" }
            try write(cleaner.clean(text), "\(place)/\(cleaner.clean(one.url.lastPathComponent))")
        }
        try? FileManager.default.removeItem(at: zip)
        let result = try Command.run("/usr/bin/ditto", ["-c", "-k", "--norsrc", "--keepParent", folder.path, zip.path])
        guard result.code == 0 else { throw CocoaError(.fileWriteUnknown) }
        return names
    }

    /// `Mast report 2026-12-27 06.30.zip`
    public static func name(_ date: Date = Date()) -> String {
        let form = DateFormatter()
        form.locale = Locale(identifier: "en_US_POSIX")
        form.dateFormat = "yyyy-MM-dd HH.mm"
        return "Mast report \(form.string(from: date)).zip"
    }
}
