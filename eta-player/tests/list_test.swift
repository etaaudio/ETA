// SPDX-License-Identifier: MIT
// The list that ETA makes (mac/App/ETAList.swift, Chooser.swift) and how the player gets it. Part of playlist_test.swift, which calls `lists`.
import Foundation
import SwiftUI

/// A player with a queue, as etad has one: a start replaces all of it. Each song has 100 s, and the test says where it is.
final class Deck: @unchecked Sendable {
    private let l = NSLock()
    private var queue: [String] = [], at = -1, place = 0.0, paused = false, log: [String] = []
    var fails = false, mute: Set<String> = []   // mute: it can't play these, and passes over them
    var said: [String] { l.withLock { log } }
    var has: [String] { l.withLock { queue } }
    func goes(to s: Double) { l.withLock { place = s } }
    func ends() { l.withLock { at = at + 1 < queue.count ? at + 1 : -1; place = 0 } }   // the song does, by itself
    func ask(_ c: String) -> [String: Any] {
        l.withLock {
            if c.hasPrefix("play ") {
                log.append(String(c.dropFirst(5)))
                switch c {
                case "play next": at = at + 1 < queue.count ? at + 1 : -1; place = 0
                case "play prev": at = max(0, at - 1); place = 0
                case "play toggle": paused.toggle()
                case "play resume": paused = false
                case "play pause": paused = true
                case _ where c.hasPrefix("play seek "): place = Double(c.dropFirst(10)) ?? 0
                default: at = -1
                }
            }
            return at < 0 ? ["ok": true, "live": true] : ["ok": true, "live": true, "player": ["state": paused ? "paused" : "playing", "track": queue[at], "index": at + 1, "position_s": place, "duration_s": 100.0]]
        }
    }
    func send(_ f: [(name: String, fd: Int32)], _ i: Int) -> String? {
        f.forEach { if $0.fd >= 0 { close($0.fd) } }
        return l.withLock {
            log.append("start \(f[i].name)")
            if fails || f[i].fd < 0 { return "can't open this song" }
            queue = f.map(\.name); at = mute.contains(f[i].name) ? -1 : i; place = 0; paused = false
            return nil
        }
    }
}

/// etad's player with a real clock, for the random runs: songs of less than a second, and answers that take a while.
final class Clock: @unchecked Sendable {
    let l = NSLock()
    var queue: [String] = [], at = -1, base = 0.0, from = Date(), paused = false, log: [String] = [], cut: [String] = [], slow = 0.0
    var may = 0   // starts that somebody asked for: any other that comes while a song plays cuts it off
    func long(_ n: String) -> Double { 0.5 + Double(n.unicodeScalars.reduce(7) { ($0 &* 31 &+ Int($1.value)) & 0xffff } % 8) / 10 }
    private func now() -> Double { base + (paused ? 0 : -from.timeIntervalSinceNow) }
    private func set(_ i: Int) { at = i < queue.count ? max(0, i) : -1; base = 0; from = Date(); paused = false }
    private func run() { while at >= 0, now() >= long(queue[at]) { let over = now() - long(queue[at]); log.append("ends \(queue[at])"); set(at + 1); base = over } }
    private func nap() { if slow > 0 { usleep(UInt32.random(in: 0...UInt32(slow * 1e6))) } }
    func ask(_ c: String) -> [String: Any] {
        nap()
        return l.withLock {
            run()
            if c.hasPrefix("play ") {
                if at < 0 { return ["ok": c == "play stop", "error": "nothing is playing"] }
                log.append(c)
                switch c {
                case "play next": set(at + 1)
                case "play prev": set(at - 1)
                case "play toggle": base = now(); from = Date(); paused.toggle()
                case "play resume": base = now(); from = Date(); paused = false
                case "play stop": at = -1
                default: base = min(Double(c.dropFirst(10)) ?? 0, long(queue[at]) - 0.05); from = Date()
                }
                return ["ok": true]
            }
            guard at >= 0 else { return ["ok": true, "live": true] }
            return ["ok": true, "live": true, "player": ["state": paused ? "paused" : "playing", "track": queue[at], "index": at + 1, "position_s": (now() * 10).rounded() / 10, "duration_s": long(queue[at])]]
        }
    }
    func send(_ f: [(name: String, fd: Int32)], _ i: Int) -> String? {
        nap(); f.forEach { if $0.fd >= 0 { close($0.fd) } }
        return l.withLock {
            run()
            if at >= 0 { if may > 0 { may -= 1 } else { cut.append("\(queue[at]) by \(f[i].name)") } }
            log.append("start \(f[i].name)"); queue = f.map(\.name); set(i); return nil
        }
    }
    var plays: String? { l.withLock { run(); return at < 0 ? nil : queue[at] } }
}

