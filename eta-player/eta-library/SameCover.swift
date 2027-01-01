// Albums with the same cover, the same album tag or the same songs are one album. SPDX-License-Identifier: MIT
import Foundation

extension LibrarySong {
    var plainName: String { Search.plain(title) + "\n" + Search.plain(artist) }
    /// "Canopy - Remastered 2009" and "Canopy" are the same song in two editions.
    var anyEdition: String { Album.withoutEdition(Search.plain(title)) + "\n" + Search.plain(artist) }
    /// The same type, sample rate and bits, and as long.
    func alike(_ s: LibrarySong) -> Bool { format == s.format && format?.kind.isEmpty == false && abs(seconds - s.seconds) <= 2 }
    func same(as s: LibrarySong) -> Bool { alike(s) && plainName == s.plainName }
}

extension Album {
    /// The song here that a copy of it stands behind. Each disc may have an "Intro": the one with the same disc and number first.
    func twin(of s: LibrarySong) -> LibrarySong? {
        let same = songs.filter { $0.same(as: s) }
        return same.first { $0.track == s.track && eta_disc_number($0.album) == eta_disc_number(s.album) } ?? same.first
    }

    /// With each song once: of copies in the same folder, with the same number, the one with the most kbit/s. The files aren't touched.
    var once: Album {
        var keep: [LibrarySong] = []
        for s in songs {   // by folder and number, so copies stand together
            let near = s.track == nil ? [] : keep.indices.reversed().prefix { keep[$0].track == s.track && keep[$0].folder == s.folder }
            if let i = near.first(where: { keep[$0].same(as: s) }) { if s.kbps ?? 0 > keep[i].kbps ?? 0 { keep[i] = s } } else { keep.append(s) }
        }
        if keep.count == songs.count { return self }
        var a = Album(id: id, songs: keep, look: look, sorted: true)
        a.face = pictured   // the look is that of this song
        return a
    }

    /// These songs and those of the same version: an album in DSD and in FLAC has two, and plays one of them.
    func version(of i: Int) -> Range<Int> { (versions.last { $0 <= i } ?? 0)..<(versions.first { $0 > i } ?? songs.count) }

    /// What stands above the version that begins with this song: its format, and its name if it is a mastering of its own or another one has the same format.
    func heading(_ i: Int) -> String {
        func of(_ s: LibrarySong) -> String { s.format.map { $0.label + ($0.bits == 1 || $0.kind.isEmpty ? "" : " · " + $0.kind) } ?? "" }
        let f = of(songs[i]), s = songs[i], title = eta_mastering(s.album), named = title != 0 || versions.contains { $0 != i && of(songs[$0]) == f }
        return [f, named ? s.album : "", Self.mastering(s) & ~title & ETA_MFSL != 0 ? "MFSL" : ""].filter { !$0.isEmpty }.joined(separator: " · ")
    }

    static func withoutEdition(_ s: String) -> String { String(decoding: s.utf8.prefix(eta_without_edition(s)), as: UTF8.self) }
    /// And without "(Live at Dover)" or "(2018 Mix)".
    private static func withoutTake(_ s: String) -> String { String(decoding: s.utf8.prefix(eta_without_take(s)), as: UTF8.self) }
    /// Which edition a disc is of, in a plain title.
    private static func edition(_ s: String) -> String { withUnsafeTemporaryAllocation(of: CChar.self, capacity: 256) { eta_edition(s, $0.baseAddress!, 256); return String(cString: $0.baseAddress!) } }
    private static func words(_ s: String) -> [Substring] { Search.plain(s).split { !$0.isLetter && !$0.isNumber } }
    /// What its album's title says of the mastering. MFSL also if only a folder says so.
    private static func mastering(_ s: LibrarySong) -> UInt32 { eta_mastering(s.album) | eta_mastering(s.path) & ETA_MFSL }

