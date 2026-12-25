// "Check for update" beside the receiver, and "Check for Updates…" in the menu for ETA itself: look for a newer version
// on GitHub, and get it. Only when the user presses them; nothing here runs by itself. The request says nothing about the
// user, the Mac or the receiver. SPDX-License-Identifier: MIT
import CryptoKit
import SwiftUI

enum Releases {
    /// Where each system's releases are (rx_system -> GitHub repository). Others can't be updated over the network yet.
    static let repos = ["beta-os": "etaaudio/beta-os"]
    static let maxSize = 256 << 20   // etad's limit too

    struct File: Equatable { var url: URL, sha256: String }

    enum Found: Equatable {
        case upToDate
        case new(version: String, test: Bool, file: File)
        case noFile(version: String)   // newer, but it can only be written to a card
        case failed(String)
    }

    /// 1.2.0-beta.3 < 1.2.0-beta.10 < 1.2.0 < 1.10.0
    static func older(_ a: String, _ b: String) -> Bool {
        let x = a.split(separator: "-", maxSplits: 1).map(String.init), y = b.split(separator: "-", maxSplits: 1).map(String.init)
        guard let m = x.first, let n = y.first else { return false }
        let r = m.compare(n, options: .numeric)
        if r != .orderedSame { return r == .orderedAscending }
        if x.count != y.count { return x.count > y.count }   // a test version comes before its release
        return x.count > 1 && x[1].compare(y[1], options: .numeric) == .orderedAscending
    }

    static func update(_ name: String, _ version: String) -> Bool { name.hasSuffix(".update") }
    /// ETA's installer for this Mac's chip
    static func installer(_ name: String, _ version: String) -> Bool {
        #if arch(arm64)
        name == "ETA-\(version)-macOS.pkg"
        #else
        name == "ETA-\(version)-macOS-x86_64.pkg"
        #endif
    }

    /// The newest release for something that runs this version. A stable version is offered stable ones only.
    static func pick(_ json: Data, repo: String, running: String, file wanted: (_ name: String, _ version: String) -> Bool = update) -> Found {
        guard let all = (try? JSONSerialization.jsonObject(with: json)) as? [[String: Any]] else { return .failed("GitHub's answer can't be read. Try again later.") }
        // ETA's test versions are named like stable ones: the mark on the release tells them apart
        let tests = running.contains("-") || all.contains { $0["tag_name"] as? String == "v" + running && $0["prerelease"] as? Bool == true }
        var best: (version: String, test: Bool, file: File?)?
        for r in all {
            guard let tag = r["tag_name"] as? String, tag.hasPrefix("v"), r["draft"] as? Bool != true else { continue }
            let v = String(tag.dropFirst()), test = r["prerelease"] as? Bool == true || v.contains("-")
            if v.range(of: "^[0-9]+(\\.[0-9]+)*(-[0-9A-Za-z.]+)?$", options: .regularExpression) == nil { continue }
            if (test && !tests) || !older(running, v) || (best.map { !older($0.version, v) } ?? false) { continue }
            let file = (r["assets"] as? [[String: Any]] ?? []).first { wanted($0["name"] as? String ?? "", v) && ($0["size"] as? Int ?? .max) <= maxSize }
            let at = file?["browser_download_url"] as? String ?? "", sum = file?["digest"] as? String ?? ""
            let ok = at.hasPrefix("https://github.com/\(repo)/releases/download/") && sum.hasPrefix("sha256:")
            best = (v, test, ok ? URL(string: at).map { File(url: $0, sha256: String(sum.dropFirst(7))) } : nil)
        }
        guard let b = best else { return .upToDate }
        return b.file.map { .new(version: b.version, test: b.test, file: $0) } ?? .noFile(version: b.version)
    }

