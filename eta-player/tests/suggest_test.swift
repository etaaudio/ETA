// mac/App/MixShuffle.swift and SuggestAddon.swift: how ETA chooses, without the player; a script stands in for the add-on. make -C mac test-app
// SPDX-License-Identifier: MIT
import Foundation

struct Dice: RandomNumberGenerator {   // SplitMix64: the same numbers each time
    var s: UInt64
    mutating func next() -> UInt64 {
        s &+= 0x9E3779B97F4A7C15
        var z = s
        z = (z ^ (z >> 30)) &* 0xBF58476D1CE4E5B9; z = (z ^ (z >> 27)) &* 0x94D049BB133111EB
        return z ^ (z >> 31)
    }
}

@main struct Test {
    static var bad = 0
    static func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
    static let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-suggest-\(getpid())")

    static func main() {
        #if !canImport(Darwin)
        signal(SIGPIPE, SIG_IGN)   // on a Mac the add-on's pipe is told to make none
        #endif
        try! FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        moods(); taste(); shuffle(); heard(); addon()
        try? FileManager.default.removeItem(at: dir)
        print(bad == 0 ? "ok   how ETA chooses" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }

    static func moods() {
        ck("the moods", Mood.allCases.map(\.title) == ["Calm", "Balanced", "Energetic", "Shuffle library"])
        ck("shuffle needs no add-on", Mood.allCases.map(\.engine) == ["calm", "balanced", "energetic", nil])
    }

    static func song(_ path: String, _ artist: String = "", _ album: String = "", genre: String = "", bpm: Double? = nil) -> MixSong { MixSong(path: path, title: path, artist: artist, album: album, genre: genre, bpm: bpm) }
    static func near(_ a: Double, _ b: Double) -> Bool { abs(a - b) < 1e-9 }

    static func taste() {
        let all = [song("/j", genre: "Jazz; Fusion", bpm: 100), song("/r", genre: "Rock"), song("/fast", bpm: 151), song("/none")], byPath = Dictionary(uniqueKeysWithValues: all.map { ($0.path, $0) })
        func weight(_ e: [(String, Double?)], _ s: MixSong) -> Double { Taste(e.map { Outcome(path: $0, kind: $1.map { .skip(played: $0) } ?? .listen) }, in: byPath).weight(s) }
        let rock = song("/x", genre: " ROCK ;Pop"), jazz = song("/y", genre: "jazz"), fusion = song("/z", genre: "Fusion")
        ck("no events", weight([], rock) == 1)
        for (played, strength) in [(0.0, 1.0), (5, 1), (17.5, 0.55), (30, 0.1), (200, 0.1)] { ck("skipped after \(played) s", near(weight([("/r", played)], rock), 1 - 0.25 * strength)) }
        ck("the first genre counts", weight([("/j", 0)], jazz) == 0.75 && weight([("/j", 0)], fusion) == 1)
        ck("others don't", weight([("/r", 0)], jazz) == 1 && weight([("/r", 0)], song("/none")) == 1)
        ck("two in a row", near(weight([("/r", 17.5), ("/r", 17.5)], rock), 1 - 0.1375 * 2.5))
        ck("the row goes over genres", near(weight([("/j", 0), ("/r", 0)], rock), 1 - 0.375) && near(weight([("/none", 0), ("/gone", 0), ("/r", 0)], rock), 0.5))
        ck("no more than twice", near(weight([("/j", 0), ("/j", 0), ("/j", 0), ("/j", 0), ("/r", 0)], rock), 0.5))
        ck("no genre below 0.4", near(weight(Array(repeating: ("/r", 0), count: 9), rock), 0.4))
        ck("a listen takes half back", near(weight([("/r", 0), ("/r", nil)], rock), 0.875))
        ck("of the tempo, too", near(weight([("/fast", 0), ("/fast", nil)], song("/x", bpm: 200)), 0.875))
        ck("and ends the row", near(weight([("/r", 0), ("/none", nil), ("/r", 0)], rock), 0.5))
        for (bpm, w) in [(89.9, 1.0), (90, 0.75), (120, 0.75), (120.1, 1)] { ck("tempo \(bpm)", weight([("/j", 0)], song("/x", bpm: bpm)) == w) }
        ck("over 150", weight([("/fast", 0)], song("/x", bpm: 150)) == 1 && weight([("/fast", 0)], song("/x", bpm: 150.1)) == 0.75)
        ck("never silent", weight(Array(repeating: ("/j", 0), count: 9), song("/x", genre: "Jazz", bpm: 110)) == 0.2)
    }

    static func shuffle() {
        var dice = Dice(s: 7)
        func pick(_ n: Int, _ from: [MixSong], after: MixSong? = nil, used: Set<String> = [], _ events: [Outcome] = []) -> [MixSong] {
            Shuffle.pick(n, from: from, after: after, used: used, taste: Taste(events, in: Dictionary(uniqueKeysWithValues: from.map { ($0.path, $0) })), using: &dice)
        }
        func same(_ a: String, _ b: String) -> Bool { !a.isEmpty && a.lowercased() == b.lowercased() }
        func apart(_ s: [MixSong]) -> Bool { zip(s, s.dropFirst()).allSatisfy { !same($0.artist, $1.artist) && !same($0.album, $1.album) } }

        // 40 songs of 8 artists on 20 albums
        let forty = (0..<40).map { song("/\($0)", "\($0 % 2 == 0 ? "Artist" : "ARTIST") \($0 % 8)", "Album \($0 % 20)") }
        var count: [String: Int] = [:]
        for _ in 0..<4000 { count[pick(1, forty)[0].path, default: 0] += 1 }
        ck("the whole library, evenly", count.count == 40 && count.values.allSatisfy { (60...145).contains($0) })   // 100, -4.1 to +4.6 sigma
        ck("no song twice while there are others", (0..<200).allSatisfy { _ in Set(pick(25, forty).map(\.path)).count == 25 })
        ck("neighbours by another artist, on another album", (0..<200).allSatisfy { _ in let a = forty[Int.random(in: 0..<40, using: &dice)]; return apart([a] + pick(25, forty, after: a)) })
        let ultra = ["Bright Cartography", "Copper Fable", "Velvet Parallax"].map { song("/u/\($0)", $0, "Ultramarine") }
        let other = song("/o", "Velvet Parallax", "Atlas of Small Rooms")
        ck("the album alone counts", (0..<50).allSatisfy { _ in pick(1, ultra + [other], after: song("/away", "Bright Cartography", "ULTRAMARINE")) == [other] })
        ck("the artist alone counts", (0..<50).allSatisfy { _ in pick(1, [ultra[2], ultra[0]], after: other) == [ultra[0]] })
        let nameless = (0..<30).map { song("/n\($0)") }
        ck("without tags none is the same", Set(pick(30, nameless).map(\.path)).count == 30)
        ck("not what was used", Set(pick(10, nameless, used: Set(nameless.prefix(20).map(\.path))).map(\.path)) == Set(nameless.suffix(10).map(\.path)))
        ck("nor what plays", !(0..<200).contains { _ in pick(29, nameless, after: nameless[3]).contains(nameless[3]) })

        // Libraries that are too small
        let four = [song("/a", "Bright Cartography", "Atlas of Small Rooms"), song("/b", "Copper Fable", "Ultramarine"), song("/c", "Velvet Parallax", "C"), song("/d", "D", "D")]
        let round = pick(25, four, after: four[0], used: ["/a", "/b", "/c", "/d"])
        ck("a small one starts over", round.count == 25 && apart([four[0]] + round) && Set(round.prefix(4).map(\.path)).count >= 3)
        ck("each comes again in turn", four.allSatisfy { s in (5...8).contains(round.count { $0 == s }) })
        let one = (0..<6).map { song("/1/\($0)", "Bright Cartography", $0 < 3 ? "Atlas of Small Rooms" : "Ultramarine") }, by = pick(25, one, after: one[0])
        ck("one artist", by.count == 25 && zip([one[0]] + by, by).allSatisfy { $0 != $1 } && Set(by.prefix(5).map(\.path)).count == 5)
        ck("before the same artist, the same album", (0..<50).allSatisfy { _ in pick(1, [ultra[0], ultra[1], one[0]], after: ultra[0]) == [ultra[1]] })
        ck("before the same album, a song again", (0..<50).allSatisfy { _ in pick(1, ultra + [other], after: ultra[0], used: ["/o"]) == [other] })
        ck("two songs", pick(4, Array(four.prefix(2)), after: four[0]).map(\.path) == ["/b", "/a", "/b", "/a"])
        ck("one song", pick(5, [four[0]]) == [four[0]] && pick(5, [four[0]], after: four[0]) == [])
        ck("none", pick(5, []) == [] && pick(0, four) == [])

        // Skips
        let mixed = (0..<40).map { song("/\($0)", genre: $0 < 20 ? "Jazz" : "Rock") }
        let skips = Array(repeating: Outcome(path: "/0", kind: .skip(played: 1)), count: 9)   // jazz: 0.4 against 1
        let jazz = (0..<4000).count { _ in pick(1, mixed, skips)[0].genre == "Jazz" }
        ck("a skipped genre comes less often, but comes", (1010...1280).contains(jazz))   // 1143 +- 4.7 sigma

        let large = (0..<100_000).map { song("/large/\($0)", "Artist \($0 % 5000)", "Album \($0 % 9000)", genre: "Genre \($0 % 20)", bpm: Double(60 + $0 % 120)) }
        let taste = Taste([Outcome(path: "/large/1", kind: .skip(played: 1))], in: ["/large/1": large[1]]), start = Date()
        let got = Shuffle.pick(25, from: large, after: large[1], used: ["/large/2"], taste: taste, using: &dice), took = -start.timeIntervalSinceNow
        ck("100,000 songs, in \(took) s", got.count == 25 && apart(got) && took < 5)   // built with -O, as the app is
    }

    static func heard() {
        func say(_ at: Double, _ of: Double) -> String { if case .skip(let p) = Outcome(path: "/a", left: at, of: of).kind { "skipped \(p)" } else { "heard" } }
        ck("Next at the start and in the middle", say(0, 200) == "skipped 0.0" && say(179, 200) == "skipped 179.0")
        ck("Next near the end", say(197, 200) == "heard" && say(181, 200) == "heard")
        ck("a short song", say(16.5, 20) == "skipped 16.5" && say(17.5, 20) == "heard")
        ck("a length that isn't known", say(10, 0) == "skipped 10.0")
    }

    static func addon() {
        typealias Failure = SuggestAddon.Failure
        func fails(_ f: () throws -> Any) -> Failure? { do { _ = try f(); return nil } catch { return error as? Failure } }
        ck("what it says", [Failure.missing, .unsigned, .version, .library, .nothing, .failed].map(\.said) ==
           ["Mix needs ETA's add-on to pick songs that go together", "The suggestions add-on isn't signed by ETA", "The suggestions add-on needs an update", "Your library has no music that can be played now", "No suggestions for this song", "No suggestions right now"])

        // The answer
        func paths(_ s: String) -> Result<[String], Error> { Result { try SuggestAddon.songs(Data(s.utf8)).map(\.path) } }
        func got(_ s: String) -> [String]? { try? paths(s).get() }
        func not(_ s: String) -> Failure? { fails { try paths(s).get() } }
        ck("songs", got(#"{"version":1,"songs":[{"path":"/m/b.flac","why":1},{"path":"\/m\/\u00e4.flac"}],"more":{}}"#) == ["/m/b.flac", "/m/ä.flac"])
        ck("why, only what the engine says and this version knows", (try? SuggestAddon.songs(Data(#"{"version":1,"songs":[{"path":"/a","why":["same_genre","of_tomorrow","near_tempo"]},{"path":"/b","why":"same_genre"},{"path":"/c","why":[1]},{"path":"/d"}]}"#.utf8)))?.map(\.why) == [[.genre, .tempo], [], [], []])
        ck("only whole paths, each once", got(#"{"version":1,"songs":[{"path":"b"},{"path":"/a"},{"path":""},{"path":"/a"},{"path":3},{},null,{"path":"/c"}]}"#) == ["/a", "/c"])
        ck("another version", not(#"{"version":2,"songs":[{"path":"/a"}]}"#) == .version && not(#"{"version":"1.1"}"#) == .version && not(#"{"songs":[]}"#) == .version)
        ck("garbage", ["", "{", "[]", "Segmentation fault", #"{"version":1}"#, #"{"version":1,"songs":"/a"}"#].allSatisfy { not($0) == .failed })

        // Which one
        let folder = dir.appendingPathComponent("Add-ons"), exe = folder.appendingPathComponent("eta-suggest"), mine = dir.appendingPathComponent("mine"), input = dir.appendingPathComponent("input")
        try! FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        func put(_ script: String, _ at: URL? = nil, mode: mode_t = 0o755) { let at = at ?? exe; try! Data("#!/bin/sh\n\(script)\n".utf8).write(to: at); chmod(at.path, mode) }
        func find(_ env: [String: String] = [:], trusted: Bool = true) -> Result<URL, Error> { Result { try SuggestAddon.find(env, folder: folder, bundled: nil) { _ in trusted } } }
        func found(_ r: Result<URL, Error>) -> String? { (try? r.get())?.path }
        ck("none there", fails { try find().get() } == .missing)
        put("", mode: 0o644); ck("can't be started", fails { try find().get() } == .missing)
        put(""); ck("there", found(find()) == exe.path)
        ck("somebody else's", fails { try find(trusted: false).get() } == .unsigned)
        put("", mine); let env = ["ETA_SUGGEST_BIN": mine.path]
        ck("the one asked for", found(find(env)) == mine.path)
        ck("somebody else's, asked for", fails { try find(env, trusted: false).get() } == .unsigned)
        ck("asked for one that isn't there", fails { try find(["ETA_SUGGEST_BIN": "/nowhere/eta-suggest"]).get() } == .missing)

        // With the one that came with ETA Player
        let home = dir.appendingPathComponent("both"), app = dir.appendingPathComponent("ETA Player.app/Contents/Resources/Add-ons/eta-suggest")
        let own = home.appendingPathComponent("eta-suggest"), its = app.appendingPathComponent("eta-suggest")
        for d in [home, app] { try! FileManager.default.createDirectory(at: d, withIntermediateDirectories: true) }
        func says(_ v: String, _ talks: Int = 1) -> String { "[ \"$*\" = version ] || exit 2\necho '{\"version\":\(talks),\"engine\":\"\(v)\"}'" }
        func which(not: URL? = nil) -> Result<URL, Error> { Result { try SuggestAddon.find([:], folder: home, bundled: app) { $0.path != not?.path } } }
        ck("neither there", fails { try which().get() } == .missing)
        put(says("0.2.0"), its); ck("the one that came with the player", found(which()) == its.path)
        ck("somebody else's in the player", fails { try which(not: its).get() } == .unsigned)
        for old in ["0.1.0", "0.2.0-beta.3", "0.2.0"] { put(says(old), own); ck("the user's \(old) doesn't hide it", found(which()) == its.path) }
        for new in ["0.2.1-beta.1", "0.10.0"] { put(says(new), own); ck("the user's newer \(new)", found(which()) == own.path) }
        ck("a newer one, asked for another", found(Result { try SuggestAddon.find(env, folder: home, bundled: app) { _ in true } }) == mine.path)
        ck("a newer one, somebody else's or half-copied", found(which(not: own)) == its.path)
        let kept = try! Data(contentsOf: own)
        put(says("0.11.0"), its); ck("an update with a newer one, and the next time", found(which()) == its.path && found(which()) == its.path)
        ck("the user's stays as it is", (try? Data(contentsOf: own)) == kept)
        for (what, script) in [("nothing", ""), ("words", "echo 9.9.9"), ("no version", says("new")), ("another protocol", says("9.9.9", 2)), ("an error", says("9.9.9") + "\nexit 1")] { put(script, own); ck("the user's says \(what) about its version", found(which()) == its.path) }
        put(says("9.9.9"), own, mode: 0o644); ck("the user's can't be started", found(which()) == its.path)
        put(says("0.1.0"), own); ck("the player's own is damaged: the user's", found(which(not: its)) == own.path)

        // The question
        let r = SuggestAddon.Request(seed: "/m/\"1\" ä.flac", mood: "calm", count: 3, dice: 11, played: ["/m/0.flac", "/m/2.flac"], feedback: [Outcome(path: "/m/0.flac", kind: .skip(played: 3)), Outcome(path: "/m/2.flac", kind: .listen)])
        let asked: NSDictionary = ["version": 1, "seed": "/m/\"1\" ä.flac", "mood": "calm", "count": 3, "seed_rng": 11, "played": ["/m/0.flac", "/m/2.flac"], "feedback": [["path": "/m/0.flac", "event": "skip", "played_s": 3], ["path": "/m/2.flac", "event": "listen"]]]
        func ask(_ script: String, _ q: SuggestAddon.Request? = nil, limit: Double = 10) -> Result<[String], Error> { put(script); return Result { try SuggestAddon.ask(exe, q ?? r, limit: limit).map(\.path) } }
        func answer(_ p: String...) -> String { "{\"version\":1,\"songs\":[\(p.map { "{\"path\":\"\($0)\"}" }.joined(separator: ","))]}" }
        let all = ask("[ \"$*\" = radio ] || exit 9\ncat > '\(input.path)'\necho '\(answer("/m/9", "/m/2.flac", "/m/\\\"1\\\" ä.flac", "/m/8", "/m/9", "/m/7", "/m/6"))'\necho words >&2")
        ck("its songs in order, without those that played, no more than asked for", (try? all.get()) == ["/m/9", "/m/8", "/m/7"])
        ck("the question", (try? JSONSerialization.jsonObject(with: Data(contentsOf: input)) as? NSDictionary) == asked)
        ck("fewer songs", (try? ask("cat >/dev/null; echo '\(answer("/a"))'").get()) == ["/a"])

        // How it can go wrong
        for (code, f) in [(2, Failure.failed), (3, .library), (4, .nothing), (1, .failed), (127, .failed)] { ck("exit \(code)", fails { try ask("cat >/dev/null; exit \(code)").get() } == f) }
        ck("an answer, then a crash", fails { try ask("cat >/dev/null; echo '\(answer("/a"))'; exit 1").get() } == .failed)
        ck("ended by signals 3 and 4", [3, 4].allSatisfy { s in fails { try ask("ulimit -c 0; kill -\(s) $$").get() } == .failed })
        ck("only songs that played", fails { try ask("cat >/dev/null; echo '\(answer("/m/2.flac"))'").get() } == .nothing)
        ck("garbage", fails { try ask("cat >/dev/null; echo words").get() } == .failed)
        ck("another version", fails { try ask("cat >/dev/null; echo '{\"version\":2}'").get() } == .version)
        ck("it isn't there", fails { try SuggestAddon.ask(dir.appendingPathComponent("gone"), r) } == .failed)
        func slow(_ what: String, _ script: String) {
            let start = Date()
            ck(what, fails { try ask(script, limit: 0.4).get() } == .failed && -start.timeIntervalSinceNow < 3)
        }
        let pid = dir.appendingPathComponent("pid")
        slow("it hangs", "echo $$ > '\(pid.path)'; exec sleep 30")
        let n = Int32((try! String(contentsOf: pid, encoding: .utf8)).trimmingCharacters(in: .whitespacesAndNewlines))!
        ck("and is ended", kill(n, 0) == -1 && errno == ESRCH)
        slow("something it started hangs", "sleep 30; :")
        slow("it answers but doesn't end", "cat >/dev/null; echo '\(answer("/a"))'; exec >&-; sleep 30")
        slow("it doesn't stop talking slowly", "while :; do echo x; sleep 0.05; done")
        let start = Date()
        ck("5 MB", fails { try ask("cat >/dev/null; head -c 5000000 /dev/zero; sleep 30", limit: 20).get() } == .failed && -start.timeIntervalSinceNow < 10)

        // More than fits in a pipe, both ways at once
        var big = r
        big.played = (0..<20_000).map { "/m/a rather long folder name/\($0).flac" }; big.count = 20_000
        try! Data(("{\"version\":1,\"songs\":[" + (0..<20_000).map { "{\"path\":\"/n/\($0).flac\"}" }.joined(separator: ",") + "]}").utf8).write(to: dir.appendingPathComponent("big"))
        ck("a long answer before the question is read", (try? ask("cat '\(dir.path)/big'; cat > '\(input.path)'", big).get())?.count == 20_000)
        ck("a long question", ((try? JSONSerialization.jsonObject(with: Data(contentsOf: input))) as? [String: Any])?["played"] as? [String] == big.played)
        ck("it ends without reading the question", (try? ask("echo '\(answer("/a"))'", big).get()) == ["/a"])
    }
}