    static let singles = "\nSingles"   // no folder has this ID
    var isSingles: Bool { id == Self.singles }

    /// The albums with those that are one put together, and for each album's ID that of the one it is in now. When they are is in LibraryCore.h.
    /// Loose songs that are still alone then share one album, "Singles". Without `editions`, "Undertow" and "Undertow [2009 Mono Remaster]" are two.
    static func together(_ all: [Album], editions: Bool = true, away: (Album) -> Bool = { _ in false }) -> (albums: [Album], home: [ID: ID]) {
        let all = all.map(\.once)
        var text: [CChar] = [], at: [Int] = [], spots: [UInt8] = [], small: [Int?] = [], names: [CChar] = [], list: [(at: Int, seconds: Double, track: Int32)] = [], from: [Int] = [0]
        let loose = all.map { eta_loose($0.songs[0].path) }
        for a in all {
            for s in [Search.plain(a.title), a.artist == "Various Artists" ? "" : Search.plain(a.artist), a.id] { at.append(text.count); text += s.utf8CString }
            let s = a.look?.small.flatMap { $0.count == ETA_SPOTS ? $0 : nil }
            small.append(s.map { _ in spots.count }); spots += s ?? Data()
            for (title, s) in a.songs.map({ (Search.plain($0.title), $0) }).sorted(by: { ($0.0, $0.1.seconds) < ($1.0, $1.1.seconds) }) { list.append((names.count, s.seconds, Int32(clamping: s.track ?? 0))); names += title.utf8CString }
            from.append(list.count)
        }
        var root = [Int32](repeating: 0, count: all.count)
        text.withUnsafeBufferPointer { t in spots.withUnsafeBufferPointer { p in names.withUnsafeBufferPointer { n in
            let songs = list.map { eta_content(title: n.baseAddress! + $0.at, seconds: $0.seconds, track: $0.track) }
            songs.withUnsafeBufferPointer { songs in
            let c = all.indices.map { i in
                eta_cover(title: t.baseAddress! + at[3 * i], artist: t.baseAddress! + at[3 * i + 1], id: t.baseAddress! + at[3 * i + 2], small: small[i].map { p.baseAddress! + $0 }, hue: all[i].look?.hue ?? -1, light: all[i].look?.light ?? 0, seen: all[i].look != nil, gone: small[i] == nil && all[i].look?.small != nil,
                          tagged: !all[i].songs[0].album.isEmpty, loose: loose[i], count: Int32(from[i + 1] - from[i]), songs: songs.baseAddress.map { $0 + from[i] })
            }
            _ = eta_together_if(c, Int32(all.count), &root, editions)   // LibraryCore.c, for ETA Player on Windows too
            }
        } } }
        var home: [ID: ID] = [:], albums: [Album] = [], left: [LibrarySong] = []
        for parts in Dictionary(grouping: all.indices, by: { root[$0] }).values {
            // One song, or a folder of a mix without album tags, whose songs have nothing to do with each other.
            if parts.allSatisfy({ loose[$0] }), parts.count == 1 && all[parts[0]].songs[0].album.isEmpty && all[parts[0]].songs[0].path.contains("/Unsorted/Mixes/") || Set(parts.flatMap { all[$0].songs.map(\.plainName) }).count == 1 {
                for p in parts { left += all[p].songs; home[all[p].id] = singles }
                continue
            }
            let a = parts.count == 1 ? all[parts[0]] : one(parts.map { all[$0] }, away)
            albums.append(a)
            for p in parts { home[all[p].id] = a.id }
        }
        // A song left over that an album has, as good or better, stands behind that one: the same title, as long, and the same artist, or without one only a single artist has it.
        if !left.isEmpty {
            var has: [String: [(song: LibrarySong, artist: String, album: ID)]] = [:]
            let sought = Set(left.map { Search.plain($0.title) }).subtracting([""])
            for (i, a) in all.enumerated() where !loose[i] { for s in a.songs { let t = Search.plain(s.title); if sought.contains(t) { has[t, default: []].append((s, Search.plain(s.artist), home[a.id]!)) } } }
            var gone: [ID: ID] = [:]
            left.removeAll { s in
                let artist = Search.plain(s.artist), same = (has[Search.plain(s.title)] ?? []).filter { abs($0.song.seconds - s.seconds) <= 2 && (artist.isEmpty || $0.artist == artist) }
                guard Set(same.map(\.artist)).count == 1, !same[0].artist.isEmpty, let it = same.first(where: { ($0.song.format?.worth ?? -1) >= (s.format?.worth ?? -1) }) else { return false }
                gone[s.albumID] = it.album
                return true
            }
            let still = Set(left.map(\.albumID))   // a folder of a mix is in Singles as long as one of its songs is
            for (id, album) in gone where !still.contains(id) { home[id] = album }
        }
        if !left.isEmpty {
            let songs = left.map { (key: (Search.plain($0.artist), Search.plain($0.title), $0.path), song: $0) }.sorted { $0.key < $1.key }.map(\.song)
            var a = Album(id: singles, songs: songs, look: all.first { $0.id == songs[0].albumID }?.look, sorted: true)
            (a.title, a.artist) = ("Singles", "Various Artists")
            albums.append(a)
        }
        return (albums, home)
    }

