// SPDX-License-Identifier: MIT
// The listening log: what counts as a play, today's time, the songs played most, Pause, Clear and the file. Run by mac/App/build.mk (test-app), after ETAPlayer.swift's model.

@main struct ListeningLogTest {
    @MainActor static func main() async throws {
        _ = NSApplication.shared
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-listening-\(getpid())"), file = dir.appendingPathComponent("new/listening.jsonl")
        let name = "eta-listening-test-\(getpid())", settings = UserDefaults(suiteName: name)!
        defer { try? FileManager.default.removeItem(at: dir); settings.removePersistentDomain(forName: name); ["lastPlayed", "lastPlace"].forEach(UserDefaults.standard.removeObject) }
        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        func opened() -> ListeningLog { ListeningLog(file, settings: settings) }
        func song(_ title: String, artist: String = "Bright Cartography", album: String = "Atlas of Small Rooms", file: String? = nil) -> Track {
            var t = Track(url: URL(fileURLWithPath: file ?? "/Demo Music/\(title).flac"), title: title, artist: artist, format: "FLAC 16/44.1")
            t.album = album
            return t
        }
        let noon = Calendar.current.startOfDay(for: .now) + 12 * 3600
        var clock = noon
        /// Plays a song from one second to another, with a status every second.
        func play(_ l: ListeningLog, _ t: Track, _ from: Int, _ to: Int, of long: Double = 200) { for s in from ... to { l.hear(t, at: Double(s), of: long, time: clock); clock += 1 } }
        func play(_ l: ListeningLog, _ title: String, _ from: Int, _ to: Int, of long: Double = 200) { play(l, song(title), from, to, of: long) }
        func stats(_ l: ListeningLog, _ title: String, on day: Date? = nil) -> [Double]? { l.stats(for: song(title), on: day ?? noon).map { [Double($0.plays), $0.today] } }

        var l = opened()
        check(!l.paused && stats(l, "Paper Harbor") == nil, "it is on by default, and empty it has no stats")
        play(l, "Paper Harbor", 0, 29); check(stats(l, "Paper Harbor") == nil, "29 seconds are no play")
        play(l, "Paper Harbor", 30, 40); check(stats(l, "Paper Harbor") == [1, 40], "the song that plays counts after 30")
        l.hear(nil); clock += 600; play(l, "Paper Harbor", 40, 50); check(stats(l, "Paper Harbor") == [1, 50], "a pause is no listening, and no new play")
        play(l, "Paper Harbor", 150, 160); check(stats(l, "Paper Harbor") == [1, 60], "nor is a jump")
        l.hear(nil); clock += 600; play(l, "Paper Harbor", 180, 190); check(stats(l, "Paper Harbor") == [1, 70], "nor a jump during a pause")
        play(l, "Paper Harbor", 0, 40); check(stats(l, "Paper Harbor") == [2, 110], "from the start again it is a second play")
        play(l, "Stairs at Nine", 0, 5); play(l, "Short Hallway", 0, 10, of: 20); check(stats(l, "Stairs at Nine") == [0, 120] && stats(l, "Short Hallway") == [1, 120], "a skipped song is no play, half of a short one is")
        check(l.stats(for: nil, on: noon) == .init(plays: 0, today: 120), "today's time without a song")
        l.hear(nil)
        check(stats(opened(), "Paper Harbor") == [2, 120] && opened().plays.map(\.seconds) == [70, 40, 10], "the same after a restart")
        check(try FileManager.default.attributesOfItem(atPath: file.path)[.posixPermissions] as? Int == 0o600, "only this user can read the file")

        play(l, "Lantern Weather", 0, 40); l.pause(true)
        check(stats(l, "Paper Harbor") == nil && opened().paused && stats(opened(), "Paper Harbor") == nil, "paused, it has no stats, also after a restart")
        play(l, "Lantern Weather", 41, 80); play(l, "Map of the Attic", 0, 40); l.pause(false)
        check(stats(l, "Lantern Weather") == [1, 160] && stats(l, "Map of the Attic") == [0, 160], "what was played meanwhile isn't recorded, and what was there is kept")
        play(l, "Lantern Weather", 81, 91); check(stats(l, "Lantern Weather") == [1, 170], "the song goes on, without the time in between")

        let week = noon + 7 * 86400
        l.pause(true); clock = week; l.pause(false)
        play(l, "Lantern Weather", 0, 40); check(stats(l, "Lantern Weather", on: week) == [2, 40], "the same song a week later is another play")
        l.hear(nil); clock += 86400; play(l, "Lantern Weather", 41, 81); check(stats(l, "Lantern Weather", on: week + 86400) == [3, 40], "also if it goes on in the middle")
        check(stats(l, "Lantern Weather") == [3, 170], "and that day's time stays")
        l.hear(nil)

        let f = try FileHandle(forWritingTo: file); f.seekToEndOfFile(); f.write(Data("\n{\"key\":\"cut o".utf8)); try f.close()
        l = opened(); play(l, "The Slow Elevator", 0, 40); l.hear(nil); check(opened().plays.map(\.title) == ["Paper Harbor", "Paper Harbor", "Short Hallway", "Lantern Weather", "Lantern Weather", "Lantern Weather", "The Slow Elevator"], "a line that was cut off spoils no other")

        play(l, "The Slow Elevator", 41, 45); check(l.clear() && l.stats(for: song("The Slow Elevator")) == nil && !FileManager.default.fileExists(atPath: file.path) && opened().plays.isEmpty, "cleared, it has no stats and no file")
        check(l.clear(), "clearing an empty log is no error")
        play(l, "The Slow Elevator", 46, 50); check(l.stats(for: song("The Slow Elevator")) == nil, "the song that was cleared doesn't come back")
        clock = noon; play(l, "Key Under the Lamp", 0, 40); check(stats(l, "Key Under the Lamp") == [1, 40], "and it goes on recording")

        check(l.stats(for: song("key under the lamp", artist: "BRIGHT CARTOGRAPHY", file: "/Demo Music/copy.m4a"), on: noon)?.plays == 1, "another file with the same tags is the same song")
        check(l.stats(for: song("Key Under the Lamp", album: "Ultramarine"), on: noon)?.plays == 0, "on another album it isn't")
        for s in 0 ... 30 { l.hear(song("01", artist: "", album: "", file: "/Demo Music/a/01.flac"), at: Double(s), time: clock); clock += 1 }
        check(["a", "b"].map { l.stats(for: song("01", artist: "", album: "", file: "/Demo Music/\($0)/01.flac"), on: noon)?.plays } == [1, 0], "without tags a song is its file")

        check(l.clear(), "cleared for midnight")
        let midnight = Calendar.current.dateInterval(of: .day, for: noon)!.end
        clock = midnight; play(l, "Paper Harbor", 0, 40); check(stats(l, "Paper Harbor") == [1, 0] && stats(l, "Paper Harbor", on: midnight) == [1, 40], "a play that begins at midnight belongs to the new day")
        clock = midnight - 1; play(l, "Stairs at Nine", 0, 50); check(stats(l, "Stairs at Nine") == [1, 50] && stats(l, "Stairs at Nine", on: midnight) == [1, 40], "one that begins a second earlier to the old")

        check(!l.top(9).isEmpty && l.clear() && l.top(9).isEmpty, "cleared, no songs were played most")
        clock = noon; play(l, "Paper Harbor", 0, 35); play(l, song("Tin Orchard", artist: "Copper Fable"), 0, 90)
        let same = ["Amber Kettle", "Moth Parade", "Winter Ferry"].flatMap { t in ["Copper Fable", "Velvet Parallax"].map { song(t, artist: $0, album: "Ultramarine") } }
        for t in same.reversed() { play(l, t, 0, 40) }
        clock += 86400; play(l, song("Paper harbor", artist: "BRIGHT CARTOGRAPHY", file: "/Demo Music/copy.m4a"), 0, 35)
        let top = l.top(9)
        check(top.first == .init(title: "Paper harbor", artist: "BRIGHT CARTOGRAPHY", plays: 2, seconds: 70), "most plays come first, those of another file with the same tags and of another day, too, under the latest title")
        check(top.dropFirst().first == .init(title: "Tin Orchard", artist: "Copper Fable", plays: 1, seconds: 90), "then the longest time")
        check(Array(top.dropFirst(2)) == same.map { .init(title: $0.title, artist: $0.artist, plays: 1, seconds: 40) }, "then it goes by title and artist")
        check(l.top(3) == Array(top.prefix(3)), "no more than asked for")
        l.hear(nil); check(opened().top(9) == top, "the same songs after a restart")
        l.pause(true); check(l.top(9).isEmpty && opened().top(9).isEmpty, "paused, there are none")
        l.pause(false); check(l.top(9) == top, "and then they are back")

        // ETA Player goes on with the last song where it was, also after a restart.
        check(l.clear(), "cleared for a restart"); clock = noon
        play(l, "Paper Harbor", 0, 40); l.hear(nil); l = opened(); clock += 600
        play(l, "Paper Harbor", 40, 80); check(stats(l, "Paper Harbor") == [1, 80], "a song that goes on after a restart is no new play")
        l.hear(nil); check(opened().plays.map(\.seconds) == [80], "and the file has it once")
        l = opened(); play(l, "Paper Harbor", 0, 40); check(stats(l, "Paper Harbor") == [2, 120], "from the start it is one")
        l.hear(nil); l = opened(); clock += 86400; play(l, "Paper Harbor", 40, 80); check(stats(l, "Paper Harbor", on: clock) == [3, 40], "and so it is on another day")

        // What Mix shows: how often and when last, today's numbers, and what became of ETA's choices.
        check(l.clear() && l.entries == nil && l.played(song("Paper Harbor")) == nil, "an empty log has no numbers, and no zeros")
        clock = noon - 86400; play(l, "Paper Harbor", 0, 40); clock = noon; play(l, "Paper Harbor", 0, 50); play(l, "Stairs at Nine", 0, 40)
        check(l.played(song("Paper Harbor"))?.plays == 2 && l.played(song("Paper Harbor"))?.last == noon && l.played(song("Tin Orchard")) == nil, "how often a song was played, and when last")
        func today(_ l: ListeningLog) -> [Double]? { l.entries.map { e in let i = Insights(plays: e.plays, ends: e.ends, library: [], now: noon + 3600); return [i.secondsToday, Double(i.songsToday), Double(i.heard), Double(i.ended)] } }
        check(today(l) == [90, 2, 0, 0], "today's time and songs")
        func chose(_ title: String, _ k: Outcome.Kind, _ mood: Mood? = .calm) { l.chose(Outcome(path: "/Demo Music/\(title).flac", kind: k), .init(track: song(title), from: mood.map { .mix($0) } ?? .picked), time: clock) }
        chose("Paper Harbor", .listen); chose("Stairs at Nine", .skip(played: 3.5)); chose("Tin Orchard", .skip(played: 40)); chose("Moth Parade", .listen, nil)
        check(today(l) == [90, 2, 1, 3], "ETA's choices heard to the end and skipped, without the listener's own")
        l.hear(nil); let again = opened()
        check(today(again) == today(l) && again.learnt == l.learnt && again.learnt.map(\.kind) == [.listen, .skip(played: 3.5), .skip(played: 40)] && again.played(song("Paper Harbor"))?.plays == 2, "the same after a restart, and ETA still knows the skips")
        let library = MixSong(path: "/x", title: "Paper Harbor", artist: "Bright Cartography", album: "Atlas of Small Rooms", genre: "Jazz", bpm: nil)
        check(l.plays[0].key == Insights.key(library), "a song of the library has the log's key, by which its genre is found")
        check(again.plays.map(\.title) == ["Paper Harbor", "Paper Harbor", "Stairs at Nine"], "a choice is no play")
        l.pause(true); chose("Winter Ferry", .listen); check(l.entries == nil && l.played(song("Paper Harbor")) == nil && l.choices.count == 3, "paused, there are no numbers, and nothing is recorded")
        l.pause(false); check(today(l)?[2] == 1, "and then they are back")
        check(l.clear() && l.entries == nil && l.learnt.isEmpty && l.played(song("Paper Harbor")) == nil, "cleared, they are gone")

        // What the player says goes into the log.
        let p = Player()
        p.send = { _, _ in nil }
        check(l.clear(), "cleared for the player"); l.follow(p)
        /// The player's own timer asks for the status, too: it gets the same, and one it asked for before no longer counts, as after a click on another song.
        func say(_ state: String, _ at: Double, _ t: Track? = nil) async throws {
            nonisolated(unsafe) let s: [String: Any] = ["player": ["state": state, "index": 1, "position_s": at, "duration_s": 2.0] as [String: Any]]
            p.ask = { $0 == "status" ? s : [:] }; p.asked += 1
            p.list.gave([t ?? song("Cupboard Moonlight")]); p.status = s
            try await Task.sleep(for: .milliseconds(20))
        }
        try await say("paused", 0); try await say("paused", 1.5); check(l.plays.isEmpty, "a paused song isn't heard")
        try await say("playing", 0.1); try await say("playing", 1.6); check(l.plays.map(\.title) == ["Cupboard Moonlight"] && l.plays[0].seconds == 1.5, "a playing one is")
        try await say("playing", 10); try await say("playing", 11.5); p.ask = { _ in [:] }; p.asked += 1; p.status = [:]; try await Task.sleep(for: .milliseconds(20))
        for at in [0, 11.5, 13] { try await say("playing", at) }
        check(l.plays.map(\.seconds) == [4.5], "one that goes on after Stop is no new play, though the player says 0 until it is there")
        let radio = Track(Station(id: "1", name: "Radio", url: URL(string: "http://127.0.0.1:9/radio")!))
        try await say("playing", 0.1, radio); try await say("playing", 1.5, radio)
        check(l.plays.map(\.title) == ["Cupboard Moonlight"], "radio isn't")
    }
}
