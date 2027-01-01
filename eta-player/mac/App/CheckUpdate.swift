// "Check for Update" beside the receiver, and "Check for Updates…" in the menu for ETA itself: look for a newer version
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

    static func update(_ name: String, _ version: String) -> Bool { name.hasSuffix(".update") }
    /// ETA's installer for this Mac's chip
    static func installer(_ name: String, _ version: String) -> Bool {
        #if arch(arm64)
        name == "ETA-\(version)-macOS.pkg"
        #else
        name == "ETA-\(version)-macOS-x86_64.pkg"
        #endif
    }

    /// The versions to offer, the newest first. GitHub's "latest" is the newest stable one; whatever is newer than that, or named like
    /// a test version, is a test version. A stable version is offered stable ones only.
    static func offers(latest: String?, feed: [String], running: String) -> [(version: String, test: Bool)] {
        let stable = latest.flatMap { Versions.ok($0) && !$0.contains("-") ? $0 : nil }
        let isTest = { (v: String) in v.contains("-") || stable.map { Versions.older($0, v) } ?? true }
        let from = (stable.map { [$0] } ?? []) + (isTest(running) ? feed.filter(Versions.ok) : [])
        return Set(from).filter { Versions.older(running, $0) }.sorted { Versions.older($1, $0) }.map { ($0, isTest($0)) }
    }

    /// From the newest version down to the first that GitHub has: its feed also names the tag of a release that is still a
    /// draft, whose files nobody can get. look: nil for such a version.
    static func first(_ offers: [(version: String, test: Bool)], look: (String, Bool) async throws -> Found?) async rethrows -> Found {
        for o in offers { if let f = try await look(o.version, o.test) { return f } }
        return .upToDate
    }

    /// The versions in GitHub's feed of releases
    static func versions(_ feed: String) -> [String] {
        feed.matches(of: #/<id>tag:github\.com,2008:Repository/[0-9]+/v([^<]+)</id>/#).map { String($0.1) }
    }

    /// The file and its checksum in a release's SHA256SUMS ("<sum>  <name>" on each line)
    static func listed(_ sums: String, repo: String, version v: String, file wanted: (String, String) -> Bool) -> File? {
        for l in sums.split(whereSeparator: \.isNewline) {
            let f = l.split(separator: " ", omittingEmptySubsequences: true).map(String.init)
            guard f.count == 2 else { continue }
            let name = f[1].hasPrefix("*") ? String(f[1].dropFirst()) : f[1]
            if wanted(name, v) { return file(name, f[0], repo, v) }
        }
        return nil
    }

    /// The same from GitHub's description of one release, for those without a SHA256SUMS
    static func described(_ json: Data, repo: String, version v: String, file wanted: (String, String) -> Bool) -> File? {
        let r = (try? JSONSerialization.jsonObject(with: json)) as? [String: Any]
        guard let a = (r?["assets"] as? [[String: Any]])?.first(where: { wanted($0["name"] as? String ?? "", v) }),
              let sum = a["digest"] as? String, sum.hasPrefix("sha256:") else { return nil }
        return file(a["name"] as? String ?? "", String(sum.dropFirst(7)), repo, v)
    }

    private static func file(_ name: String, _ sum: String, _ repo: String, _ v: String) -> File? {
        guard name.wholeMatch(of: #/[0-9A-Za-z._-]+/#) != nil, sum.wholeMatch(of: #/[0-9a-fA-F]{64}/#) != nil else { return nil }
        return URL(string: "https://github.com/\(repo)/releases/download/v\(v)/\(name)").map { File(url: $0, sha256: sum.lowercased()) }
    }

    /// No cookies, nothing kept, and no name of this Mac or its system.
    static let session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.httpAdditionalHeaders = ["User-Agent": "ETA-Player/\(Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "0") ( https://github.com/etaaudio/ETA )", "Accept-Language": "en"]
        c.timeoutIntervalForRequest = 15
        return URLSession(configuration: c)
    }()

    static func why(_ e: Error) -> String {
        [.notConnectedToInternet, .cannotFindHost, .networkConnectionLost, .dnsLookupFailed].contains((e as? URLError)?.code)
            ? "No internet connection." : "GitHub isn't answering. Try again later."
    }

    /// GitHub's hourly limit for one internet address, used up: also by others who share it.
    static func refused(_ code: Int, reset: String?, after: String? = nil) -> String {
        guard code == 403 || code == 429, let t = after.flatMap(Double.init).map({ Date().timeIntervalSince1970 + $0 }) ?? reset.flatMap(Double.init) else { return "GitHub sent an error (\(code)). Try again later." }
        let s = "GitHub got too many requests from your internet connection. Try again after \(Date(timeIntervalSince1970: t + 60).formatted(date: .omitted, time: .shortened))."
        lock.withLock { wait = (Date(timeIntervalSince1970: t), s) }
        return s
    }
    static func refused(_ r: HTTPURLResponse?) -> String { refused(r?.statusCode ?? 0, reset: r?.value(forHTTPHeaderField: "X-RateLimit-Reset"), after: r?.value(forHTTPHeaderField: "Retry-After")) }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var wait: (until: Date, why: String)?
    /// Until then GitHub isn't asked again, and this says why.
    static func waiting(_ now: Date = Date()) -> String? { lock.withLock { wait.flatMap { now < $0.until ? $0.why : nil } } }

    /// The feed, the latest release and SHA256SUMS are plain pages without an hourly limit; only a release without SHA256SUMS needs the API.
    static func check(repo: String?, running: String, file wanted: (String, String) -> Bool = update) async -> Found {
        guard let repo, let base = URL(string: "https://github.com/\(repo)/releases") else { return .failed("This receiver can't be updated from here.") }
        if let w = waiting() { return .failed(w) }
        do {
            var head = URLRequest(url: base.appendingPathComponent("latest"))
            head.httpMethod = "HEAD"
            let ask = head
            async let l = session.data(for: ask), f = session.data(from: base.appendingPathExtension("atom"))
            let (latest, feed) = try await (l.1, f)
            let code = (feed.1 as? HTTPURLResponse)?.statusCode ?? 0
            guard code == 200 else { return .failed(refused(feed.1 as? HTTPURLResponse)) }
            // it leads to .../releases/tag/v1.2.0; without a stable release it doesn't
            let tag = latest.url.flatMap { $0.deletingLastPathComponent().lastPathComponent == "tag" ? $0.lastPathComponent : nil }
            let new = offers(latest: tag.flatMap { $0.hasPrefix("v") ? String($0.dropFirst()) : nil }, feed: versions(String(decoding: feed.0, as: UTF8.self)), running: running)
            return try await first(new) { v, test in
                let got: File?
                let (sums, r) = try await session.data(from: base.appendingPathComponent("download/v\(v)/SHA256SUMS"))
                if (r as? HTTPURLResponse)?.statusCode == 200 { got = listed(String(decoding: sums, as: UTF8.self), repo: repo, version: v, file: wanted) } else {
                    guard let api = URL(string: "https://api.github.com/repos/\(repo)/releases/tags/v\(v)") else { return .noFile(version: v) }
                    let (d, a) = try await session.data(from: api)
                    let h = a as? HTTPURLResponse, code = h?.statusCode ?? 0
                    if code == 404 { return nil }
                    guard code == 200 else { return .failed(refused(h)) }
                    got = described(d, repo: repo, version: v, file: wanted)
                }
                return got.map { .new(version: v, test: test, file: $0) } ?? .noFile(version: v)
            }
        } catch { return .failed(why(error)) }
    }

    /// The file in a folder of its own, checked against GitHub's checksum, or the error.
    static func get(_ f: File) async -> (file: URL?, error: String?) {
        do {
            let (tmp, r) = try await session.download(from: f.url)
            let code = (r as? HTTPURLResponse)?.statusCode ?? 0
            guard code == 200 else { return (nil, "Couldn't download the file (GitHub error \(code)). Try again later.") }
            guard r.expectedContentLength <= maxSize else { return (nil, "The file is too large to be an update.") }
            guard SHA256.hash(data: try Data(contentsOf: tmp)).map({ String(format: "%02x", $0) }).joined() == f.sha256 else {
                return (nil, "The download is damaged. Try again.")
            }
            let to = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            try FileManager.default.createDirectory(at: to, withIntermediateDirectories: true)
            let file = to.appendingPathComponent(f.url.lastPathComponent)
            try FileManager.default.moveItem(at: tmp, to: file)
            return (file, nil)
        } catch { return (nil, error is URLError ? why(error) : "Couldn't save the file on this Mac.") }
    }
}