    private static func one(_ parts: [Album], _ away: (Album) -> Bool) -> Album {
        // What can be played now comes first, and of that MFSL, then other masterings, then the album as it always was, then concerts and special mixes. Of each the best format, then the most songs: "Deluxe" before the plain one.
        // "Citrus Hours - RCA" beside "Citrus Hours" is another mastering, though no word says so.
        func bare(_ a: Album) -> String { edition(withoutTake(Search.plain(a.title))) }
        let name = parts.map(bare).min { ($0.utf8.count, $0) < ($1.utf8.count, $1) }!
        func rank(_ a: Album) -> Int { let m = mastering(a.songs[0]) | eta_mastering(a.title); if m == 0, bare(a) != name, eta_begins(bare(a), name) { return bare(a).dropFirst(name.count).split(separator: " ").contains("live") ? 3 : 1 }; return m & ETA_TAKE != 0 ? 3 : m & ETA_MFSL != 0 ? 0 : m != 0 ? 1 : 2 }
        let parts = parts.map { (first: (away($0) ? 1 : 0, rank($0), -$0.worth), a: $0) }.sorted { $0.first != $1.first ? $0.first < $1.first : (-$0.a.songs.count, $0.a.id) < (-$1.a.songs.count, $1.a.id) }.map(\.a)
        // Songs that are there already in the same type, sample rate and bits stay out; the files aren't touched.
        var there: [String: [(song: LibrarySong, album: String, name: String, made: UInt32)]] = [:], versions: [(names: Set<String>, edition: String, parts: [(disc: Int32, songs: [LibrarySong])])] = []
        for p in parts {
            let album = Search.plain(p.title), disc = eta_disc_number(p.title), edition = Self.edition(album), name = bare(p), made = mastering(p.songs[0]) | eta_mastering(p.title)
            func copy(_ n: String, _ s: LibrarySong) -> Bool { (there[n] ?? []).contains { o, title, called, its in
                o.alike(s) && (eta_begins(title, album) || eta_begins(album, title)) && its == made && called == name   // "Slow Neon (Black)" is none of "Slow Neon"; another mastering is no copy, though it is as long: "(Mono)" and one that doesn't say
            } }
            let all = p.songs.map { ($0.plainName, $0) }
            // A song of another edition in the same format that is longer or shorter: it was made anew, and stays whole, also with the songs that are as long by chance.
            let anew = all.contains { n, s in !copy(n, s) && (there[n] ?? []).contains { $0.album != album && $0.song.format == s.format } }
            let new = anew ? all : all.filter { !copy($0, $1) }
            if new.isEmpty { continue }
            for (n, s) in new { there[n, default: []].append((s, album, name, made)) }
            // The same songs in another format are another version, and so is a disc of another edition; other songs belong to the first: a compilation kept in a folder for each artist, or disc 2.
            let names = made & ETA_TAKE != 0 ? new.map { withoutTake(Search.plain($0.1.title)) + "\n" + Search.plain($0.1.artist) } : new.count == all.count ? new.map(\.1.anyEdition) : new.map(\.0)   // what a deluxe edition has besides the album, such as "Canopy (Mono)", belongs to it
            if let i = versions.firstIndex(where: { v in (disc == 0 && made & ETA_TAKE == 0 || v.edition == edition) && names.filter(v.names.contains).count * 2 < names.count }) { versions[i].names.formUnion(names + new.map(\.0)); versions[i].parts.append((disc, new.map(\.1))) }
            else { versions.append((Set(names + new.map(\.0)), edition, [(disc, new.map(\.1))])) }
        }
        var songs: [LibrarySong] = [], starts: [Int] = []
        for v in versions {
            starts.append(songs.count)
            for (_, parts) in Dictionary(grouping: v.parts, by: \.disc).sorted(by: { $0.key < $1.key }) {   // disc 1 first; without a number before them
                let all = parts.flatMap(\.songs), tracks = Set(all.compactMap(\.track))
                songs += parts.count > 1 && tracks.count == all.count ? all.sorted { $0.track! < $1.track! } : parts.sorted { $0.songs[0].path.localizedStandardCompare($1.songs[0].path) == .orderedAscending }.flatMap(\.songs)
            }
        }
        var a = Album(id: parts[0].id, songs: songs, look: parts[0].look, sorted: true)
        if a.look == nil, let p = parts.first(where: { $0.look != nil }) { a.look = p.look; a.face = p.pictured }
        else { a.face = parts[0].pictured }
        a.versions = starts
        // "Sol Aveline" and "Sol Aveline and the Harbourmasters", "Finch, Marlow" and "Marlow Finch" are one, not "Various Artists".
        let artists = Set(parts.map(\.artist)), least = artists.min { ($0.contains(",") ? 1 : 0, $0.count, $0) < ($1.contains(",") ? 1 : 0, $1.count, $1) }!
        if a.artist == "Various Artists", artists.count > 1, !artists.contains(a.artist), !words(least).isEmpty, artists.allSatisfy({ Set(words($0)).isSuperset(of: words(least)) }) {
            var letter = [CChar](repeating: 0, count: 8)
            a.artist = least; a.filed = Search.plain(least).withCString { String(cString: eta_filed($0)) }; eta_initial(a.filed, &letter); a.initial = String(cString: letter)
        }
        if Set(parts.map(\.title)).count > 1 {   // "The Pier (Disc 1)" and its others are "The Pier", and the editions of "Undertow" too
            func cut(_ s: String) -> (name: String, edition: String) {
                let t = withoutTake(s); return (String(decoding: t.utf8.prefix(eta_without_disc(t)), as: UTF8.self), String(s.dropFirst(t.count)))
            }
            if Set(parts.map { edition(Search.plain($0.title)) }).count == 1, edition(Search.plain(a.title)) != "volume" {   // the discs of one edition keep its name
                let t = cut(a.title); a.title = t.name + t.edition; return a
            }
            let t = parts.map { withoutTake($0.title) }.min { $0.utf8.count < $1.utf8.count }!   // not "The Complete Studio Recordings - 1971 Velvet Parallax IV"
            a.title = parts.allSatisfy { edition(Search.plain($0.title)) == "volume" } && !a.artist.isEmpty ? a.artist : withoutTake(String(decoding: t.utf8.prefix(eta_without_disc(t)), as: UTF8.self))
        }
        return a
    }
}
