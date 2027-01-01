// mac/App/Insights.swift: the numbers on the cards of Mix, with made-up songs. make -C mac test-app. SPDX-License-Identifier: MIT
import Foundation

@main struct Test {
    static var bad = 0
    static func ck(_ what: String, _ ok: Bool, _ got: Any = "") { if !ok { bad += 1; print("FAIL \(what) \(got)") } }
    static var c: Calendar { var c = Calendar(identifier: .gregorian); c.timeZone = TimeZone(identifier: "UTC")!; c.firstWeekday = 2; return c }
    static let now = ISO8601DateFormatter().date(from: "2026-05-14T20:00:00Z")!   // a Thursday
    static func play(_ title: String, _ artist: String, _ album: String = "Ultramarine", days: Int = 0, seconds: Double = 60) -> Insights.Play {
        .init(key: Insights.key(artist: artist, album: album, title: title, path: ""), title: title, artist: artist, album: album, start: now - Double(days) * 86400 - 3600, seconds: seconds)
    }
    static func song(_ title: String, _ artist: String, _ album: String = "Ultramarine", _ genre: String = "") -> MixSong { MixSong(path: "/m/\(artist)/\(album)/\(title).flac", title: title, artist: artist, album: album, genre: genre, bpm: nil) }
    static func made(_ plays: [Insights.Play], _ ends: [Insights.End] = [], _ library: [MixSong] = []) -> Insights { Insights(plays: plays, ends: ends, library: library, now: now, calendar: c) }

