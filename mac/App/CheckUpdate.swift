// "Check for update" beside the receiver: looks for a newer version of the receiver's own system on GitHub, and gets it.
// Only when the user presses the button; nothing here runs by itself. The request says nothing about the user or the
// receiver. The file then goes the same way as a dropped one (UpdateReceiver.swift). SPDX-License-Identifier: MIT
import SwiftUI

enum Releases {
    /// Where each system's releases are (rx_system -> GitHub repository). Others can't be updated over the network yet.
    static let repos = ["beta-os": "etaaudio/beta-os"]
    static let maxSize = 256 << 20   // etad's limit too

    enum Found: Equatable {
        case upToDate
        case new(version: String, test: Bool, file: URL)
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

    /// The newest release for a receiver that runs this version. One on a stable version is offered stable ones only.
    static func pick(_ json: Data, repo: String, running: String) -> Found {
        guard let all = (try? JSONSerialization.jsonObject(with: json)) as? [[String: Any]] else { return .failed("GitHub's answer can't be read. Try again later.") }
        var best: (version: String, test: Bool, file: URL?)?
        for r in all {
            guard let tag = r["tag_name"] as? String, tag.hasPrefix("v"), r["draft"] as? Bool != true else { continue }
            let v = String(tag.dropFirst()), test = r["prerelease"] as? Bool == true || v.contains("-")
            if v.range(of: "^[0-9]+(\\.[0-9]+)*(-[0-9A-Za-z.]+)?$", options: .regularExpression) == nil { continue }
            if (test && !running.contains("-")) || !older(running, v) || (best.map { !older($0.version, v) } ?? false) { continue }
            let file = (r["assets"] as? [[String: Any]] ?? []).first {
                ($0["name"] as? String ?? "").hasSuffix(".update") && ($0["size"] as? Int ?? .max) <= maxSize
            }.flatMap { $0["browser_download_url"] as? String }
            best = (v, test, file.flatMap { $0.hasPrefix("https://github.com/\(repo)/releases/download/") ? URL(string: $0) : nil })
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

    static func check(system: String, running: String) async -> Found {
        guard let repo = repos[system], let url = URL(string: "https://api.github.com/repos/\(repo)/releases?per_page=30") else { return .failed("This receiver can't be updated from here.") }
        do {
            let (d, r) = try await session.data(from: url)
            let code = (r as? HTTPURLResponse)?.statusCode ?? 0
            return code == 200 ? pick(d, repo: repo, running: running) : .failed("GitHub refused to answer (\(code)). Try again in an hour.")
        } catch { return .failed(why(error)) }
    }

    /// The update file in a folder of its own, or the error.
    static func get(_ url: URL) async -> (file: URL?, error: String?) {
        do {
            let (tmp, r) = try await session.download(from: url)
            let code = (r as? HTTPURLResponse)?.statusCode ?? 0
            guard code == 200 else { return (nil, "GitHub didn't give the file (\(code)). Try again later.") }
            let to = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
            try FileManager.default.createDirectory(at: to, withIntermediateDirectories: true)
            let file = to.appendingPathComponent(url.lastPathComponent)
            try FileManager.default.moveItem(at: tmp, to: file)
            return (file, nil)
        } catch { return (nil, error is URLError ? why(error) : "The file couldn't be saved on this Mac.") }
    }
}

/// Under the receiver in the panel: its version, the button, and what it found.
struct CheckUpdate: View {
    @ObservedObject var p: Player
    let install: (URL) -> Void   // opens the update window with this file: it asks, and shows how far it is
    @State private var found: Releases.Found?
    @State private var foundFor = ""   // the system and version it was found for: another receiver starts afresh
    @State private var busy = false
    @State private var error: String?

    var system: String { p.status["rx_system"] as? String ?? "" }
    var running: String { p.status["rx_version"] as? String ?? "" }
    var updating: Bool {
        guard let s = (p.status["update"] as? [String: Any])?["state"] as? String else { return false }
        return !UpdateReceiver.ended.contains(s)
    }

    var body: some View {
        if Releases.repos[system] != nil {
            let result = foundFor == system + running ? found : nil
            HStack(alignment: .firstTextBaseline) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("\(UpdateReceiver.names[system] ?? system) \(running)")
                    if let t = text(result) { Text(t).font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true) }
                    if let error { Text(error).font(.caption).foregroundStyle(.red).fixedSize(horizontal: false, vertical: true) }
                }
                Spacer()
                if busy { ProgressView().controlSize(.small) }
                if case .new(_, _, let url) = result { Button("Install…") { get(url) }.disabled(busy || updating) }
                else { Button("Check for update") { check() }.disabled(busy || updating) }
            }
        }
    }

    func text(_ f: Releases.Found?) -> String? {
        switch f {
        case nil: return nil
        case .upToDate: return "Up to date"
        case .new(let v, let test, _): return "\(v) is available" + (test ? " (a test version)" : "")
        case .noFile(let v): return "\(v) is available, but not as an update. Write it to the card by hand."
        case .failed(let e): return e
        }
    }

    func check() {
        let s = system, r = running
        busy = true; error = nil; found = nil
        Task { found = await Releases.check(system: s, running: r); foundFor = s + r; busy = false }
    }

    func get(_ url: URL) {
        busy = true; error = nil
        Task {
            let r = await Releases.get(url)
            busy = false; error = r.error
            if let f = r.file { install(f) }
        }
    }
}
