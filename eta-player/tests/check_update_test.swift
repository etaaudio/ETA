// mac/App/CheckUpdate.swift: which release is offered. And whether an error of Install.swift can be read. make -C mac test-app. With "live" it also asks GitHub itself.
// SPDX-License-Identifier: MIT
import AppKit
import SwiftUI

// Stand-ins for ETAPlayer.swift
enum Etad { static func ask(_ c: String) -> [String: Any] { [:] } }
@MainActor final class Player: ObservableObject { @Published var status: [String: Any] = [:]; var switches = 0; func poll() {} }

let repo = "etaaudio/beta-os"
var bad = 0
func expect(_ what: String, _ running: String, _ feed: [String], latest: String?, _ want: String) {
    let n = Releases.offers(latest: latest, feed: feed, running: running).first, got = n.map { $0.version + ($0.test ? " test" : "") } ?? "up to date"
    if got != want { bad += 1; print("FAIL \(what): \(got), not \(want)") }
}
func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }

final class Said: @unchecked Sendable { private(set) var all: [String] = []; func add(_ s: String) { all.append(s) } }   // one after another

@main struct Test {
    @MainActor static func main() async {
        let b2 = "1.2.0-beta.2", b3 = "1.2.0-beta.3", b10 = "1.2.0-beta.10", s = "1.2.0", old = "1.1.0"
        expect("a newer test version", b2, [b3, b2, old], latest: old, "1.2.0-beta.3 test")
        expect("the same", b3, [b3, b2, old], latest: old, "up to date")
        expect("10 comes after 3, in any order", b3, [old, b10, b3], latest: old, "1.2.0-beta.10 test")
        expect("the release comes after its test versions", b10, [b10, s], latest: s, "1.2.0")
        expect("and never the way back", s, [b10, s], latest: s, "up to date")
        expect("stable: no test versions", old, [b10, old], latest: old, "up to date")
        expect("stable: the next stable one", old, ["1.3.0-beta.1", s, old], latest: s, "1.2.0")
        expect("stable: not a newer one that isn't the latest", old, ["1.3.0", old], latest: old, "up to date")
        expect("1.10 comes after 1.9", "1.9.0", ["1.10.0"], latest: "1.10.0", "1.10.0")
        expect("the latest isn't in the feed any more", "1.9.0-beta.1", ["1.8.0"], latest: "1.10.0", "1.10.0")
        expect("strange names", b2, ["next", "9.9 &lt;b&gt;", "../../9", "9.9/x"], latest: "9.9 x", "up to date")
        expect("no stable release yet", "0.1.0", ["0.2.0"], latest: nil, "0.2.0 test")
        expect("no releases", old, [], latest: nil, "up to date")
        // ETA itself: its test versions are named like stable ones
        expect("ETA: a test version is offered the next one", "1.1.7", ["1.1.8", "1.1.7", old], latest: old, "1.1.8 test")
        expect("ETA: the stable one isn't", old, ["1.1.8", "1.1.7", old], latest: old, "up to date")
        expect("ETA: an old test version gets the stable one", "1.1.7", ["1.1.8", s], latest: s, "1.2.0")
        // the feed names 1.2.0-beta.10, a draft: its files are "not found" for everyone
        let stub = Releases.File(url: URL(string: "https://x")!, sha256: "")
        func offered(_ what: String, _ running: String, has: [String: Releases.Found], _ want: Releases.Found) async {
            let got = await Releases.first(Releases.offers(latest: old, feed: [b10, b3, b2, old, b10], running: running)) { v, _ in has[v] }
            if got != want { bad += 1; print("FAIL \(what): \(got), not \(want)") }
        }
        let new3 = Releases.Found.new(version: b3, test: true, file: stub), new10 = Releases.Found.new(version: b10, test: true, file: stub)
        await offered("the newest that is there", b2, has: [b10: new10, b3: new3], new10)
        await offered("a draft is passed over", b2, has: [b3: new3], new3)
        await offered("only a draft is newer", b3, has: [b3: new3], .upToDate)
        await offered("nothing is there", "1.0.0-beta.1", has: [:], .upToDate)
        await offered("without a file for this Mac: said, not passed over", b2, has: [b10: .noFile(version: b10), b3: new3], .noFile(version: b10))
        await offered("no answer isn't \"not found\"", b2, has: [b10: .failed("x"), b3: new3], .failed("x"))
        ck("all of them, the newest first", Releases.offers(latest: old, feed: [b3, b10, old, b2, b10], running: b2).map { $0.version } == [b10, b3])
        ck("the feed", Releases.versions("<id>tag:github.com,2008:https://github.com/x/y/releases</id>\n<id>tag:github.com,2008:Repository/15/v1.2.0-beta.3</id>\n<id>tag:github.com,2008:Repository/15/beta</id><id>tag:github.com,2008:Repository/15/v1.1.0</id>") == [b3, old])
        let sum = String(repeating: "0a", count: 32)
        #if arch(arm64)
        let pkg = "ETA-1.1.8-macOS.pkg"
        #else
        let pkg = "ETA-1.1.8-macOS-x86_64.pkg"
        #endif
        let sums = "\(sum)  ETA-1.1.8-source.tar.gz\n\(sum)  ETA-1.1.8-macOS.pkg\n\(sum) *ETA-1.1.8-macOS-x86_64.pkg\n"
        func listed(_ t: String, _ v: String = "1.1.8", _ w: (String, String) -> Bool = Releases.installer) -> Releases.File? { Releases.listed(t, repo: "etaaudio/ETA", version: v, file: w) }
        ck("the installer for this chip", listed(sums) == .init(url: URL(string: "https://github.com/etaaudio/ETA/releases/download/v1.1.8/\(pkg)")!, sha256: sum))
        ck("no installer", listed(sums, "1.1.9") == nil && listed("") == nil)
        ck("a bad checksum", listed("123  \(pkg)") == nil && listed("\(sum.dropLast())g  \(pkg)") == nil)
        ck("a file from elsewhere", listed("\(sum)  ../../x.update", "1.1.8", Releases.update) == nil && listed("\(sum)  https://example.com/x.update", "1.1.8", Releases.update) == nil)
        func described(_ digest: Any?, _ name: String = "beta-os-1.2.0.update") -> Releases.File? {
            var a: [String: Any] = ["name": name, "browser_download_url": "https://example.com/x"]; a["digest"] = digest
            return Releases.described(try! JSONSerialization.data(withJSONObject: ["assets": [["name": "card.img.xz"], a]]), repo: repo, version: s, file: Releases.update)
        }
        ck("GitHub's description", described("sha256:\(sum)")?.url.absoluteString == "https://github.com/\(repo)/releases/download/v1.2.0/beta-os-1.2.0.update")
        ck("no checksum there, or no file", described(nil) == nil && described("sha256:") == nil && described("sha256:\(sum)", "x.img") == nil)
        ck("not a description", Releases.described(Data("[1]".utf8), repo: repo, version: s, file: Releases.update) == nil)
        let now = Date(); ck("not waiting", Releases.waiting(now) == nil)
        _ = Releases.refused(429, reset: nil, after: "120"); ck("GitHub isn't asked before the time it names", Releases.waiting(now + 100)?.contains("Try again after ") == true && Releases.waiting(now + 130) == nil)
        ck("refused", Releases.refused(403, reset: "1798250000").contains("Try again after ") && Releases.refused(500, reset: nil) == "GitHub sent an error (500). Try again later.")
        func row(_ what: String, _ st: [String: Any] = [:], _ f: Releases.Found? = nil, getting: String? = nil, error: String? = nil, started: Bool = false, want: String) {
            let r = CheckUpdate.row(["rx_system": "beta-os", "rx_version": "1.2.0-beta.2"].merging(st) { $1 }, found: f, checking: false, getting: getting, error: error, started: started)
            let got = "\(r.title) / \(r.note) / \(r.button ?? "-")"
            if got != want { bad += 1; print("FAIL \(what): \(got)") }
        }
        func up(_ s: String, _ v: String = "1.2.0-beta.2") -> [String: Any] { ["rx_version": v, "update": ["state": s, "version": "1.2.0-beta.3", "percent": 42, "error": "It went back."] as [String: Any]] }
        let new = Releases.Found.new(version: "1.2.0-beta.3", test: true, file: .init(url: URL(string: "https://x")!, sha256: "")), c = "Check for Update"
        row("nothing pressed", want: "βETA OS 1.2.0-beta.2 / Installed / \(c)")
        row("found", [:], new, want: "1.2.0-beta.3 is available / This is a test version. The music stops for about a minute. / Install")
        row("found, but the download failed", [:], new, error: "No internet connection.", want: "1.2.0-beta.3 is available / No internet connection. / Install")
        row("downloading", [:], new, getting: "1.2.0-beta.3", want: "Updating to 1.2.0-beta.3… / Downloading / -")
        row("sending", up("sending"), started: true, want: "Updating to 1.2.0-beta.3… 42% / Keep the receiver switched on. / -")
        row("restarting, from a dropped file", up("restarting"), want: "Updating to 1.2.0-beta.3… / Keep the receiver switched on. / -")
        row("done", up("done", "1.2.0-beta.3"), started: true, want: "βETA OS 1.2.0-beta.3 / Up to date / \(c)")
        row("went back", up("failed"), started: true, want: "βETA OS 1.2.0-beta.2 / It went back. / \(c)")
        row("an older failure", up("failed"), want: "βETA OS 1.2.0-beta.2 / Installed / \(c)")
        // The panel is closed while the file is downloaded: the row knows of it when it is opened again.
        let p = Player(), rx: [String: Any] = ["rx_system": "beta-os", "rx_version": b2]
        nonisolated(unsafe) var given = 0
        func installs(_ error: String? = nil) async -> (ReceiverUpdate, () async -> Void) {
            let u = ReceiverUpdate(), dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)   // it is removed afterwards
            var waits = true
            u.look = { _, _ in new }; u.give = { _ in given += 1; return nil }
            u.get = { _ in while waits { try? await Task.sleep(nanoseconds: 10_000_000) }; return error == nil ? (dir.appendingPathComponent("x.update"), nil) : (nil, error) }
            p.status = rx; u.check(p)
            for _ in 0..<100 where u.checking { try? await Task.sleep(nanoseconds: 10_000_000) }
            u.install(p)
            return (u, { waits = false; for _ in 0..<100 where u.getting != nil { try? await Task.sleep(nanoseconds: 10_000_000) } })
        }
        do { let (u, go) = await installs(); u.closed(p); u.check(p); u.install(p)
            ck("the download still shows when the panel is opened again", u.getting == "1.2.0-beta.3" && !u.checking)
            await go(); ck("and the receiver gets it once", given == 1 && u.started && u.error == nil)
            ck("the rest of the status is the poll's", p.status["rx_version"] as? String == b2)
            p.status = up("sending"); u.closed(p); ck("what is under way isn't forgotten", u.started)
            p.status = up("failed"); u.closed(p); ck("but its end is, once it was seen", !u.started) }
        do { let (u, go) = await installs("No internet connection."); u.closed(p); await go()
            ck("a download that failed meanwhile is told", u.error == "No internet connection." && u.found == new)
            u.closed(p); ck("once", u.error == nil && u.found == nil) }
        do { let (u, go) = await installs(); given = 0; p.status["rx_version"] = "1.1.0"; await go()
            ck("another receiver chosen meanwhile doesn't get it", given == 0 && !u.started && u.error != nil) }
        // "Switch to ODE"
        let away = "ETA can't reach the Pi. Open ODE's page: if it is there, ODE runs, and ETA may be switched off on it. If there is no page, switch the Pi off and on: βETA OS comes back, or ODE starts again."
        func ode(_ what: String, _ st: [String: Any], _ asked: ReceiverUpdate.Switch = .none, getting: Bool = false, want: String) {
            let r = SwitchToODE.row(st, asked: asked, getting: getting), got = r.map { "\($0.note) / \($0.button ?? "-")" } ?? "nothing"
            if got != want { bad += 1; print("FAIL Switch to ODE, \(what): \(got)") }
        }
        func sw(_ state: String, _ error: String? = nil, other: String = "ode-os") -> [String: Any] { ["rx_other": other, "switch": ["state": state, "system": "ode-os", "error": error ?? NSNull()] as [String: Any]] }
        ode("an etad that doesn't know it", [:], want: "nothing")
        ode("no ODE on the card", ["rx_other": "", "switch": NSNull()], want: "nothing")
        ode("ODE itself runs", ["rx_other": "beta-os"], want: "nothing")
        ode("ODE is on the card", ["rx_other": "ode-os", "switch": NSNull(), "update": NSNull()], want: " / Switch to ODE")
        ode("during an update", up("sending").merging(["rx_other": "ode-os"]) { $1 }, want: "nothing")
        ode("while an update is downloaded", ["rx_other": "ode-os"], getting: true, want: "nothing")
        ode("being asked", ["rx_other": "ode-os"], .asking, want: "Switching to ODE… / -")
        ode("restarting, also when asked elsewhere", sw("restarting"), want: "Switching to ODE… / -")
        ode("done", sw("done", other: ""), .asked, want: "ODE is running. / -")
        ode("it came back", sw("failed", "ODE didn't start. βETA OS is running again."), .asked, want: "ODE didn't start. βETA OS is running again. / Switch to ODE")
        ode("nothing came back", sw("failed", "ODE doesn't answer. Switch the receiver's power off and on: the old system comes back.", other: ""), .asked, want: away + " / -")
        ode("it was never asked: not taken for ODE's silence", sw("failed", "The receiver doesn't answer. Check its power and the network, then try again."), .asked, want: "The receiver doesn't answer. Check its power and the network, then try again. / Switch to ODE")
        ode("how an older one ended", sw("done"), want: " / Switch to ODE")
        ode("refused", ["rx_other": "ode-os"], .refused("No receiver is connected."), want: "No receiver is connected. / Switch to ODE")
        let first = "The music stops and the Pi restarts. ODE then starts every time. You can go back on ODE's page: System → βETA OS."
        ck("what it asks", SwitchToODE.question(["rx_no_way_back": false]) == first)
        ck("and after a start that failed", SwitchToODE.question(["rx_no_way_back": true]) == first + "\n\nODE didn't come up last time. If it doesn't show up within 5 minutes, switch the Pi off and on, and βETA OS is back.")
        do { let u = ReceiverUpdate(), said = Said()
            func switches(_ reply: [String: Any], _ then: [String: Any]) async {
                u.ask = { said.add($0); return $0 == "status" ? then : reply }
                u.switchToODE(p); u.switchToODE(p); ck("the Installer waits while it is asked", u.switches([:]))
                for _ in 0..<100 where u.toODE == .asking { try? await Task.sleep(nanoseconds: 10_000_000) }
            }
            p.status = ["rx_other": "ode-os"]
            await switches(["ok": true], sw("asking"))
            ck("a status read before it is dropped", p.switches == 1)
            ck("etad is asked once, and the row knows at once", said.all == ["rx switch ode-os", "status"] && u.toODE == .asked && ReceiverUpdate.runs(p.status["switch"]))
            u.closedODE(p); ck("the panel closed meanwhile: it is remembered", u.toODE == .asked)
            p.status = sw("done"); u.closedODE(p); ck("until its end was seen", u.toODE == .none)
            await switches(["ok": false, "error": "No receiver is connected."], [:])
            ck("a refusal is told", u.toODE == .refused("No receiver is connected.") && !u.switches([:])) }
        // mac/App/Install.swift: nothing is missing here, as after an install that put all files in place but couldn't start the service.
        let parts = SystemParts()
        ck("nothing to say about the installed parts", !parts.shows)
        parts.error = "Restart the Mac."; parts.refresh()
        ck("an error stays until it was read", parts.state == .ok && parts.shows)
        // mac/App/UpdateReceiver.swift: a βETA OS file that brings ODE, told from a normal one
        let dir = FileManager.default.temporaryDirectory, header = Data(repeating: 7, count: 180)
        func file(_ name: String, _ d: Data, size: UInt64 = 0) -> URL {
            let u = dir.appendingPathComponent(name)
            try? d.write(to: u)
            if size > 0, let h = try? FileHandle(forWritingTo: u) { try? h.truncate(atOffset: size); try? h.close() }
            return u
        }
        ck("it begins with ETA-WITH-OTHER-1", Etad.bringsOther(file("with.update", header + Data("ETA-WITH-OTHER-1".utf8) + Data(count: 100))))
        ck("a normal update doesn't", !Etad.bringsOther(file("normal.update", header + Data(count: 4096))))
        ck("larger than 16 MB does", Etad.bringsOther(file("large.update", header, size: 180 + (16 << 20) + 1)))
        ck("16 MB itself doesn't", !Etad.bringsOther(file("most.update", header, size: 180 + (16 << 20))))
        let args = CommandLine.arguments
        if args.count == 2, args[1] == "live" {   // pages without an hourly limit
            for v in ["1.2.0-beta.3", "1.1.0"] { print("live, running \(v): \(await Releases.check(repo: repo, running: v))") }
            for v in ["1.1.5", "1.1.7", "1.1.0", "0.5.4"] { print("live, ETA \(v): \(await Releases.check(repo: "etaaudio/ETA", running: v, file: Releases.installer))") }
            print("no such file: \(await Releases.get(.init(url: URL(string: "https://github.com/\(repo)/releases/download/v1.2.0-beta.3/none.update")!, sha256: "")).error ?? "?")")
        }
        // counts towards the 60 an hour of this internet address, and the user's own button needs those
        if args.count == 2, args[1] == "limited" { print("live, running \(b2): \(await Releases.check(repo: repo, running: b2))") }
        print(bad == 0 ? "ok   Check for update: offers the right release" : "\(bad) failed")
        exit(bad == 0 ? 0 : 1)
    }
}