    static func main() {
        // Days in a row
        ck("no music", made([]).streak == 0 && made([]).longest == 0 && made([]).weeks.count == 12)
        let run = made([0, 1, 2, 10, 11, 12, 13].map { play("a", "Copper Fable", days: $0) })
        ck("three days, and once four", run.streak == 3 && run.longest == 4, (run.streak, run.longest))
        ck("today may still come", made([1, 2].map { play("a", "Copper Fable", days: $0) }).streak == 2)
        ck("a day without music ends it", made([2, 3].map { play("a", "Copper Fable", days: $0) }).streak == 0)
        ck("the calendar ends today, and its weeks begin on Monday", run.weeks.last?.count == 4 && run.weeks.dropLast().allSatisfy { $0.count == 7 } && run.weeks.last?.last?.day == c.startOfDay(for: now) && run.weeks.last!.map(\.played) == [false, true, true, true], run.weeks.last!)
        // Sums, and the time before
        let sums = made([play("a", "Copper Fable", seconds: 100), play("b", "Copper Fable", days: 29, seconds: 50), play("c", "Copper Fable", days: 30, seconds: 7), play("d", "Copper Fable", days: 59, seconds: 3), play("e", "Copper Fable", days: 60, seconds: 1000)])
        ck("30 days, today among them", sums.songs == 2 && sums.seconds == 150 && sums.songsToday == 1 && sums.secondsToday == 100, sums.songs)
        ck("and the 30 before", sums.songsBefore == 2 && sums.secondsBefore == 10)
        ck("no comparison where there is nothing to compare with", made([play("a", "Copper Fable")]).songsBefore == nil)
        // ETA's choices
        func ends(_ heard: Int, _ skipped: Int, days: Int = 0) -> [Insights.End] { (0..<heard + skipped).map { .init(time: now - Double(days) * 86400, heard: $0 < heard) } }
        ck("too few to say", made([], ends(6, 1)).gauge == nil && made([], ends(6, 1)).missing == 3)
        ck("enough", made([], ends(7, 3)).gauge == 70 && made([], ends(7, 3)).missing == 0)
        ck("none was heard", made([], ends(0, 12)).gauge == 0)
        ck("old ones don't count", made([], ends(7, 3, days: 40)).gauge == nil)

        // Genres
        func shares(_ h: [(String, Double)]) -> [String] { Insights.shares(h.map { (tag: $0.0, seconds: $0.1) }).map { "\($0.name) \($0.percent)" } }
        ck("nothing heard", shares([]) == [] && shares([("Jazz", 0)]) == [])
        ck("one spelling, the one heard most", shares([("Hip-Hop", 10), ("hip hop", 30), ("HipHop", 10), ("Jazz", 50)]) == ["hip hop 50", "Jazz 50"], shares([("Hip-Hop", 10), ("hip hop", 30), ("HipHop", 10), ("Jazz", 50)]))
        ck("several genres: the first has the time", shares([("Jazz; Fusion", 60), (" ; Fusion", 40)]) == ["Jazz 60", "Fusion 40"])
        ck("thirds make 100", shares([("A", 1), ("B", 1), ("C", 1)]) == ["A 34", "B 33", "C 33"], shares([("A", 1), ("B", 1), ("C", 1)]))
        let many = shares([("A", 30), ("B", 25), ("C", 15), ("D", 10), ("E", 8), ("F", 7), ("", 5)])
        ck("five, and the others", many == ["A 30", "B 25", "C 15", "D 10", "E 8", "Other 12"], many)
        ck("no row with nothing", shares([("A", 9999), ("B", 1)]) == ["A 100"])
        var dice = 7; func roll(_ n: Int) -> Int { dice = (dice &* 1103515245 &+ 12345) & 0x7fffffff; return (dice >> 8) % n }
        ck("always 100", (0..<500).allSatisfy { _ in Insights.shares((0...roll(12)).map { (tag: "G\($0)", seconds: Double(1 + roll(1000))) }).reduce(0) { $0 + $1.percent } == 100 })
        let gone = made([play("a", "Copper Fable", seconds: 75), play("b", "Copper Fable", seconds: 25)], [], [song("a", "Copper Fable", "Ultramarine", "Jazz")])
        ck("a song that has left the library has no genre, and isn't guessed", gone.genres.map(\.name) == ["Jazz", "No genre"] && gone.genres.map(\.percent) == [75, 25], gone.genres)
        ck("tags in another case are the same song", made([play("A", "COPPER FABLE")], [], [song("a", "Copper Fable", "Ultramarine", "Jazz")]).genres.map(\.name) == ["Jazz"])

        // Artists and guests
        let known: Set = ["copper fable", "velvet parallax", "salt, pine & sons"]
        func who(_ artist: String, _ title: String = "Lattice") -> [String] { Insights.artists(artist, title, known: known) }
        ck("a guest in the title", who("Copper Fable", "Lattice (feat. Odalys)") == ["Copper Fable", "Odalys"], who("Copper Fable", "Lattice (feat. Odalys)"))
        ck("with more behind it", who("Copper Fable", "Lattice [ft. Odalys] (Live)") == ["Copper Fable", "Odalys"] && who("Copper Fable", "Lattice featuring Odalys (Live)") == ["Copper Fable", "Odalys"])
        ck("in the artist", who("Copper Fable feat. Odalys") == ["Copper Fable", "Odalys"] && who("Copper Fable FT Odalys") == ["Copper Fable", "Odalys"])
        ck("in both, once", who("Copper Fable feat. Odalys", "Lattice (feat.  ODALYS)") == ["Copper Fable", "Odalys"])
        ck("several artist tags", who("Copper Fable; Odalys") == ["Copper Fable", "Odalys"])
        ck("a band's name stays whole", who("Salt, Pine & Sons") == ["Salt, Pine & Sons"] && who("Ember/Oak with Marl and Fen") == ["Ember/Oak with Marl and Fen"])
        ck("also as a guest", who("Copper Fable", "Lattice (feat. Salt, Pine & Sons)") == ["Copper Fable", "Salt, Pine & Sons"] && who("Odalys", "Lattice (feat. Marl & Fen)") == ["Odalys", "Marl & Fen"])
        ck("two guests the library knows", who("Odalys", "Lattice (feat. Copper Fable & Velvet Parallax)") == ["Odalys", "Copper Fable", "Velvet Parallax"])
        ck("words that only look like it", who("Odalys", "Defeat. The Loft Craft") == ["Odalys"], who("Odalys", "Defeat. The Loft Craft"))
        ck("nobody", who("Various Artists") == [] && who("") == [])
        let top = made([play("a", "Copper Fable", seconds: 100), play("b (feat. Odalys)", "Copper  fable", "Slow Prisms", seconds: 60), play("c", "Odalys", "Ember", seconds: 30), play("d", "Marl", "x", seconds: 20), play("e", "Fen", "x", seconds: 10), play("f", "Oak", "x", seconds: 5), play("g", "Various Artists", "x", seconds: 500)], [],
                       [song("z", "Copper Fable"), song("y", "Copper Fable", "Slow Prisms")])
        ck("four, the longest first, a song in full for each", top.artists.map(\.name) == ["Copper Fable", "Odalys", "Marl", "Fen"] && top.artists.map(\.seconds) == [160, 90, 20, 10], top.artists)
        ck("the cover of the album played most, where the library has one", top.artists.map(\.picture) == ["/m/Copper Fable/Ultramarine/z.flac", nil, nil, nil], top.artists.map(\.picture))

        let large = (0..<60_000).map { play("s\($0 % 9000)", "Artist \($0 % 700)", "Album \($0 % 900)", days: $0 % 400) }, lib = (0..<30_000).map { song("s\($0)", "Artist \($0 % 700)", "Album \($0 % 900)", "Genre \($0 % 20)") }, t = Date()
        _ = made(large, [], lib); ck("60,000 plays and 30,000 songs", -t.timeIntervalSinceNow < 8, -t.timeIntervalSinceNow)   // built without -O
        print(bad == 0 ? "ok   the numbers of Mix" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
