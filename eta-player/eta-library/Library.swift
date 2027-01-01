// The music library: finds the albums in folders. How they are searched and sorted is in Albums.swift. SPDX-License-Identifier: MIT
//
// Needs Cover and CoverHue from ETA Player (from-eta/ has copies for this repo's own app and tests).
import AppKit
import AudioToolbox
import AVFoundation
import Vision

extension LibrarySong {
    static let kinds: Set<String> = ["flac", "m4a", "alac", "wav", "wave", "aif", "aiff", "aifc", "caf", "dsf", "dff", "mp3", "aac", "wma"]   // what ETA Player plays

    /// The song's tags and length.
    static func read(_ url: URL, changed: Double) async -> LibrarySong {
        var (s, more) = start(url, changed)
        if more { await s.readRest() }
        return s
    }

    /// What can be read on the thread it is called on, and whether there is more: for a NAS, where any read can hang, and
    /// Swift's own few threads must not.
    static func start(_ url: URL, _ changed: Double) -> (LibrarySong, more: Bool) {
        var more = false
        var s = LibrarySong(path: url.path, changed: changed)
        let named = SongTags.named(url), dsd = ["dsf", "dff"].contains(url.pathExtension.lowercased())
        if let t = SongTags(url) {
            s.title = t.title; s.artist = t.artist; s.album = t.album; s.albumArtist = t.albumArtist; s.genre = t.genre; s.composer = t.composer
            s.year = t.year; s.day = t.day; s.track = t.track; s.bpm = t.bpm; s.seconds = t.seconds; s.format = t.format; s.kbps = s.lossy ? t.kbps : nil
        } else {   // macOS reads some others
            more = true
            s.format = SoundFormat(); s.day = 0
            var f: AudioFileID?
            if AudioFileOpenURL(url as CFURL, .readPermission, 0, &f) == noErr, let f {
                defer { AudioFileClose(f) }
                s.format = .of(f, url); s.kbps = s.lossy ? 0 : nil
                var n = UInt32(MemoryLayout<Double>.size), info: Unmanaged<CFDictionary>?
                AudioFileGetProperty(f, kAudioFilePropertyEstimatedDuration, &n, &s.seconds)
                n = UInt32(MemoryLayout<Unmanaged<CFDictionary>?>.size)
                if AudioFileGetProperty(f, kAudioFilePropertyInfoDictionary, &n, &info) == noErr, let i = info?.takeRetainedValue() as? [String: Any] {
                    let t = { (k: String) in (i[k] as? String ?? (i[k] as? NSNumber)?.stringValue ?? "").trimmingCharacters(in: .whitespacesAndNewlines) }
                    s.title = t(kAFInfoDictionary_Title); s.artist = t(kAFInfoDictionary_Artist); s.album = t(kAFInfoDictionary_Album)
                    s.genre = t(kAFInfoDictionary_Genre); s.composer = t(kAFInfoDictionary_Composer)
                    s.dated(t(kAFInfoDictionary_Year)); s.dated(t(kAFInfoDictionary_RecordedDate))
                    s.track = Int(t(kAFInfoDictionary_TrackNumber).prefix { $0.isNumber })
                    s.bpm = tempo(t(kAFInfoDictionary_Tempo))
                }
            }
        }
        if dsd { if s.artist.isEmpty { s.artist = named.artist }; if s.album.isEmpty { s.album = named.album } }
        if s.title.isEmpty { s.title = named.title }
        return (s, more)
    }

    mutating func readRest() async {
        for m in (try? await AVURLAsset(url: url).load(.metadata)) ?? [] {   // what AudioToolbox leaves out
            let key = (m.identifier?.rawValue ?? "").removingPercentEncoding?.lowercased() ?? "", last = key.split(separator: "/").last.map(String.init) ?? ""
            guard ["tbpm", "tmpo", "bpm", "tempo", "tpe2", "aart", "albumartist", "album artist", "tcon", "©gen", "genre", "tyer", "tdrc", "©day", "date"].contains(last) else { continue }
            var v = (try? await m.load(.stringValue)) ?? nil
            if v == nil { v = ((try? await m.load(.numberValue)) ?? nil)?.stringValue }
            guard let v, !v.isEmpty else { continue }
            switch last {
            case "tbpm", "tmpo", "bpm", "tempo": bpm = bpm ?? Self.tempo(v)
            case "tpe2", "aart", "albumartist", "album artist": albumArtist = v
            case "tcon", "©gen", "genre": if genre.isEmpty { genre = v }
            default: dated(v)
            }
        }
    }

    /// The first date gives the year; another of that year may know the day.
    private mutating func dated(_ s: String) {
        let d = Int(eta_date(s))
        if year == nil, d > 0 { year = d / 10000 }
        if (day ?? 0) == 0, year == d / 10000 { day = d % 10000 }
    }

    private static func tempo(_ s: String) -> Double? { Double(s).flatMap { (20...400).contains($0) ? $0 : nil } }   // 0 is how some programs write "unknown"
}

