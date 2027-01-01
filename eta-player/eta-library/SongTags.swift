// What a music file says about itself: SongTags.c, which ETA Player for Windows reads with too. SPDX-License-Identifier: MIT
import Foundation

struct SongTags {
    var title = "", artist = "", album = "", albumArtist = "", genre = "", composer = ""
    var year: Int?, day = 0, track: Int?, bpm: Double?, seconds = 0.0
    var format = SoundFormat(), channels = 0, kbps = 0
    var picture: Data?

    /// Nil if it can't be read or understood: CAF, AAC without a box, and what isn't music. The picture only when asked for, as it is the largest part.
    init?(_ url: URL, picture: Bool = false) {
        guard let f = fopen(url.path, "rb") else { return nil }
        defer { fclose(f) }
        var t = eta_tags()
        defer { eta_tags_free(&t) }
        guard eta_tags_read(f, url.pathExtension.lowercased(), picture, &t) else { return nil }
        self.init(t)
    }

    private init(_ t: eta_tags) {
        func text(_ p: UnsafeMutablePointer<CChar>?) -> String { p.map { String(cString: $0) } ?? "" }
        title = text(t.title); artist = text(t.artist); album = text(t.album); albumArtist = text(t.album_artist); genre = text(t.genre); composer = text(t.composer)
        let out = withUnsafePointer(to: t) { Int(eta_first_out($0)) }   // of a later edition the original date
        year = out > 0 ? out / 10000 : nil; day = out % 10000; track = t.track > 0 ? Int(t.track) : nil; bpm = t.bpm > 0 ? t.bpm : nil; seconds = t.seconds
        format = SoundFormat(kind: withUnsafeBytes(of: t.f.kind) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }, rate: Int(t.f.rate), bits: Int(t.f.bits)); channels = Int(t.f.channels); kbps = Int(t.kbps)
        picture = t.pic.map { Data(bytes: $0, count: t.npic) }
    }

    /// Folders with songs of several albums, as the library found them.
    static var shared: Set<String> { get { lock.withLock { several } } set { lock.withLock { several = newValue } } }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var several: Set<String> = []

    /// Whether the cover in the song's folder goes before the picture in the song: always in an album's folder. Where albums share one, only one chosen in Album Art that couldn't be put into the song.
    static func chosen(_ song: URL) -> Bool {
        let alone = !shared.contains(song.deletingLastPathComponent().path)
        for n in ["cover.jpg", "cover.png"] {   // only the one that would show
            if let f = try? FileHandle(forReadingFrom: song.deletingLastPathComponent().appending(path: n)) { let d = (try? f.read(upToCount: 65)) ?? Data(); return alone && !d.isEmpty || eta_chosen_cover([UInt8](d), d.count) }
        }
        return false
    }

    /// Title, artist and album from the names of the file and its folder, which is often all a DSD file has: "05 - Artist - Title (DSD256).dsf" in "Artist - Album [DSD64]".
    static func named(_ url: URL) -> SongTags {
        var t = eta_tags()
        defer { eta_tags_free(&t) }
        eta_tags_from_name(url.path, &t)
        return SongTags(t)
    }

    /// Without rate labels ("(DSD256)", "[DSD64]", "_DSD128"), underscores and doubled spaces.
    static func clean(_ s: String) -> String { var b = Array(s.utf8CString); eta_clean(&b); return String(cString: b) }
}
