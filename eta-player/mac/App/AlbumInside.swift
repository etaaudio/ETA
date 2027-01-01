// What is in an album's folder, for Album Art: its songs, and the artist and title to search for when the tags don't say. SPDX-License-Identifier: MIT
import Foundation

struct AlbumInside: Equatable, Sendable {
    struct Song: Equatable, Identifiable, Sendable { let id: String, name: String, seconds: Double }
    var songs: [Song] = [], artist = "", title = ""
    var guessed = false             // the artist or the title comes from names, not from tags
    var others: [String] = []       // more titles it could have

    /// Its songs in order; those of "CD 1" and the like if it has none itself.
    static func files(_ folder: String, _ kinds: Set<String>) -> [URL] {
        func inside(_ d: URL) -> [URL] { ((try? FileManager.default.contentsOfDirectory(at: d, includingPropertiesForKeys: nil, options: .skipsHiddenFiles)) ?? []).sorted { $0.path.localizedStandardCompare($1.path) == .orderedAscending } }
        func songs(_ l: [URL]) -> [URL] { l.filter { kinds.contains($0.pathExtension.lowercased()) } }
        let here = inside(URL(fileURLWithPath: folder)), found = songs(here)
        return found.isEmpty ? here.filter(\.hasDirectoryPath).flatMap { songs(inside($0)) } : found
    }

    /// Reads the disk: not for the main thread. artist, title: what the tags say, or nothing. shared: other albums are in the same folder.
    // ponytail: of a folder with more songs only the first 200 are read; the engine could name an album's songs
    static func read(_ folder: String, artist: String, title: String, shared: Bool, kinds: Set<String>) -> AlbumInside {
        var a = AlbumInside(), tagged: [String] = [], artists: [String] = [], titles: [String] = []
        for u in files(folder, kinds).prefix(200) {
            let t = SongTags(u), n = SongTags.named(u)
            if shared, (t?.album ?? "").lowercased() != title.lowercased() { continue }
            a.songs.append(Song(id: u.path, name: t.map { $0.title.isEmpty ? n.title : $0.title } ?? n.title, seconds: t?.seconds ?? 0))
            tagged.append(t.map { $0.albumArtist.isEmpty ? $0.artist : $0.albumArtist } ?? "")
            artists.append(n.artist); titles.append(n.album)
        }
        a.artist = artist.isEmpty ? most(tagged) : artist
        if a.artist.isEmpty { a.artist = most(artists.map { Int($0) == nil ? $0 : "" }); a.guessed = !a.artist.isEmpty }   // "1976 - A Room at the Harbour" isn't by 1976
        a.title = title
        if title.isEmpty {
            let name = SongTags.clean((folder as NSString).lastPathComponent).replacingOccurrences(of: #"^(19|20)\d\d *- *(?=\D)"#, with: "", options: .regularExpression)
            a.title = most(titles).replacingOccurrences(of: #"^(19|20)\d\d *- *(?=\D)"#, with: "", options: .regularExpression)
            if a.title.isEmpty { a.title = name }
            a.guessed = true
            if name != a.title { a.others = [name] }
        }
        return a
    }

    /// What more than half of them say.
    private static func most(_ all: [String]) -> String {
        Dictionary(all.map { ($0, 1) }, uniquingKeysWith: +).first { !$0.key.isEmpty && $0.value * 2 > all.count }?.key ?? ""
    }
}

extension AlbumInside {
    /// The pictures Album Art has to choose from for an album without a cover: the files the library finds for it (Art.files) that a cover can be made of, the likeliest first.
    /// albums: the folders of all albums, whose pictures are their own. Reads the disk: not for the main thread.
    static func pictures(_ folder: String, among albums: [String], kinds: Set<String>) -> [String] {
        let songs = files(folder, kinds), taken = Art.taken(Set(albums + songs.map { $0.deletingLastPathComponent().path }))
        return Art.files(songs, taken: taken).map(\.id).filter { ["jpg", "jpeg", "png"].contains(($0 as NSString).pathExtension.lowercased()) }
    }
}

/// Pick Covers: the albums without a cover that have pictures, the one with the most first, as it needs a choice most. Those without any are left out, and counted.
struct CoverTour: Equatable, Sendable {
    let ids: [Int], none: Int, pictures: [Int: Int]
    private(set) var at = 0, used: Set<Int> = []

    init(_ albums: [(id: Int, pictures: Int)]) {
        let some = albums.enumerated().filter { $0.element.pictures > 0 }
        ids = some.sorted { a, b in a.element.pictures != b.element.pictures ? a.element.pictures > b.element.pictures : a.offset < b.offset }.map(\.element.id)
        none = albums.count - some.count
        pictures = Dictionary(some.map { ($0.element.id, $0.element.pictures) }) { a, _ in a }
    }
    /// The album on screen; nil: all have been seen.
    var album: Int? { at < ids.count ? ids[at] : nil }
    var skipped: Int { ids.count - used.count }
    /// With one picture only, one click uses it.
    var quick: Bool { album.map { pictures[$0] == 1 } ?? false }
    mutating func skip() { at = min(at + 1, ids.count) }
    mutating func back() { at = max(at - 1, 0) }
    mutating func chose(_ id: Int) { used.insert(id); if id == album { skip() } }
    mutating func undone(_ id: Int) { used.remove(id) }
}