extension Look {
    /// 24 by 24, four bytes each, red first.
    static func pixels(_ i: CGImage) -> [UInt8] {
        let n = 24
        var px = [UInt8](repeating: 0, count: n * n * 4)
        px.withUnsafeMutableBytes {
            let c = CGContext(data: $0.baseAddress, width: n, height: n, bitsPerComponent: 8, bytesPerRow: n * 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
            c?.interpolationQuality = .high
            c?.draw(i, in: CGRect(x: 0, y: 0, width: n, height: n))
        }
        return px
    }

    static func of(_ i: CGImage, _ song: URL? = nil) -> Look {
        var seen = eta_seen()
        eta_look(pixels(i), 0, &seen)
        return Look(hue: seen.hue < 0 ? nil : seen.hue, light: seen.light, things: Things.may(song) ? Things.on(i) : nil, small: withUnsafeBytes(of: seen.small) { Data($0) })
    }
}

/// What is on the covers. While music plays, only on those of the albums in the queue: the others get their turn after it.
enum Things {
    private static let lock = NSLock()
    nonisolated(unsafe) private static var folders: Set<String>?   // those of the queue while it plays
    static func only(_ songs: Set<String>?) { let f = songs.map { Set($0.map { ($0 as NSString).deletingLastPathComponent }) }; lock.withLock { folders = f } }
    static func may(_ song: URL?) -> Bool { lock.withLock { folders.map { f in song.map { f.contains($0.deletingLastPathComponent().path) } ?? false } ?? true } }

    /// Apple's own recognition, on the neural engine where there is one: about 10 ms a cover. Half sure at least: below that it saw a guitar in a trumpet.
    static func on(_ i: CGImage) -> [String] {
        let r = VNClassifyImageRequest()
        if let d = try? r.supportedComputeStageDevices[.main]?.first(where: { if case .neuralEngine = $0 { true } else { false } }) { r.setComputeDevice(d, for: .main) }
        try? VNImageRequestHandler(cgImage: i).perform([r])
        return (r.results ?? []).filter { $0.confidence >= 0.5 && !vague.contains($0.identifier) }.map { $0.identifier.replacingOccurrences(of: "_", with: " ") }.sorted()
    }
    private static let vague: Set = ["adult", "structure", "sign", "document", "printed_page", "screenshot", "art", "outdoor", "land", "liquid", "container", "media", "cd", "material", "recreation", "wood_processed", "wood_natural",
                                     "music", "headgear", "clothing", "optical_equipment", "flame", "decoration"]
}

// MARK: - Files that hang

/// Runs this on a thread of its own. Swift has only a few for everybody, and they must never wait for a NAS.
func onThread<R>(_ job: @escaping @Sendable () -> R) async -> R {
    await withCheckedContinuation { c in
        let t = Thread { c.resume(returning: autoreleasepool { job() }) }
        t.qualityOfService = .utility
        t.start()
    }
}

/// What the job returns, or nil once it takes longer than `limit` seconds or isn't wanted any more: a hung read can't be cancelled, only left behind.
func within<R: Sendable>(_ limit: Double, _ job: @escaping @Sendable () async -> R) async -> R? {
    let first = First<R?>()
    let t = Task.detached(priority: .utility) { first.give(await job()) }
    DispatchQueue.global().asyncAfter(deadline: .now() + limit) { first.give(nil) }
    defer { t.cancel() }
    return await withTaskCancellationHandler { await withCheckedContinuation { first.wait($0) } } onCancel: { first.give(nil) }
}

/// Passes on the first answer only.
private final class First<T>: @unchecked Sendable {
    private let lock = NSLock()
    private var answer: T?, waiting: CheckedContinuation<T, Never>?

    func give(_ a: T) {
        let w: CheckedContinuation<T, Never>? = lock.withLock { if answer != nil { return nil }; answer = a; defer { waiting = nil }; return waiting }
        w?.resume(returning: a)
    }
    func wait(_ c: CheckedContinuation<T, Never>) {
        if let a: T = lock.withLock({ if answer == nil { waiting = c }; return answer }) { c.resume(returning: a) }
    }
}

// MARK: - The library

@MainActor final class MusicLibrary: ObservableObject {
    @Published private(set) var albums: [Album] = [] {
        didSet {   // the search looks through the songs themselves until their word list is there
            words = nil; listing?.cancel()
            listing = Task { [albums] in
                guard (try? await Task.sleep(for: .seconds(0.3))) != nil else { return }   // while folders are read, this changes all the time
                let w = await Task.detached(priority: .utility) { WordList(albums) }.value
                if !Task.isCancelled { words = w }
            }
        }
    }
    private(set) var words: WordList?
    /// The albums as they are in the folders, before those with the same cover are put together; and for each the one it is in.
    private(set) var parts: [Album] = []
    private var home: [Album.ID: Album.ID] = [:]
    /// All editions of an album as one, or each by itself: for EditionsButton.
    @Published var editions = UserDefaults.standard.object(forKey: "libraryEditions") as? Bool ?? true {
        didSet { if editions != oldValue { UserDefaults.standard.set(editions, forKey: "libraryEditions"); Task { await show() } } }
    }
    private var listing: Task<Void, Never>?
    @Published private(set) var doing: String?   // what it is busy with
    @Published private(set) var missing: [String] = []   // what can't be read now: a folder on a NAS that is off, or only a folder in it without permission
    @Published private(set) var folders: [String] = []

    var patience = 30.0   // seconds until a file counts as hung; a sleeping NAS disk needs about 15
    var look: @Sendable (URL, SongTags?) -> Look? = { Read.look($0, $1) }, hear: @Sendable (URL, Double) async -> Heard? = { await Tempo.hear($0, seconds: $1) }   // the tests have some that hang

    // Where the view is, so that it is there again after another one took its place.
    @Published var query = ""
    var picked: Album.ID?   // the album you went to: stays in the middle when the order changes
    @Published var opened: Album.ID?   // the album shown by itself; none: the covers
    @Published var front: URL?   // the cover you stopped at, for what a player draws in its colour
    @Published private(set) var asked = 0
    @Published var chosen: Set<Album.ID> = []   // the albums selected on the strip; none: all of them show

