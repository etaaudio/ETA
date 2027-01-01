// ETA Player's side of ETA Meta, for the Mac: starts it, sends orders, hears answers. SPDX-License-Identifier: MIT
import Foundation
import Security

@MainActor final class MetaEngine {
    private let process = Process(), orders = Pipe()
    private var over = false, greeted = false, held: [String] = []

    /// Only when the user pressed a button. `hears` gets each answer's fields, and the picture if it has one; no fields: the engine is gone.
    init?(_ exe: URL, hears: @escaping @MainActor ([String], Data?) -> Void) {
        let answers = Pipe()
        process.executableURL = exe
        process.arguments = ["player"]
        process.standardInput = orders
        process.standardOutput = answers
        _ = fcntl(orders.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1)   // it may end while an order is on its way
        do { try process.run() } catch { if exe == Self.addOn { Self.old = true }; return nil }
        let from = answers.fileHandleForReading
        let mine = Weak(self)
        Thread.detachNewThread {
            MetaEngine.read(from) { f, body in
                DispatchQueue.main.async { MainActor.assumeIsolated { if let e = mine.engine, !e.over { e.greeted || e.greet(f, exe) ? hears(f, body) : hears(["eta-meta", "?"], nil) } } }
            }
        }
    }

    // MARK: which one: the player's own, or the add-on with live search in a folder that updates of the player leave alone

    nonisolated static let folder = URL.applicationSupportDirectory.appending(path: "ETA/Add-ons")
    static let own = Bundle.main.url(forAuxiliaryExecutable: "eta-meta")
    private static let addOn = usable(folder.appending(path: "eta-meta"))
    private static var old = false
    static var here: URL? { old ? own : addOn ?? own }

    /// It is made for another version of the player: from now on its own one is used. What to tell the user.
    static func mismatch(_ exe: URL) -> String {
        guard exe == addOn else { return "Please update ETA: ETA Player and ETA Meta are from different versions." }
        old = true
        return "The live search add-on needs an update. Please reopen this window."
    }
    /// ETA's certificates, by their SHA-1, as codesign's requirements name them: an add-on signed with any of them is taken.
    /// Everything is signed with the new one. The old one only keeps add-ons working that people have already, and goes on 31 March 2027.
    nonisolated static let certificates = [
        "2aad830c710154a9e1be31294442915d6d60380d",   // ETA Audio, until 31 March 2027
        "48a4735c8131177a6f307f8d9c975eee827bbfd6",   // ETA Audio 2026: the one in GitHub's secrets, packaging/check-certificate.sh
    ]
    nonisolated static func signed(by certificates: [String]) -> String { certificates.map { "certificate leaf = H\"\($0)\"" }.joined(separator: " or ") }
    /// Only one that has live search, and only from ETA.
    nonisolated static func usable(_ exe: URL, by who: String = signed(by: certificates)) -> URL? {
        knows("options-online", exe) && FileManager.default.isExecutableFile(atPath: exe.path) && signed(exe, by: who) ? exe : nil
    }
    /// Whether a program is from ETA: an add-on runs with the player's permission to read the music.
    nonisolated static func signed(_ exe: URL, by who: String = signed(by: certificates)) -> Bool {
        var code: SecStaticCode?, rule: SecRequirement?
        guard SecStaticCodeCreateWithPath(exe as CFURL, [], &code) == errSecSuccess, let code,
              SecRequirementCreateWithString(who as CFString, [], &rule) == errSecSuccess, let rule else { return false }
        return SecStaticCodeCheckValidity(code, SecCSFlags(rawValue: kSecCSCheckAllArchitectures | kSecCSStrictValidate), rule) == errSecSuccess
    }
    /// Whether an ETA Meta knows both lists of To Be Sorted.
    nonisolated static func sorts(_ exe: URL) -> Bool { knows("renumber", exe) && knows("strays", exe) }
    /// Whether an ETA Meta knows an order, without starting it: an older one is a file without that word.
    nonisolated static func knows(_ order: String, _ exe: URL) -> Bool { (try? Data(contentsOf: exe, options: .mappedIfSafe))?.range(of: Data("\0\(order)\0".utf8)) != nil }

    private final class Weak: @unchecked Sendable { weak var engine: MetaEngine?; init(_ e: MetaEngine) { engine = e } }

    /// Its first line. Orders wait for it, so that one from another version gets none. False: it doesn't fit, or is an add-on that ended at once.
    private func greet(_ f: [String], _ exe: URL) -> Bool {
        guard f == ["eta-meta", "1"] else { return f.isEmpty && exe != Self.addOn }
        greeted = true
        held.forEach { _ = write($0) }; held = []
        return true
    }

    /// False: it is too long, or the engine is gone.
    func send(_ fields: String...) -> Bool {
        let line = fields.map { $0.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\t", with: "\\t").replacingOccurrences(of: "\n", with: "\\n").replacingOccurrences(of: "\r", with: "\\r") }
            .joined(separator: "\t") + "\n"
        guard !over, line.utf8.count < 1 << 17 else { return false }
        if !greeted { held.append(line); return true }
        return write(line)
    }
    private func write(_ line: String) -> Bool {
        let b = Array(line.utf8), fd = orders.fileHandleForWriting.fileDescriptor
        var at = 0
        while at < b.count {
            let n = b[at...].withUnsafeBytes { Darwin.write(fd, $0.baseAddress, $0.count) }
            if n < 0 && errno == EINTR { continue }
            if n <= 0 { return false }
            at += n
        }
        return true
    }

    /// It stops what it does, and ends by itself; it isn't killed, as it may be moving a file. Nothing more is heard.
    func end() {
        guard !over else { return }
        over = true
        try? orders.fileHandleForWriting.close()
    }

    nonisolated private static func read(_ from: FileHandle, _ hear: ([String], Data?) -> Void) {
        var b = [UInt8](), at = 0, seen = 0
        func more() -> Bool {
            let d = from.availableData
            if d.isEmpty { return false }
            b.removeFirst(at); seen -= at; at = 0
            b.append(contentsOf: d)
            return true
        }
        while true {
            while seen < b.count, b[seen] != 10 { seen += 1 }
            if seen == b.count { if more() { continue }; break }
            let f = b[at..<seen].split(separator: 9, omittingEmptySubsequences: false).map { plain($0) }
            seen += 1; at = seen
            var body: Data?
            if f[0] == "found" && f.count == 4 || f[0] == "option" && f.count >= 7, let n = Int(f[f[0] == "found" ? 3 : 6]), n > 0 {   // the picture, and a line's end
                while b.count - at < n + 1 { if !more() { hear([], nil); return } }
                body = Data(b[at..<at + n])
                at += n + 1; seen = at
            }
            hear(f, body)
        }
        hear([], nil)
    }
    nonisolated private static func plain(_ s: ArraySlice<UInt8>) -> String {
        guard s.contains(92) else { return String(decoding: s, as: UTF8.self) }
        var o = [UInt8](), escaped = false
        for c in s {
            if escaped { o.append(c == 116 ? 9 : c == 110 ? 10 : c == 114 ? 13 : c); escaped = false } else if c == 92 { escaped = true } else { o.append(c) }
        }
        return String(decoding: o, as: UTF8.self)
    }
}