private let wav: Data = {   // a tenth of a second
    func le(_ v: Int, _ n: Int) -> [UInt8] { (0..<n).map { UInt8(v >> (8 * $0) & 255) } }
    let head: [[UInt8]] = [Array("RIFF".utf8), le(36 + 8820, 4), Array("WAVEfmt ".utf8), le(16, 4), le(1, 2), le(1, 2), le(44100, 4), le(88200, 4), le(2, 2), le(16, 2), Array("data".utf8), le(8820, 4)]
    return Data(head.joined()) + Data(count: 8820)
}()

extension PlaylistTest {
    static func songs(_ dir: URL) throws -> [MixSong] {
        try (0..<80).map { i in
            let u = dir.appendingPathComponent("s\(i).wav"); try wav.write(to: u)
            return MixSong(path: u.path, title: "s\(i)", artist: ["Bright Cartography", "Copper Fable", "Velvet Parallax"][i % 3], album: ["Atlas of Small Rooms", "Ultramarine"][i % 2] + " \(i / 6)", genre: "", bpm: nil)
        }
    }

    @MainActor static func lists(_ dir: URL, _ check: (Bool, String) -> Void) async throws {
        let keys = ["etaList", "etaMood", "lastPlayed", "lastPlace"]
        func file(_ n: String) throws -> URL { let u = dir.appendingPathComponent(n); try wav.write(to: u); return u }
        let album = try (0..<4).map { try file("album\($0).wav") }
        let library = try songs(dir)
        func forget() { for k in keys { UserDefaults.standard.removeObject(forKey: k) } }

        // The list by itself: one question at a time, and each answer once.
        do { var l = ETAList(); let t = album.map(Track.init)
            func eta(_ i: ClosedRange<Int>) -> [ETAList.Row] { i.map { ETAList.Row(track: Track(URL(fileURLWithPath: library[$0].path)), from: .mix(.shuffle)) } }
            func names() -> [String] { l.rows.map(\.track.url.lastPathComponent) }
            let q = l.ask(.shuffle, fresh: false)!
            check(l.ask(.shuffle, fresh: false) == nil, "asking for more twice is one question")
            check(l.take(eta(0...3), for: q) && !l.take(eta(0...3), for: q) && l.rows.count == 4, "an answer that comes twice counts once")
            l.plays(l.rows[1].id); let old = l.ask(.calm, fresh: true)!, new = l.ask(.shuffle, fresh: true)!
            check(!l.take(eta(4...6), for: old) && l.rows.count == 4, "a late answer changes nothing")
            l.plays(l.rows[2].id)
            check(l.take([l.rows[2]] + eta(4...6), for: new) && names() == ["s0.wav", "s1.wav", "s2.wav", "s4.wav", "s5.wav", "s6.wav"], "a song that began while they were looked for stays, and doesn't come again: \(names())")
            let row = l.choose(t, from: 1)
            check(row == 4 && names() == ["s0.wav", "s1.wav", "s2.wav", "album0.wav", "album1.wav", "album2.wav", "album3.wav", "s4.wav", "s5.wav", "s6.wav"], "an album comes right after what plays, and ETA's songs stay below it")
            check(l.batch(row).songs.map(\.id) == l.tracks[0...6].map(\.id) && l.batch(row).start == 4 && l.batch(7).songs.count == 8, "the player gets the album whole, and ETA's songs one at a time")
            l.plays(l.rows[row].id); l.gave(l.batch(row).songs)
            let q2 = l.ask(.shuffle, fresh: true)!; check(l.take(eta(7...8), for: q2) && Array(names()[3...]) == ["album0.wav", "album1.wav", "album2.wav", "album3.wav", "s7.wav", "s8.wav"], "other choices never touch an album that plays")
            check(l.stands(t.map(\.url.path)) == 3 && l.stands([library[7].path]) == nil, "the album is known to be there")
            _ = l.choose([Track(album[0])], from: 0); check(names()[5...] == ["album0.wav", "s7.wav", "s8.wav"], "another choice takes the place of the rest of it: \(names())")
            let data = try JSONEncoder().encode(l), back = try JSONDecoder().decode(ETAList.self, from: data)
            check(back.rows.map(\.track.url) == l.rows.map(\.track.url) && back.rows.map(\.mood) == l.rows.map(\.mood) && back.at == l.at && back.question == nil && back.rows.allSatisfy { $0.track.playable }, "it is the same after a restart")
        }

        var log: [String] = []
        func dress(_ p: Player, _ d: Deck) {
            p.watched = true; p.ask = { d.ask($0) }; p.send = { d.send($0, $1) }
            p.chooser.library = { { library } }; p.chooser.addOn = { throw SuggestAddon.Failure.missing }
            p.chooser.log = { h, r in log.append("\(h.kind == .listen ? "heard" : "skipped") \(r.track.title)") }
        }
        /// A new player with a library of 80 songs, without the add-on, and its list.
        func made() async throws -> (Player, Deck) {
            forget(); log = []
            let p = Player(), d = Deck(); dress(p, d)
            p.chooser.more(); try await until(p) { p.list.rows.count == 25 && p.list.question == nil }
            return (p, d)
        }
        /// The same, with its first song playing.
        func on() async throws -> (Player, Deck) { let (p, d) = try await made(); p.playPause(); try await until(p) { p.starting == nil && p.playing?.id == p.tracks[0].id }; return (p, d) }
        func until(_ p: Player, _ done: () -> Bool) async throws { for _ in 0..<200 where !done() { await p.poll()?.value; try await Task.sleep(for: .milliseconds(30)) } }
        func names(_ p: Player) -> [String] { p.tracks.map(\.url.lastPathComponent) }
        func quiet(_ p: Player) async throws { try await until(p) { p.starting == nil && p.list.question == nil && p.loading == 0 } }
        func rest(_ s: Double) async throws { try await Task.sleep(for: .seconds(s)) }

        // Without the add-on the library is shuffled, and it says so.
        do { let (p, d) = try await made()
            check(Set(names(p)).count == 25 && p.list.rows.allSatisfy { $0.mood == .shuffle } && d.said.isEmpty && !p.busy, "a list is there before anything plays, and nothing starts by itself")
            check(p.chooser.mood == .balanced && p.chooser.note?.contains("add-on") == true, "one line says that suggestions need the add-on: \(p.chooser.note ?? "-")")
            let n = names(p); p.chooser.more(); p.chooser.more(); try await quiet(p); check(names(p) == n, "a full list isn't filled again")
            p.chooser.choose(.shuffle); try await quiet(p); check(names(p) != n && p.chooser.note == nil && UserDefaults.standard.string(forKey: "etaMood") == "shuffle", "Shuffle library needs none, and is remembered")
        }
        // An old playlist stays as it is, and isn't shown.
        do { forget(); let old = album.map(\.path); UserDefaults.standard.set(old, forKey: "playlist")
            for _ in 0..<2 { let p = Player(), d = Deck(); dress(p, d); check(!p.tracks.contains { old.contains($0.url.path) }, "the playlist of an earlier version isn't in the list")
                p.chooser.more(); try await until(p) { p.list.rows.count == 25 && p.list.question == nil }; p.playPause(); try await quiet(p); p.stop(); await p.moving?.value }
            check(UserDefaults.standard.stringArray(forKey: "playlist") == old, "and is still saved, for whoever goes back"); UserDefaults.standard.removeObject(forKey: "playlist") }
        // A restart in the middle of a question.
        do { let (p, _) = try await on(), n = names(p); p.chooser.library = { { Thread.sleep(forTimeInterval: 0.5); return library } }; p.chooser.choose(.shuffle)
            let q = Player(), d = Deck(); dress(q, d)
            check(names(q) == n && q.list.at == 0 && q.last?.id == q.tracks[0].id && q.list.question == nil, "a restart while songs are looked for keeps the list and its place")
            q.playPause(); try await until(q) { q.starting == nil && q.player != nil }; check(d.said == ["start " + n[0]] && names(q)[0] == n[0], "and Play goes on in it: \(d.said)")
            UserDefaults.standard.set(Data("{\"rows\":3".utf8), forKey: "etaList"); check(Player().list.rows.isEmpty, "a damaged list is a new one") ; try await quiet(p) }

        // One song after the other.
        do { let (p, d) = try await on(), n = names(p)
            check(d.has == [n[0]], "the player has only the song that plays: \(d.has)")
            check(p.upNext(3).map(\.id) == p.tracks[1...3].map(\.id), "Up Next shows what comes")
            d.goes(to: 99); await p.poll()?.value; try await rest(0.4); check(d.said.count == 1, "it isn't cut off near its end")
            d.goes(to: 99.9); await p.poll()?.value; d.ends(); let t = Date(); while d.said.count == 1, t.timeIntervalSinceNow > -3 { try await rest(0.01) }
            check(t.timeIntervalSinceNow > -0.5, "the next song follows at once, without waiting for the next look: \(-t.timeIntervalSinceNow) s"); try await quiet(p)
            check(p.playing?.id == p.tracks[1].id && log == ["heard \(p.tracks[0].title)"] && names(p) == n, "the list goes on, and one song was heard to its end: \(log)")
        }
        // Next is a skip, after which ETA chooses anew.
        do { let (p, d) = try await on(), n = names(p); d.goes(to: 7); await p.poll()?.value
            p.run("play next"); try await quiet(p)
            check(d.said == ["start " + n[0], "start " + n[1]] && log == ["skipped \(p.tracks[0].title)"] && p.chooser.heard == [Outcome(path: p.tracks[0].url.path, kind: .skip(played: 7))], "Next starts the next song, and is one skip: \(d.said) \(log)")
            check(Array(names(p)[..<2]) == Array(n[..<2]) && names(p) != n && names(p).count == 27 && Set(names(p)).count == 27, "the songs after it are other ones, and none comes twice")
            p.run("play next"); p.run("play next"); try await quiet(p)
            check(log.count == 3 && p.list.at == 3 && p.playing?.id == p.tracks[3].id, "two quick clicks are two skips: \(log)")
        }
        // A click on a song.
        do { let (p, d) = try await on(), n = names(p); p.play(row: 6); p.play(row: 6); try await quiet(p)
            check(d.said == ["start " + n[0], "start " + n[6]] && names(p) == n && log.isEmpty, "a click plays the song, and changes nothing in the list: \(d.said)")
            d.goes(to: 99.9); await p.poll()?.value; d.ends(); try await until(p) { d.said.count == 3 && p.starting == nil }
            check(d.said.last == "start " + n[7], "which goes on from there")
            p.play(row: 22); try await quiet(p); check(names(p).count == 50 && Array(names(p)[..<25]) == n && Set(names(p)).count == 50, "near its end more songs join it, none twice: \(names(p).count)") }
        // A song that was left by a click is neither skipped nor heard; the one that was clicked counts like any other.
        do { let (p, d) = try await on(); d.goes(to: 50); await p.poll()?.value; p.play(row: 3); try await quiet(p); check(log.isEmpty && p.chooser.heard.isEmpty, "a click is no skip, and earns nothing")
            let n = names(p); d.goes(to: 99.9); await p.poll()?.value; d.ends(); try await until(p) { d.said.count == 3 && p.starting == nil }
            check(log == ["heard \(p.tracks[3].title)"] && p.chooser.heard.map(\.kind) == [.listen], "heard to its end, the clicked song counts: \(log)")
            p.chooser.refresh(); check(p.list.renews, "it is being made"); try await quiet(p); check(!p.list.renews && Array(names(p)[...4]) == Array(n[...4]) && names(p) != n && d.said.count == 3, "a refresh makes a new list below the song that plays")
            p.chooser.library = { { [] } }; let was = names(p); p.chooser.refresh(); try await quiet(p); check(!p.list.renews && names(p) == was, "one that fails leaves the list as it was, and comes to rest") }
        // Where a song came from, for the cover in the play bar.
        do { let (p, _) = try await on(); let all = { (_: Track) in true }, none = { (_: Track) in false }
            check(p.origin(known: all) == .mix, "a song of Mix comes from there")
            p.play(songs: album, from: 1, album: true); try await quiet(p); check(p.origin(known: all) == .album && p.origin(known: none) == .mix, "one of an album from it, or from Mix if the library no longer has it")
            p.stop(); check(p.origin(known: all) == .album, "also after Stop"); await p.moving?.value
            let q = Player(); check(q.last != nil && q.origin(known: all) == .album, "and after a restart")
            dress(q, Deck()); q.play(songs: [album[3]]); try await until(q) { q.playing?.title == "album3" }; check(q.origin(known: all) == .mix, "a dropped song stands in Mix"); q.stop()
            UserDefaults.standard.removeObject(forKey: "etaList"); let r = Player(); check(r.origin(known: all) == .album && r.origin(known: none) == .mix, "the last song of an earlier version: its album, if there is one")
            r.play(Station(id: "1", name: "x", url: URL(string: "http://127.0.0.1:9/x")!)); check(r.origin(known: all) == .stations, "a station comes from the stations"); r.stop()
            forget(); check(Player().origin(known: all) == nil, "nothing was played: nowhere to go") }
        // Previous.
        do { let (p, d) = try await on(), n = names(p); p.play(row: 1); try await quiet(p); p.run("play prev"); try await until(p) { p.list.at == 0 }
            check(p.playing?.id == p.tracks[0].id && p.upNext(1).first?.id == p.tracks[1].id, "Previous goes back in the list")
            p.chooser.choose(.shuffle); try await quiet(p); check(Array(names(p)[..<2]) == Array(n[..<2]) && names(p) != n, "what the player has doesn't change, whatever is chosen")
            p.run("play next"); try await until(p) { p.list.at == 1 }; check(d.said.last == "next", "and Next is the player's own: \(d.said)") }

        // An album plays whole and in order, then the list goes on.
        do { let (p, d) = try await on(), n = names(p); p.play(songs: album, from: 1); try await quiet(p)
            check(d.said.last == "start album1.wav" && Array(d.has.suffix(4)) == album.map(\.lastPathComponent) && names(p) == [n[0]] + album.map(\.lastPathComponent) + n[1...], "an album from the library: \(d.has)")
            p.run("play next"); p.run("play next"); try await until(p) { d.said.count == 4 && p.playing?.title == "album3" }
            check(d.said.suffix(2) == ["next", "next"] && log.isEmpty && names(p).count == 29, "Next in it is the player's own, and no skip of ETA's: \(d.said)")
            p.run("play next"); try await quiet(p); check(p.playing?.id == p.tracks[5].id && d.said.last == "start " + n[1] && log.isEmpty, "after its last song the list goes on where it was: \(d.said)") }
        do { let (p, d) = try await on(), n = names(p); p.play(songs: album); try await quiet(p); p.run("play next"); p.run("play next"); p.run("play next"); p.run("play next"); try await quiet(p)
            check(p.playing?.url.lastPathComponent == n[1] && d.has.last == n[1], "four quick clicks go through the album and on: \(d.said)") }
        do { let (p, d) = try await on(), n = names(p); p.play(songs: album); try await quiet(p); p.play(songs: album, from: 2); try await quiet(p)
            check(names(p).count == 29 && d.said.last == "start album2.wav", "another song of the album that plays: it isn't in the list twice")
            for _ in 0..<2 { d.goes(to: 99.9); await p.poll()?.value; d.ends(); await p.poll()?.value }; try await quiet(p)
            check(d.said.last == "start " + n[1], "and by itself it goes on, too: \(d.said)") }
        do { let (p, d) = try await on(), n = names(p); d.fails = true; p.play(songs: album); try await until(p) { p.message != nil }; try await quiet(p)
            check(p.playing?.id == p.tracks[0].id && names(p) == n && p.list.at == 0, "an album that can't be started leaves the song and the list as they were"); d.fails = false }

        // Dropped songs play right away, folders don't, and the list stays.
        do { let (p, d) = try await on(), n = names(p), folder = dir.appendingPathComponent("folder"); try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true); try wav.write(to: folder.appendingPathComponent("in.wav"))
            var got: [URL] = []
            p.take([folder]) { got = $0 }; try await quiet(p); check(names(p) == n && got.count == 1 && d.said.count == 1, "a dropped folder is the library's: nothing else changes")
            p.take([album[2], folder, album[0]]) { got += $0 }; try await quiet(p)
            check(names(p) == [n[0], "album2.wav", "album0.wav"] + n[1...] && got.count == 2 && d.said.last == "start album2.wav", "dropped songs play right away, in the order of the drop: \(names(p).prefix(4))")
            p.run("play next"); try await until(p) { p.playing?.title == "album0" }; p.run("play next"); try await quiet(p); check(d.said.last == "start " + n[1], "and then the list goes on where it was") }