    /// No cookies, nothing kept, and no name of this Mac or its system.
    static let session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.httpAdditionalHeaders = ["User-Agent": "ETA", "Accept-Language": "en"]
        c.timeoutIntervalForRequest = 15
        return URLSession(configuration: c)
    }()

    static func why(_ e: Error) -> String {
        [.notConnectedToInternet, .cannotFindHost, .networkConnectionLost, .dnsLookupFailed].contains((e as? URLError)?.code)
            ? "No internet connection." : "GitHub isn't answering. Try again later."
    }

    static func check(repo: String?, running: String, file: (String, String) -> Bool = update) async -> Found {
        guard let repo, let url = URL(string: "https://api.github.com/repos/\(repo)/releases?per_page=30") else { return .failed("This receiver can't be updated from here.") }
        do {
            let (d, r) = try await session.data(from: url)
            let code = (r as? HTTPURLResponse)?.statusCode ?? 0
            return code == 200 ? pick(d, repo: repo, running: running, file: file) : .failed("GitHub refused to answer (\(code)). Try again in an hour.")
        } catch { return .failed(why(error)) }
    }

    /// The file in a folder of its own, checked against GitHub's checksum, or the error.
    static func get(_ f: File) async -> (file: URL?, error: String?) {
        do {
            let (tmp, r) = try await session.download(from: f.url)
            let code = (r as? HTTPURLResponse)?.statusCode ?? 0
            guard code == 200 else { return (nil, "GitHub didn't give the file (\(code)). Try again later.") }
            guard SHA256.hash(data: try Data(contentsOf: tmp)).map({ String(format: "%02x", $0) }).joined() == f.sha256 else {
                return (nil, "The download is damaged. Try again.")
            }
            let to = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            try FileManager.default.createDirectory(at: to, withIntermediateDirectories: true)
            let file = to.appendingPathComponent(f.url.lastPathComponent)
            try FileManager.default.moveItem(at: tmp, to: file)
            return (file, nil)
        } catch { return (nil, error is URLError ? why(error) : "The file couldn't be saved on this Mac.") }
    }
}

/// Under the receiver in the panel: its version, the button, what it found, and the update itself.
struct CheckUpdate: View {
    @ObservedObject var p: Player
    @State private var found: Releases.Found?
    @State private var foundFor = ""      // the system and version it was found for: another receiver starts afresh
    @State private var checking = false
    @State private var getting: String?   // the version being downloaded
    @State private var error: String?
    @State private var started = false    // from this row: an older update's failure isn't shown

    struct Row: Equatable { var title: String, note: String, red = false, button: String? = nil, spin = false }

    var system: String { p.status["rx_system"] as? String ?? "" }
    var running: String { p.status["rx_version"] as? String ?? "" }

