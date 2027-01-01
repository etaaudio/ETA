// The covers of the songs, and the colours they give the window. SPDX-License-Identifier: MIT
import AVFoundation
import AppKit
import CryptoKit

/// Album covers, small: cover.jpg or cover.png in the album's folder, else the picture in the song, else another one in the folder. Kept for the session, and the library's on this Mac: from a NAS each takes 20 times as long, and more while it wakes up.
enum Cover {
    static let kept: NSCache<NSURL, NSImage> = { let c = NSCache<NSURL, NSImage>(); c.countLimit = 500; return c }()
    private static let none = NSImage()   // looked, and there is none

    /// Files have other covers now: what is kept for the session is read again, and the views that show one are told. `album`: the address of the one that changed; nil: any may have.
    /// Until the library has seen it, an album has the address of its cover before, so from here on its samples are neither used nor made, until the next start.
    static func forget(_ album: URL? = nil) {
        if let album, let f = sample(album) { for f in [f, mine(album, "\n700"), found(album)] { try? FileManager.default.removeItem(at: f) } } else if album == nil { try? FileManager.default.removeItem(at: samples) }
        lock.withLock { if let album { stale?.insert(album.path) } else { stale = nil } }
        kept.removeAllObjects(); NotificationCenter.default.post(name: changed, object: nil)
    }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var stale: Set<String>? = []   // songs whose album has another cover since the start; nil: all
    static let changed = Notification.Name("ETACoverChanged")

    /// The song that played last: its large cover stays on this Mac, and shows while its disk is away.
    static func keep(_ song: URL?) async {
        lock.withLock { last = song?.path }
        guard let song, await Task.detached(operation: { sample(of: song, 700) != nil }).value else { return }   // away already: what is kept is its
        let has = await large(song) != nil
        await Task.detached { try? FileManager.default.removeItem(at: lastFile); if has, let f = sample(of: song, 700) { link(f.path, lastFile.path) } }.value
    }
    nonisolated(unsafe) private static var last: String?
    private static var lastFile: URL { samples.appending(path: "last.jpg") }
    private static func lastCover(_ url: URL, _ most: Int) async -> NSImage? {
        guard lock.withLock({ last == url.path }) else { return nil }
        return await Task.detached { access(url.path, F_OK) == 0 ? nil : small(CGImageSourceCreateWithURL(lastFile as CFURL, nil), most) }.value
    }

    /// `turn`: a cover that isn't on this Mac waits there to be read; nil also if nobody wants it any more by then.
    static func of(_ url: URL, turn: CoverQueue? = nil) async -> NSImage? {
        if let i = kept.object(forKey: url as NSURL) { return i === none ? nil : i }
        var i = await Task.detached(priority: .utility) { local(url) }.value
        if i == nil {
            let place = await turn?.wait(url)
            if turn != nil, place == nil { return nil }
            let middle = await turn?.near.prefix(5).contains(url) == true   // its large picture comes next: both of one read
            i = await Task.detached(priority: .utility) { if let i = local(url) { return i }; return middle ? await whole(url, 160) : await here(url, sample(url), 160, 160, 0.8) { sample(url) } }.value
            if let place { await turn?.done(place) }
        }
        if let i { kept.setObject(i, forKey: url as NSURL) }
        else if await Task.detached(operation: { FileManager.default.fileExists(atPath: url.deletingLastPathComponent().path) }).value { kept.setObject(none, forKey: url as NSURL) }   // not while its drive is away
        if i == nil { return await lastCover(url, 160) }
        return i
    }

    /// The sample `f`, else the cover itself, which is kept as `f` with `side` pixels. `now`: what its sample is once it is read, another one if the cover changed meanwhile.
    private static func here(_ url: URL, _ f: URL?, _ side: Int, _ most: Int, _ quality: Double, _ now: () -> URL?) async -> NSImage? {
        guard let f else { return await read(url, most) }
        if let i = small(CGImageSourceCreateWithURL(f as CFURL, nil), most) { return i }
        let i = await read(url, side)
        guard let c = i?.cgImage(forProposedRect: nil, context: nil, hints: nil), let d = NSBitmapImageRep(cgImage: c).representation(using: .jpeg, properties: [.compressionFactor: quality]) else { return i }
        if now() == f {
            // The songs of an album have the same picture: one file with a name for each.
            let one = named(d); folder()
            if url.fragment != nil { try? d.write(to: f, options: .atomic) }
            else if FileManager.default.fileExists(atPath: one.path) || (try? d.write(to: one, options: .atomic)) != nil { unlink(f.path); link(one.path, f.path) }
        }
        return most < side ? small(CGImageSourceCreateWithData(d as CFData, nil), most) : i
    }