        // Files that are gone, and songs that can't be played there.
        do { let (p, d) = try await on(), n = names(p); for i in 1...2 { try FileManager.default.removeItem(at: p.tracks[i].url) }
            d.goes(to: 99.9); await p.poll()?.value; d.ends(); try await until(p) { d.said.count == 2 && p.starting == nil }
            check(d.said.last == "start " + n[3] && p.message == nil && !names(p).contains(n[1]) && !names(p).contains(n[2]), "songs whose files are gone are passed over: \(d.said)")
            for i in 1...2 { _ = try file(n[i]) } }
        do { let (p, d) = try await made(), n = names(p); d.mute = [n[1], n[2]]; p.playPause(); try await quiet(p); p.play(row: 1); try await until(p) { p.playing?.url.lastPathComponent == n[3] }
            check(p.playing?.url.lastPathComponent == n[3] && log.isEmpty, "songs the player passes over are passed over here: \(d.said)")
            d.mute = Set(library.map { URL(fileURLWithPath: $0.path).lastPathComponent }); p.run("play next"); try await rest(1); try await quiet(p)
            check(!p.busy && d.said.count < 12, "but not for ever, if none can be played: \(d.said.count)") }
        do { let (p, d) = try await on(); p.remove(folder: dir.path); check(p.tracks.count == 1 && d.said.count == 1, "a folder that leaves the library takes its songs out of what is to come, not the one that plays") ; try await quiet(p); check(p.tracks.count > 5, "and others come") }

