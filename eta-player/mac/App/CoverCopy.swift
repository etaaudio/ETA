// The Covers step of Tidy Up Library: a cover that is only inside the songs also goes beside them, as it is. SPDX-License-Identifier: MIT
import Foundation
import ImageIO

/// An album's songs in one folder.
struct CoverCopy: Sendable {
    let folder: String, title: String, artist: String, song: URL
    var cover: URL?   // to show it; nil: the album has none

    /// Those with a cover, but none in their folder. Not where albums share one: it would be the others' cover, too. Blocks the thread it is on.
    static func lacking(_ all: [CoverCopy]) -> [CoverCopy] {
        let one = Dictionary(grouping: all, by: \.folder).values.filter { $0.count == 1 && $0[0].cover != nil }.map { $0[0] }.sorted { $0.folder.localizedStandardCompare($1.folder) == .orderedAscending }
        let lock = NSLock()
        nonisolated(unsafe) var bare: Set<String> = []
        DispatchQueue.concurrentPerform(iterations: one.count) { i in if isBare(one[i].folder) { lock.withLock { _ = bare.insert(one[i].folder) } } }
        return one.filter { bare.contains($0.folder) }
    }
    /// No cover in it, however its name is written. One that can't be listed may have one.
    private static func isBare(_ folder: String) -> Bool {
        (try? FileManager.default.contentsOfDirectory(atPath: folder)).map { Set($0.map { $0.lowercased() }).isDisjoint(with: Cover.names) } ?? false
    }

    /// The very bytes in the song, as cover.jpg or cover.png. False: nothing was written. Blocks the thread it is on.
    func save() -> Bool {
        guard let d = SongTags(song, picture: true)?.picture, Cover.small(CGImageSourceCreateWithData(d as CFData, nil), 160) != nil, Self.isBare(folder) else { return false }
        let jpeg = d.starts(with: [0xFF, 0xD8, 0xFF]), png = d.starts(with: [0x89, 0x50, 0x4E, 0x47])
        guard jpeg || png else { return false }
        let path = folder + (jpeg ? "/cover.jpg" : "/cover.png"), f = open(path, O_WRONLY | O_CREAT | O_EXCL, 0o644)   // never one that is there, even if it came just now
        guard f >= 0 else { return false }
        let h = FileHandle(fileDescriptor: f, closeOnDealloc: false)
        var ok = (try? h.write(contentsOf: d)) != nil && (try? h.synchronize()) != nil
        ok = close(f) == 0 && ok
        if !ok { unlink(path) }   // half of a cover, and ours
        return ok
    }
}
