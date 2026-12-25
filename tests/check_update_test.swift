// mac/App/CheckUpdate.swift: which release is offered. make -C mac test-app. With "live" it also asks GitHub itself.
// SPDX-License-Identifier: MIT
import AppKit
import SwiftUI

// Stand-ins for ETAPlayer.swift
enum Etad { static func ask(_ c: String) -> [String: Any] { [:] } }
@MainActor final class Player: ObservableObject { @Published var status: [String: Any] = [:]; func poll() {} }

let repo = "etaaudio/beta-os"
func rel(_ tag: String, pre: Bool = false, draft: Bool = false, file: String? = nil, size: Int = 9_000_000, sum: String = "sha256:00") -> [String: Any] {
    let v = tag.dropFirst(), url = file ?? "https://github.com/\(repo)/releases/download/\(tag)/beta-os-\(v).update"
    return ["tag_name": tag, "prerelease": pre, "draft": draft,
            "assets": [["name": "card.img.xz", "size": 1, "browser_download_url": "x"]] + (file == "" ? [] : [["name": "beta-os-\(v).update", "size": size, "browser_download_url": url, "digest": sum]])]
}
var bad = 0
func expect(_ what: String, _ running: String, _ list: [[String: Any]], _ want: String) {
    let f = Releases.pick(try! JSONSerialization.data(withJSONObject: list), repo: repo, running: running)
    let got: String
    switch f {
    case .upToDate: got = "up to date"
    case .new(let v, let t, _): got = v + (t ? " test" : "")
    case .noFile(let v): got = "no file \(v)"
    case .failed: got = "failed"
    }
    if got != want { bad += 1; print("FAIL \(what): \(got), not \(want)") }
}