/// How far the update from the row below is. Not the row's own: the panel can be closed meanwhile.
@MainActor final class ReceiverUpdate: ObservableObject {
    static let shared = ReceiverUpdate()
    @Published private(set) var found: Releases.Found?
    @Published private(set) var foundFor = ""      // the system and version it was found for: another receiver starts afresh
    @Published private(set) var checking = false
    @Published private(set) var getting: String?   // the version being downloaded
    @Published private(set) var error: String?
    @Published private(set) var started = false    // from the row: an older update's failure isn't shown
    enum Switch: Equatable { case none, asking, asked, refused(String) }
    @Published private(set) var toODE = Switch.none   // from here: how an older switch ended isn't shown
    var look: (String?, String) async -> Releases.Found = { await Releases.check(repo: $0, running: $1) }, get = Releases.get, give: @Sendable (URL) -> String? = { Etad.update($0, ask: false).error }, ask: @Sendable (String) -> [String: Any] = { Etad.ask($0) }   // the test has its own

    static func receiver(_ p: Player) -> String { (p.status["rx_system"] as? String ?? "") + (p.status["rx_version"] as? String ?? "") }

    func check(_ p: Player) {
        guard !checking, getting == nil else { return }
        let s = p.status["rx_system"] as? String ?? "", r = p.status["rx_version"] as? String ?? ""
        checking = true; error = nil; found = nil; started = false
        Task { found = await look(Releases.repos[s], r); foundFor = s + r; checking = false }
    }

