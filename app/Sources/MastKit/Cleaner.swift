// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Foundation

/// Takes out of a log what is nobody else's business, before it is shown, copied or put into a report: who the person is, their Mac and
/// drives, passwords, keys and codes, addresses, and the numbers of accounts. It knows forms, not meanings, so a person still reads a
/// report before they give it away, and the app says so.
public struct Cleaner: Sendable {
    let home: String
    /// The person's names and the Mac's, with what stands for each.
    let names: [(name: String, instead: String)]
    let volumes: [String]

    public init(home: String = NSHomeDirectory(), user: String = NSUserName(), others: [String] = Cleaner.ownNames(), volumes: [String] = []) {
        self.home = home
        // The longer one first, as one can begin with another.
        names = ([user] + others).filter { $0.count > 1 }.unique.sorted { $0.count > $1.count }.map { ($0, "…") }
        self.volumes = volumes.filter { !$0.isEmpty }.sorted { $0.count > $1.count }
    }

    /// The person's whole name, and what the Mac is called on its network.
    public static func ownNames() -> [String] {
        let host = ProcessInfo.processInfo.hostName
        return [NSFullUserName(), host, host.replacing(/\.(local|lan|home)$/, with: "")].filter { $0.count > 2 && $0 != "localhost" }
    }

    /// A word with a value behind it that nobody else may have. The value goes, the word stays: it can matter that it was there.
    private static let secrets = #"(?i)((?<![a-z])(?:pass(?:word|wd|phrase)?|pwd|secret|client_secret|(?:access|refresh|auth|id|login|session|steam|csrf|xsrf)?[_-]?token|api[_ -]?key|private[_ -]?key|auth[_-]?code|authorization|cookie|set-cookie|session[_-]?(?:id|key)|(?:auth)?ticket|credentials?|account[_ ]?name|user[_ ]?name|persona[_ ]?name|e-?mail|login)["']?[ \t]*(?:=|:(?!:))[ \t]*)(?:"[^"\r\n]*"|'[^'\r\n]*'|(?:bearer|basic)[ \t]+[^\s,;"']+|[^\s,;&"']+)"#
    /// The same as a program's arguments have them, with only a space between: -password x.
    private static let arguments = #"(?i)((?<=[\s"'])[-/]{1,2}(?:pass(?:word|wd)?|pwd|login|user(?:name)?|token|auth\w*|ticket|code|key)[ \t]+)(?:"[^"\r\n]*"|[^\s"-][^\s"]*)"#
    /// What macOS writes into its own reports to tell one Mac from another.
    private static let machine = #"("(?:crashReporterKey|incident|incident_id|sleepWakeUUID|bootSessionUUID|deviceIdentifierForVendor|systemID)"\s*:\s*)"[^"]*""#
    private static let rules: [(NSRegularExpression, String)] = [
        (machine, "$1\"…\""),
        (secrets, "$1…"),
        (arguments, "$1…"),
        (#"(?i)\bbearer[ \t]+[A-Za-z0-9._~+/=-]{8,}"#, "Bearer …"),
        // What a page is asked with, and who asks.
        (#"(?i)\b((?:https?|wss?|ftp)://)[^\s/@"'<>]+@"#, "$1…@"),
        (#"(?i)\b((?:https?|wss?)://[^\s?#"'<>]+)[?#][^\s"'<>]+"#, "$1?…"),
        (#"\beyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]*)?"#, "…"),
        (#"\b(?:gh[pousr]_|github_pat_|sk-|xox[abprs]-)[A-Za-z0-9_-]{12,}"#, "…"),
        (#"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}"#, "…"),
        // Steam's numbers of a person.
        (#"(?<![0-9])7656119[0-9]{10}(?![0-9])"#, "…"),
        (#"\[U:1:[0-9]+\]"#, "[U:1:…]"),
        (#"(?i)(?<![0-9a-f:])(?:[0-9a-f]{2}[:-]){5}[0-9a-f]{2}(?![0-9a-f:-])"#, "…"),
        // Not the Mac itself, and nothing with a number in it that no address has, as Windows' version 10.0.26100.1.
        (#"(?<![0-9.])(?!127\.|0\.0\.0\.0|255\.255\.)(?:(?:25[0-5]|2[0-4][0-9]|1?[0-9]?[0-9])\.){3}(?:25[0-5]|2[0-4][0-9]|1?[0-9]?[0-9])(?![0-9.])"#, "…"),
    ].map { (try! NSRegularExpression(pattern: $0.0), $0.1) }

    public func clean(_ text: String) -> String {
        var text = text
        if home.count > 1 { text = text.replacing(home, with: "~") }
        for (name, instead) in names {
            // As a word only, so that a short name doesn't make holes in others.
            guard let word = try? NSRegularExpression(pattern: "(?<![A-Za-z0-9])\(NSRegularExpression.escapedPattern(for: name))(?![A-Za-z0-9])", options: .caseInsensitive) else { continue }
            text = Self.replace(word, in: text, by: instead)
        }
        for name in volumes {
            for slash in ["/", "\\"] { text = text.replacing("Volumes\(slash)\(name)", with: "Volumes\(slash)Drive") }
        }
        for (rule, instead) in Self.rules { text = Self.replace(rule, in: text, by: instead) }
        return text
    }
    private static func replace(_ rule: NSRegularExpression, in text: String, by instead: String) -> String {
        rule.stringByReplacingMatches(in: text, range: NSRange(text.startIndex..., in: text), withTemplate: instead)
    }

    public static func volumes(_ places: Places) -> [String] { Files.names(in: places.volumes).filter { $0 != "Macintosh HD" } }
}
