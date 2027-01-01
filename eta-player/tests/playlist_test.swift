// SPDX-License-Identifier: MIT
// The player: what is sent to it, where a song goes on, and this Mac's own outputs. ETA's list is in list_test.swift. Run by mac/App/build.mk (test-app), after ETAPlayer.swift's model.

func release(_ s: String) { let fd = open(s, O_RDWR | O_NONBLOCK); usleep(700_000); close(fd) }

@main struct PlaylistTest {
    @MainActor static func main() async throws {
        for k in ["etaList", "etaMood", "lastPlayed", "lastPlace", "output", "outputName", "convert", "rates", "volume", "precise", "crossfeed x", "filter x"] { UserDefaults.standard.removeObject(forKey: k) }   // left by a run that failed
        _ = NSApplication.shared
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-playlist-\(getpid())")
        try FileManager.default.createDirectory(at: dir.appendingPathComponent("@eaDir"), withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir); for k in ["etaList", "etaMood", "playlist", "lastPlayed", "lastPlace"] { UserDefaults.standard.removeObject(forKey: k) } }
        func file(_ name: String) -> String { let p = dir.appendingPathComponent(name).path; FileManager.default.createFile(atPath: p, contents: Data()); return p }
        func real(_ p: String) -> String { realpath(p, nil).map { r in defer { free(r) }; return String(cString: r) } ?? p }
        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        func wait(_ what: String, _ done: () -> Bool) async throws {
            for _ in 0..<100 where !done() { try await Task.sleep(nanoseconds: 100_000_000) }
            check(done(), what)
        }

        /// Half a second.
        func sound(_ name: String) throws -> URL {
            func le(_ n: Int, _ size: Int) -> [UInt8] { (0..<size).map { UInt8(n >> (8 * $0) & 255) } }
            let head: [[UInt8]] = [Array("RIFF".utf8), le(36 + 44100, 4), Array("WAVEfmt ".utf8), le(16, 4), le(1, 2), le(1, 2), le(44100, 4), le(88200, 4), le(2, 2), le(16, 2), Array("data".utf8), le(44100, 4)]
            let u = dir.appendingPathComponent(name); try Data(Array(head.joined()) + [UInt8](repeating: 0, count: 44100)).write(to: u); return u
        }
        let a = file("a.wav"), c = file("c.wav")

        // Dropped: songs play right away, and folders go on to the library. The list stays as it is.
        let (d1, d2, none) = ("drop/b", "drop/a", "drop/none")
        for d in [d1 + "/2nd album", d2, none] { try FileManager.default.createDirectory(at: dir.appendingPathComponent(d), withIntermediateDirectories: true) }
        _ = [file(d1 + "/1.wav"), file(d1 + "/2nd album/1.wav"), file(d2 + "/1.wav"), file(none + "/notes.txt")]
        let link = dir.appendingPathComponent("link")
        try FileManager.default.createSymbolicLink(at: link, withDestinationURL: dir.appendingPathComponent(d2))
        do { let s = Player(); s.ask = { _ in ["ok": true] }; s.send = { f, _ in f.forEach { close($0.fd) }; return nil }
            var got: [[URL]] = []
            s.take([dir.appendingPathComponent(d1), dir.appendingPathComponent(none), link]) { got.append($0) }
            try await wait("a drop is read") { s.loading == 0 }
            check(got.map { $0.map(\.path) } == [[d1, d2].map { real(dir.appendingPathComponent($0).path) }], "the library gets the folders with music by their real paths: \(got)")
            check(s.list.rows.isEmpty && s.message == nil && !s.busy, "and nothing plays")
            s.take([dir.appendingPathComponent(none)]) { got.append($0) }
            try await wait("a folder without music says so") { s.loading == 0 && s.message == Player.noMusic }
            check(got.count == 1, "and the library doesn't get it") }

        // Two albums asked for quickly: the first one's file hangs, and must not start after the second.
        let r = Player(), late = file("late.wav")
        var two = [late, a].map { Track(URL(fileURLWithPath: $0)) }
        for i in two.indices { two[i].playable = true }
        unlink(late); mkfifo(late, 0o600)
        nonisolated(unsafe) var sent: [String] = []
        r.ask = { _ in ["ok": true] }   // never the service that runs here
        r.send = { files, start in sent.append(files[start].name); files.forEach { close($0.fd) }; return nil }
        r.list = ETAList(two)
        r.play(row: 0); r.playPause(); r.play(row: 1)
        await Task.detached { release(late); release(late) }.value; try await Task.sleep(nanoseconds: 500_000_000)
        check(sent == ["a.wav"], "only the song asked for last starts: \(sent)")

        // The song that plays is known by what was sent, not by its place or its file's name.
        func plays(_ i: Int, _ track: String) { r.status = ["player": ["state": "playing", "index": i, "track": track]] }
        r.list = ETAList(["x/01.wav", "y/01.wav", "y/02.wav"].map { n in try? FileManager.default.createDirectory(at: dir.appendingPathComponent(n).deletingLastPathComponent(), withIntermediateDirectories: true); var t = Track(URL(fileURLWithPath: file(n))); t.playable = true; return t })
        let (x1, y1, y2) = (r.tracks[0], r.tracks[1], r.tracks[2])
        plays(1, "01.wav"); r.play(row: 1)
        check(r.playing?.id != y1.id, "a song that was asked for doesn't play yet")
        try await wait("it is sent") { sent.count == 2 }; try await Task.sleep(nanoseconds: 200_000_000)
        plays(2, "01.wav"); check(r.playing?.id == y1.id && r.list.at == 1, "the song that plays")
        let fresh = Player(); fresh.list = ETAList([x1, y1, y2])
        fresh.status = ["player": ["state": "playing", "index": 1, "track": "01.wav"]]; check(fresh.playing == nil, "two files of that name: no guess")
        fresh.status = ["player": ["state": "playing", "index": 1, "track": "02.wav"]]; check(fresh.playing?.id == y2.id, "one of that name is it")

        // Play after Stop: the song that was stopped.
        let z = Player()
        nonisolated(unsafe) var began: [Int] = [], commands: [String] = []
        z.send = { files, start in began.append(start); files.forEach { close($0.fd) }; return nil }
        z.ask = { if $0.hasPrefix("play") { usleep(200_000); commands.append($0) }; return ["ok": true] }
        z.list = ETAList((0..<4).map { _ in var t = Track(URL(fileURLWithPath: a)); t.playable = true; return t })
        func now(_ i: Int) { z.status = ["player": ["state": "playing", "index": i + 1, "position_s": 8.0, "duration_s": 9.0]] }
        func sends(_ n: Int, _ what: String) async throws { try await wait(what) { began.count == n && !z.busy } }
        check(!z.busy && z.list.following == 0, "nothing was played: the first one is next")
        z.play(row: 1)
        check(z.busy, "a song on its way can be stopped")
        try await sends(1, "the song is sent")
        now(2); z.stop()
        check(!z.busy && z.stopped?.id == z.tracks[2].id, "a song was stopped")
        z.playPause()
        check(z.busy && began.count == 1 && commands.isEmpty, "Play right after Stop waits for the stop")
        try await sends(2, "and then starts the song")
        check(began == [1, 2] && commands == ["play stop", "play seek 8.0"], "the stopped one, without a toggle, from where it was: \(began) \(commands)")
        z.play(row: 3); z.stop()
        check(z.stopped?.id == z.tracks[3].id && z.list.at == 3 && !z.busy, "a song stopped on its way is the one to play again")
        try await Task.sleep(nanoseconds: 500_000_000)
        check(began.count == 2, "and it doesn't start by itself")

