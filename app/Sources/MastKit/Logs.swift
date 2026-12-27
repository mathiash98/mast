// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Foundation

/// What is written down of the next game, and of all that it starts, see "The next game" in app/CORE.md.
public struct Watch: Sendable, Equatable, Codable {
    /// Which calls to Windows are told, each with what it is given and what it gives. `none` still has what went wrong.
    public enum Calls: String, Sendable, Codable, CaseIterable { case none, usual, all }
    public var calls = Calls.none
    /// The engines' own detailed logs.
    public var engine = false
    public init(calls: Calls = .none, engine: Bool = false) { self.calls = calls; self.engine = engine }

    /// Those that show where a start goes wrong, and that no game makes thousands of in a frame.
    public static let usual = ["LoadLibrary*", "GetProcAddress", "CoCreateInstance*", "CoGetClassObject", "CreateProcess*", "ShellExecute*", "ExitProcess", "TerminateProcess",
                               "RaiseException", "CreateWindowEx*", "MessageBox*", "TaskDialog*", "CreateFile*", "RegOpenKey*", "OpenService*", "StartService*", "WinVerifyTrust*",
                               "D3D1*", "Direct3DCreate*", "CreateDXGIFactory*", "vkCreateInstance", "vkCreateDevice", "getaddrinfo", "GetAddrInfo*", "WinHttpOpen*", "InternetOpen*"]
    /// The core's word for them, or nil for none.
    var list: String? { switch calls { case .none: nil; case .usual: Self.usual.joined(separator: ","); case .all: "*" } }
}

/// The files that Mast, its engines and macOS wrote about programs.
public struct Logs: Sendable {
    public enum Kind: String, Sendable, CaseIterable { case watched, stopped, engine, mac }
    public struct Entry: Sendable, Identifiable, Equatable {
        public var id: String { url.path }
        public let url: URL
        public let kind: Kind
        /// The program's name, or the file's.
        public let name: String
        public let date: Date
        public let size: Int
    }

    let places: Places
    public init(places: Places) { self.places = places }

    /// Each game that was watched has a folder of its own in here.
    public static func watched(_ logs: URL) -> URL { logs.appending(path: "Watched") }
    /// The folder for the game that has the choice with this number.
    static func folder(_ number: Int64, in logs: URL) -> URL {
        let form = DateFormatter()
        form.locale = Locale(identifier: "en_US_POSIX")
        form.dateFormat = "yyyy-MM-dd HH.mm.ss"
        return watched(logs).appending(path: form.string(from: Date(timeIntervalSince1970: Double(number) / 1000)))
    }

    var macs: URL { places.home.appending(path: "Library/Logs/DiagnosticReports") }

    /// Newest first. Files with nothing in them aren't there: a process that only asks what the Mac can do leaves one.
    public func list() -> [Entry] {
        var all: [Entry] = []
        func add(_ url: URL, _ kind: Kind, _ name: String) {
            guard let values = try? url.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey, .contentModificationDateKey]), values.isRegularFile == true, let size = values.fileSize, size > 0 else { return }
            all.append(Entry(url: url, kind: kind, name: name, date: values.contentModificationDate ?? .distantPast, size: size))
        }
        for name in Files.names(in: places.logs) {
            let url = places.logs.appending(path: name)
            if name.hasSuffix(".mast.crash") { add(url, .stopped, Self.program(crash: name)) }
            else if ["log", "txt"].contains(url.pathExtension.lowercased()) { add(url, .engine, name) }
        }
        let watched = Self.watched(places.logs)
        for run in Files.names(in: watched) {
            for name in Files.names(in: watched.appending(path: run)) {
                add(watched.appending(path: "\(run)/\(name)"), .watched, name.hasSuffix(".mast.crash") ? Self.program(crash: name) : name)
            }
        }
        for name in Files.names(in: macs) where name.hasSuffix(".ips") && ["mast-", "Mast-"].contains(where: name.hasPrefix) { add(macs.appending(path: name), .mac, name) }
        return all.sorted { ($0.date, $0.url.path) > ($1.date, $1.url.path) }
    }

    /// `2026-12-25-194523-steam.exe-40862.mast.crash` is `steam.exe`.
    static func program(crash name: String) -> String { name.wholeMatch(of: /\d{4}-\d\d-\d\d-\d{6}-(.+)-\d+\.mast\.crash/).map { String($0.output.1) } ?? name }

    /// The end of a file for the page, without what is nobody else's business. Its first line can be a part of one, which goes.
    public static func end(of url: URL, bytes: Int = 128 << 10, cleaner: Cleaner) -> [String] {
        guard let (text, whole) = read(url, start: 0, end: bytes) else { return [] }
        var lines = cleaner.clean(text).split(separator: "\n", omittingEmptySubsequences: false).map { String($0.prefix(2000)) }
        if !whole { lines.removeFirst() }
        if lines.last?.isEmpty == true { lines.removeLast() }
        return lines
    }

    /// The first and the last bytes of a file as a text, and whether that is all of it.
    static func read(_ url: URL, start: Int, end: Int) -> (String, Bool)? {
        guard let file = try? FileHandle(forReadingFrom: url), let size = (try? file.seekToEnd()).map(Int.init) else { return nil }
        defer { try? file.close() }
        func part(_ at: Int, _ count: Int) -> String { (try? file.seek(toOffset: UInt64(at))) == nil ? "" : String(decoding: (try? file.read(upToCount: count)) ?? Data(), as: UTF8.self) }
        if size <= start + end { return (part(0, size), true) }
        let last = part(size - end, end)
        return (start == 0 ? last : part(0, start) + "\n\n[\(size - start - end) bytes are left out here]\n\n" + last, false)
    }

    /// Puts Mast's own files away. Those of macOS are the Mac's.
    public func clear() {
        for name in Files.names(in: places.logs) where name.hasSuffix(".mast.crash") || name.hasSuffix(".log") || name == "Watched" {
            try? FileManager.default.removeItem(at: places.logs.appending(path: name))
        }
    }
}