    /// Gets the file and starts: the row has said that the music stops. etad checks the file before it stops anything.
    func install(_ p: Player) {
        guard getting == nil, case .new(let v, _, let file) = found else { return }
        getting = v; error = nil
        Task {
            let r = await get(file)
            var why = r.error
            if let f = r.file {
                let same = Self.receiver(p) == foundFor
                let t = await Task.detached { [give] () -> (error: String?, status: [String: Any]) in
                    let e = same ? give(f) : "This receiver isn't connected any more. Nothing was changed."
                    try? FileManager.default.removeItem(at: f.deletingLastPathComponent())   // etad has read it whole
                    return (e, Etad.ask("status"))
                }.value
                why = t.error
                if why == nil { p.status["update"] = t.status["update"]; started = true; found = nil }
            }
            error = why; getting = nil
        }
    }

    /// etad stops the music and asks the receiver to start ODE, once the user has agreed.
    func switchToODE(_ p: Player) {
        guard toODE != .asking else { return }
        toODE = .asking
        Task {
            let r = await Task.detached { [ask] () -> (reply: [String: Any], status: [String: Any]) in (ask("rx switch ode-os"), ask("status")) }.value
            if r.reply["ok"] as? Bool == true { p.switches += 1; p.status["switch"] = r.status["switch"]; toODE = .asked } else { toODE = .refused(r.reply["error"] as? String ?? "The switch failed.") }
        }
    }

    /// Whether the status' "update" or "switch" is still under way
    static func runs(_ s: Any?) -> Bool { (s as? [String: Any]).map { !UpdateReceiver.ended.contains($0["state"] as? String ?? "") } ?? false }

    /// Whether a switch to ODE is being asked for or is under way
    func switches(_ st: [String: Any]) -> Bool { toODE == .asking || Self.runs(st["switch"]) }