    /// Opens this album; a new one goes to the middle of the covers, as soon as it is read.
    func show(_ id: Album.ID) { let id = home[id] ?? id; query = ""; chosen = []; picked = id; opened = albums.contains { $0.id == id } ? id : nil; asked += 1; sought = nil }

    /// To the covers, with this song's album in the middle and nothing searched for: as a player opens. An album that isn't here: the first one.
    func start(at song: String?) { query = ""; chosen = []; opened = nil; sought = nil; picked = song.flatMap(album(with:)); asked += 1 }

    /// From an open album back to the covers. It is in the middle there, in whatever order.
    func toCovers() { if let opened { picked = opened; if near.first != opened { asked += 1 } }; opened = nil }   // asked: another one was in the middle behind it

    /// Out of the search. The album you were looking at stays in the middle.
    func leave() { picked = opened ?? near.first ?? picked; query = "" }
    @Published var leaving = false   // the pointer is where a click leaves the search: its ✕ lights up

    /// The song that plays, by its path: the lists and the covers mark it.
    struct Now: Equatable { var path: String, paused: Bool }
    @Published var now: Now?
    var sought: String?   // the song to bring into view once its album is open

    /// The album this song is in; nil if it isn't in the library. Asks no disk.
    func album(with song: String) -> Album.ID? {
        guard let s = kept.songs[song], kept.folders.contains(where: { Self.inside(song, $0) }) else { return nil }
        return home[s.albumID]   // nil while it is still being read
    }
    /// The song in this album's list that this one is: itself, or the one that stands for a copy put together with it (SameCover.swift).
    func listed(_ song: String, in a: Album) -> String? {
        if a.songs.contains(where: { $0.path == song }) { return song }
        guard album(with: song) == a.id, let s = kept.songs[song] else { return nil }
        return a.twin(of: s)?.path
    }
    /// Opens the album this song is in, with the song in view. False, and nothing happens, if it isn't in the library.
    func show(song: String) -> Bool {
        guard let id = album(with: song) else { return false }
        show(id); sought = albums.first { $0.id == id }.flatMap { listed(song, in: $0) }
        return true
    }

