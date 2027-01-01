// The listener's own numbers for the cards of Mix, worked out from the listening log and the library's tags. No views in here, and nothing leaves the Mac. SPDX-License-Identifier: MIT
//
// The log has no genres, and old entries stay as they are: a play is joined with the library's song of the same artist, album and title when the numbers are shown.
import Foundation

struct Insights: Equatable, Sendable {
    /// One song played, as the log has it (ListeningLog.Play).
    struct Play: Sendable { let key, title, artist, album: String, start: Date, seconds: Double }
    struct End: Sendable { let time: Date, heard: Bool }   // of one of ETA's choices
    struct Share: Equatable, Sendable { let name: String, percent: Int, kind: Kind; enum Kind: Sendable { case genre, other, untagged } }
    struct Artist: Equatable, Sendable { let name: String, seconds: Double, picture: String? }   // picture: the path of a song that has the cover
    struct Square: Equatable, Sendable { let day: Date, played: Bool }

    static let days = 30, span = "Last 30 days", enough = 10   // enough: so many of ETA's choices have to be over before they say something

    var streak = 0, longest = 0
    var weeks: [[Square]] = []           // the calendar: a column each, the oldest first; the last one ends today
    var songs = 0, songsBefore: Int?     // in the span, and in as many days before it; nil: the log doesn't go back that far
    var seconds = 0.0, secondsBefore: Double?
    var songsToday = 0, secondsToday = 0.0
    var heard = 0, ended = 0             // ETA's choices in the span
    var genres: [Share] = []
    var artists: [Artist] = []

    /// How many of ETA's choices were heard to their end, in percent. Nil: too few to say.
    var gauge: Int? { ended < Self.enough ? nil : Int((Double(heard) / Double(ended) * 100).rounded()) }
    /// How many more it takes.
    var missing: Int { max(0, Self.enough - ended) }

    init(plays: [Play], ends: [End], library: [MixSong], now: Date = .now, calendar c: Calendar = .current) {
        let today = c.startOfDay(for: now), end = c.date(byAdding: .day, value: 1, to: today)!
        func back(_ n: Int, from d: Date) -> Date { c.date(byAdding: .day, value: -n, to: d)! }
        let from = back(Self.days, from: end), before = back(Self.days, from: from)

        let heardOn = Set(plays.map { c.startOfDay(for: $0.start) })
        var run = 0, last: Date?
        for d in heardOn.sorted() { run = last.map { c.date(byAdding: .day, value: 1, to: $0) == d } == true ? run + 1 : 1; longest = max(longest, run); last = d }
        if let last, last >= back(1, from: today) { streak = run }   // today may still come
        let first = back(c.component(.weekday, from: today) - c.firstWeekday + (c.component(.weekday, from: today) < c.firstWeekday ? 7 : 0), from: today)
        weeks = (0..<12).reversed().map { w in (0..<7).compactMap { c.date(byAdding: .day, value: $0 - 7 * w, to: first) }.filter { $0 <= today }.map { Square(day: $0, played: heardOn.contains($0)) } }

        let some = plays.filter { $0.start >= from && $0.start < end }, old = plays.filter { $0.start >= before && $0.start < from }, now = some.filter { $0.start >= today }
        func sum(_ p: [Play]) -> Double { p.reduce(0) { $0 + $1.seconds } }
        (songs, seconds, songsToday, secondsToday) = (some.count, sum(some), now.count, sum(now))
        if !old.isEmpty { (songsBefore, secondsBefore) = (old.count, sum(old)) }
        let done = ends.filter { $0.time >= from && $0.time < end }
        (heard, ended) = (done.count { $0.heard }, done.count)

        let wanted = Set(some.map(\.key)), byKey = Dictionary(library.lazy.map { (Self.key($0), $0) }.filter { wanted.contains($0.0) }) { a, _ in a }
        genres = Self.shares(some.map { (byKey[$0.key]?.genre ?? "", $0.seconds) })
        artists = Self.top(some, library)
    }

    /// As ListeningLog.Play.key has it.
    static func key(_ s: MixSong) -> String { key(artist: s.artist, album: s.album, title: s.title, path: s.path) }
    static func key(artist: String, album: String, title: String, path: String) -> String { artist.isEmpty && album.isEmpty ? path : [artist, album, title].joined(separator: "\u{1f}").lowercased() }

    // MARK: genres