    /// The panel is closed: next time the row starts afresh, unless something is still under way.
    func closed(_ p: Player) {
        if !checking, getting == nil, !(started && Self.runs(p.status["update"])) { found = nil; error = nil; started = false }
    }
    /// The same for the switch
    func closedODE(_ p: Player) { if toODE != .asking, !Self.runs(p.status["switch"]) { toODE = .none } }
}

/// The paired receiver's row in the panel: its name and DAC, the update button, and its switch.
struct CheckUpdate: View {
    @ObservedObject var p: Player
    let name: String, caption: String, toggle: AnyView
    @ObservedObject private var u = ReceiverUpdate.shared

    struct Row: Equatable { var title: String, note: String, red = false, button: String? = nil, spin = false }

    var body: some View {
        let f = u.foundFor == ReceiverUpdate.receiver(p) ? u.found : nil
        let r: Row? = Releases.repos[p.status["rx_system"] as? String ?? ""] == nil ? nil : Self.row(p.status, found: f, checking: u.checking, getting: u.getting, error: u.error, started: u.started)
        HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text(name)
                if !caption.isEmpty { small(caption) }
                if let r, r.note != "Installed" {   // the version only once the button was pressed
                    small(r.title)
                    if !["Up to date", "Checking"].contains(r.note) { small(r.note, red: r.red) }
                }
            }
            Spacer(minLength: 0)
            if let r {
                if r.spin { ProgressView().controlSize(.small) }
                if let b = r.button { Button(r.note == "Up to date" ? r.note : b) { if b == "Install" { u.install(p) } else { u.check(p) } }.controlSize(.small).fixedSize().help(b) }
            }
            toggle
        }.onDisappear { u.closed(p) }
    }

    func small(_ text: String, red: Bool = false) -> some View {
        Text(text).font(.caption).monospacedDigit().foregroundStyle(red ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary)).fixedSize(horizontal: false, vertical: true)
    }

    /// What the row says. The status comes from etad: an update from a dropped file shows here too.
    static func row(_ st: [String: Any], found: Releases.Found?, checking: Bool, getting: String?, error: String?, started: Bool) -> Row {
        let system = st["rx_system"] as? String ?? "", now = "\(UpdateReceiver.names[system] ?? system) \(st["rx_version"] as? String ?? "")"
        let u = st["update"] as? [String: Any], state = u?["state"] as? String ?? ""
        if let v = getting { return Row(title: "Updating to \(v)…", note: "Downloading", spin: true) }
        if let u, !UpdateReceiver.ended.contains(state) {
            let pc = state == "sending" ? " \(u["percent"] as? Int ?? 0)%" : ""
            return Row(title: "Updating to \(u["version"] as? String ?? "")…\(pc)", note: "Keep the receiver switched on.", spin: true)
        }
        if checking { return Row(title: now, note: "Checking", spin: true) }
        if case .new(let v, let test, _) = found {
            return Row(title: "\(v) is available", note: error ?? (test ? "This is a test version. " : "") + "The music stops for about a minute.", red: error != nil, button: "Install")
        }
        let check = "Check for Update"
        if let error { return Row(title: now, note: error, red: true, button: check) }
        switch found {
        case .upToDate: return Row(title: now, note: "Up to date", button: check)
        case .noFile(let v): return Row(title: now, note: "\(v) is available, but you can't install it from here. Write it to the receiver's card on your computer.", button: check)
        case .failed(let e): return Row(title: now, note: e, button: check)
        default: break
        }
        if started, state == "failed" { return Row(title: now, note: u?["error"] as? String ?? "The update failed.", red: true, button: check) }
        return Row(title: now, note: started && state == "done" ? "Up to date" : "Installed", button: check)
    }
}

/// "Switch to ODE" at the panel's foot, for a βETA OS receiver with ODE on its card; and what came of it.
struct SwitchToODE: View {
    @ObservedObject var p: Player
    @ObservedObject private var u = ReceiverUpdate.shared