    /// Shows only this artist's albums, as a search that can be cleared. False, and nothing happens, if there are none.
    func show(artist: String) -> Bool {
        let q = "artist:\"=\(artist.filter { !"\"“”".contains($0) })\" ", s = Search(q)
        guard !artist.isEmpty, albums.contains(where: { !s.songs(in: $0).isEmpty }) else { return false }
        opened = nil; chosen = []; query = q
        return true
    }

    /// The one album here that all of these are: its folder, or songs of it. Nil for anything new, and for several albums.
    func album(of urls: [URL]) -> Album.ID? {
        let paths = urls.map(Self.real), here = { (s: String, p: String) in s == p || Self.inside(s, p) }
        guard paths.allSatisfy({ p in kept.folders.contains { here(p, $0) } }) else { return nil }
        let hit = parts.filter { $0.songs.contains { s in paths.contains { here(s.path, $0) } } }, ids = Set(hit.map { home[$0.id] ?? $0.id })
        return ids.count == 1 && paths.allSatisfy { p in hit.contains { $0.songs.contains { here($0.path, p) } } } ? ids.first : nil
    }

    /// A drag along the strip selects this stretch of the row; with a selection, it undoes that instead. Stays as near as it can to number `middle`.
    func drag(_ stretch: ClosedRange<Int>, of row: [Album], middle: Int) {
        chosen = chosen.isEmpty ? Set(row[stretch].map(\.id)) : []
        picked = nearest(middle, in: row)
    }

    /// What shows of the row. A selection with nothing in it is cleared, but not by a search that finds nothing: that may be half typed ("year:19").
    func narrow(_ row: [Album]) -> [Album] {
        if row.isEmpty || chosen.isEmpty { return row }
        let some = row.filter { chosen.contains($0.id) }
        if some.isEmpty { chosen = []; return row }
        return some
    }

    /// The album that shows nearest to number `i` of the row.
    func nearest(_ i: Int, in row: [Album]) -> Album.ID? {
        row.indices.filter { chosen.isEmpty || chosen.contains(row[$0].id) }.min { abs($0 - i) < abs($1 - i) }.map { row[$0].id }
    }

    private struct Kept: Codable, Equatable {
        var folders: [String] = [], songs: [String: LibrarySong] = [:], looks: [String: Look] = [:]
        var dates: [String: Double]?   // of every folder with all its songs known: only those with another date are read

        /// `songs` also has those of folders that were removed, in case they come back. These are the others.
        // ponytail: kept for good, about 200 bytes a song; forget the oldest if that ever adds up
        var current: [LibrarySong] {
            let roots = folders.map { $0.hasSuffix("/") ? $0 : $0 + "/" }
            return songs.values.filter { s in roots.contains { s.path.hasPrefix($0) } }
        }
    }

    /// `Kept` as it is in the file, a list for each field: opens in about 60% of the time that an object for each song takes, and saves three times as fast.
    private struct Columns: Codable {
        var folders: [String]
        var path, title, artist, album, albumArtist, genre, composer: [String]
        var changed, seconds: [Double], year, track: [Int?], bpm: [Double?], heard: [Bool]
        var formats: [SoundFormat]?, format: [Int]?   // each different one once, and for each song which; -1: not known. Since the order by format
        var key: [Int?]?   // since the order by tempo goes by key
        var day: [Int?]?   // since the order by date
        var kbps: [Int?]?  // since of two copies in a folder the better one shows
        var version: Int?   // of the ETA Player that wrote it; nil: 1.2.11 or older
        var whole: Bool?    // nothing is missing that `fill` could find
        var lookID: [String], hue: [Double?], light: [Double], things: [[String]?]?, small: [Data?]?   // small: since albums with the same cover are one
        var dated: [String]?, date: [Double]?

        static let now = 2   // 2: the cover in an album's folder goes before the picture in the songs

        init(_ k: Kept, whole: Bool) {
            version = Self.now; self.whole = whole
            let s = Array(k.songs.values), l = Array(k.looks), d = k.dates.map(Array.init)
            folders = k.folders
            path = s.map(\.path); title = s.map(\.title); artist = s.map(\.artist); album = s.map(\.album); albumArtist = s.map(\.albumArtist)
            genre = s.map(\.genre); composer = s.map(\.composer); changed = s.map(\.changed); seconds = s.map(\.seconds)
            year = s.map(\.year); track = s.map(\.track); bpm = s.map(\.bpm); heard = s.map(\.heard)
            let f = Array(Set(s.compactMap(\.format))), number = Dictionary(uniqueKeysWithValues: zip(f, f.indices))
            formats = f; format = s.map { $0.format.flatMap { number[$0] } ?? -1 }
            key = s.map(\.key); day = s.map(\.day); kbps = s.map(\.kbps)
            lookID = l.map(\.key); hue = l.map(\.value.hue); light = l.map(\.value.light); things = l.map(\.value.things); small = l.map(\.value.small)
            dated = d?.map(\.key); date = d?.map(\.value)
        }

        /// Nil if the lists don't fit together: a damaged file.
        var kept: Kept? {
            let n = path.count
            guard [title, artist, album, albumArtist, genre, composer].allSatisfy({ $0.count == n }), [changed.count, seconds.count, year.count, track.count, bpm.count, heard.count].allSatisfy({ $0 == n }),
                  format.map({ $0.count == n }) ?? true, key.map({ $0.count == n }) ?? true, day.map({ $0.count == n }) ?? true, kbps.map({ $0.count == n }) ?? true, hue.count == lookID.count, light.count == lookID.count, things.map({ $0.count == lookID.count }) ?? true, small.map({ $0.count == lookID.count }) ?? true, dated?.count == date?.count else { return nil }
            var k = Kept(); k.folders = folders
            let formats = formats ?? [], format = format
            k.songs = Dictionary(path.indices.map { i in
                (path[i], LibrarySong(path: path[i], changed: changed[i], title: title[i], artist: artist[i], album: album[i], albumArtist: albumArtist[i], genre: genre[i], composer: composer[i],
                                      year: year[i], day: day?[i], track: track[i], seconds: seconds[i], bpm: bpm[i], heard: heard[i],
                                      format: format.flatMap { formats.indices.contains($0[i]) ? formats[$0[i]] : nil }, key: key?[i], kbps: kbps?[i]))
            }) { $1 }
            k.looks = Dictionary(lookID.indices.map { (lookID[$0], Look(hue: hue[$0], light: light[$0], things: things?[$0], small: small?[$0])) }) { $1 }
            if let dated, let date { k.dates = Dictionary(zip(dated, date)) { $1 } }
            return k
        }
    }
    private var kept = Kept(), saved = Kept()
    private let file: URL
    private nonisolated var copy: URL { file.deletingPathExtension().appendingPathExtension("before.json") }   // the index as the last version left it, should this one spoil it
    private enum Before { case copy, aside }
    private let writing = NSLock()
    private nonisolated(unsafe) var before: Before?, newest = 0   // guarded by `writing`: what to do with the file there before the first save (keep it beside the new one, or, if it can't be read, move it out of the way), and the number of the save that is in the file
    private var work: Task<Void, Never>?, shown = Date.distantPast

    /// What was found before shows at once and is taken to be right. Only after `wait`, with the player long open, are the
    /// folders that changed since read, quietly.
    init(file: URL = .applicationSupportDirectory.appending(path: "ETA Library/library.json"), wait: Duration = .seconds(15)) {
        self.file = file
        func open(_ u: URL) -> Columns? { (try? Data(contentsOf: u)).flatMap { try? JSONDecoder().decode(Columns.self, from: $0) } }
        if let c = open(file), let k = c.kept {
            kept = k; saved = k; whole = c.whole == true && c.key != nil && c.day != nil && c.kbps != nil && c.small != nil
            if c.version != Columns.now { before = .copy }
            if c.version ?? 0 < 2 { kept.dates = kept.dates?.mapValues { _ in -1 } }   // every cover once more, but no song. Until that is done the file has it so, too
        } else {
            if FileManager.default.fileExists(atPath: file.path) { before = .aside }
            if let k = open(copy)?.kept { kept = k }   // not `saved`: the first look saves it
            // In ETA Player 1.2.6 it was index.json, with an object for each song. Left as it is: that version can't read the new one, and would start anew over it.
            else if let d = try? Data(contentsOf: file.deletingLastPathComponent().appending(path: "index.json")), let k = try? JSONDecoder().decode(Kept.self, from: d) { kept = k }
        }
        NotificationCenter.default.addObserver(forName: NSApplication.willTerminateNotification, object: nil, queue: .main) { [weak self] _ in MainActor.assumeIsolated { self?.close() } }
        folders = kept.folders
        parts = Album.gather(kept.current, looks: kept.looks); SongTags.shared = Self.shared(parts)
        (albums, home) = Album.together(parts, editions: editions)
        if !folders.isEmpty { work = Task { try? await Task.sleep(for: wait); if !Task.isCancelled { await look() } } }
    }

    func add(_ urls: [URL]) {
        for p in urls.map(Self.real) where !kept.folders.contains(where: { $0 == p || Self.inside(p, $0) }) {
            kept.folders.removeAll { Self.inside($0, p) }   // now part of the new one
            kept.folders.append(p)
        }
        scan()
    }

    /// What was read from its songs is kept: added again, they show at once, and only changed files are read.
    func remove(_ folder: String) { kept.folders.removeAll { $0 == folder }; scan() }

    /// Reads the folders where something was added, deleted or renamed. `everyFile` also finds files that were only written
    /// to, such as by some tag editors; `again` reads every tag, cover and tempo anew.
    func scan(everyFile: Bool = false, again: Bool = false) {
        if everyFile || again { kept.dates = nil }
        folders = kept.folders
        if again { for k in kept.songs.keys { kept.songs[k]?.changed = -1 } }   // songs that can't be reached now stay as they are, and so do their covers' colours
        let before = work
        before?.cancel(); filling?.cancel(); looked = false   // it starts again after this
        work = Task { await before?.value; if !Task.isCancelled { await look() } }
    }

    /// Songs in these folders were written to. That need not change a folder's date, so they are read anyhow.
    func scan(in some: [String]) {
        for d in (kept.dates ?? [:]).keys where some.contains(where: { d == $0 || Self.inside(d, $0) }) { kept.dates?[d] = -1 }
        scan()
    }

    func done() async { while let w = work { await w.value; if w == work { break } }; while let n = filling { await n.value; if n == filling { return } } }

    /// The songs in the player's queue while it plays, else nil. The neural engine leaves the covers of other albums for later then.
    var playing: Set<String>? { didSet { if playing != oldValue { Things.only(playing); if looked { fill() } } } }
    private var filling: Task<Void, Never>?, looked = false
    private var whole = false   // see Columns
    private var failed: Set<String> = []   // folders where a cover or a song hung in the last look
    /// The albums on screen: they get what they lack first.
    var near: [Album.ID] = []

    /// What songs and covers lack that were read by an older ETA Player, or while music played. One album after the other, each file opened once, and while music plays only those in the queue.
    private func fill() {
        if whole { return }
        let last = filling
        last?.cancel()
        filling = Task { [look, hear] in
            await last?.value
            @MainActor func lacks(_ a: Album) -> Bool { a.songs.contains { kept.songs[$0.path].map(\.lacks) ?? true } || a.look != nil && kept.looks[a.id].map { $0.things == nil || $0.small == nil } == true }
            // While music plays, others get only the small picture that tells which albums are one: that takes a read, not the neural engine.
            var left = parts.filter { a in lacks(a) && (playing.map { q in a.songs.contains { q.contains($0.path) } } ?? true || a.look.map { $0.small == nil } == true) }.map(\.id)
            var twins: [String: [Album.ID]] = [:]   // copies of an album: one read is enough for all of them
            @MainActor func twin(_ a: Album) -> String { "\(home[a.id] ?? a.id)\n\(a.look?.hue ?? -1) \(a.look?.light ?? -1)" }
            for a in parts where a.look != nil && a.look?.small == nil { twins[twin(a), default: []].append(a.id) }
            let all = Dictionary(parts.map { ($0.id, $0) }) { a, _ in a }, many = left.count
            var todo = Set(left), away = missing, seen = Date() - 9, told = Date.distantPast, some = false
            left.reverse()   // from the end is quick
            // `seen`: what is on screen shows after a second, the rest every ten
            while !Task.isCancelled, let id = near.first(where: todo.contains) ?? left.popLast() {
                guard todo.remove(id) != nil, let a = all[id], !away.contains(where: { Self.inside(a.songs[0].path, $0) }) else { continue }
                if told.timeIntervalSinceNow < -0.5 { doing = "Updating library, \((many - todo.count).formatted()) of \(many.formatted())"; told = Date() }
                let new = a.songs.filter(\.lacks).map(\.url), first = a.look != nil && (a.look?.things == nil || a.look?.small == nil) ? a.songs[0].url : nil
                let got = await within(patience) { await onThread {
                    let h = first.flatMap { SongTags($0, picture: true) }
                    return (new.map { u in let t = u == first && h != nil ? h : SongTags(u); return (u.path, t?.format ?? SoundFormat.read(u), t?.year, t?.day ?? 0, t?.kbps ?? 0) }, first.map { u in look(u, h) ?? (FileManager.default.isReadableFile(atPath: u.path) ? Look(light: -1, things: []) : nil) })
                } }
                guard let (formats, l) = got else { away += kept.folders.filter { Self.inside(a.songs[0].path, $0) }; continue }   // it hung: the others in its folder at the next start
                for case let (p, f?, y, d, k) in formats { if var s = kept.songs[p] { s.format = s.format ?? f; s.kbps = s.lossy ? k : nil; s.year = y ?? s.year; s.day = d;   /* the original date, too */ kept.songs[p] = s; some = true } }
                if var l = l ?? nil, let old = kept.looks[id] {   // all of it: if it isn't the cover that was there, its colour is another too
                    if l.light < 0 { kept.looks[id]?.things = []; kept.looks[id]?.small = Data() } else {
                        l.things = l.things ?? old.things; kept.looks[id] = l
                        for t in twins[twin(a)] ?? [] where t != id && kept.looks[t]?.small == nil { kept.looks[t] = l; if !lacks(all[t]!) { todo.remove(t) } }
                    }   // below 0: there is no picture any more, and none to look for again
                    some = true
                }
                if seen.timeIntervalSinceNow < -10, some { await show(); await saveSome(); seen = Date(); some = false }
            }
            // Then the keys, which take the longest: the same three songs speak for an album as for tempo.
            @MainActor func unheard(_ a: Album) -> [LibrarySong] { a.songs.prefix(3).filter { kept.songs[$0.path].map { $0.key == nil } ?? false } }
            // Not where something hung or couldn't be read just now: next time.
            var mute = Set(parts.filter { a in !unheard(a).isEmpty && !a.songs.contains { failed.contains($0.folder) } && playing.map { q in a.songs.contains { q.contains($0.path) } } ?? true }.map(\.id)), done = 0
            let count = mute.count
            while !Task.isCancelled, let id = near.first(where: mute.contains) ?? mute.first {
                var next = [id]   // two albums side by side: measured on an M1, more than four songs at once are no faster
                mute.remove(id)
                if let id = near.first(where: mute.contains) ?? mute.first { next.append(id); mute.remove(id) }
                done += next.count
                if told.timeIntervalSinceNow < -0.5 { doing = "Finding musical keys, \(done.formatted()) of \(count.formatted())"; told = Date() }
                let songs = next.compactMap { all[$0] }.flatMap(unheard).filter { s in !away.contains { Self.inside(s.path, $0) } }, limit = 4 * patience
                await withTaskGroup(of: (LibrarySong, (Heard?, Bool)?).self) { g in
                    for s in songs { g.addTask(priority: .utility) { (s, await within(limit) { await Self.listen(s, hear) }) } }
                    for await (s, got) in g where !Task.isCancelled {   // cut short, it may be wrong
                        if let (h, read) = got { if read { keep(h, s.path); some = true } } else { away += kept.folders.filter { Self.inside(s.path, $0) } }
                    }
                }
                if seen.timeIntervalSinceNow < -10, some { await show(); await saveSome(); seen = Date(); some = false }
            }
            if some { await show() }
            whole = !Task.isCancelled && !parts.contains { lacks($0) || !unheard($0).isEmpty }
            if some || whole { await save() }   // whole: anew in this version's form, even if little was missing
            if !Task.isCancelled { doing = nil }
        }
    }

    /// The real path, not a link's: the songs are found under it, and are looked for there while the folder is away.
    nonisolated static func real(_ u: URL) -> String { realpath(u.path, nil).map { p in defer { free(p) }; return String(cString: p) } ?? u.path }
    nonisolated static func inside(_ path: String, _ folder: String) -> Bool { path.hasPrefix(folder.hasSuffix("/") ? folder : folder + "/") }

    /// The folders that several albums are in.
    private nonisolated static func shared(_ all: [Album]) -> Set<String> {
        var one: [String: Album.ID] = [:], several: Set<String> = []
        for a in all { for f in Set(a.songs.map(\.folder)) where one.updateValue(a.id, forKey: f) != nil { several.insert(f) } }
        return several
    }

    private func look() async {
        if kept.dates == nil { doing = "Looking for music…" }   // else it is a moment's work, and mostly for nothing
        if kept.folders != saved.folders { await show(); await save() }   // the player may be closed before anything is read
        await lookThrough()
        if kept != saved { await show(); await save() }
        if !Task.isCancelled { doing = nil; looked = true; fill() }
    }

    private func lookThrough() async {
        let old = kept.dates ?? Dictionary(kept.songs.values.map { ($0.folder, -1) }) { a, _ in a }, had = kept.looks   // every folder again: one that is away now gets that look when it is back
        var dates: [String: Double] = [:], listed: Set<String> = []
        var gone: [String] = [], found: Set<String> = []   // gone: music folders that are away, and folders in the others that can't be listed
        for d in kept.folders.filter({ old[$0] == nil }) + kept.folders.filter({ old[$0] != nil }) {   // what was just added first
            do {
                let f = try await read(d)
                found.formUnion(f.files); listed.formUnion(f.listed); dates.merge(f.dates) { $1 }
                gone += f.unlisted.sorted()
                if !f.listed.isEmpty { await show() }   // the next folder can take long: a NAS that is off
            } catch {
                if Task.isCancelled { return }
                gone.append(d)
            }
        }
        if Task.isCancelled { return }   // what was just added again isn't in `found`
        dates.merge(old.filter { o in gone.contains { o.key == $0 || Self.inside(o.key, $0) } }) { new, _ in new }   // what changes in there meanwhile is seen once it can be read
        missing = gone
        if listed.isEmpty, dates == old { return }   // as it was
        whole = false; failed = []
        let folders = kept.folders
        kept.songs = kept.songs.filter { s in found.contains(s.key) || gone.contains { Self.inside(s.key, $0) } || !folders.contains { Self.inside(s.key, $0) } }   // a NAS that is off keeps its songs
        kept.dates = kept.dates?.filter { dates[$0.key] != nil }   // with their songs, or a folder that comes back would count as known

        let all = await gathered(), songs = kept.songs, ids = await Task.detached { Set(songs.values.map(\.albumID)) }.value
        kept.looks = kept.looks.filter { ids.contains($0.key) }
        let here = { (s: LibrarySong) in !gone.contains { Self.inside(s.path, $0) } }
        // Whether albums share a folder decides which cover goes first
        let shared = await Task.detached { Self.shared(all) }.value, turned = shared.symmetricDifference(SongTags.shared); SongTags.shared = shared
        // When its folder changed, and with `everyFile`, an album gets another look: its cover may be new, or gone. Not if it was read just now, or its folder was only added again.
        let again = all.filter { a in here(a.songs[0]) && a.songs.contains { listed.contains($0.folder) && (a.look == nil || had[a.id] != nil && old[$0.folder] != nil) || turned.contains($0.folder) } }
        await each(again, "Finding cover colors", limit: patience, { [look] a in await onThread { let u = a.songs[0].url, l = look(u, nil); return (l, l != nil || FileManager.default.isReadableFile(atPath: u.path)) } }) { a, seen in
            if let (l, read) = seen, read { self.kept.looks[a.id] = l } else { dates[a.songs[0].folder] = -1; self.failed.insert(a.songs[0].folder) }   // it hung, or the NAS went off: next time
        }

        // ponytail: three songs speak for an album without tempo tags; all of them if that ever sorts badly.
        let quiet = all.filter { $0.bpm == nil }.flatMap { $0.songs.prefix(3) }.filter { !$0.heard && here($0) }
        await each(quiet, "Finding tempos", limit: 4 * patience, { [hear] s in await Self.listen(s, hear) }) { s, heard in   // a minute of a large file, over Wi-Fi
            if let (h, read) = heard, read { self.keep(h, s.path) } else { dates[s.folder] = -1; self.failed.insert(s.folder) }   // it hung, or the NAS went off: next time
        }
        if !Task.isCancelled { kept.dates = dates }   // only now is everything in them known
    }

    /// What is heard in a song, and whether it could be read at all.
    private nonisolated static func listen(_ s: LibrarySong, _ hear: @Sendable (URL, Double) async -> Heard?) async -> (Heard?, Bool) {
        if let h = await hear(s.url, s.seconds) { return (h, true) }
        return (nil, await onThread { FileManager.default.isReadableFile(atPath: s.path) })
    }

    /// A tempo from a tag stays.
    private func keep(_ h: Heard?, _ path: String) {
        kept.songs[path]?.key = h?.key ?? -1
        if kept.songs[path]?.bpm == nil { kept.songs[path]?.heard = true; kept.songs[path]?.bpm = h?.bpm }
    }

    /// Reads what is new or changed in a folder. An album's cover comes with its first song, so that both show at once.
    private func read(_ dir: String) async throws -> FolderScan<Read>.Found {
        enum News { case read([Read], Int, Int), end(FolderScan<Read>.Found) }
        let covers = Claims(kept.looks.keys), songs = kept.songs, dates = kept.dates ?? [:], patience = patience, look = look
        let (news, send) = AsyncThrowingStream.makeStream(of: News.self)
        Thread.detachNewThread {   // of its own: it waits all the time
            let scan = FolderScan(dir, kinds: LibrarySong.kinds, known: songs.filter { Self.inside($0.key, dir) }.mapValues(\.changed), dates: dates, patience: patience) { Read($0, $1, covers, patience / 2) { look($0, nil) } }
            send.onTermination = { _ in scan.stop() }
            do { send.yield(.end(try scan.run { send.yield(.read($0, $1, $2)) })); send.finish() } catch { send.finish(throwing: error) }
        }
        var pause = 0.0
        for try await n in news {
            switch n {
            case .end(let f): return f
            case .read(let new, let n, let all):
                whole = false
                for r in new { kept.songs[r.song.path] = r.song; if let l = r.look { kept.looks[r.song.albumID] = l } }
                guard -shown.timeIntervalSinceNow > pause else { continue }
                doing = "Reading songs: \(n.formatted()) of \(all.formatted())"
                let t = Date()
                await show()
                pause = max(0.5, -4 * t.timeIntervalSinceNow)   // a large library takes longer to show: less often then
                await saveSome()
            }
        }
        throw CancellationError()
    }

    /// Four at a time, so that a NAS keeps up. Shows what there is every few seconds. `got` has nil for one that took
    /// longer than `limit` seconds. After four of those the NAS counts as gone, and what is left gets nil untried.
    private func each<T: Sendable, R: Sendable>(_ items: [T], _ what: String, limit: Double, _ job: @escaping @Sendable (T) async -> R, got: (T, R?) -> Void) async {
        guard !items.isEmpty, !Task.isCancelled else { return }
        await withTaskGroup(of: (T, R?).self) { g in
            var next = items.makeIterator(), n = 0, hung = 0
            for _ in 0..<4 { if let i = next.next() { g.addTask(priority: .utility) { (i, await within(limit) { await job(i) }) } } }
            for await (i, r) in g {
                if Task.isCancelled { break }   // a job cut short may be wrong: not kept
                got(i, r); n += 1
                if case .none = r { hung += 1 }
                if hung == 4 { while let i = next.next() { got(i, nil) } }
                if shown.timeIntervalSinceNow < -3 { doing = "\(what): \(n) of \(items.count)"; await show(); await saveSome() }
                if let i = next.next() { g.addTask(priority: .utility) { (i, await within(limit) { await job(i) }) } }
            }
        }
    }

    // Both away from the main thread: with 50,000 songs each takes about a second. ponytail: always all albums; only the changed ones if that is ever too slow.
    private func gathered() async -> [Album] {
        let k = kept
        return await Task.detached { Album.gather(k.current, looks: k.looks) }.value
    }
    private var shows = 0
    private func show() async {
        shows += 1
        let turn = shows
        let all = await gathered(), gone = missing, editions = editions
        let (one, home) = await Task.detached { Album.together(all, editions: editions) { a in gone.contains { Self.inside(a.songs[0].path, $0) } } }.value
        if turn < shows { return }   // a newer one is on its way, and may even be there already
        // Where you are stays, even if that album has just become part of another.
        parts = all; self.home = home
        picked = picked.map { home[$0] ?? $0 }; chosen = Set(chosen.map { home[$0] ?? $0 })
        albums = one
        if let o = opened, let h = home[o], h != o { opened = h }
        shown = Date()
    }

    /// The whole index is written anew each time, so what is found in half a minute goes in together: a hard disk has its music to read. Closing the player saves the rest.
    private func saveSome() async { if wrote.timeIntervalSinceNow < -30 { await save() } }
    private var wrote = Date.distantPast

    /// One after the other, so that `saved` is the last one.
    private func save() async {
        let last = saving, t = Task { await last?.value; await write() }
        saving = t
        await t.value
        wrote = Date()
    }
    private var saving: Task<Void, Never>?, saves = 0

    /// As the player closes: what isn't saved yet, at once.
    private func close() { if kept != saved { saves += 1; try? put(kept, whole, saves) } }

    private func write() async {
        saves += 1
        let k = kept, whole = whole, n = saves
        do { try await Task.detached { [self] in try put(k, whole, n) }.value; saved = k } catch { NSLog("ETA Library: can't save the index: \(error.localizedDescription)") }
    }

    /// Blocks the thread it is on. Closing may overtake a save that is still on its way: of two, the newer one stays in the file.
    private nonisolated func put(_ k: Kept, _ whole: Bool, _ number: Int) throws {
        let d = try JSONEncoder().encode(Columns(k, whole: whole))
        try writing.withLock {
            if number < newest { return }
            try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
            switch before {
            case .copy:   // in one step, so that there always is one
                let new = copy.appendingPathExtension("new")
                try? FileManager.default.removeItem(at: new)
                try FileManager.default.copyItem(at: file, to: new)
                if rename(new.path, copy.path) != 0 { throw CocoaError(.fileWriteUnknown) }
            case .aside: try FileManager.default.moveItem(at: file, to: file.deletingPathExtension().appendingPathExtension("damaged \(Int(Date().timeIntervalSince1970)).json"))
            case nil: break
            }
            before = nil   // done, even if the disk is too full for the new one
            try d.write(to: file, options: .atomic)
            newest = number
        }
    }
}