        // Stop, a pause, a start that fails, nothing to choose from.
        do { let (p, d) = try await on(), n = names(p); d.goes(to: 99.9); await p.poll()?.value; p.stop(); try await rest(0.4); await p.poll()?.value
            check(d.said == ["start " + n[0], "stop"] && !p.busy && p.list.at == 0, "Stop in the last seconds: nothing follows: \(d.said)")
            p.playPause(); try await quiet(p); check(d.said[2] == "start " + n[0], "Play starts the same song again")
            p.run("play toggle"); try await until(p) { p.paused }; d.goes(to: 99.9); await p.poll()?.value; try await rest(0.3); check(p.paused && p.list.at == 0 && log.isEmpty, "paused, it waits")
            d.fails = true; p.run("play next"); try await until(p) { p.message != nil }; try await quiet(p); check(p.playing?.id == p.tracks[0].id && p.list.at == 0, "a next song that can't be started: the old one stays") }
        do { forget(); let p = Player(), d = Deck(); dress(p, d); p.chooser.library = { { [] } }; p.chooser.more(); try await quiet(p)
            check(p.list.rows.isEmpty && p.chooser.note != nil, "an empty library has no list: \(p.chooser.note ?? "-")"); p.playPause(); try await quiet(p); try await rest(0.1); check(!p.busy, "Play has nothing to start")
            p.play(songs: [album[0]]); try await until(p) { p.playing != nil }; d.goes(to: 99.9); await p.poll()?.value; d.ends(); try await until(p) { !p.busy }; check(!p.busy && d.said == ["start album0.wav"] && p.startsAt(p.tracks[0]) == 0, "a song without a library ends in silence, and starts anew the next time: \(d.said)") }
        do { let (p, d) = try await on(); p.chooser.library = { { Thread.sleep(forTimeInterval: 0.3); return library } }; p.remove(folder: dir.path); p.run("play next")
            check(p.playing?.id == p.tracks[0].id && p.busy, "Next before there is a next song: this one plays on"); try await until(p) { d.said.count == 2 && p.starting == nil }
            check(p.list.at == 1 && log.count == 1, "until it is found: \(d.said)")
            p.remove(folder: dir.path); p.run("play next"); p.stop(); try await quiet(p); try await rest(0.4); check(!p.busy && d.said.last == "stop", "Stop meanwhile: nothing starts") }