    var body: some View {
        VStack(spacing: 0) {
            if let r = Self.row(p.status, asked: u.toODE, getting: u.getting != nil) {
                HStack(spacing: 8) {
                    if r.spin { ProgressView().controlSize(.small) }
                    Text(r.note).font(.callout).foregroundStyle(r.red ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary)).fixedSize(horizontal: false, vertical: true)
                    Spacer(minLength: 0)
                    if let b = r.button {
                        Button(b) { if say("Switch to ODE?", Self.question(p.status), [b, "Not Now"]) { u.switchToODE(p) } }.controlSize(.small).fixedSize()
                    }
                }.padding(.horizontal, 16).padding(.vertical, 10).overlay(alignment: .top) { Divider() }
            }
        }.onDisappear { u.closedODE(p) }
    }

    static func question(_ st: [String: Any]) -> String {
        "The music stops and the Pi restarts. ODE then starts every time. You can go back on ODE's page: System → βETA OS."
            + (st["rx_no_way_back"] as? Bool == true ? "\n\nODE didn't come up last time. If it doesn't show up within 5 minutes, switch the Pi off and on, and βETA OS is back." : "")
    }

    /// "Switch to ODE", only while βETA OS says that ODE is on its card; and what came of it. Nil: neither.
    static func row(_ st: [String: Any], asked: ReceiverUpdate.Switch, getting: Bool) -> CheckUpdate.Row? {
        if asked == .asking || ReceiverUpdate.runs(st["switch"]) { return CheckUpdate.Row(title: "", note: "Switching to ODE…", spin: true) }
        var r = CheckUpdate.Row(title: "", note: "")
        let s = st["switch"] as? [String: Any], why = s?["error"] as? String ?? "The switch failed."
        switch (asked, s?["state"] as? String) {
        case (.refused(let e), _): r.note = e; r.red = true
        case (.asked, "done"): r.note = "ODE is running."
        case (.asked, "failed"):   // etad's own: "ODE didn't start. βETA OS is running again.", or why it wasn't begun
            r.note = !why.hasPrefix("ODE doesn't answer") ? why
                : "ETA can't reach the Pi. Open ODE's page: if it is there, ODE runs, and ETA may be switched off on it. If there is no page, switch the Pi off and on: βETA OS comes back, or ODE starts again."
            r.red = true
        default: break
        }
        if st["rx_other"] as? String == "ode-os", !getting, !ReceiverUpdate.runs(st["update"]) { r.button = "Switch to ODE" }
        return r.note.isEmpty && r.button == nil ? nil : r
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
            case .noFile(let v): say("ETA \(v) is available", "There is no installer for this Mac. You have version \(Self.version).")
            case .failed(let e): say("Couldn't check for updates", e)
            case .new(let v, let test, let file):
                guard say("ETA \(v) is available", "\(test ? "This is a test version. " : "")You have version \(Self.version).\n\nETA Player closes and the Installer opens. Enter your Mac's password there. The music stops for a moment. Your pairing and settings stay.",
                          ["Install", "Not Now"]) else { return }
                if receiverFirst() { return }
                let r = await Releases.get(file)
                guard let pkg = r.file else { say("Couldn't download the update", r.error ?? ""); return }
                if receiverFirst() { return }   // it may have begun during the download
                if NSWorkspace.shared.open(pkg) { NSApp.terminate(nil) } else { say("Couldn't open the installer", "Nothing was changed.") }
            }
        }
    }

    /// True while the receiver is being updated or switches to ODE: the Installer would end etad, which sends the update and follows the switch.
    private func receiverFirst() -> Bool {
        let st = Etad.ask("status"), switches = ReceiverUpdate.shared.switches(st)
        guard switches || ReceiverUpdate.runs(st["update"]) else { return false }
        say(switches ? "The receiver is switching to ODE" : "The receiver is being updated", "Wait until it finishes. Then update ETA.")
        return true
    }
}

/// True for the first button
@MainActor @discardableResult private func say(_ title: String, _ text: String, _ buttons: [String] = ["OK"]) -> Bool {
    let a = NSAlert()
    a.messageText = title
    a.informativeText = text
    buttons.forEach { a.addButton(withTitle: $0) }
    return a.runModal() == .alertFirstButtonReturn
}