    /// About 11 KB each, and 150 KB for a large one. macOS empties this folder when the disk is full.
    // ponytail: the samples of covers that changed stay there; remove old ones if that ever adds up
    nonisolated(unsafe) static var samples = URL.cachesDirectory.appending(path: "ETA Player Covers")   // the tests have their own
    private static func named(_ d: Data) -> URL { samples.appending(path: SHA256.hash(data: d).map { String(format: "%02x", $0) }.joined() + ".jpg") }
    private static func folder() { try? FileManager.default.createDirectory(at: samples, withIntermediateDirectories: true) }
    private static func mine(_ url: URL, _ more: String = "") -> URL { named(Data((url.absoluteString + more).utf8)) }
    /// What the library kept as it looked for the colour: for any song in the folder, as it needn't have read the album's first one.
    private static func found(_ url: URL) -> URL { named(Data((url.deletingLastPathComponent().path + "#" + (url.fragment ?? "")).utf8)) }
    /// An album's cover if it is on this Mac. Asks nothing of the NAS.
    private static func local(_ url: URL) -> NSImage? {
        guard url.fragment != nil, let f = sample(url) else { return nil }
        return small(CGImageSourceCreateWithURL(f as CFURL, nil), 160) ?? small(CGImageSourceCreateWithURL(found(url) as CFURL, nil), 160)
    }
    /// The library has read a song's cover for its colour, `mark` in the album's address: small, it is kept, so that the row needn't read it again.
    static func store(_ i: CGImage, _ song: URL, _ mark: String) {
        guard let u = URL(string: "#" + mark, relativeTo: song)?.absoluteURL else { return }
        save(i, found(u))
    }
    private static func save(_ i: CGImage, _ f: URL) {
        let d = NSMutableData()
        guard !FileManager.default.fileExists(atPath: f.path), let o = CGImageDestinationCreateWithData(d, "public.jpeg" as CFString, 1, nil) else { return }
        CGImageDestinationAddImage(o, i, [kCGImageDestinationImageMaxPixelSize: 160, kCGImageDestinationLossyCompressionQuality: 0.8] as CFDictionary)
        if CGImageDestinationFinalize(o) { folder(); try? d.write(to: f, options: .atomic) }
    }

    /// For an album in the library: its address ends with the cover's colour (Album.cover), so another cover has another sample.
    private static func sample(_ url: URL) -> URL? {
        url.fragment == nil ? sample(of: url, 160) : lock.withLock({ stale?.contains(url.path) ?? true }) ? nil : mine(url)
    }
    /// For any song: the dates and sizes of the files its cover can be in tell whether it changed, whoever did it. Asking a NAS for them takes a moment, reading the cover much longer. Nil: the song isn't there.
    private static func sample(of url: URL, _ side: Int) -> URL? {
        func seen(_ path: String) -> String? { var s = stat(); return stat(path, &s) == 0 ? "\(s.st_size) \(s.st_mtimespec.tv_sec).\(s.st_mtimespec.tv_nsec) \(s.st_ctimespec.tv_sec).\(s.st_ctimespec.tv_nsec)" : nil }
        guard let song = seen(url.path) else { return nil }
        let dir = url.deletingLastPathComponent()
        // A cover beside the song counts for less once albums share the folder
        return named(Data(([url.path, "\(side)", song, SongTags.shared.contains(dir.path) ? "shared" : ""] + names.map { seen(dir.appendingPathComponent($0).path) ?? "" }).joined(separator: "\n").utf8))
    }

    /// For the top of the window: sharp. `most`: up to 700.
    /// With an album's address, the one kept on this Mac shows without asking the NAS whether it changed, as its small one does.
    static func large(_ url: URL, _ most: Int = 700, turn: CoverQueue? = nil) async -> NSImage? {
        if let i = await sharp(url, most) { return i }
        let place = await turn?.wait(url)
        if turn != nil, place == nil { return nil }
        let i = await Task.detached(priority: .userInitiated) { await whole(url, most) }.value
        if let place { await turn?.done(place) }
        if i == nil { return await lastCover(url, most) }
        return i
    }
    /// An album's large cover, only if it is on this Mac.
    private static func sharp(_ url: URL, _ most: Int = 700) async -> NSImage? {
        guard url.fragment != nil, sample(url) != nil else { return nil }
        return await Task.detached(priority: .userInitiated) { small(CGImageSourceCreateWithURL(mine(url, "\n700") as CFURL, nil), most) }.value
    }
    private static func whole(_ url: URL, _ most: Int) async -> NSImage? {
        let f = sample(of: url, 700), i = await here(url, f, 700, most, 0.9) { sample(of: url, 700) }
        if url.fragment != nil, let f, let own = sample(url), let c = i?.cgImage(forProposedRect: nil, context: nil, hints: nil) {   // both by its address, too
            let s = mine(url, "\n700"); unlink(s.path); link(f.path, s.path)
            save(c, own)
        }
        return i
    }
    /// The covers in an album's folder, the first one goes before the others.
    static let names = ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg"]