        // Pause while the next song is looked for: this one is silent at once, and that one waits.
        do { let (p, d) = try await on(); p.chooser.library = { { Thread.sleep(forTimeInterval: 0.3); return library } }; p.remove(folder: dir.path); p.run("play next"); p.playPause()
            check(!p.plays, "Pause while the next song is looked for"); try await until(p) { p.list.at == 1 && p.starting == nil }; check(p.paused && d.said[1] == "pause", "it waits: \(d.said)")
            p.playPause(); try await until(p) { !p.paused }; check(p.plays && p.list.at == 1, "until Play") }

        // Nothing to choose from: it is asked once, not for ever. A station isn't taken for a song that made no sound. Next pressed again while it waits is one skip.
        do { forget(); let p = Player(), d = Deck(); dress(p, d); nonisolated(unsafe) var read = 0; p.chooser.library = { { read += 1; return [] } }
            p.playPause(); try await rest(0.5); check(read <= 2 && p.list.question == nil && !p.busy, "an empty library is looked through once: \(read)") }
        do { let (p, _) = try await on(), t = Track(Station(id: "1", name: "x", url: URL(string: "http://127.0.0.1:9/x")!)), n = p.list.at; p.ask = { _ in ["ok": true] }; p.asked += 1; p.starting = t
            await p.done(p.asked, nil) { p.list.gave([t]) }; try await rest(0.2); check(p.list.at == n && p.starting == nil, "a station whose sound isn't there yet: the list doesn't go on") }
        do { let (p, _) = try await on(); p.chooser.library = { { Thread.sleep(forTimeInterval: 0.3); return library } }; p.remove(folder: dir.path)
            for _ in 0..<3 { p.run("play next") }; try await quiet(p); try await until(p) { p.list.at == 1 }; check(log.count == 1, "Next pressed three times while it waits is one skip: \(log)") }
        // A new list that was being made when the player ended is made after a restart, with the same number.
        do { let (p, _) = try await on(), n = names(p); p.chooser.library = { { Thread.sleep(forTimeInterval: 0.5); return library } }; p.chooser.choose(.shuffle)
            let q = Player(), d = Deck(), dice = p.list.dice; dress(q, d); check(q.list.unfinished && names(q) == n, "a new list that wasn't finished"); q.chooser.more(); try await quiet(q)
            check(names(q) != n && !q.list.unfinished && q.list.dice == dice && !(Player().list.unfinished), "is made after the restart, once"); try await quiet(p) }
        // ETA answers while an album is on its way that then can't be started.
        do { var l = ETAList(); let t = album.map(Track.init), q = l.ask(.shuffle, fresh: false)!; func eta(_ i: Int) -> ETAList.Row { .init(track: Track(URL(fileURLWithPath: library[i].path)), from: .mix(.shuffle)) }
            _ = l.take([eta(0), eta(1)], for: q); l.plays(l.rows[0].id); l.gave([l.rows[0].track]); let old = l, new = l.ask(.shuffle, fresh: true)!; let i = l.choose(t, from: 0); l.plays(l.rows[i].id)
            _ = l.take([eta(2), eta(3)], for: new); l.back(to: old)
            check(l.rows.map(\.track.url.lastPathComponent) == ["s0.wav", "s2.wav", "s3.wav"] && l.at == 0, "its answer stays: \(l.rows.map(\.track.title))") }