    var body: some View {
        if Releases.repos[system] != nil {
            let f = foundFor == system + running ? found : nil
            let r = Self.row(p.status, found: f, checking: checking, getting: getting, error: error, started: started)
            HStack {
                VStack(alignment: .leading, spacing: 2) {
                    Text(r.title).monospacedDigit().lineLimit(1).minimumScaleFactor(0.8)
                    Text(r.note).font(.caption).foregroundStyle(r.red ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary)).fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 4)
                if r.spin { ProgressView().controlSize(.small) }
                if let b = r.button { Button(b) { if b == "Install" { install() } else { check() } } }
            }
        }
    }

    /// What the row says. The status comes from etad: an update from a dropped file shows here too.
    static func row(_ st: [String: Any], found: Releases.Found?, checking: Bool, getting: String?, error: String?, started: Bool) -> Row {
        let system = st["rx_system"] as? String ?? "", now = "\(UpdateReceiver.names[system] ?? system) \(st["rx_version"] as? String ?? "")"
        let u = st["update"] as? [String: Any], state = u?["state"] as? String ?? ""
        if let v = getting { return Row(title: "Updating to \(v)…", note: "Downloading it", spin: true) }
        if let u, !UpdateReceiver.ended.contains(state) {
            let pc = state == "sending" ? " \(u["percent"] as? Int ?? 0)%" : ""
            return Row(title: "Updating to \(u["version"] as? String ?? "")…\(pc)", note: "Leave the receiver switched on.", spin: true)
        }
        if checking { return Row(title: now, note: "Checking", spin: true) }
        if case .new(let v, let test, _) = found {
            return Row(title: "\(v) is available", note: error ?? (test ? "Test version. " : "") + "The music stops for about a minute.", red: error != nil, button: "Install")
        }
        let check = "Check for update"
        if let error { return Row(title: now, note: error, red: true, button: check) }
        switch found {
        case .upToDate: return Row(title: now, note: "Up to date", button: check)
        case .noFile(let v): return Row(title: now, note: "\(v) is available, but not as an update. Write it to the card by hand.", button: check)
        case .failed(let e): return Row(title: now, note: e, button: check)
        default: break
        }
        if started, state == "failed" { return Row(title: now, note: u?["error"] as? String ?? "The update failed.", red: true, button: check) }
        return Row(title: now, note: started && state == "done" ? "Up to date" : "Installed", button: check)
    }

    func check() {
        let s = system, r = running
        checking = true; error = nil; found = nil; started = false
        Task { found = await Releases.check(repo: Releases.repos[s], running: r); foundFor = s + r; checking = false }
    }

    /// Gets the file and starts: the row has said that the music stops. etad checks the file before it stops anything.
    func install() {
        guard case .new(let v, _, let file) = found else { return }
        getting = v; error = nil
        Task {
            let r = await Releases.get(file)
            var why = r.error
            if let f = r.file {
                let t = await Task.detached { () -> (error: String?, status: [String: Any]) in
                    let e = Etad.update(f, ask: false).error
                    try? FileManager.default.removeItem(at: f.deletingLastPathComponent())   // etad has read it whole
                    return (e, Etad.ask("status"))
                }.value
                why = t.error
                if why == nil { p.status = t.status; started = true; found = nil }
            }
            error = why; getting = nil
        }
    }
}

/// "Check for Updates…" in the ETA Player menu: ETA itself (this app, its driver and service). macOS's Installer installs it.
@MainActor final class PlayerUpdate: ObservableObject {
    @Published private(set) var busy = false
    static let version = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "0"

    func check() {
        busy = true
        Task {
            defer { busy = false }
            switch await Releases.check(repo: "etaaudio/ETA", running: Self.version, file: Releases.installer) {
            case .upToDate: say("ETA is up to date", "You have version \(Self.version).")
            case .noFile(let v): say("ETA \(v) is available", "It has no installer for this Mac. You have version \(Self.version).")
            case .failed(let e): say("Couldn't check for updates", e)
            case .new(let v, let test, let file):
                guard say("ETA \(v) is available", "\(test ? "It is a test version. " : "")You have version \(Self.version).\n\nETA Player closes and macOS's Installer opens. It asks for your password, and the music stops for a moment. Pairing and settings stay.",
                          ["Install", "Not Now"]) else { return }
                if let u = (Etad.ask("status")["update"] as? [String: Any])?["state"] as? String, !UpdateReceiver.ended.contains(u) {
                    say("The receiver is being updated", "Wait until that is done, then update ETA."); return
                }
                let r = await Releases.get(file)
                guard let pkg = r.file else { say("Couldn't get the update", r.error ?? ""); return }
                if NSWorkspace.shared.open(pkg) { NSApp.terminate(nil) } else { say("Couldn't open the installer", "Nothing was changed.") }
            }
        }
    }

    /// True for the first button
    @discardableResult private func say(_ title: String, _ text: String, _ buttons: [String] = ["OK"]) -> Bool {
        let a = NSAlert()
        a.messageText = title
        a.informativeText = text
        buttons.forEach { a.addButton(withTitle: $0) }
        return a.runModal() == .alertFirstButtonReturn
    }
}
