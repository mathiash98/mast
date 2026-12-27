// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Foundation
import Testing
@testable import MastKit

@Suite struct CleanerTests {
    private let cleaner = Cleaner(home: "/Users/kim", user: "kim", others: ["Kim Example", "Kims-Mac"], volumes: ["Kims Games"])

    @Test func takesOutWhatIsNobodysBusiness() {
        for (text, clean) in [
            (#"C:\Users\Kim\AppData Kim Example on Kims-Mac.local"#, #"C:\Users\…\AppData … on ….local"#),
            ("/Volumes/Kims Games/Steam Z:\\Volumes\\Kims Games\\x", "/Volumes/Drive/Steam Z:\\Volumes\\Drive\\x"),
            ("password=hunter2 next", "password=… next"),
            (#"{"access_token": "abc.def", "n": 1}"#, #"{"access_token": …, "n": 1}"#),
            ("Authorization: Bearer abcdefghijkl", "Authorization: …"),
            (#"game.exe -login kim2 -password "a b" -windowed"#, #"game.exe -login … -password … -windowed"#),
            ("GET https://example.com/a?code=1&state=2 done", "GET https://example.com/a?… done"),
            ("https://me:pw@example.com/a", "https://…@example.com/a"),
            ("mail kim2@example.com now", "mail … now"),
            ("SteamID 76561198000000001 [U:1:39734273]", "SteamID … [U:1:…]"),
            ("from 203.0.113.7:443 en0 a4:83:e7:00:11:22", "from …:443 en0 …"),
            (#""crashReporterKey" : "ABC-1", "incident_id":"DEF""#, #""crashReporterKey" : "…", "incident_id":"…""#),
        ] { #expect(cleaner.clean(text) == clean) }
    }

    @Test func leavesWhatALogIsFor() {
        for text in ["mast: OpenProcessToken 0000ffffffff 000000000008 00000014fd30 from 7ff7ddf51090 #3004", "GetProcAddress: no RtlQueryTokens in ntdll.dll", "Windows 10.0.26100.1, 127.0.0.1",
                     "tokens per frame", "exception 0xC0000005 at 7ff6a1b2c3d4", "std::cookie::value", "Direct3D 11.1", "2026-12-27 06:30:15.123"] {
            #expect(cleaner.clean(text) == text)
        }
    }
}

@Suite struct LogsTests {
    private func filled() throws -> Stand {
        let stand = try Stand()
        try stand.file("Support/Logs/2026-12-25-194523-old-name.exe-40862.mast.crash", "old")
        try stand.file("Support/Logs/game.exe-display.log", "windows")
        try stand.file("Support/Logs/Watched/2026-12-27 06.30.00/game.exe-12.txt", "mast: password=hunter2\nmast: the process ends with 0x00000003\n")
        try stand.file("Support/Logs/Watched/2026-12-27 06.30.00/game.exe-13.txt", "")
        try stand.file("Support/Home/Library/Logs/DiagnosticReports/mast-host-2026-12-27-060000.ips", "{}")
        try stand.file("Support/Home/Library/Logs/DiagnosticReports/Other-2026-12-27-060000.ips", "{}")
        return stand
    }

    @Test func findsThem() throws {
        let stand = try filled(), logs = Logs(places: stand.places), all = logs.list()
        #expect(Set(all.map(\.name)) == ["old-name.exe", "game.exe-display.log", "game.exe-12.txt", "mast-host-2026-12-27-060000.ips"])
        #expect(Set(all.map(\.kind)) == Set(Logs.Kind.allCases))
        let cleaner = Cleaner(home: "", user: "", others: [])
        #expect(Logs.end(of: try #require(all.first { $0.kind == .watched }).url, cleaner: cleaner) == ["mast: password=…", "mast: the process ends with 0x00000003"])
        let long = try stand.file("long.txt", (1...1000).map { "line \($0)" }.joined(separator: "\n"))
        let end = Logs.end(of: long, bytes: 100, cleaner: cleaner)
        #expect(end.last == "line 1000" && end.allSatisfy { $0.hasPrefix("line ") } && end.count < 12)
        logs.clear()
        #expect(logs.list().map(\.kind) == [.mac])
    }

    @Test func aReportHasThemWithoutSecrets() throws {
        let stand = try filled(), zip = stand.root.appending(path: "Mast report.zip")
        let names = try Report.make(zip, app: "1", framework: nil, places: stand.places, program: nil, words: "It ended. My mail is kim@example.com", cleaner: Cleaner(home: "", user: "", others: []))
        #expect(names.contains("What happened.txt") && names.contains("Mast and this Mac.txt") && names.contains("Watched/game.exe-12.txt") && names.contains { $0.hasPrefix("Stopped/") } && names.contains { $0.hasPrefix("macOS/") })
        try stand.run("/usr/bin/ditto", ["-x", "-k", zip.path, stand.root.appending(path: "out").path])
        let folder = stand.root.appending(path: "out/Mast report")
        #expect(try String(contentsOf: folder.appending(path: "Watched/game.exe-12.txt"), encoding: .utf8).hasPrefix("mast: password=…\n"))
        #expect(try String(contentsOf: folder.appending(path: "What happened.txt"), encoding: .utf8) == "It ended. My mail is …\n")
    }
}