    /// Of a tag with several genres the first one has all the time, as in the library's order by genre. Without a tag it is "No genre", also for a song that has left the library.
    static func genre(_ tag: String) -> String { tag.split(whereSeparator: { ";\0".contains($0) }).lazy.map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }.first { !$0.isEmpty } ?? "" }

    /// The five largest, then all others as one. "Hip-Hop", "hip hop" and "HipHop" are one, under the spelling heard most. The percentages add up to 100, and none is 0.
    static func shares(_ heard: [(tag: String, seconds: Double)]) -> [Share] {
        var time: [String: Double] = [:], names: [String: [String: Double]] = [:]
        for (tag, s) in heard where s > 0 {
            let name = genre(tag), plain = name.lowercased().filter { $0.isLetter || $0.isNumber }, id = plain.isEmpty ? name : plain
            time[id, default: 0] += s; names[id, default: [:]][name, default: 0] += s
        }
        let all = time.values.reduce(0, +)
        guard all > 0 else { return [] }
        let order = time.sorted { ($1.value, $0.key) < ($0.value, $1.key) }
        var parts: [(name: String, seconds: Double, kind: Share.Kind)] = order.prefix(5).map { id, s in
            (id.isEmpty ? "No genre" : names[id]!.max { ($0.value, $1.key) < ($1.value, $0.key) }!.key, s, id.isEmpty ? .untagged : .genre)
        }
        let rest = order.dropFirst(5).reduce(0) { $0 + $1.value }
        if rest > 0 { parts.append(("Other", rest, .other)) }
        // What rounding down leaves over goes to those that lost most by it.
        let exact = parts.map { $0.seconds / all * 100 }
        var whole = exact.map { Int($0) }
        for i in exact.indices.sorted(by: { (exact[$1] - Double(whole[$1]), $0) < (exact[$0] - Double(whole[$0]), $1) }).prefix(100 - whole.reduce(0, +)) { whole[i] += 1 }
        return zip(parts, whole).filter { $1 > 0 }.map { Share(name: $0.name, percent: $1, kind: $0.kind) }
    }

    // MARK: artists

    /// The same artist in another case or with other spaces.
    static func same(_ name: String) -> String { name.lowercased().split(whereSeparator: \.isWhitespace).joined(separator: " ") }

    /// The artists of a song, each once, the main one first: several artist tags (the library's reader puts a semicolon between them), then guests after "feat.", "ft." or "featuring" in the artist and in the title.
    /// "&", "and", a comma, "/" and "with" are in bands' names: they part guests only if the library knows each of the names as an artist.
    static func artists(_ artist: String, _ title: String, known: Set<String>) -> [String] {
        let tags = artist.split(whereSeparator: { ";\0".contains($0) }).map(String.init)
        var all: [String] = []
        for t in tags { let (own, guests) = parted(t); all += [own] + apart(guests, known) }
        all += apart(parted(title).guests, known)
        var seen = Set(["", "various artists"])
        return all.map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }.filter { seen.insert(same($0)).inserted }
    }
    /// "Song (feat. A) [Live]" to "Song" and "A".
    private static func parted(_ s: String) -> (own: String, guests: String) {
        guard let r = s.range(of: #"(?:^|[\s(\[])(?:feat\.?|ft\.?|featuring)\s+"#, options: [.regularExpression, .caseInsensitive]) else { return (s, "") }
        let open = s[r].first.flatMap { ["(": ")", "[": "]"][$0] } as Character?, rest = s[r.upperBound...]
        let guests = rest.prefix { open != nil ? $0 != open : !"([".contains($0) }
        return (String(s[..<r.lowerBound]), String(guests))
    }
    private static func apart(_ guests: String, _ known: Set<String>) -> [String] {
        let whole = guests.trimmingCharacters(in: .whitespacesAndNewlines)
        if whole.isEmpty || known.contains(same(whole)) { return [whole] }
        let parts = whole.replacingOccurrences(of: #"\s*(?:,|/|\s&\s|\sand\s|\swith\s)\s*"#, with: "\u{1f}", options: [.regularExpression, .caseInsensitive]).split(separator: "\u{1f}").map(String.init)
        return parts.count > 1 && parts.allSatisfy { known.contains(same($0)) } ? parts : [whole]
    }

    /// The four heard longest. A song counts in full for each of its artists, so these are no shares.
    private static func top(_ plays: [Play], _ library: [MixSong]) -> [Artist] {
        let known = Set(library.lazy.map { same($0.artist) })
        var time: [String: Double] = [:], names: [String: [String: Double]] = [:], albums: [String: [String: Double]] = [:]
        for p in plays where p.seconds > 0 {
            for (i, name) in artists(p.artist, p.title, known: known).enumerated() {
                let id = same(name)
                time[id, default: 0] += p.seconds; names[id, default: [:]][name, default: 0] += p.seconds
                if i == 0, !p.album.isEmpty { albums[id, default: [:]][same(p.album), default: 0] += p.seconds }
            }
        }
        let four = time.sorted { ($1.value, $0.key) < ($0.value, $1.key) }.prefix(4), ids = Set(four.map(\.key))
        var covers: [String: [String: String]] = [:]   // by artist and album
        for s in library {
            let id = same(artists(s.artist, "", known: known).first ?? "")
            if ids.contains(id), covers[id]?[same(s.album)] == nil { covers[id, default: [:]][same(s.album)] = s.path }
        }
        return four.map { id, s in
            let best = albums[id]?.filter { covers[id]?[$0.key] != nil }.max { ($0.value, $1.key) < ($1.value, $0.key) }?.key
            return Artist(name: names[id]!.max { ($0.value, $1.key) < ($1.value, $0.key) }!.key, seconds: s, picture: best.flatMap { covers[id]?[$0] })
        }
    }
}