        // The song that played last shows after Stop and after a restart, and Play starts it.
        do {
            let one = try sound("last one.wav"), two = try sound("last two.wav"), wav = try Data(contentsOf: one)
            nonisolated(unsafe) var sent: [[String]] = [], slow = 0.0, said: [String] = []
            func fresh(_ songs: [URL]? = nil) -> Player {   // none: as after a restart
                if let songs { UserDefaults.standard.set(try? JSONEncoder().encode(ETAList(songs.map(Track.init))), forKey: "etaList") }
                let p = Player(); sent = []; said = []
                p.send = { files, start in sent.append([files[start].name]); files.forEach { if $0.fd >= 0 { close($0.fd) } }; return nil }
                p.ask = { if $0.hasPrefix("play") { usleep(UInt32(slow * 1e6)); said.append($0) }; return ["ok": true] }
                return p
            }
            UserDefaults.standard.removeObject(forKey: "lastPlayed")
            let p = fresh([one, two]); check(p.tracks.map(\.url) == [one, two], "two songs")
            check(p.shown == nil && !p.away, "nothing was ever played")
            p.list.gave(p.tracks); p.status = ["player": ["state": "playing", "index": 2, "track": "last two.wav"]]
            check(p.shown?.url == two, "the song that plays shows")
            p.status = ["player": ["state": "playing", "index": 9, "track": "x.wav"]]; check(p.shown == nil, "not the last one while something unknown plays")
            p.status = [:]; check(p.shown?.url == two && p.list.at == 1, "at its end it stays")
            p.list.gave(p.tracks); p.status = ["player": ["state": "playing", "index": 1, "track": "last one.wav", "position_s": 0.3]]; p.stop(); await p.moving?.value
            check(p.shown?.url == one && !p.busy, "after Stop it stays, too")
            let q = fresh()
            check(q.shown?.url == one && q.shown?.seconds == 0.5 && !q.busy, "and after a restart, with its length")
            check(q.shown.map { q.startsAt($0) } == 0.3, "and where it was")
            q.playPause(); try await wait("Play starts it there") { sent == [["last one.wav"]] && said == ["play seek 0.3"] }
            let r = fresh([two])
            r.playPause(); try await wait("a list without it: it takes the place of what was chosen before and plays, from there too") { sent == [["last one.wav"]] && said == ["play seek 0.3"] && r.tracks.map(\.url) == [one] }
            r.list.gave(r.tracks); r.status = ["player": ["state": "playing", "index": 1, "track": "last one.wav", "position_s": 0.6]]; r.stop(); await r.moving?.value   // of a longer file, whose name this one has by now
            let short = fresh([one])   // a file that got shorter
            check(short.shown.map { short.startsAt($0) } == 0, "its old place is behind its end")
            short.playPause(); try await wait("it plays from its start") { sent == [["last one.wav"]] && !short.busy }; check(said.isEmpty, "without a jump: \(said)")
            try FileManager.default.removeItem(at: one)
            let t = fresh(); try await wait("its disk is away: name and length stay") { t.away && t.shown?.title == "last one" && t.shown?.seconds == 0.5 }
            t.playPause(); try await wait("Play says so") { t.message?.hasPrefix("last one can't be reached") == true && !t.busy }
            check(sent.isEmpty, "and starts nothing else")
            try wav.write(to: one); t.reach(); try await wait("the disk is back") { !t.away }

            // Quitting: comes back once the output is given back, but doesn't wait for ever.
            t.list.gave(t.tracks); t.status = ["player": ["state": "playing", "index": 1, "track": "last two.wav"]]; slow = 0.3
            await t.stop(within: 4); check(said == ["play stop"] && !t.busy, "quitting waits for the stop")
            t.status = ["player": ["state": "playing", "index": 1, "track": "last two.wav"]]; slow = 2; let from = Date()
            await t.stop(within: 0.3); check(from.timeIntervalSinceNow > -1.5, "but not for one that hangs")
            try await wait("which ends") { said.count == 2 }
            UserDefaults.standard.removeObject(forKey: "lastPlayed")
        }

