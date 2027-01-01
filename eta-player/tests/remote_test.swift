// SPDX-License-Identifier: MIT
// The iPhone remote's connection, on this Mac alone: only the scanned key gets in, and what a phone may say is a short list.
import Foundation
import Network

@main @MainActor struct RemoteTest {
    static var failed = 0, macs: [Wire<Press>] = [], pressed: [Press] = [], ready = 0
    static func check(_ ok: Bool, _ what: String) { print(ok ? "ok   \(what)" : "FAIL \(what)"); if !ok { failed += 1 } }
    static func until(_ s: Double, _ done: () -> Bool) -> Bool {
        let end = Date().addingTimeInterval(s)
        while !done() && Date() < end { RunLoop.main.run(until: Date().addingTimeInterval(0.02)) }
        return done()
    }

    /// A made-up library as it is on the Mac, and as a phone puts it together from what arrives.
    static func shelf() {
        var songs: [LibrarySong] = [], covers: [String: Look] = [:]
        /// Of two covers `a` and `a + 1` the picture is the same, but not to the last digit.
        func folder(_ path: String, _ artist: String, _ album: String, _ titles: [String], from: Int = 1, format: SoundFormat = SoundFormat(kind: "FLAC", rate: 44100, bits: 16), cover: UInt8?) {
            for (i, t) in titles.enumerated() { songs.append(LibrarySong(path: "/Music/\(path)/\(t).flac", changed: 1, title: t, artist: artist, album: album, track: from + i, seconds: Double(100 + 10 * t.count), format: format)) }
            covers[songs.last!.albumID] = cover.map { Look(hue: Double($0) / 256, light: 0.5, small: Data(repeating: $0, count: ETA_SPOTS)) }
        }
        folder("Atlas", "Bright Cartography", "Atlas of Small Rooms", ["Harbor", "Lantern", "Slow Compass"], cover: 10)
        folder("Atlas Mono", "Bright Cartography", "Atlas of Small Rooms [2009 Mono Remaster]", ["Harbor", "Lantern", "Slow Compass"], format: SoundFormat(kind: "FLAC", rate: 96000, bits: 24), cover: 30)
        folder("Ultramarine", "Copper Fable", "Ultramarine", ["Meridian", "Paper Boats"], cover: 50)
        folder("More/Ultramarine", "Copper Fable", "Ultramarine", ["Glass", "Tidewater"], from: 3, cover: 70)
        folder("Low Tide", "Velvet Parallax", "Low Tide", ["Driftwood", "Undertow"], cover: 90)
        folder("Plain", "Velvet Parallax", "Plain", ["Chalk", "Flint"], cover: nil)
        folder("Unsorted/Saltmarsh", "Velvet Parallax", "", ["Saltmarsh"], cover: 91)   // the cover of Low Tide
        folder("Unsorted/Lantern", "Bright Cartography", "", ["Lantern"], cover: 110)   // a copy of the one on Atlas of Small Rooms
        folder("Unsorted/Ash", "Copper Fable", "", ["Ash"], cover: 130)
        folder("Unsorted/Ember", "Copper Fable", "", ["Ember"], cover: 150)
        folder("Unsorted/Kindling", "Copper Fable", "", ["Kindling"], cover: nil)

        func told(_ a: [Album]) -> [String] {
            a.map { b in
                let versions = b.versions.map { b.songs[b.version(of: $0)].map(\.title).joined(separator: ", ") }
                return "\(b.title): \(versions.joined(separator: " / "))"
            }.sorted()
        }
        let expected = ["Atlas of Small Rooms: Harbor, Lantern, Slow Compass / Harbor, Lantern, Slow Compass", "Low Tide: Driftwood, Undertow, Saltmarsh", "Plain: Chalk, Flint",
                        "Singles: Ash, Ember, Kindling", "Ultramarine: Meridian, Paper Boats, Glass, Tidewater"]
        let parts = Album.gather(songs, looks: covers), mac = Album.together(parts)
        check(told(mac.albums) == expected, "folders with one album tag are one album on the Mac, editions are its versions, and loose songs are in Singles")
        guard let sent = Shelved.pack(Shelf(parts: parts)), let shelf: Shelf = Shelved.open(sent.data) else { return check(false, "a library arrives") }
        let phone = Album.together(Album.gather(shelf.songs, looks: shelf.looks))
        check(told(phone.albums) == expected, "the phone has the same albums, with the same songs: \(told(phone.albums))")
        let copy = "/Music/Unsorted/Lantern\n"
        check(phone.home[copy] == mac.home[copy] && phone.albums.first { $0.id == phone.home[copy] }?.title == "Atlas of Small Rooms", "a copy among the loose songs stands behind the album that has it")
        check(shelf.looks.values.allSatisfy { $0.small == nil }, "the small covers stay on the Mac")
        check(shelf.looks.count == 9 && shelf.looks["/Music/Plain\nplain"] == nil && shelf.looks["/Music/Unsorted/Kindling\n"] == nil, "a folder without a picture sends no look")
        check(Shelved.pack(Shelf(parts: parts.reversed()))?.version == sent.version, "the same library is the same version, in whatever order it was read")

        // The phone can also show each edition by itself: a loose song with the cover of one of them belongs to that one.
        folder("Unsorted/Fathom", "Bright Cartography", "", ["Fathom"], cover: 31)
        let more = Album.gather(songs, looks: covers), its = Shelf(parts: more)
        let alone = Album.together(more, editions: false).albums, there = Album.together(Album.gather(its.songs, looks: its.looks), editions: false).albums
        check(alone.count == 6 && alone.contains { $0.songs.map(\.title) == ["Harbor", "Lantern", "Slow Compass", "Fathom"] }, "with each edition by itself the Mac has the song with one of them")
        check(told(there) == told(alone), "and so has the phone: \(told(there))")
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
        func stopped(_ was: Bool?, _ now: Bool?) -> Bool { let song = Playing(title: "Meridian", at: 40, of: 200); return Now(files: song, stop: now).news(since: Now(files: song, stop: was), after: 1) }
        check(stopped(true, false) && !stopped(true, true) && !stopped(false, false) && !stopped(nil, false), "Stop is news for a paused song too, which goes on showing")
        // An ETA Player from before Stop says nothing of it: the phone then has no Stop button.
        let before = #"{"files":{"playing":true,"title":"Meridian","artist":"Copper Fable","album":"Ultramarine","note":"","at":1,"of":200,"cover":""},"music":{"playing":false,"title":"","artist":"","album":"","note":"","at":0,"of":0,"cover":""},"receiver":"","receivers":[]"#
        func now(_ end: String) -> Now? { try? JSONDecoder().decode(Now.self, from: Data((before + end).utf8)) }
        let older = now("}"), newer = now(#","stop":false}"#)
        check(older?.files.title == "Meridian" && older?.stop == nil && newer?.stop == false, "an older Mac doesn't know Stop, a newer one says when there is nothing to stop")
        let loud = now(#","stop":false,"volume":{"at":40,"fixed":true},"removes":true}"#)
        check(older?.volume == nil && older?.removes == nil && loud?.volume == Now.Volume(at: 40, fixed: true) && loud?.removes == true, "nor a volume, nor taking songs off the list")
        check(now(#","removes":false}"#)?.removes == false, "a Mac on which ETA makes the list says that songs can't be taken off it")
        check(Link.service(key) == Link.service(key) && Link.service(key) != Link.service(other), "the Bluetooth name is the key's own")

        let list = (0..<20_000).map { "Song \($0)" }, packed = Shelved.pack(list)!
        check(Shelved.open(packed.data) == list && Shelved.pack(list)!.version == packed.version && Shelved.pack(list + ["one more"])!.version != packed.version, "a library arrives as it was sent, and only a changed one is another version")
        check((Shelved.open(Data([1, 2, 3])) as [String]?) == nil, "a damaged one is left alone")
        shelf()

        let p = Link.parameters(key)
        p.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
        let l = try NWListener(using: p)
        l.newConnectionHandler = { c in MainActor.assumeIsolated {
            let w = Wire<Press>(c, most: 1 << 12)
            w.got = { pressed.append($0) }
            w.state = { if $0 == .ready { ready += 1; w.send(News(now: Now(files: Playing(playing: true, title: "Lied – ü")), cover: "f1", picture: Data(repeating: 7, count: 300_000))) } }
            macs.append(w); w.start()
        } }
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
        a.send(Press(key: .pick, at: 3, id: "AB12", song: "CD34"))
        check(until(5) { pressed.count == 2 } && pressed[1].key == .pick && pressed[1].id == "AB12" && pressed[1].song == "CD34" && pressed[1].at == 3, "a song of a playlist too")
        pressed.removeLast()
        macs[0].send(News(lists: [MusicList(id: "AB12", name: "Mine", all: false)], list: "AB12", tracks: [Song(id: "CD34", title: "T", artist: "A", format: "B", seconds: 1, playable: true)]))
        check(until(5) { news().count == 2 } && news()[1].lists?.first?.name == "Mine" && news()[1].tracks?.first?.id == "CD34" && news()[1].now == nil, "and the playlists arrive")
        macs[0].send(News(now: Now(stop: true)))
        check(until(5) { news().count == 3 } && news()[2].now?.stop == true, "that there is something to stop too")
        a.send(Press(key: .stop))
        check(until(5) { pressed.count == 2 } && pressed[1].key == .stop && pressed[1].source == .files, "and Stop is on the list")
        pressed.removeLast()
        a.send(Press(key: .volume, at: 35))
        check(until(5) { pressed.count == 2 } && pressed[1].key == .volume && pressed[1].at == 35, "the volume")
        pressed.removeLast()
        a.send(Press(key: .remove, id: "EF56"))
        check(until(5) { pressed.count == 2 } && pressed[1].key == .remove && pressed[1].id == "EF56", "and taking a song off the playlist")
        pressed.removeLast()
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