/// A song as FolderScan's threads read it, and its album's cover if no other song brought that yet.
private struct Read: Sendable {
    let song: LibrarySong
    var look: Look?

    /// Nil if the file can't be opened. Blocks the thread it is on, but for the cover no longer than `limit` seconds: the song counts without it.
    init?(_ url: URL, _ changed: Double, _ covers: Claims, _ limit: Double, _ cover: @escaping @Sendable (URL) -> Look?) {
        let (first, more) = LibrarySong.start(url, changed)
        guard first.seconds > 0 || FileManager.default.isReadableFile(atPath: url.path) else { return nil }
        song = more ? Self.wait { var s = first; await s.readRest(); return s } : first
        if covers.claim(song.albumID) {
            let box = Box<Look?>(), done = DispatchSemaphore(value: 0), t = Thread { box.it = autoreleasepool { cover(url) }; done.signal() }
            t.qualityOfService = Thread.current.qualityOfService   // someone may be waiting for the first albums
            t.start()
            if done.wait(timeout: .now() + limit) == .success { look = box.it ?? nil }
        }
    }

    private static func wait<T>(_ job: @escaping @Sendable () async -> T) -> T {
        let box = Box<T>(), done = DispatchSemaphore(value: 0)
        Task.detached { box.it = await job(); done.signal() }
        done.wait()
        return box.it!
    }