        // Quick clicks while the service or the NAS is slow: the last one counts. The service here is one with a state.
        final class Slow: @unchecked Sendable {
            let l = NSLock(); var log: [String] = [], at = -1, sending = 0.0, stops: [Double] = [], fails = false, refuseSeek = false, pos = 0.0, state = "playing", link = "STREAMING"   // link: to the receiver
            func ask(_ c: String) -> [String: Any] {
                if c == "play stop" { let d = l.withLock { stops.isEmpty ? 0 : stops.removeFirst() }; usleep(UInt32(d * 1e6)); l.withLock { log.append("stop"); at = -1 } }
                else if c.hasPrefix("play ") {
                    let refuse = l.withLock { () -> Bool in
                        log.append(String(c.dropFirst(5)))
                        if c == "play resume" { state = "playing" }
                        if c == "play pause" || c == "play toggle" && state == "playing" { state = "paused" } else if c == "play toggle" { state = "playing" }
                        if c.hasPrefix("play seek ") {
                            if refuseSeek { return true }
                            pos = Double(c.dropFirst(10)) ?? -1
                        }
                        return false
                    }
                    if refuse { return ["ok": false, "error": "can't seek"] }
                }
                return l.withLock { c == "status" && at >= 0 ? ["ok": true, "live": true, "state": link, "player": ["state": state, "index": at + 1, "position_s": pos, "duration_s": 99.0]] : ["ok": true, "live": true] }
            }
            func send(_ f: [(name: String, fd: Int32)], _ i: Int) -> String? { f.forEach { close($0.fd) }; usleep(UInt32(sending * 1e6)); return l.withLock { if fails { return "no" }; log.append("start \(i)"); (at, pos, state) = (i, 0, "playing"); return nil } }
        }
        func clicked() async throws -> (Player, Slow) {
            for k in ["etaList", "lastPlace"] { UserDefaults.standard.removeObject(forKey: k) }; let p = Player(), s = Slow(); p.watched = true; p.send = { s.send($0, $1) }; p.ask = { s.ask($0) }
            try await Task.sleep(nanoseconds: 100_000_000); p.list = ETAList((0..<4).map { var t = Track(URL(fileURLWithPath: file("row \($0).wav"))); t.playable = true; return t }); return (p, s)
        }
        func pause(_ s: Double) async throws { try await Task.sleep(nanoseconds: UInt64(s * 1e9)) }
        func hears(_ p: Player, _ s: Slow, _ at: Double, _ state: String = "playing") async { s.l.withLock { (s.pos, s.state) = (at, state) }; await p.poll()?.value }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); try await pause(0.2); p.stop(); try await pause(0.8)
            check(s.log == ["start 2", "stop"] && !p.busy && p.list.at == 2, "Stop while a song is handed over stops it: \(s.log)") }
        do { let (p, s) = try await clicked(); p.play(row: 1); try await pause(0.3); s.stops = [0.5, 0]; p.stop(); p.play(row: 2); p.stop(); p.play(row: 3); try await pause(1)
            check(s.log.last == "start 3" && s.at == 3, "a slow stop doesn't end the song after the next one: \(s.log)"); p.stop(); p.stop(); check(p.list.at == 3 && p.stopped?.id == p.tracks[3].id, "Stop twice forgets nothing") }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); p.stop(); s.fails = true; p.playPause(); try await pause(0.4)
            check(!p.busy && p.stopped?.id == p.tracks[2].id, "a Play that failed starts the same song again") }
        do { let (p, s) = try await clicked(), pipe = dir.appendingPathComponent("album.wav"); mkfifo(pipe.path, 0o600); p.play(songs: [pipe], from: 0)
            check(p.busy, "an album that is still being read can be stopped"); p.stop(); check(!p.busy, "and is, at once"); p.message = nil
            await Task.detached { release(pipe.path) }.value; try await wait("an album from the NAS is read") { p.loading == 0 }
            check(p.message == nil && !p.busy && s.log == ["stop"], "it doesn't start after a Stop") }   // it can't be played: play(row:) would say so
        do { let (p, s) = try await clicked(); s.sending = 0.2; p.play(row: 2); p.play(row: 2); try await pause(0.1); p.play(row: 2); try await pause(0.8)
            check(s.log == ["start 2"] && p.playing?.id == p.tracks[2].id, "a double or triple click starts a song once: \(s.log)") }
        do { let (p, _) = try await clicked(), n = p.tracks.count, two = try ["one", "two"].map { try sound("album \($0).wav") }; p.play(songs: two, from: 1); p.play(songs: two, from: 1)
            try await wait("both clicks' albums are read") { p.loading == 0 }; try await wait("it plays") { p.starting == nil && p.playing?.url == two[1] }; check(p.tracks.map(\.url) == two && n == 4, "an album clicked twice is in the list once, in place of what was chosen before") }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); p.playTo(nil); await p.moving?.value
            check(s.log == ["start 2", "stop"] && !p.busy && p.stopped?.id == p.tracks[2].id, "Play To another output stops the song, and Play starts it again there: \(s.log)") }

        // A song goes on where it was, whatever stopped it.
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.stop()
            check(p.shown.map { p.startsAt($0) } == 42, "its place shows after Stop"); p.playPause(); try await pause(0.3)
            check(s.log == ["start 2", "stop", "start 2", "seek 42.0"], "Play goes on there: \(s.log)")
            await hears(p, s, 0); check(p.startsAt(p.tracks[2]) == 42, "not yet there, the service says 0: that is no place")
            s.at = 1; await hears(p, s, 0, "loading"); check(p.startsAt(p.tracks[2]) == 42, "nor has the next song one while it loads")
            s.at = 2; await hears(p, s, 60); check(abs(Player().startsAt(p.tracks[2]) - 60) < 5, "without a Stop, as after a crash, it is a few seconds off at most")
            s.log = []; p.playTo(nil); p.playPause(); try await pause(0.3); check(s.log == ["stop", "start 2", "seek 60.0"], "Play To another output: it goes on there: \(s.log)")
            p.stop(); try await pause(0.2); s.log = []; s.sending = 0.4; p.playPause(); try await pause(0.2); p.stop(); try await pause(0.8)
            check(s.log == ["start 2", "seek 60.0", "stop"] && !p.busy && s.at == -1, "Stop while it is handed over comes after the jump: \(s.log)") }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.play(row: 1); try await pause(0.3); p.stop(); p.playPause(); try await pause(0.3)
            check(s.log == ["start 2", "start 1", "stop", "start 1"], "another song starts at its start, and doesn't get the place of the one before: \(s.log)")
            await hears(p, s, 50); s.at = -1; await p.poll()?.value; p.playPause(); try await pause(0.3)
            check(s.log.suffix(2) == ["start 1", "seek 50.0"], "a service that died in the middle of a song: \(s.log)")
            p.play(row: 3); try await pause(0.3); await hears(p, s, 98); s.at = -1; await p.poll()?.value; try await pause(0.3)   // ETA looks for a next song, and has no library here
            check(!p.busy && p.startsAt(p.tracks[3]) == 0 && Player().startsAt(p.tracks[3]) == 0, "a song that ended by itself has no place")
            p.playPause(); try await pause(0.3); check(s.log.last == "start 3", "and starts anew: \(s.log)") }
        do { let (p, s) = try await clicked(), pipe = dir.appendingPathComponent("asked before.wav"); mkfifo(pipe.path, 0o600); p.play(row: 2); try await pause(0.3); await hears(p, s, 42)
            p.play(songs: [pipe], from: 0); p.play(row: 2); await Task.detached { release(pipe.path) }.value; try await wait("an album was read meanwhile") { p.loading == 0 }
            check(s.log == ["start 2"] && p.message == nil && p.playing?.id == p.tracks[2].id, "the song that plays, asked for again, plays on: \(s.log)")
            await hears(p, s, 43, "paused"); p.play(row: 2); try await pause(0.3); check(s.log == ["start 2", "resume"] && !p.paused, "and when it was paused, too: \(s.log)")
            s.link = "READY"; await hears(p, s, 44); s.log = []; p.play(row: 2); try await pause(0.3); check(s.log == ["start 2", "seek 44.0"], "another computer took the receiver: the song takes it back, and goes on: \(s.log)")
            await hears(p, s, 45, "paused"); s.log = []; p.play(row: 2); try await pause(0.3); check(s.log == ["resume"], "paused, it needs no new start for that: \(s.log)") }
        do { let (p, s) = try await clicked()
            var dsd = Track(url: URL(fileURLWithPath: file("row 4.dsf")), title: "Row 4", artist: "", format: "DSD64")
            dsd.seconds = 90; dsd.playable = true; p.list = ETAList(p.tracks + [dsd])
            p.play(row: 4); try await pause(0.3); await hears(p, s, 12); p.stop()
            check(p.startsAt(p.tracks[4]) == 12, "a DSD song keeps its place")
            p.playPause(); try await pause(0.3)
            check(s.log.suffix(2) == ["start 4", "seek 12.0"], "and goes on there, like any other song: \(s.log)") }
        do { let (p, s) = try await clicked(); s.refuseSeek = true
            p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.stop(); s.log = []
            p.playPause(); try await pause(0.3)
            check(s.log.contains("start 2") && s.at == 2 && p.busy, "if the place can't be found, the song still starts: \(s.log)") }
        do { let (p, s) = try await clicked(); p.watched = false; p.play(row: 1); try await pause(0.5); check(p.player != nil && s.at == 1, "a song that starts with the window hidden is noticed") }

        // Pause while a song is on its way: the last press counts, whenever it comes.
        func comes(_ p: Player, _ s: Slow, _ row: Int, _ state: String, _ what: String) async throws {
            try await pause(0.9)
            check(s.at == row && s.state == state && p.starting == nil && p.paused == (state == "paused") && p.plays != p.paused && p.playing?.id == p.tracks[row].id && p.message == nil, "\(what): \(s.log) \(s.state) \(p.message ?? "")")
        }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); check(p.plays, "a song on its way has a Pause button"); try await pause(0.1); p.playPause(); check(!p.plays, "which works")
            try await comes(p, s, 2, "paused", "Pause while the first song loads: it waits at its start"); check(s.pos == 0, "at its start")
            p.playPause(); try await comes(p, s, 2, "playing", "until Play") }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); try await pause(0.1); p.playPause(); p.playPause()
            try await comes(p, s, 2, "playing", "Pause, then Play before it has loaded: it plays") }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.stop(); try await pause(0.2); s.sending = 0.4
            p.playPause(); try await pause(0.1); p.run("play pause"); try await comes(p, s, 2, "paused", "a media key or the phone pauses it too"); check(s.pos == 42, "and it waits at its place: \(s.pos)") }
        for (first, second) in [(0.0, 0.1), (0.1, 0.1), (0.1, 0.6), (0.6, 0.1)] { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2)
            try await pause(first); p.run("play pause"); try await pause(second); p.run("play pause"); try await comes(p, s, 2, "paused", "Pause twice is Pause, after \(first) and \(second) s more") }
        do { let (p, s) = try await clicked(); p.play(row: 1); try await pause(0.3); p.moving = Task { _ = try? await pause(0.4) }; p.play(row: 2); try await pause(0.1); p.playPause()
            try await comes(p, s, 2, "paused", "Pause while an old song still plays is for the new one"); check(s.log.starts(with: ["start 1", "pause", "start 2"]), "and the old one is silent before that: \(s.log)") }
        do { let (p, s) = try await clicked(); p.play(row: 1); try await pause(0.3); p.moving = Task { _ = try? await pause(0.4) }; p.play(row: 2); try await pause(0.1); p.playPause(); p.playPause()
            try await comes(p, s, 2, "playing", "and Play again lets the new one play") }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); try await pause(0.1); p.run("play pause"); p.play(row: 2); try await comes(p, s, 2, "playing", "a click on the paused song is Play") }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); try await pause(0.1); p.run("play pause"); p.play(row: 3); try await pause(0.4); try await comes(p, s, 3, "playing", "another song after Pause plays") }
        do { let (p, s) = try await clicked(); s.sending = 0.4; p.play(row: 2); try await pause(0.1); p.run("play pause"); p.stop(); try await pause(0.9)
            check(!p.busy && s.at == -1 && s.log.last == "stop", "Stop after Pause stops it: \(s.log)") }
        for old in [false, true] { let (p, s) = try await clicked(), pipe = dir.appendingPathComponent("read \(old).wav"); mkfifo(pipe.path, 0o600)
            if old { p.play(row: 1); try await pause(0.3) }
            p.play(songs: [dir.appendingPathComponent("last one.wav"), pipe], from: 0); p.playPause()
            await Task.detached { release(pipe.path) }.value; try await wait("an album is read after Pause") { p.loading == 0 }
            try await comes(p, s, old ? 2 : 0, "paused", "it waits too" + (old ? ", and the old song is silent" : "")); check(!old || s.log.starts(with: ["start 1", "pause"]), "at once: \(s.log)")
            p.playPause(); try await comes(p, s, old ? 2 : 0, "playing", "until Play") }
        do { let (p, s) = try await clicked(); p.play(songs: [dir.appendingPathComponent("last one.wav")], from: 0); try await pause(0.4); p.stop(); await p.moving?.value
            let q = Player(); q.watched = true; q.send = { s.send($0, $1) }; q.ask = { s.ask($0) }; s.sending = 0.4
            q.playPause(); q.playPause(); try await pause(0.9); check(q.paused && s.state == "paused" && q.playing?.title == "last one", "after a restart the last song waits as well: \(s.log)") }
        UserDefaults.standard.removeObject(forKey: "etaList")

        let t0 = Date(), same = sideBySide(Array(0..<64)) { i -> Int in usleep(50_000); return i }
        check(same == Array(0..<64) && -t0.timeIntervalSinceNow < 1.5, "64 slow answers take the time of a few, in order")
        check(Etad.opened([URL(fileURLWithPath: a), dir.appendingPathComponent("none.wav")]).map { $0.fd >= 0 } == [true, false], "a missing file keeps its place")

        // An output of this Mac: the second process, played here by a script that answers as Output.c does.
        let fake = dir.appendingPathComponent("fake"), told = dir.appendingPathComponent("told").path
        try """
        #!/bin/sh
        while IFS= read -r l; do
            echo "$l" >> '\(told)'
            case "$l" in
            status) echo '{"ok":true,"stuck":false,"trouble":"","trouble_at":0,"volume":0.500,"exact":true,"player":{"state":"playing","track":"a.wav","index":1,"count":2,"format":"S24_3","rate":96000,"dsd_rate":0,"dop":false,"position_s":1.0,"duration_s":9.0,"bit_perfect":true}}';;
            "play stop") exit 0;;
            *) echo '{"ok":true}';;
            esac
        done
        """.write(to: fake, atomically: true, encoding: .utf8)
        chmod(fake.path, 0o755)
        let h = Here()
        h.program = fake
        check(h.device == nil && h.ask("play pause")["ok"] as? Bool == false, "no output of this Mac until one is chosen")
        h.choose(.init(id: "x", name: "My DAC"))
        check(h.play([URL(fileURLWithPath: a), URL(fileURLWithPath: c)], start: 1) == nil, "songs go to the second process")
        let st = h.state()
        check(st.player?["index"] as? Int == 2 && st.player?["format"] as? String == "24-bit packed" && st.volume == 0.5, "its answer reads like etad's: \(st)")
        let next = h.ask("play next")["ok"] as? Bool == true, heard = try String(contentsOfFile: told, encoding: .utf8)
        check(next && heard == "play convert on\nplay files 1\t\(a)\t\(c)\nstatus\nplay next\n", "commands arrive as they are: \(heard)")
        _ = h.ask("play stop")
        check(h.state().trouble.hasPrefix("My DAC: ") && h.state().player == nil, "one that ends is noticed: \(h.state().trouble)")
        check(Here().device?.name == "My DAC", "the choice is remembered")
        h.choose(nil)
        check(Here().device == nil, "and so is going back to a receiver")
        h.choose(.init(id: "x", name: "My DAC"))
        h.convert(true)
        UserDefaults.standard.set(40.0, forKey: "volume")
        try "".write(toFile: told, atomically: true, encoding: .utf8)
        _ = h.play([URL(fileURLWithPath: a)], start: 0); _ = h.play([URL(fileURLWithPath: a)], start: 0); h.setVolume(); h.convert(false)
        UserDefaults.standard.removeObject(forKey: "volume")
        let words = try String(contentsOfFile: told, encoding: .utf8)
        check(words == "play volume 40\nplay convert on\nplay files 0\t\(a)\nplay files 0\t\(a)\nplay volume 40\nplay convert off\n", "to convert or not is said once at the start, and when it changes: \(words)")
        UserDefaults.standard.set(false, forKey: "filter x"); h.filter(); h.choose(.init(id: "x", name: "My DAC"))
        let bassOff = try String(contentsOfFile: told, encoding: .utf8).hasSuffix("play filter off\n")
        try "".write(toFile: told, atomically: true, encoding: .utf8)
        _ = h.play([URL(fileURLWithPath: a)], start: 0)
        check(try bassOff && String(contentsOfFile: told, encoding: .utf8).hasPrefix("play filter off\n"), "the ETA Filter, switched off, is off before the next first song too")
        UserDefaults.standard.removeObject(forKey: "filter x")
        Here.choose(96000, "x"); h.rate()
        check(Here.rate("x") == 96000 && Here.rate("y") == 0, "a sample rate is remembered for its own output")
        h.choose(.init(id: "x", name: "My DAC"))
        try "".write(toFile: told, atomically: true, encoding: .utf8)
        _ = h.play([URL(fileURLWithPath: a)], start: 0)
        let first = try String(contentsOfFile: told, encoding: .utf8)
        check(first.hasPrefix("play only 96000\n"), "and said before the first song: \(first)")
        UserDefaults.standard.removeObject(forKey: "rates")
        var f = Feed(); f.on = true; f.pick("strong"); f.keep("x")
        check(Feed.of("x") == f && !Feed.of("y").on && f.command == "play feed 4.500 700 280", "crossfeed is remembered for its own output: \(f.command)")
        f.hz = 900; f.keep("x"); f = Feed.of("x"); check(f.mode == "custom" && f.command == "play feed 4.500 900 280", "a preset with values of one's own, of an earlier version, is Custom: \(f.mode) \(f.command)")
        f.pick("low"); f.keep("x"); f = Feed.of("x"); check(f.shown == "low" && f.command == "play feed 9.500 700 280", "Low: \(f.command)")
        f.pick("custom"); check(f.command == "play feed 4.500 900 280", "Custom comes back with its own values: \(f.command)")
        f.on = false; check(f.shown == "off" && f.mode == "custom" && f.command == "play feed off", "Off keeps the mode"); f.on = true
        for (old, now) in [("light", "low"), ("mono", "medium")] {   // as an earlier version kept them, without own
            UserDefaults.standard.set(Data(#"{"on":true,"mode":"\#(old)","db":\#(old == "light" ? 9.5 : 6),"hz":700,"us":280,"res":1,"src":1}"#.utf8), forKey: "crossfeed x")
            let was = Feed.of("x"); check(was.on && was.mode == now, "\(old) of an earlier version: \(was.mode)")
        }
        f.pick("strong"); f.keep("x")
        f.mode = "resistor"; check(f.command == "play feed 6.021 0 0", "a resistor at first: \(f.command)"); f.res = 6; f.src = 0; check(f.command == "play feed 120.000 0 0", "a resistor of 1 MΩ behind 1 Ω: \(f.command)")
        h.choose(.init(id: "x", name: "My DAC"))
        try "".write(toFile: told, atomically: true, encoding: .utf8)
        _ = h.play([URL(fileURLWithPath: a)], start: 0)
        let fed = try String(contentsOfFile: told, encoding: .utf8)
        check(fed.hasPrefix("play feed 4.500 700 280\n"), "and said before the first song: \(fed)")
        UserDefaults.standard.removeObject(forKey: "crossfeed x")
        check(Here.dsd([44100, 96000]) == [] && Here.dsd([176400]) == [64] && Here.dsd([192000, 384000]) == [64, 128], "DSD where DoP fits")
        h.choose(nil)

        // The output goes away: its message says "press play", which has to start the same song.
        let says = dir.appendingPathComponent("says"), ends = dir.appendingPathComponent("ends")
        func say(_ trouble: Int, _ player: String) throws { try #"{"ok":true,"stuck":false,"trouble":"\#(trouble > 0 ? "My DAC isn't connected." : "")","trouble_at":\#(trouble),"volume":0.5,"exact":true,"player":\#(player)}"#.appending("\n").write(to: says, atomically: true, encoding: .utf8) }
        try "#!/bin/sh\nwhile IFS= read -r l; do case \"$l\" in status) cat '\(says.path)';; *) echo \"$l\" >> '\(told)'; echo '{\"ok\":true}';; esac; done\n".write(to: ends, atomically: true, encoding: .utf8)
        chmod(ends.path, 0o755)
        let ourOwn = Here.shared.program
        Here.shared.program = ends; Here.shared.choose(.init(id: "x", name: "My DAC"))
        do { let (p, _) = try await clicked(), on = #"{"state":"playing","track":"row 2.wav","index":2,"count":4,"format":"S16","rate":44100,"position_s":1.0,"duration_s":9.0}"#; try say(0, on); p.play(row: 2)
            try await wait("a song plays on this Mac's output") { p.playing?.id == p.tracks[2].id && p.starting == nil }
            try say(5, "null"); await p.poll()?.value
            check(p.message == "My DAC isn't connected." && !p.busy && p.stopped?.id == p.tracks[2].id, "the output is gone: Play starts the same song again")
            try "".write(toFile: told, atomically: true, encoding: .utf8); try say(5, on); p.playPause(); try await wait("it is back") { p.playing?.id == p.tracks[2].id && p.starting == nil }
            let words = try String(contentsOfFile: told, encoding: .utf8); check(words.hasPrefix("play files 2\t") && words.hasSuffix("\nplay seek 1.0\n"), "from where it was: \(words)")
            p.play(row: 2); try await pause(0.3); check(try String(contentsOfFile: told, encoding: .utf8) == words, "asked for again, it plays on here too")
            p.message = nil; try say(6, "null"); p.play(row: 1); try await wait("it is still gone") { p.message != nil && !p.busy }
            check(p.stopped?.id == p.tracks[1].id, "also a song that never began") }
        Here.shared.choose(nil); Here.shared.program = ourOwn
        print("this Mac's outputs:", Here.all().map { ($0.name, Here.rates($0.id)) })

        // What isn't bit-perfect plays too, and is called what it is.
        func made(_ how: String, _ name: String) throws -> Track {
            let from = dir.appendingPathComponent("two.wav"), to = dir.appendingPathComponent(name)
            if !FileManager.default.fileExists(atPath: from.path) {
                func le(_ v: Int, _ n: Int) -> Data { Data((0..<n).map { UInt8(v >> (8 * $0) & 255) }) }
                let pcm = Data((0..<44_100 * 4).map { UInt8(truncatingIfNeeded: $0 / 64) })
                let parts: [Data] = [Data("RIFF".utf8), le(36 + pcm.count, 4), Data("WAVEfmt ".utf8), le(16, 4), le(1, 2), le(2, 2), le(44_100, 4), le(176_400, 4), le(4, 2), le(16, 2), Data("data".utf8), le(pcm.count, 4), pcm]
                try Data(parts.joined()).write(to: from)
            }
            let c = Process(); c.executableURL = URL(fileURLWithPath: "/usr/bin/afconvert"); c.arguments = how.split(separator: " ").map(String.init) + [from.path, to.path]
            try c.run(); c.waitUntilExit(); return Track(to)
        }
        let kinds = [("-f m4af -d aac", "x.m4a", "AAC 44.1"), ("-f WAVE -d LEF32", "f.wav", "WAV float/44.1"), ("-f WAVE -d LEI16 -c 1", "m.wav", "WAV 16/44.1 mono"), ("-f WAVE -d LEI16", "s.wav", "WAV 16/44.1")]
        for (how, name, format) in kinds { let t = try made(how, name); check(t.playable && t.format == format, "\(name) plays: \(t.format)") }
        let wma = URL(fileURLWithPath: "../tests/tagged.wma"), w = Track(wma)   // run in mac/
        check(w.playable && w.format == "WMA 44.1" && w.title == "Lattice" && w.artist == "Odalys" && w.album == "Ember" && abs(w.seconds - 2) < 0.1, "WMA plays, with its tags: \(w.format), \(w.title)")
        check(audioFiles([wma]).count == 1, "and is music in a folder")
        var pro = try Data(contentsOf: wma)
        let kind = pro.range(of: Data([0x61, 1, 2, 0, 0x44, 0xAC]))!.lowerBound, pro_ = dir.appendingPathComponent("pro.wma")
        pro[kind] = 0x62; try pro.write(to: pro_)
        check(!Track(pro_).playable && Track(pro_).format == "WMA Pro", "WMA Pro doesn't, and says so: \(Track(pro_).format)")
        r.list = ETAList([try made(kinds[0].0, "y.m4a")])
        r.status = ["player": ["format": "24-bit packed", "rate": 44_100, "track": "y.m4a", "bit_perfect": false]]
        check(r.quality == "Not bit-perfect · AAC 44.1", "never called bit-perfect: \(r.quality ?? "-")")
        r.status = ["player": ["format": "16-bit", "rate": 44_100, "track": "y.m4a", "bit_perfect": false, "to_rate": 44_100, "to_bits": 24, "loud": 40]]
        check(r.quality == "Volume 40 % · Dithered to 24-bit / 44.1 kHz", "the volume is shown: \(r.quality ?? "")")
        r.status = ["player": ["format": "16-bit", "rate": 44_100, "track": "s.wav", "bit_perfect": false, "plain": true]]
        check(r.quality?.lowercased().contains("perfect") == false, "a Mac's own speakers: only the format: \(r.quality ?? "-")")
        r.status = ["player": ["format": "16-bit", "rate": 44_100, "track": "y.m4a", "bit_perfect": true]]
        check(r.quality == "Bit-perfect · 16-bit / 44.1 kHz", "and what is, still is")
        r.status = ["player": ["format": "16-bit", "rate": 44_100, "track": "s.wav", "bit_perfect": false, "crossfeed": true, "to_rate": 44_100, "to_bits": 24]]
        check(r.quality == "Crossfeed · Dithered to 24-bit / 44.1 kHz", "crossfeed on its way to a receiver: \(r.quality ?? "-")")
        r.status = ["player": ["format": "24-bit", "rate": 44_100, "track": "y.m4a", "bit_perfect": false, "filter": true, "to_rate": 44_100, "to_bits": 24]]
        check(r.quality == "AAC · ETA Filter · Dithered to 24-bit / 44.1 kHz", "the ETA Filter shows: \(r.quality ?? "-")")
        r.status = ["player": ["format": "24-bit packed", "rate": 88_200, "track": "d.dsf", "dsd_rate": 11_289_600, "dop": false, "bit_perfect": false]]
        check(r.quality == "DSD256 · Converted to PCM, 24-bit / 88.2 kHz", "DSD for a DAC that takes none: \(r.quality ?? "-")")

        // The crossfeed switch: what it is set to shows at once, for a receiver and for an output of this Mac, and each has its own.
        for k in ["convert", "crossfeed x", "crossfeed receiver"] { UserDefaults.standard.removeObject(forKey: k) }
        let away = Player(); var said: [String] = []
        away.ask = { if $0.hasPrefix("play feed") { said.append($0) }; return ["ok": true, "crossfeed": "off"] }
        away.status = ["crossfeed": "off"]
        let there = Crossfeed.shared.of(away)
        check(!there.wrappedValue.on, "off at first")
        there.wrappedValue.on = true
        check(there.wrappedValue.on, "on before the service answers")
        try await Task.sleep(for: .milliseconds(500))
        check(said == ["play feed 6.000 700 280"], "a receiver's is said to the service, once: \(said)")
        try await Task.sleep(for: .milliseconds(2200))
        check(!there.wrappedValue.on, "and then what the service says counts")

        // The switch in the bar: crossfeed, dither and the DSD mode together, and off, as ETA is when it is new.
        let chosen = ["modes dither", "modes dsd", "modes dsd x", "modes filter x", "dsp off x", "dsp off receiver", "rates"]
        for k in chosen { UserDefaults.standard.removeObject(forKey: k) }
        var asks = Set<String>()
        let one = NSLock()   // each command comes on a thread of its own
        away.ask = { c in if c != "status", c != "peers", c != "interfaces" { one.withLock { _ = asks.insert(c) } }; return ["ok": true] }
        away.status = ["crossfeed": "off", "dither": "auto", "dsd": "auto"]
        let cross = Crossfeed.shared
        check(!cross.modes(away), "the modes are off at first")
        cross.setModes(away, true)
        check(cross.modes(away), "on at once")
        try await Task.sleep(for: .milliseconds(400))
        check(asks == ["play feed 6.000 700 280", "dither on", "dsd auto"], "on: crossfeed and dither: \(asks)")
        try await Task.sleep(for: .milliseconds(2200))   // what On asked for counts for 2 s: only then DoP, chosen elsewhere
        away.status = ["crossfeed": "6 700 280", "dither": "on", "dsd": "dop"]; asks = []
        cross.setModes(away, false)
        try await Task.sleep(for: .milliseconds(400))
        check(asks == ["play feed off", "dither off", "dsd auto"], "off: nothing changes the sound any more, and lossy songs get no dither either: \(asks)")
        away.status = ["crossfeed": "off", "dither": "off", "dsd": "auto"]; asks = []
        cross.setModes(away, true)
        try await Task.sleep(for: .milliseconds(400))
        check(asks == ["play feed 6.000 700 280", "dither on", "dsd dop"], "on again: the DSD mode chosen before: \(asks)")
        try await Task.sleep(for: .milliseconds(2200))
        away.status = ["crossfeed": "off", "dither": "on", "dsd": "auto"]
        check(cross.modes(away), "dither alone counts as on")
        let rows = cross.effects(away)
        check(rows.map(\.id) == ["crossfeed", "dither", "dsd", "eta filter"] && rows[1].on && rows[1].value == "On" && !rows[3].ready && rows[3].value == "Coming soon", "the DSP window: each effect of a receiver, dither on, the ETA Filter not there yet: \(rows.map(\.id))")
        asks = []
        if case .choice(let now, _) = rows[1].control { now.wrappedValue = "off" }
        try await Task.sleep(for: .milliseconds(300))
        check(asks == ["dither off"], "its dither menu tells the service: \(asks)")

        // Off right after On: the status is still from before both, and Off counts all the same.
        try await Task.sleep(for: .milliseconds(2200))
        for k in chosen { UserDefaults.standard.removeObject(forKey: k) }
        away.status = ["crossfeed": "off", "dither": "auto", "dsd": "auto"]
        cross.setModes(away, true); try await Task.sleep(for: .milliseconds(300)); asks = []
        cross.setModes(away, false); try await Task.sleep(for: .milliseconds(300))
        check(asks.isSuperset(of: ["play feed off", "dither off"]) && !cross.modes(away), "off right after on: \(asks)")
        // Dither that the user had switched off stays off.
        try await Task.sleep(for: .milliseconds(2200))
        away.status = ["crossfeed": "6 700 280", "dither": "off", "dsd": "auto"]; asks = []
        cross.setModes(away, false); try await Task.sleep(for: .milliseconds(300))
        let quiet: Set = ["play feed off", "dither off", "dsd auto"]
        check(asks == quiet, "off doesn't bring dither back: \(asks)")
        // Off again asks for the same, whatever the status says, and forgets nothing.
        asks = []
        cross.setModes(away, false); try await Task.sleep(for: .milliseconds(300))
        check(asks == quiet && !cross.modes(away), "off twice is off: \(asks)")
        away.status = ["crossfeed": "off", "dither": "off", "dsd": "auto"]; try await Task.sleep(for: .milliseconds(2200)); asks = []
        cross.setModes(away, false); try await Task.sleep(for: .milliseconds(300))
        check(asks == quiet, "also when the service says that all is off: \(asks)")
        for k in chosen { UserDefaults.standard.removeObject(forKey: k) }
        away.status = ["crossfeed": "6 700 280", "dither": "on", "dsd": "dop"]; try await Task.sleep(for: .milliseconds(2200))
        cross.setModes(away, false); cross.setModes(away, false); try await Task.sleep(for: .milliseconds(300)); asks = []
        cross.setModes(away, true); try await Task.sleep(for: .milliseconds(300))
        check(asks == ["play feed 6.000 700 280", "dither on", "dsd dop"], "on after two offs: all that was chosen: \(asks)")
        // A slow service: what On asks for doesn't arrive after what Off asks for.
        var order: [String] = []
        let quick = away.ask
        away.ask = { c in if ["dither on", "play feed 6.000 700 280", "dsd dop"].contains(c) { usleep(300_000) }; one.withLock { order.append(c) }; return ["ok": true] }
        cross.setModes(away, true); try await Task.sleep(for: .milliseconds(100)); cross.setModes(away, false)
        try await Task.sleep(for: .milliseconds(1800))
        let came = ["play feed", "dither", "dsd"].map { w in one.withLock { order.last { $0.hasPrefix(w) } } ?? "-" }
        check(came == ["play feed off", "dither off", "dsd auto"], "on, then off within a second, ends as off: \(came)")
        away.ask = quick

        // Radio: a queue of one without an end. Pause is Stop, and Play comes back to the station, not to the playlist.
        let air = Player(); air.ask = { _ in ["ok": true] }
        let jazz = Station.jazz88, other = Station(id: "2", name: "Salt/Pine", url: URL(string: "http://127.0.0.1:9/x")!, place: "Berlin", codec: "MP3")
        UserDefaults.standard.removeObject(forKey: "stations"); Stations.shared.mine = [other]
        air.status = ["ok": true]; air.play(other)
        check(air.message?.contains("too old") == true && air.starting == nil, "an older service for the receiver can't play it, and says so")
        air.message = nil
        check(!air.radio("play toggle"), "without a station a command is the player's")
        air.list.gave([Track(other, format: "MP3 44.1", song: "Rope and Tide")])
        air.status = ["ok": true, "live": true, "player": ["index": 1, "track": "Salt/Pine", "state": "playing", "position_s": 5.0, "duration_s": 0.0, "bit_perfect": false, "format": "24-bit packed", "rate": 44100]]
        check(air.playing?.title == "Rope and Tide" && air.playing?.artist == "Salt/Pine" && air.song == "Rope and Tide" && air.quality == "Not bit-perfect · MP3 44.1", "the song, then the station, and what it is")
        check(Track(jazz).title == "Jazz 88.3 KSDS" && Track(other).url.lastPathComponent == "Salt-Pine", "without a song: the station and its place")
        check(air.radio("play seek 9") && air.radio("play resume") && air.busy && !air.radio("play volume 40"), "it can't be wound, and the volume is the player's")
        check(air.radio("play pause") && air.player == nil && air.stopped?.station == other, "pause stops it")
        air.status = ["ok": true, "live": true]; air.playPause()
        check(air.starting?.station == other && air.busy, "and Play connects again")
        air.stop(); check(!air.busy, "Stop while it connects")
        air.playPause(); check(air.starting?.station == other, "a mark that went is no choice: Play connects again"); air.stop()

        // A station's news counts while it is on, also when an album that can't be played was asked for, and no longer.
        func tuned(_ p: Player, _ s: Slow) async -> Int {   // as after `.ready`, but without the directory and the pipe: its news comes from here
            p.play(other); p.radio?.stream.stop(); p.radio?.ready = true; p.list.gave([Track(other)]); p.starting = nil; s.l.withLock { s.at = 0 }; await p.poll()?.value
            check(p.playing?.station == other, "a station plays"); return p.asked
        }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.stop(); try await pause(0.2); _ = await tuned(p, s); await hears(p, s, 60); s.log = []
            p.play(row: 2); try await pause(0.3); check(s.log == ["start 2", "seek 42.0"] && p.playing?.id == p.tracks[2].id, "after the radio a song goes on where it was: \(s.log)") }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); await hears(p, s, 42); p.stop(); try await pause(0.2); s.log = []
            p.play(other); try await pause(0.2)
            check(!s.log.contains(where: { $0.hasPrefix("seek") }), "Play on the radio connects to what is on now, without a jump: \(s.log)")
            p.radio?.stream.stop(); p.stop() }
        let bad = [URL(fileURLWithPath: c)]   // an empty file
        do { let (p, s) = try await clicked(), mine = await tuned(p, s); p.play(songs: bad, from: 0)
            try await wait("an album whose song can't be played") { p.message?.hasPrefix("c: ") == true }
            p.radio(other, mine, .title("Blue")); p.radio(other, mine, .lost)
            check(p.playing?.title == "Blue" && p.waiting && s.log.isEmpty, "the station plays on, with its titles")
            p.radio(other, mine, .over("gone")); check(p.message == "Salt/Pine: gone" && p.player == nil && p.stopped?.station == other, "and says why it ends")
            p.radio(other, mine, .lost); check(!p.waiting, "nothing is heard of it after that") }
        do { let (p, _) = try await clicked(); p.play(other); p.play(songs: bad, from: 0); check(p.radio?.stream == nil, "a station that still connects gives way to an album at once")
            try await wait("which can't be played") { p.message != nil }; check(!p.busy, "and nothing goes on without a Stop button") }
        do { let (p, s) = try await clicked(), mine = await tuned(p, s), pipe = dir.appendingPathComponent("later.wav"); mkfifo(pipe.path, 0o600); p.play(songs: [pipe], from: 0)
            p.radio(other, mine, .over("gone")); check(p.opening == p.asked, "a station that ends while an album is read doesn't keep it from playing")
            await Task.detached { release(pipe.path) }.value; try await wait("it is read") { p.loading == 0 } }
        do { let (p, s) = try await clicked(); p.play(row: 2); try await pause(0.3); p.play(other); p.radio(other, p.asked, .over("gone"))
            check(p.message == "Salt/Pine: gone" && p.starting == nil && p.playing?.id == p.tracks[2].id && s.log == ["start 2"], "a station that isn't there leaves the song before it alone: \(s.log)")
            p.stop(); p.play(other); p.radio(other, p.asked, .over("gone")); check(!p.busy && p.stopped?.station == other, "with nothing before it, it is what Play tries again")
            p.starting = p.tracks[1]; check(p.named(other, "MP3 44.1").station == other, "a station that is handed over late isn't called like the song asked for since") }

        // Paused, a station has no player, but the media keys are still its. Paused by `eta`, the player still has it.
        do { let (p, s) = try await clicked(); _ = await tuned(p, s)
            p.run("play pause"); check(p.player == nil && p.quiet?.station == other, "a paused station is still there for the media keys")
            p.run("play pause"); check(!p.busy, "pausing it twice changes nothing")
            p.run("play toggle"); check(p.starting?.station == other && p.quiet?.station == other, "the same key connects again")
            p.run("play toggle"); check(!p.busy && p.quiet?.station == other, "and pauses it on its way")
            p.run("play resume"); check(p.starting?.station == other, "Play connects too")
            p.stop(); check(p.quiet == nil && p.stopped?.station == other, "after Stop the keys are others'") }
        // Its pipe to this Mac's own output goes with it, also when nobody has opened it yet: the second process would wait for it.
        func pipes() -> Int { ((try? FileManager.default.contentsOfDirectory(atPath: NSTemporaryDirectory())) ?? []).filter { $0.hasPrefix("eta-radio-") }.count }
        Here.shared.program = ends; Here.shared.choose(.init(id: "x", name: "My DAC")); try say(0, "null")
        do { let (p, _) = try await clicked(), were = pipes(); p.play(other); p.radio?.stream.stop(); p.radio(other, p.asked, .ready("MP3 44.1"))
            try await wait("a station is handed over") { pipes() == were + 1 && p.starting == nil }
            p.stop(); check(pipes() == were, "stopped before its sound comes, a station leaves no pipe") }
        Here.shared.choose(nil); Here.shared.program = ourOwn
        for press in ["toggle", "resume", "Play in the window"] { let (p, s) = try await clicked(); _ = await tuned(p, s); p.status["player"] = ["state": "paused", "index": 1]
            p.run("play pause"); check(p.paused, "paused from outside, it stays paused")
            if press.count > 6 { p.playPause() } else { p.run("play \(press)") }
            check(p.starting?.station == other, "and plays again: \(press)"); p.stop() }
        UserDefaults.standard.removeObject(forKey: "stations")

        UserDefaults.standard.set(false, forKey: "convert"); Here.shared.choose(.init(id: "x", name: "My DAC"))
        let ours = Player(); ours.ask = { _ in ["ok": true] }
        let own = Crossfeed.shared.of(ours)
        check(ours.here?.id == "x" && !own.wrappedValue.on, "an output's own is off")
        own.wrappedValue.on = true
        check(own.wrappedValue.on && Feed.of("x").on && UserDefaults.standard.bool(forKey: "convert"), "its first click counts, and turns on Convert When Needed")
        own.wrappedValue.on = false
        check(!own.wrappedValue.on && !Feed.of("x").on, "and off again")
        UserDefaults.standard.set(["x": 128], forKey: "rates")
        check(cross.modes(ours), "an output's DSD counts as on")
        cross.setModes(ours, false); try await Task.sleep(for: .milliseconds(300))
        check(Here.rate("x") == 0 && UserDefaults.standard.bool(forKey: "convert"), "off: its own sample rate, and Convert When Needed stays")
        cross.setModes(ours, true); try await Task.sleep(for: .milliseconds(300))
        check((UserDefaults.standard.dictionary(forKey: "rates") as? [String: Int])?["x"] == 128 && cross.of(ours).wrappedValue.on, "on: DSD and crossfeed are back")
        let here = cross.effects(ours)
        check(here.map(\.id) == ["crossfeed", "dither", "volume", "rate", "eta filter"] && here[3].value == "DSD128" && here[1].on, "an output's DSP window: its dither is on with crossfeed, and its DSD shows: \(here.map(\.value))")

        // The ETA Filter: off until its switch is used, also with a lossy song. Each output keeps its switch.
        cross.of(ours).wrappedValue.on = false   // the checks before left it on, and Crossfeed.shared remembers it without its default
        for k in ["convert", "crossfeed x", "filter x", "rates"] { UserDefaults.standard.removeObject(forKey: k) }
        let lossy: [String: Any] = ["player": ["format": "24-bit", "rate": 44_100, "to_rate": 176_400, "to_bits": 24, "filter": true, "filter_installed": true]], untouched: [String: Any] = ["player": ["format": "24-bit", "rate": 44_100, "to_rate": 176_400, "to_bits": 24, "filter": false, "filter_installed": true]], bass = cross.filter(ours)
        func row(_ id: String) -> Effect { cross.effects(ours).first { $0.id == id }! }
        ours.status = ["player": ["format": "16-bit", "rate": 44_100, "filter": false, "filter_installed": false]]
        check(row("eta filter").value == "Coming soon" && !row("eta filter").ready, "without the add-on, the row says that the ETA Filter is coming soon")
        ours.status = ["player": ["format": "16-bit", "rate": 44_100, "filter": false, "filter_installed": true]]
        check(!bass.wrappedValue && !cross.filtering(ours) && !row("eta filter").on && row("eta filter").ready && !row("dither").on, "off at first, with a lossless song")
        check(!cross.dithering(ours) && !cross.modes(ours), "and the bar's button is dark")
        ours.status = ["player": ["format": "24-bit", "rate": 44_100, "to_rate": 44_100, "to_bits": 24, "filter": false, "filter_installed": false]]
        check(row("dither").on && cross.dithering(ours) && !cross.filtering(ours) && cross.modes(ours), "a lossy song without the add-on: plain dither, which lights the button")
        ours.status = untouched
        check(!bass.wrappedValue && !cross.filtering(ours) && !row("eta filter").on && row("eta filter").ready && row("eta filter").value == "Off" && row("dither").on, "and with it: the filter is ready, and off")
        cross.setModes(ours, false); cross.setModes(ours, true); try await Task.sleep(for: .milliseconds(2300))
        check(!bass.wrappedValue && Here.filter("x") == nil && cross.of(ours).wrappedValue.on, "all effects off and on again doesn't switch it on")
        cross.of(ours).wrappedValue.on = false
        bass.wrappedValue = true; ours.status = lossy
        check(bass.wrappedValue && cross.filtering(ours) && row("eta filter").on && cross.modes(ours), "switched on, it runs")
        bass.wrappedValue = false
        check(!bass.wrappedValue && !cross.filtering(ours) && Here.filter("x") == false && Here.filter("y") == nil, "switched off, it is off at once, for this output")
        bass.wrappedValue = true
        check(bass.wrappedValue && cross.filtering(ours) && Here.filter("x") == true, "and on")
        ours.status = [:]
        check(bass.wrappedValue && !cross.filtering(ours) && !row("eta filter").on, "its light is on only while it changes the sound")
        check(row("eta filter").ready && row("eta filter").value == "On", "and its switch stays when nothing plays")
        func dsd(_ dop: Bool) -> [String: Any] { ["player": ["format": "24-bit packed", "rate": dop ? 176_400 : 88_200, "dsd_rate": 2_822_400, "dop": dop, "bit_perfect": dop, "to_rate": 0]] }
        ours.status = dsd(false); check(cross.dithering(ours) && row("dither").on, "DSD made into PCM gets dither, which lights the button")
        ours.status = dsd(true); check(!cross.dithering(ours) && !row("dither").on, "as DoP it doesn't")
        UserDefaults.standard.set(false, forKey: "convert"); ours.status = lossy
        check(!bass.wrappedValue && !cross.filtering(ours), "never without Convert When Needed")
        bass.wrappedValue = true
        check(bass.wrappedValue && UserDefaults.standard.bool(forKey: "convert"), "which it turns on")
        ours.status = [:]
        // Off is off (ETA#275): the ETA Filter, dither, crossfeed and the sample rate, whatever the status still says. It stays so when ETA Player starts again, until something is turned on.
        for k in ["convert", "crossfeed x", "filter x", "rates"] { UserDefaults.standard.removeObject(forKey: k) }
        cross.of(ours).wrappedValue.on = true; bass.wrappedValue = true
        UserDefaults.standard.set(["x": 96000], forKey: "rates"); ours.status = lossy
        check(cross.modes(ours), "with all of them on, so is the switch")
        cross.setModes(ours, false); try await Task.sleep(for: .milliseconds(2300))   // longer than what was asked for counts
        check(!cross.modes(ours) && !cross.filtering(ours) && !bass.wrappedValue && !cross.of(ours).wrappedValue.on, "off with a lossy song: the button is dark, the filter and crossfeed are off")
        check(Here.rate("x") == 0, "and songs keep their own sample rate")
        let again = Crossfeed()   // as after a restart
        check(!again.modes(ours) && !again.filtering(ours), "off after a restart too")
        cross.setModes(ours, true); try await Task.sleep(for: .milliseconds(300))
        check(cross.modes(ours) && bass.wrappedValue && cross.of(ours).wrappedValue.on && Here.rate("x") == 96000, "on: all that was chosen is back")
        cross.setModes(ours, false); cross.setModes(ours, false); cross.setModes(ours, true); cross.setModes(ours, false); try await Task.sleep(for: .milliseconds(2300))
        check(!cross.modes(ours) && Here.off("x") && Here.chosen("x") == 0 && !bass.wrappedValue && !cross.of(ours).wrappedValue.on, "off, off, on, off at once: off")
        cross.setModes(ours, true); try await Task.sleep(for: .milliseconds(300))
        check(cross.modes(ours) && bass.wrappedValue && cross.of(ours).wrappedValue.on && Here.rate("x") == 96000, "and on still brings all of it back")
        for k in ["convert", "crossfeed x", "rates", "modes dsd x"] { UserDefaults.standard.removeObject(forKey: k) }
        cross.of(ours).wrappedValue.on = false; bass.wrappedValue = true; try await Task.sleep(for: .milliseconds(2300))
        check(cross.modes(ours), "the ETA Filter alone counts as on")
        cross.setModes(ours, false); check(!cross.modes(ours) && !cross.of(ours).wrappedValue.on, "so the switch turns it off, and not crossfeed on")
        Here.shared.choose(nil)
        away.status = lossy
        check(!cross.filtering(away) && !cross.filter(away).wrappedValue && cross.effects(away).last?.value == "Coming soon", "not on a receiver, where it is coming soon")
        for k in ["convert", "crossfeed x", "crossfeed receiver", "filter x"] + chosen { UserDefaults.standard.removeObject(forKey: k) }
        try await lists(dir, check)
    }
}