@main struct Test {
    @MainActor static func main() async {
        let b2 = rel("v1.2.0-beta.2", pre: true), b3 = rel("v1.2.0-beta.3", pre: true), b10 = rel("v1.2.0-beta.10", pre: true), s = rel("v1.2.0"), old = rel("v1.1.0")
        expect("a newer test version", "1.2.0-beta.2", [b3, b2, old], "1.2.0-beta.3 test")
        expect("the same", "1.2.0-beta.3", [b3, b2, old], "up to date")
        expect("10 comes after 3, in any order", "1.2.0-beta.3", [old, b10, b3], "1.2.0-beta.10 test")
        expect("the release comes after its test versions", "1.2.0-beta.10", [b10, s], "1.2.0")
        expect("and never the way back", "1.2.0", [b10, s], "up to date")
        expect("stable: no test versions", "1.1.0", [b10, old], "up to date")
        expect("stable: the next stable one", "1.1.0", [rel("v1.3.0-beta.1", pre: true), s, old], "1.2.0")
        expect("a test version that isn't marked", "1.1.0", [rel("v1.3.0-beta.1")], "up to date")
        expect("a marked one without a test name", "1.1.0", [rel("v1.3.0", pre: true)], "up to date")
        expect("1.10 comes after 1.9", "1.9.0", [rel("v1.10.0")], "1.10.0")
        expect("a draft", "1.1.0", [rel("v1.2.0", draft: true)], "up to date")
        expect("no update file", "1.1.0", [rel("v1.2.0", file: ""), old], "no file 1.2.0")
        expect("a file from elsewhere", "1.1.0", [rel("v1.2.0", file: "https://example.com/x.update")], "no file 1.2.0")
        expect("far too large", "1.1.0", [rel("v1.2.0", size: 1 << 30)], "no file 1.2.0")
        expect("no checksum", "1.1.0", [rel("v1.2.0", sum: "")], "no file 1.2.0")
        expect("a strange tag", "1.1.0", [rel("vnext"), rel("v9.9 <b>")], "up to date")
        expect("no releases", "1.1.0", [], "up to date")
        if case .failed = Releases.pick(Data("{\"message\":\"x\"}".utf8), repo: repo, running: "1.1.0") {} else { bad += 1; print("FAIL an answer that isn't a list") }
        // ETA itself: its test versions are named like stable ones
        #if arch(arm64)
        let pkg = "macOS.pkg", other = "macOS-x86_64.pkg"
        #else
        let pkg = "macOS-x86_64.pkg", other = "macOS.pkg"
        #endif
        func eta(_ v: String, pre: Bool, _ kinds: [String]) -> [String: Any] {
            ["tag_name": "v\(v)", "prerelease": pre, "assets": kinds.map { ["name": "ETA-\(v)-\($0)", "size": 1_000_000, "digest": "sha256:00", "browser_download_url": "https://github.com/etaaudio/ETA/releases/download/v\(v)/ETA-\(v)-\($0)"] as [String: Any] }]
        }
        let list = try! JSONSerialization.data(withJSONObject: [eta("1.1.8", pre: true, [other, pkg]), eta("1.1.7", pre: true, [pkg]), eta("1.1.0", pre: false, [pkg])])
        func player(_ v: String) -> Releases.Found { Releases.pick(list, repo: "etaaudio/ETA", running: v, file: Releases.installer) }
        if case .new("1.1.8", true, let f) = player("1.1.7"), f.url.lastPathComponent == "ETA-1.1.8-\(pkg)" {} else { bad += 1; print("FAIL ETA: a test version is offered the next one, for this chip") }
        if player("1.1.0") != .upToDate { bad += 1; print("FAIL ETA: the stable one is offered a test version") }
        func row(_ what: String, _ st: [String: Any] = [:], _ f: Releases.Found? = nil, getting: String? = nil, error: String? = nil, started: Bool = false, want: String) {
            let r = CheckUpdate.row(["rx_system": "beta-os", "rx_version": "1.2.0-beta.2"].merging(st) { $1 }, found: f, checking: false, getting: getting, error: error, started: started)
            let got = "\(r.title) / \(r.note) / \(r.button ?? "-")"
            if got != want { bad += 1; print("FAIL \(what): \(got)") }
        }
        func up(_ s: String, _ v: String = "1.2.0-beta.2") -> [String: Any] { ["rx_version": v, "update": ["state": s, "version": "1.2.0-beta.3", "percent": 42, "error": "It went back."] as [String: Any]] }
        let new = Releases.Found.new(version: "1.2.0-beta.3", test: true, file: .init(url: URL(string: "https://x")!, sha256: "")), c = "Check for update"
        row("nothing pressed", want: "βETA OS 1.2.0-beta.2 / Installed / \(c)")
        row("found", [:], new, want: "1.2.0-beta.3 is available / Test version. The music stops for about a minute. / Install")
        row("found, but the download failed", [:], new, error: "No internet connection.", want: "1.2.0-beta.3 is available / No internet connection. / Install")
        row("downloading", [:], new, getting: "1.2.0-beta.3", want: "Updating to 1.2.0-beta.3… / Downloading it / -")
        row("sending", up("sending"), started: true, want: "Updating to 1.2.0-beta.3… 42% / Leave the receiver switched on. / -")
        row("restarting, from a dropped file", up("restarting"), want: "Updating to 1.2.0-beta.3… / Leave the receiver switched on. / -")
        row("done", up("done", "1.2.0-beta.3"), started: true, want: "βETA OS 1.2.0-beta.3 / Up to date / \(c)")
        row("went back", up("failed"), started: true, want: "βETA OS 1.2.0-beta.2 / It went back. / \(c)")
        row("an older failure", up("failed"), want: "βETA OS 1.2.0-beta.2 / Installed / \(c)")
        let args = CommandLine.arguments
        if args.count == 2, args[1] == "live" {
            for v in ["1.2.0-beta.2", "1.2.0-beta.3", "1.1.0", "0.9.0"] { print("live, running \(v): \(await Releases.check(repo: repo, running: v))") }
            for v in ["1.1.5", "1.1.0", "0.5.4"] { print("live, ETA \(v): \(await Releases.check(repo: "etaaudio/ETA", running: v, file: Releases.installer))") }
            if case .new(_, _, let u) = await Releases.check(repo: repo, running: "1.2.0-beta.2") {
                print("no such file: \(await Releases.get(.init(url: u.url.deletingLastPathComponent().appendingPathComponent("none.update"), sha256: "")).error ?? "?")")
            }
        }
        print(bad == 0 ? "ok   Check for update: offers the right release" : "\(bad) failed")
        exit(bad == 0 ? 0 : 1)
    }
}
