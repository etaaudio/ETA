// The iPhone remote's connection, on this Mac alone: only the scanned key gets in, and what a phone may say is a short list.
import Foundation
import Network

@main struct RemoteTest {
    static var failed = 0
    static func check(_ ok: Bool, _ what: String) { print(ok ? "ok   \(what)" : "FAIL \(what)"); if !ok { failed += 1 } }
    static func until(_ s: Double, _ done: () -> Bool) -> Bool {
        let end = Date().addingTimeInterval(s)
        while !done() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
        return done()
    }

    static func main() throws {
        let key = Link.newKey(), other = Link.newKey()
        check(Link.key(Link.url(key)) == key, "the code gives the key back")
        check(Link.key(URL(string: "etaremote://pair?key=" + String(repeating: "zz", count: 32))!) == nil && Link.key(URL(string: "https://pair?key=" + String(repeating: "00", count: 32))!) == nil
              && Link.key(URL(string: "etaremote://pair?key=00")!) == nil, "other codes are refused")
        check(Link.name(key) != Link.name(other) && !Link.name(key).contains(Link.url(key).query!.suffix(8)), "the announced name is the key's own and doesn't show it")

        // What rings the bell for a sleeping phone, and what doesn't.
        let was = Now(files: Playing(playing: true, title: "A", at: 10, of: 200, cover: "f1"))
        func then(_ change: (inout Playing) -> Void) -> Bool { var n = was; change(&n.files); return n.news(since: was, after: 1) }
        check(!then { $0.at = 11 }, "the clock running on is no news")
        check(then { $0.title = "B"; $0.at = 0 } && then { $0.playing = false; $0.at = 11 } && then { $0.at = 90 } && then { $0 = Playing() }, "another song, pause, a jump and stop are")
        check(Link.service(key) == Link.service(key) && Link.service(key) != Link.service(other), "the Bluetooth name is the key's own")

        let list = (0..<20_000).map { "Song \($0)" }, packed = Shelved.pack(list)!
        check(Shelved.open(packed.data) == list && Shelved.pack(list)!.version == packed.version && Shelved.pack(list + ["one more"])!.version != packed.version, "a library arrives as it was sent, and only a changed one is another version")
        check((Shelved.open(Data([1, 2, 3])) as [String]?) == nil, "a damaged one is left alone")

        let p = Link.parameters(key)
        p.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        let l = try NWListener(using: p)
        var macs: [Wire<Press>] = [], pressed: [Press] = [], ready = 0
        l.newConnectionHandler = { c in
            let w = Wire<Press>(c, most: 1 << 12)
            w.got = { pressed.append($0) }
            w.state = { if $0 == .ready { ready += 1; w.send(News(now: Now(files: Playing(playing: true, title: "Lied – ü")), cover: "f1", picture: Data(repeating: 7, count: 300_000))) } }
            macs.append(w); w.start()
        }
        l.start(queue: .main)
        guard until(5, { l.port.map { $0.rawValue > 0 } ?? false }) else { print("FAIL no listener"); exit(1) }
        func phone(_ q: NWParameters) -> (Wire<News>, () -> [News], () -> NWConnection.State) {
            let w = Wire<News>(NWConnection(host: "127.0.0.1", port: l.port!, using: q), most: 1 << 25)
            var n: [News] = [], s = NWConnection.State.setup
            w.got = { n.append($0) }; w.state = { s = $0 }; w.start()
            return (w, { n }, { s })
        }

        let (a, news, _) = phone(Link.parameters(key))
        check(until(5) { news().count == 1 } && news()[0].now?.files.title == "Lied – ü" && news()[0].picture?.count == 300_000, "a phone with the key hears what plays, cover too")
        a.send(Press(key: .seek, source: .music, at: 61.5))
        check(until(5) { pressed.count == 1 } && pressed[0].key == .seek && pressed[0].source == .music && pressed[0].at == 61.5, "its button arrives")
        for bad in ["{\"key\":\"unpair\",\"source\":\"files\"}\n", "{\"key\":\"play\",\"source\":\"/etc/passwd\"}\n", "not json\n"] { a.c.send(content: Data(bad.utf8), completion: .idempotent) }
        a.send(Press(key: .next))
        check(until(5) { pressed.count >= 2 } && pressed.count == 2 && pressed[1].key == .next, "anything not on the list does nothing")

        let (b, bn, bs) = phone(Link.parameters(other))
        _ = until(3) { if case .failed = bs() { return true }; if case .waiting = bs() { return true }; return bs() == .ready }
        check(bs() != .ready && bn().isEmpty && ready == 1, "a phone with another key gets nothing")
        let (d, dn, _) = phone(.tcp)
        d.c.send(content: Data("{\"key\":\"play\",\"source\":\"files\"}\n".utf8), completion: .idempotent)
        _ = until(1.5) { !dn().isEmpty }
        check(dn().isEmpty && pressed.count == 2 && ready == 1, "without encryption: nothing")

        a.c.send(content: Data(repeating: 65, count: 100_000), completion: .idempotent)
        check(until(5) { macs[0].c.state == .cancelled }, "an endless line ends the connection")
        b.c.cancel(); d.c.cancel(); l.cancel()
        print(failed == 0 ? "remote_test: all passed" : "remote_test: \(failed) FAILED")
        exit(failed == 0 ? 0 : 1)
    }
}