    /// The colour the cover gives the window (CoverHue.swift).
    static func hue(_ url: URL) async -> Double? { await of(url)?.cgImage(forProposedRect: nil, context: nil, hints: nil).flatMap(CoverHue.of) }

    private static func read(_ url: URL, _ most: Int = 160) async -> NSImage? {
        let dir = url.deletingLastPathComponent()
        func beside(_ names: ArraySlice<String>) -> NSImage? { for n in names { if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil), most) { return i } }; return nil }
        if SongTags.chosen(url), let i = beside(names.prefix(2)) { return i }
        if let d = await inside(url), let i = small(CGImageSourceCreateWithData(d as CFData, nil), most) { return i }
        return beside(names[...])
    }

    /// The picture in the song, as it is.
    static func inside(_ url: URL) async -> Data? {
        if let d = SongTags(url, picture: true)?.picture, CGImageSourceCreateWithData(d as CFData, nil).map(CGImageSourceGetCount) ?? 0 > 0 { return d }
        let tags = (try? await AVURLAsset(url: url).load(.metadata)) ?? []   // macOS knows some others
        guard let art = AVMetadataItem.metadataItems(from: tags, filteredByIdentifier: .commonIdentifierArtwork).first else { return nil }
        return try? await art.load(.dataValue)
    }

    static func small(_ s: CGImageSource?, _ most: Int) -> NSImage? {
        // Shrinking opens the whole picture: a small file with huge dimensions can need gigabytes
        guard let s, let p = CGImageSourceCopyPropertiesAtIndex(s, 0, nil) as? [CFString: Any],
              let w = p[kCGImagePropertyPixelWidth] as? Double, let h = p[kCGImagePropertyPixelHeight] as? Double, w * h <= 50e6,
              let i = CGImageSourceCreateThumbnailAtIndex(s, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: most,
                                                                 kCGImageSourceCreateThumbnailWithTransform: true] as CFDictionary) else { return nil }
        return NSImage(cgImage: i, size: .zero)
    }
}

/// The covers of a row that have to be read, from a NAS perhaps: two at once, the one nearest the middle first, and none while the row rushes by. One that leaves the row gives up its place; a read that has begun ends, and is kept.
@MainActor final class CoverQueue {
    static let row = CoverQueue()
    /// The covers around the middle, the nearest first.
    var near: [URL] = [] { didSet { if near.first != oldValue.first { quiet = .now + .seconds(0.15); next() } } }
    private var quiet = ContinuousClock.now, later: Task<Void, Never>?
    private var waiting: [(id: Int, url: URL, go: CheckedContinuation<Int?, Never>)] = [], reading: [Int: URL] = [:], ids = 0

    /// A number to call `done` with after the read; nil if the one who asks was cancelled meanwhile.
    func wait(_ url: URL) async -> Int? {
        ids += 1
        let id = ids
        return await withTaskCancellationHandler {
            await withCheckedContinuation { c in
                if Task.isCancelled { c.resume(returning: nil) } else { waiting.append((id, url, c)); next() }
            }
        } onCancel: { Task { @MainActor in if let i = self.waiting.firstIndex(where: { $0.id == id }) { self.waiting.remove(at: i).go.resume(returning: nil) } } }
    }

    func done(_ id: Int) { if reading.removeValue(forKey: id) != nil { next() } }

    private func next() {
        if ContinuousClock.now < quiet {
            if later == nil { later = Task { while ContinuousClock.now < quiet { try? await Task.sleep(until: quiet) }; later = nil; next() } }
            return
        }
        while reading.count < 2 {
            let free = waiting.indices.filter { !reading.values.contains(waiting[$0].url) }   // the same one twice: the second finds it on this Mac
            guard let i = free.min(by: { place(waiting[$0].url) < place(waiting[$1].url) }) else { return }
            let w = waiting.remove(at: i)
            reading[w.id] = w.url; w.go.resume(returning: w.id)
            Task { try? await Task.sleep(for: .seconds(30)); done(w.id) }   // a file that hangs doesn't keep the others waiting
        }
    }
    private func place(_ u: URL) -> Int { near.firstIndex(of: u) ?? .max }
}
