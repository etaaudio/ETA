// All the pictures of an album: those in its folders, and those inside its songs. SPDX-License-Identifier: MIT
import Foundation
import ImageIO

struct Art: Identifiable, Sendable {
    let id: String, name: String   // the path of its file, or of the song it is in
    var data: Data?                // only for one in a song

    private static let kinds: Set<String> = ["jpg", "jpeg", "png", "gif", "bmp", "tif", "tiff", "webp", "heic"]
    private var source: CGImageSource? { data.map { CGImageSourceCreateWithData($0 as CFData, nil) } ?? CGImageSourceCreateWithURL(URL(fileURLWithPath: id) as CFURL, nil) }
    /// Blocks the thread it is on.
    func image(_ most: Int = 700) -> CGImage? { Cover.small(source, most)?.cgImage(forProposedRect: nil, context: nil, hints: nil) }

    /// The folders with music and all above them: what is in there belongs to other albums.
    static func taken(_ folders: Set<String>) -> Set<String> {
        var all: Set<String> = []
        for f in folders { var d = f; while d.count > 1, all.insert(d).inserted { d = (d as NSString).deletingLastPathComponent } }
        return all
    }

    /// The picture files, the cover first: of the songs' folders and those in them without music, such as "Scans"; from "CD 1" also of the folder it is in. None where albums share a folder: nobody knows whose they are. Blocks the thread it is on.
    static func files(_ songs: [URL], taken: Set<String>) -> [Art] {
        func disc(_ f: String) -> Bool { (f as NSString).lastPathComponent.range(of: #"^(cd|dis[ck]|dvd)[ _.-]*\d"#, options: [.regularExpression, .caseInsensitive]) != nil }
        var dirs: [String] = [], all: [(file: URL, size: Int)] = []
        for u in songs {
            let d = u.deletingLastPathComponent().path, up = (d as NSString).deletingLastPathComponent
            for f in disc(d) ? [up, d] : [d] where !dirs.contains(f) && !SongTags.shared.contains(f) { dirs.append(f) }
        }
        func look(_ dir: String, _ deep: Int) {
            let keys: [URLResourceKey] = [.isDirectoryKey, .fileSizeKey]
            let list = ((try? FileManager.default.contentsOfDirectory(at: URL(fileURLWithPath: dir, isDirectory: true), includingPropertiesForKeys: keys, options: .skipsHiddenFiles)) ?? [])
                .map { (URL(fileURLWithPath: dir + "/" + $0.lastPathComponent), try? $0.resourceValues(forKeys: Set(keys))) }   // not its own path: macOS may write "/private/var" for "/var"
            let inner = list.filter { $0.1?.isDirectory == true && !$0.0.lastPathComponent.hasPrefix("@") }.map(\.0.path)   // "@eaDir" is Synology's own
            if deep == 0, !songs.contains(where: { $0.deletingLastPathComponent().path == dir }), inner.contains(where: { taken.contains($0) && !disc($0) }) { return }   // above "CD 1", but not of one album
            for (u, v) in list where v?.isDirectory == false && kinds.contains(u.pathExtension.lowercased()) && all.count < 300 { all.append((u, v?.fileSize ?? 0)) }
            if deep < 2 { for d in inner where !taken.contains(d) { look(d, deep + 1) } }
        }
        for d in dirs { look(d, 0) }

        let own = all.filter { !$0.file.lastPathComponent.hasPrefix("AlbumArt_{") && $0.file.lastPathComponent != "AlbumArtSmall.jpg" }   // Windows Media Player's small copies of the cover
        if !own.isEmpty { all = own }

        func rank(_ u: URL) -> Int { let n = u.lastPathComponent.lowercased(); return Cover.names.firstIndex(of: n).flatMap { dirs.contains(u.deletingLastPathComponent().path) ? $0 : nil } ?? (n.contains("cover") || n.contains("front") ? 10 : 11) }
        all.sort { let (a, b) = (rank($0.file), rank($1.file)); return a != b ? a < b : $0.file.path.localizedStandardCompare($1.file.path) == .orderedAscending }
        var one: [(file: URL, size: Int)] = []   // a copy with the same bytes shows once
        for a in all where !one.contains(where: { $0.size == a.size && FileManager.default.contentsEqual(atPath: $0.file.path, andPath: a.file.path) }) { one.append(a) }
        return one.map { Art(id: $0.file.path, name: $0.file.lastPathComponent) }
    }

    /// The pictures inside the songs that aren't among `files`, also not in another size.
    static func inside(_ songs: [URL], files: [Art]) async -> [Art] {
        var new: [Art] = [], seen: Set<Data> = [], looks: [Data]?
        for u in songs {
            if Task.isCancelled { break }
            guard let d = await Cover.inside(u), seen.insert(d).inserted else { continue }
            let a = Art(id: u.path, name: "In “\(u.lastPathComponent)”", data: d)
            guard let l = await onThread({ a.look }) else { continue }
            if looks == nil { looks = await onThread { files.compactMap(\.look) } }
            if looks!.contains(where: { alike($0, l) }) { continue }
            looks!.append(l); new.append(a)
        }
        return new
    }
    private var look: Data? { image(160).flatMap { Look.of($0).small } }
    /// The same picture, saved again: closer than any two pages of a booklet.
    private static func alike(_ a: Data, _ b: Data) -> Bool { a.count == b.count && zip(a, b).reduce(0) { $0 + abs(Int($1.0) - Int($1.1)) } < a.count * 5 }
}