    /// What the song's cover looks like: the one in the file, else the picture in its folder. Blocks the thread it is on.
    /// `read`: its header with the picture, if someone has it already.
    static func look(_ url: URL, _ read: SongTags? = nil) -> Look? {
        guard let h = read ?? SongTags(url, picture: true) else {
            return wait { await Cover.large(url)?.cgImage(forProposedRect: nil, context: nil, hints: nil) }.map { seen($0, url) }   // not `of`: that may have the old one
        }
        let dir = url.deletingLastPathComponent()   // the same names as in Cover.swift
        if SongTags.chosen(url) { for n in ["cover.jpg", "cover.png"] { if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil)) { return seen(i, url) } } }
        if let d = h.picture, let i = small(CGImageSourceCreateWithData(d as CFData, nil)) { return seen(i, url) }
        for n in ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg"] {   // not lazy…first: that opens the file twice, and stops the app if it is gone by then
            if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil)) { return seen(i, url) }
        }
        return nil
    }

    private static func seen(_ i: CGImage, _ url: URL) -> Look { let l = Look.of(i, url); Cover.store(i, url, l.mark); return l }

    /// Nil for more than 50 million pixels: some pictures of a few MB need gigabytes to open.
    private static func small(_ s: CGImageSource?) -> CGImage? {
        guard let s, let p = CGImageSourceCopyPropertiesAtIndex(s, 0, nil) as? [CFString: Any], let w = p[kCGImagePropertyPixelWidth] as? Double, let h = p[kCGImagePropertyPixelHeight] as? Double,
              w * h <= 50e6 else { return nil }
        return CGImageSourceCreateThumbnailAtIndex(s, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: 300] as CFDictionary)
    }
}

private final class Box<T>: @unchecked Sendable { var it: T? }

private final class Claims: @unchecked Sendable {
    private let lock = NSLock()
    private var taken: Set<String>
    init(_ taken: some Sequence<String>) { self.taken = Set(taken) }
    func claim(_ id: String) -> Bool { lock.withLock { taken.insert(id).inserted } }
}
