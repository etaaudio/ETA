// How ETA chooses, without the player: the moods, what it learns from skips, and the shuffle that needs no add-on. SPDX-License-Identifier: MIT
import Foundation

enum Mood: String, CaseIterable, Codable, Sendable {
    case calm, balanced, energetic, shuffle
    var title: String { self == .shuffle ? "Shuffle library" : rawValue.capitalized }
    /// What the add-on knows it as; nil: it isn't needed.
    var engine: String? { self == .shuffle ? nil : rawValue }
}

/// What became of one of ETA's choices.
struct Outcome: Equatable, Sendable {
    enum Kind: Equatable, Sendable { case skip(played: Double), listen }   // played: seconds
    let path: String, kind: Kind

    init(path: String, kind: Kind) { (self.path, self.kind) = (path, kind) }
    /// Next was pressed at this place: in the last seconds of a song, it was heard to its end.
    init(path: String, left at: Double, of long: Double) { self.init(path: path, kind: long > 0 && (at >= long - 3 || at > 0.9 * long) ? .listen : .skip(played: at)) }
}

struct MixSong: Equatable, Sendable {
    var path, title, artist, album, genre: String, bpm: Double?

    /// The same artist or the same album. No name is never the same as another.
    func near(_ o: MixSong) -> Bool { Self.near(artist, o.artist) || Self.near(album, o.album) }
    static func near(_ a: String, _ b: String) -> Bool { !a.isEmpty && a.lowercased() == b.lowercased() }
}

// MARK: - Skips

/// What the listener's skips say about genres and tempos. Never enough to silence one.
struct Taste: Sendable {
    private var genres: [String: Double] = [:], bands: [Int: Double] = [:]   // penalties, 0 to 0.6

    init(_ events: [Outcome], in songs: [String: MixSong]) {
        var row = 0.0
        for e in events {
            let genre = songs[e.path].flatMap(Self.genre), band = songs[e.path].flatMap(Self.band)
            switch e.kind {
            case .skip(let played):
                let more = 0.25 * Self.strength(played) * min(2, 1 + 0.5 * row)
                row += 1
                if let genre { genres[genre] = min(0.6, genres[genre, default: 0] + more) }
                if let band { bands[band] = min(0.6, bands[band, default: 0] + more) }
            case .listen:
                row = 0
                if let genre { genres[genre]? /= 2 }
                if let band { bands[band]? /= 2 }
            }
        }
    }

    func weight(_ s: MixSong) -> Double {
        if genres.isEmpty && bands.isEmpty { return 1 }
        return max(0.2, (1 - (Self.genre(s).flatMap { genres[$0] } ?? 0)) * (1 - (Self.band(s).flatMap { bands[$0] } ?? 0)))
    }

    /// Skipped at once: 1. After half a minute it says little about the song.
    static func strength(_ played: Double) -> Double { played <= 5 ? 1 : played >= 30 ? 0.1 : 1 - 0.9 * (played - 5) / 25 }

    /// Of "Jazz; Fusion" the first.
    private static func genre(_ s: MixSong) -> String? { s.genre.split(separator: ";").lazy.map { $0.trimmingCharacters(in: .whitespaces) }.first { !$0.isEmpty }?.lowercased() }
    /// The bands of the library's filter (Albums.swift).
    private static func band(_ s: MixSong) -> Int? { s.bpm.map { $0 < 90 ? 0 : $0 <= 120 ? 1 : $0 <= 150 ? 2 : 3 } }
}

// MARK: - Shuffle

enum Shuffle {
    /// `n` songs of the whole library by chance, skipped genres and tempos less often. If the library is large enough, no two in a row share an artist or album,
    /// and none comes again before all others.
    static func pick<R: RandomNumberGenerator>(_ n: Int, from songs: [MixSong], after: MixSong?, used: Set<String>, taste: Taste, using rng: inout R) -> [MixSong] {
        var names: [String: Int] = [:]   // numbers are compared faster; 0: no name, which is never the same as another
        func number(_ s: String) -> Int {
            if s.isEmpty { return 0 }
            let new = names.count + 1
            return { if $0 == nil { $0 = new }; return $0! }(&names[s.lowercased()])
        }
        let artist = songs.map { number($0.artist) }, album = songs.map { number($0.album) }, weight = songs.map(taste.weight)
        var times = songs.map { used.contains($0.path) ? 1 : 0 }   // how often each was heard
        var last = after.flatMap { a in songs.firstIndex { $0.path == a.path } }, by = after.map { number($0.artist) } ?? 0, on = after.map { number($0.album) } ?? 0
        if let last { times[last] = 1 }

        func next() -> Int? {
            for loose in 0...2 {   // if there is no other: 1: the same album, 2: also the same artist
                func fits(_ i: Int) -> Bool { i != last && (loose > 0 || on == 0 || album[i] != on) && (loose > 1 || by == 0 || artist[i] != by) }
                var least = Int.max, sum = 0.0, found: Int?
                for i in times.indices where times[i] <= least && fits(i) {
                    if times[i] < least { least = times[i]; sum = 0 }
                    sum += weight[i]
                }
                if sum == 0 { continue }
                var at = Double.random(in: 0..<sum, using: &rng)
                for i in times.indices where times[i] == least && fits(i) {
                    found = i; at -= weight[i]
                    if at < 0 { break }
                }
                return found
            }
            return nil
        }
        var out: [MixSong] = []
        while out.count < n, let i = next() {
            out.append(songs[i]); times[i] += 1
            (last, by, on) = (i, artist[i], album[i])
        }
        return out
    }
}