        // The add-on is asked with what was played and skipped. Until it answers, the library is shuffled.
        do { forget(); let p = Player(), d = Deck(), exe = dir.appendingPathComponent("suggests"), told = dir.appendingPathComponent("told.json"); dress(p, d)
            try "#!/bin/sh\ncat > '\(told.path)'\nsleep 0.3\necho '{\"version\":1,\"songs\":[\((10..<18).map { "{\"path\":\"\(library[$0].path)\"\($0 == 10 ? ",\"why\":[\"same_genre\",\"new\"]" : "")}" }.joined(separator: ","))]}'\n".write(to: exe, atomically: true, encoding: .utf8); chmod(exe.path, 0o755)
            func asked() -> [String: Any] { (try? Data(contentsOf: told)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] } ?? [:] }
            p.chooser.addOn = { exe }; p.chooser.library = { { Array(library[40...]) } }; p.chooser.more()
            try await until(p) { !p.list.rows.isEmpty }; check(p.list.rows.count == 25 && p.list.question?.mood == .balanced, "the shuffle fills the list first")
            let first = p.tracks[0]; try await quiet(p)
            check(names(p) == [first.url.lastPathComponent] + (10..<18).map { "s\($0).wav" } && p.chooser.note == nil && asked()["mood"] as? String == "balanced" && asked()["seed"] as? String == first.url.path && asked()["played"] as? [String] == [first.url.path], "then the engine's songs come, after the one they go by: \(names(p))")
            check(p.list.rows[1].why == [.genre] && p.list.rows[2].why.isEmpty, "why only where the engine says it")
            p.playPause(); try await quiet(p); p.run("play next"); try await quiet(p); p.run("play next"); try await quiet(p)
            check(((asked()["feedback"] as? [[String: Any]])?.compactMap { $0["event"] as? String }) == ["skip", "skip"] && (asked()["played"] as? [String])?.last == library[11].path && Set(names(p)).count == names(p).count, "it hears of the skips, and no song comes twice: \(asked())")
            let one = asked()["seed_rng"] as? Int; check(one != nil && one == p.list.dice && (try? JSONDecoder().decode(ETAList.self, from: UserDefaults.standard.data(forKey: "etaList")!))?.dice == one, "the engine's number is kept with the list, so that a restart asks with the same one")
            let n = names(p), said = d.said; p.chooser.refresh(); p.chooser.refresh(); check(p.list.renews, "a new list is being made"); let q = p.list.question; p.chooser.refresh(); check(p.list.question == q, "asked again meanwhile, it stays one")
            try await quiet(p); check(!p.list.renews && asked()["seed_rng"] as? Int != one && d.said == said && Array(names(p)[...p.list.at!]) == Array(n[...p.list.at!]), "it has another number, and the song that plays isn't touched")
            p.chooser.choose(.calm); try await quiet(p); check(asked()["mood"] as? String == "calm" && p.playing?.url.path == library[11].path && d.said.count == 3, "another mood: what plays isn't touched")
        }
        // A small library, whose songs have to come again.
        do { forget(); let p = Player(), d = Deck(); dress(p, d); p.chooser.library = { { Array(library[..<3]) } }; p.chooser.more(); try await quiet(p); p.playPause(); try await quiet(p)
            for _ in 0..<8 { p.run("play next"); try await quiet(p) }
            check(p.list.at == 8 && p.player != nil && zip(names(p), names(p).dropFirst()).allSatisfy { $0 != $1 }, "three songs go on for ever, none twice in a row: \(names(p))") }
        // Files that never answer don't hold up the next question.
        do { let (p, _) = try await made(), pipe = dir.appendingPathComponent("hangs.wav"), n = names(p); mkfifo(pipe.path, 0o600)
            p.chooser.library = { { [MixSong(path: pipe.path, title: "", artist: "", album: "", genre: "", bpm: nil)] } }; p.chooser.choose(.shuffle); try await rest(0.2)
            check(names(p) == n, "until there is an answer the list stays"); try FileHandle(forUpdating: pipe).close() }

        for seed: UInt64 in [3, 17, 4242] { try await random(seed, dir, check) }
        forget()
    }

    /// Random clicks while songs end and answers are slow. Whatever happens: no song is cut off unless somebody asked for another one, what plays is what the list says, and the list's next song follows.
    @MainActor static func random(_ start: UInt64, _ dir: URL, _ check: (Bool, String) -> Void) async throws {
        var seed = start; func r(_ n: Int) -> Int { seed = seed &* 6364136223846793005 &+ 1442695040888963407; return Int((seed >> 33) % UInt64(n)) }
        for k in ["etaList", "etaMood", "lastPlayed", "lastPlace"] { UserDefaults.standard.removeObject(forKey: k) }
        let library = try songs(dir), p = Player(), d = Clock(), lag = [0, 5, 60][r(3)] * 1000; d.slow = [0, 0.02, 0.08][r(3)]
        p.watched = true; p.ask = { d.ask($0) }; p.send = { d.send($0, $1) }
        p.chooser.library = { { usleep(UInt32(lag)); return library } }; p.chooser.addOn = { throw SuggestAddon.Failure.missing }
        func open() -> Int { (0..<2048).filter { fcntl(Int32($0), F_GETFD) >= 0 }.count }
        func rest(_ s: Double) async throws { try await Task.sleep(for: .seconds(s)) }
        func good(_ ok: Bool, _ what: @autoclosure () -> String) { if !ok { print(d.log.suffix(40).joined(separator: "\n")); check(false, "seed \(start): " + what()) } }
        let polls = Task { @MainActor in while !Task.isCancelled { p.poll(); try? await Task.sleep(for: .milliseconds(200)) } }
        p.chooser.more(); while p.list.rows.isEmpty { try await rest(0.01) }
        let were = open(); var followed = 0
        p.playPause()
        for _ in 0..<6 {
            for _ in 0..<(1 + r(5)) {
                try await rest(Double(r(30)) / 100)
                let op = r(12); d.l.withLock { d.log.append("--- \(op)"); d.may += 1 }
                switch op {
                case 0...4: if p.player != nil { p.run("play next") }
                case 5: if p.player != nil { p.run("play prev") }
                case 6: if p.player != nil { p.run("play toggle"); try await rest(0.1); if p.paused { p.run("play toggle") } }
                case 7, 8: p.chooser.choose(.shuffle)
                case 9: p.play(row: r(p.tracks.count))
                case 10: let i = r(60); p.play(songs: library[i ..< i + 3].map { URL(fileURLWithPath: $0.path) }, from: r(3))
                default: p.stop(); try await rest(0.05); p.playPause()
                }
            }
            for _ in 0..<200 { try await rest(0.02); if p.starting == nil, p.loading == 0, p.list.question == nil { break } }
            try await rest(0.3); if p.paused { p.run("play resume") }
            p.message = nil; d.l.withLock { d.may = 0 }
            if d.plays == nil, !p.busy { p.playPause(); try await rest(0.3) }
            for _ in 0..<2 {   // now nobody clicks: each song plays to its end, and the one below it follows
                var was = d.plays; for _ in 0..<100 where was == nil || p.starting != nil || p.playing?.url.lastPathComponent != was || p.list.question != nil { try await rest(0.01); was = d.plays }
                guard let was, let at = p.list.at, p.tracks[at].url.lastPathComponent == was, let f = p.list.following else { if d.plays == nil || p.playing?.url.lastPathComponent != d.plays { continue }; good(false, "\(d.plays ?? "-") plays, the list is at \(p.list.at.map { p.tracks[$0].title } ?? "-")"); break }
                let want = p.tracks[f].url.lastPathComponent, till = Date(timeIntervalSinceNow: 4)
                while d.plays == was, till > Date() { try await rest(0.005) }
                var now = d.plays; while now == nil, till > Date() { try await rest(0.005); now = d.plays }
                good(now == want, "after \(was) came \(now ?? "nothing"), not \(want)"); followed += 1
            }
            good(d.l.withLock { d.cut }.isEmpty, "cut off: \(d.cut)")
        }
        p.stop(); polls.cancel(); await p.moving?.value; try await rest(0.5)
        good(open() <= were, "files are left open: \(were), \(open())")
        check(followed > 6, "random clicks, seed \(start): \(followed) songs followed as the list says, and none was cut off")
    }
}
