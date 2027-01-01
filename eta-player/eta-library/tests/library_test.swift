// Scans the albums of make_music.sh, then searches and sorts them. SPDX-License-Identifier: MIT
import AppKit
import Combine
import CoreGraphics
import Foundation
import ImageIO

@MainActor func check(_ ok: Bool, _ what: String) { print(ok ? "ok   " : "FAIL ", what); if !ok { failed = true } }
@MainActor var failed = false

@main struct Test {
    /// The songs of answers.txt, which ETA Player for Windows is tested with too.
    @MainActor static func answers() throws {
        var songs: [LibrarySong] = [], looks: [String: Look] = [:], albums: [Album] = [], asked = 0
        let orders: [String: Order] = ["color": .colour, "tempo": .tempo, "key": .key, "genre": .genre, "format": .format, "both": .both, "artist": .artist, "date": .date]
        for line in try String(contentsOf: URL(filePath: #filePath).deletingLastPathComponent().appending(path: "answers.txt"), encoding: .utf8).split(separator: "\n") where !line.hasPrefix("#") {
            let f = line.split(separator: "|", omittingEmptySubsequences: false).map(String.init), n = { (i: Int) in Double(f[i])! }
            switch f[0] {
            case "song":
                songs.append(LibrarySong(path: "/m/" + f[1], changed: 0, title: f[2], artist: f[3], album: f[4], albumArtist: f[5], genre: f[6], composer: f[7], year: eta_date(f[8]) > 0 ? Int(eta_date(f[8])) / 10000 : nil, day: Int(eta_date(f[8])) % 10000, track: Int(n(9)), seconds: n(10),
                                         bpm: n(11) > 0 ? n(11) : nil, heard: false, format: SoundFormat(kind: f[13], rate: Int(n(14)), bits: Int(n(15))), key: n(12) < 0 ? nil : Int(n(12))))
            case "cover": looks["/m/\(f[1])\n\(f[2])"] = Look(hue: n(3) < 0 ? nil : n(3), light: n(4))
            default:
                if albums.isEmpty { albums = Dictionary(grouping: songs, by: \.albumID).map { Album(id: $0, songs: $1, look: looks[$0]) } }
                let got = f[0] == "row" ? Search(f[2]).albums(in: albums, by: orders[f[1]]!).map(\.title).joined(separator: "/") : f[0] == "hints" ? Search.hints(f[1], albums).map(\.label).joined(separator: "/")
                    : orders[f[1]]!.shelf(albums.first { $0.title == f[2] }!)
                asked += 1
                if got != f.last { check(false, "\(line), not \(got)") }
            }
        }
        check(asked > 40, "answers.txt: \(asked) answers as on Windows, or it says which not")
    }

    /// A folder without permission, a full disk, and closing at the wrong moment. With songs of its own.
    @MainActor static func trouble() async throws {
        let fm = FileManager.default, dir = fm.temporaryDirectory.appending(path: "library-trouble-\(getpid())"), music = dir.appending(path: "music"), locked = music.appending(path: "Locked")
        func rights(_ u: URL, _ n: Int) throws { try fm.setAttributes([.posixPermissions: n], ofItemAtPath: u.path) }
        func age(_ u: URL, _ hours: Double) throws { try fm.setAttributes([.modificationDate: Date(timeIntervalSinceNow: -3600 * hours)], ofItemAtPath: u.path) }   // files made just now count as still being copied
        func song(_ p: String) throws {   // a second of silence
            let u = music.appending(path: p), le = { (n: Int, size: Int) in (0..<size).map { UInt8(n >> (8 * $0) & 255) } }
            try fm.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true)
            try Data(Array("RIFF".utf8) + le(8036, 4) + Array("WAVEfmt ".utf8) + le(16, 4) + le(1, 2) + le(1, 2) + le(8000, 4) + le(8000, 4) + le(1, 2) + le(8, 2) + Array("data".utf8) + le(8000, 4) + [UInt8](repeating: 128, count: 8000)).write(to: u)
            try age(u, 5); try age(u.deletingLastPathComponent(), 5)
        }
        defer { try? rights(music, 0o755); try? rights(locked, 0o755); try? fm.removeItem(at: dir) }
        for p in ["Locked/1.wav", "Locked/Deep/1.wav", "Open/1.wav"] { try song(p) }
        try age(locked, 5); try age(music, 5)
        let index = dir.appending(path: "rights.json"), q = MusicLibrary(file: index), root = MusicLibrary.real(music), shut = MusicLibrary.real(locked)
        nonisolated(unsafe) var light = 0.2
        q.look = { _, _ in Look(hue: 0, light: light, small: Data()) }; q.hear = { _, _ in Heard(bpm: 99, key: 3) }
        func names(_ q: MusicLibrary) -> [String] { q.parts.map(\.title).sorted() }
        func part(_ t: String) -> Album? { q.parts.first { $0.title == t } }

        try rights(locked, 0); q.add([music]); await q.done()
        check(names(q) == ["Open"] && q.missing == [shut], "a folder without permission is what can't be read, not the music folder around it: \(q.missing)")
        check(part("Open")?.bpm == 99 && part("Open")?.key == 3, "beside it tempo and key are heard: \(part("Open")?.bpm ?? 0)")
        try rights(locked, 0o755); q.scan(); await q.done()
        check(names(q) == ["Deep", "Locked", "Open"] && q.missing.isEmpty && q.parts.allSatisfy { $0.bpm == 99 && $0.key == 3 }, "with permission it is read as well: \(names(q))")

        try rights(locked, 0); light = 0.8; try song("New/1.wav"); try age(music, 4); try age(music.appending(path: "Open"), 4); q.scan(everyFile: true); await q.done()
        check(names(q) == ["Deep", "Locked", "New", "Open"] && q.missing == [shut] && names(MusicLibrary(file: index)) == names(q), "without it again, its songs stay: \(names(q))")
        check(part("New")?.bpm == 99 && part("New")?.key == 3 && part("Open")?.look?.light == 0.8, "while beside it songs are heard and covers looked at: \(part("New")?.bpm ?? 0), \(part("Open")?.look?.light ?? 0)")
        let saved = try Data(contentsOf: index); q.scan(); await q.done(); check(try Data(contentsOf: index) == saved && names(q).count == 4 && q.missing == [shut], "and a look that finds nothing new changes nothing")
        try rights(locked, 0o755); q.scan(); await q.done(); light = 0.5
        try age(locked, 4); try rights(locked, 0); q.scan(); await q.done(); check(q.missing == [shut] && names(q).count == 4, "its songs stay when only a change in it tells that it can't be read")
        try rights(locked, 0o755); try fm.removeItem(at: locked.appending(path: "1.wav")); try age(locked, 3); try age(locked.appending(path: "Deep"), 4); q.scan(); await q.done()
        check(names(q) == ["Deep", "New", "Open"] && q.missing.isEmpty && part("Deep")?.look?.light == 0.5, "once it is back, what changed meanwhile shows: \(names(q)), \(part("Deep")?.look?.light ?? 0)")
        try age(locked, 2); try rights(locked, 0o444); q.scan(); await q.done()
        check(names(q).contains("Deep") && !q.missing.isEmpty, "a folder that only tells the names in it keeps its songs: \(names(q))")
        try rights(locked, 0o755); q.scan(); await q.done()

        try rights(music, 0); q.scan(everyFile: true); await q.done(); let all = names(q), what = q.missing
        try rights(music, 0o755); try fm.moveItem(at: music, to: dir.appending(path: "off")); q.scan(); await q.done()
        check(all.count == 3 && what == [root] && names(q) == all && q.missing == [root], "a music folder that can't be read, or is away, is that itself, and its songs stay")
        try fm.createDirectory(at: music, withIntermediateDirectories: true); q.scan(); await q.done()
        check(names(q) == all && q.missing == [root], "also if a share that is off leaves an empty folder behind")
        try fm.removeItem(at: music); try fm.moveItem(at: dir.appending(path: "off"), to: music); q.scan(); await q.done()
        check(names(q) == all && q.missing.isEmpty, "until it is back")

        // A folder that is added again just as a look at the others ends.
        do {
            let d = MusicLibrary(file: dir.appending(path: "again.json")), open = music.appending(path: "Open"), new = music.appending(path: "New"); var back = false
            d.look = { _, _ in Look(hue: 0, light: 0.5, small: Data()) }; d.hear = { _, _ in Heard(bpm: 99, key: 3) }
            d.add([open, new]); await d.done(); d.remove(MusicLibrary.real(new)); await d.done(); d.hear = { _, _ in Heard(bpm: 50, key: 5) }
            let watch = d.$albums.sink { _ in if back { back = false; d.add([new]) } }; defer { watch.cancel() }
            try age(open, 3); back = true; d.scan(); await d.done()
            check(names(d) == ["New", "Open"] && d.parts.allSatisfy { $0.bpm == 99 }, "a folder added again during a look still has what was heard: \(d.parts.map { $0.bpm ?? 0 })")
        }

        // Everything is read again while one of the folders is away.
        do {
            let d = MusicLibrary(file: dir.appending(path: "off.json")), open = music.appending(path: "Open"), new = music.appending(path: "New"), off = dir.appending(path: "off")
            nonisolated(unsafe) var light = 0.2; d.look = { _, _ in Look(hue: 0, light: light, small: Data()) }; d.hear = { _, _ in Heard(bpm: 99, key: 3) }
            func lights() -> [String: Double] { Dictionary(uniqueKeysWithValues: d.parts.map { ($0.title, $0.look?.light ?? 0) }) }
            d.add([open, new]); await d.done()
            try fm.moveItem(at: new, to: off); light = 0.7; d.scan(again: true); await d.done()
            check(lights() == ["Open": 0.7, "New": 0.2], "Read Everything Again: an album that is away keeps its colour: \(lights())")
            try fm.moveItem(at: off, to: new); d.scan(); await d.done()
            check(lights() == ["Open": 0.7, "New": 0.7], "and gets its new one when it is back: \(lights())")
        }

        // Music starts and stops while a folder is read.
        do {
            let d = MusicLibrary(file: dir.appending(path: "busy.json")), many = dir.appending(path: "music/Many"), one = NSLock(); nonisolated(unsafe) var heard: [String] = []
            d.look = { _, _ in Look(hue: 0, light: 0.5, small: Data()) }; d.hear = { u, _ in one.withLock { heard.append(u.path) }; try? await Task.sleep(for: .seconds(0.3)); return Heard(bpm: 99, key: 3) }
            d.add([music.appending(path: "Open")]); await d.done(); heard = []
            for i in 0..<16 { try song("Many/\(i)/1.wav") }
            d.add([many]); while one.withLock({ heard.isEmpty }) { try await Task.sleep(for: .seconds(0.02)) }
            d.playing = ["/other/song.flac"]; try await Task.sleep(for: .seconds(0.1))
            check(d.doing != nil, "what the library is busy with stays there when music starts")
            d.playing = nil; await d.done(); check(heard.count == 16 && d.parts.count == 17, "and no song is heard twice: 16 in \(heard.count)")
            try fm.removeItem(at: many)
        }

        // A large folder is removed while its albums are put in order for the screen, which then ends later than that of the few that are left.
        do {
            let file = dir.appending(path: "large.json"), n = 30_000, first = Claimed()
            var c: [String: Any] = ["folders": ["/away"], "path": (0..<n).map { "/away/\($0 / 10)/\($0).flac" }, "album": (0..<n).map { "Album \($0 / 10)" }, "lookID": [String](), "hue": [Double](), "light": [Double](), "heard": [Bool](repeating: true, count: n)]
            for k in ["title", "artist", "albumArtist", "genre", "composer"] { c[k] = [String](repeating: "x", count: n) }
            for k in ["changed", "seconds", "year", "track", "bpm", "key", "day"] { c[k] = [Int](repeating: 1, count: n) }
            try JSONSerialization.data(withJSONObject: c).write(to: file)
            let d = MusicLibrary(file: file); d.hear = { _, _ in Heard(bpm: 99, key: 3) }; d.look = { _, _ in Look(hue: 0, light: 0.5, things: nil, small: Data()) }
            d.playing = ["/other/song.flac"]; d.add([music.appending(path: "Open")]); await d.done(); check(d.parts.count == n / 10 + 1, "a large folder that is away")
            d.look = { _, _ in _ = first.take(); return Look(hue: 0, light: 0.5, small: Data()) }; d.playing = nil
            while !first.taken { try await Task.sleep(for: .seconds(0.002)) }
            try await Task.sleep(for: .seconds(0.02)); d.remove("/away"); await d.done()
            check(names(d) == ["Open"], "the albums of a removed folder don't come back: \(d.parts.count)")
        }

        // A damaged index is out of the way, and then there is no room for the new one.
        signal(SIGXFSZ, SIG_IGN)
        for closing in [false, true] {
            let file = dir.appending(path: "full \(closing).json"); var size = rlimit()
            try Data("{\"folders\":[".utf8).write(to: file)   // cut short
            let d = MusicLibrary(file: file); d.look = { _, _ in nil }; d.hear = { _, _ in Heard(bpm: 99, key: 3) }
            getrlimit(RLIMIT_FSIZE, &size); let most = size.rlim_cur; size.rlim_cur = 100; setrlimit(RLIMIT_FSIZE, &size)   // like a full disk: files can still be moved
            d.add([music]); await d.done()
            size.rlim_cur = most; setrlimit(RLIMIT_FSIZE, &size)
            let aside = try fm.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil).filter { $0.lastPathComponent.hasPrefix("full \(closing).damaged") }
            check(!fm.fileExists(atPath: file.path) && aside.count == 1 && names(d).count == 3, "a damaged index is moved, and the new one doesn't fit on the disk")
            if closing { NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil) } else { d.scan(); await d.done() }
            check(names(MusicLibrary(file: file)) == names(d) && aside.map { try? String(contentsOf: $0, encoding: .utf8) } == ["{\"folders\":["], "with room again, \(closing ? "closing the player" : "the next look") saves it, and the damaged one is kept")
        }

        // The player closes while an older save is still waiting for its turn, which must not come last then.
        do {
            let file = dir.appending(path: "late.json"), d = MusicLibrary(file: file), open = music.appending(path: "Open"), new = music.appending(path: "New"); var shows: CheckedContinuation<Void, Never>?
            func later(_ turns: Int, _ f: @escaping () -> Void) { DispatchQueue.main.async { turns == 0 ? f() : later(turns - 1, f) } }
            let watch = d.$albums.sink { _ in   // it saves next
                guard let c = shows else { return }
                shows = nil; for _ in 0..<2 * ProcessInfo.processInfo.activeProcessorCount { Task.detached { usleep(500_000) } }   // every thread that could do it is busy
                later(9) { c.resume() }
            }
            defer { watch.cancel() }
            await withCheckedContinuation { shows = $0; d.add([open]) }
            d.add([new]); NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil)
            usleep(2_000_000)   // on the main thread: nothing newer is saved
            check(MusicLibrary(file: file).folders == [open, new].map(MusicLibrary.real), "closing the player saves the last word: \(MusicLibrary(file: file).folders.map { ($0 as NSString).lastPathComponent })")
            await d.done()
        }
    }

    @MainActor static func main() async throws {
        Cover.samples = FileManager.default.temporaryDirectory.appending(path: "library-samples-\(getpid())"); defer { try? FileManager.default.removeItem(at: Cover.samples) }
        try answers()
        try await trouble()
        let music = URL(fileURLWithPath: CommandLine.arguments[1]).standardizedFileURL, index = FileManager.default.temporaryDirectory.appending(path: "library-test-\(getpid()).json")
        defer { try? FileManager.default.removeItem(at: index) }
        let l = MusicLibrary(file: index)
        let link = FileManager.default.temporaryDirectory.appending(path: "library-test-link-\(getpid())")
        try FileManager.default.createSymbolicLink(at: link, withDestinationURL: music)
        defer { try? FileManager.default.removeItem(at: link) }
        l.add([link]); await l.done()   // through a link, as some keep their music
        func album(_ t: String) -> Album { l.albums.first { $0.title == t }! }
        for a in Order.tempo.sort(l.albums) { print("     ", a.title, "|", a.artist, "|", a.bpm ?? 0, a.heard ? "heard" : "tag", "|", a.look?.name ?? "-", "|", a.songs.count) }

        check(l.albums.count == 6, "six albums: two CDs of a box are one")
        check(album("Box").songs.count == 2 && album("Box").artist == "The Box", "the box has both songs and its album artist")
        check(abs((album("Blue One").bpm ?? 0) - 124) < 2 && album("Blue One").heard, "hears 124 BPM")
        check(abs((album("Red").bpm ?? 0) - 90) < 2, "hears 90 BPM, next to a file that isn't music")
        check(album("Tagged").bpm == 172 && !album("Tagged").heard, "a FLAC's BPM tag counts before what it hears")
        check(album("Aiff").bpm == 133, "an AIFF's BPM tag")
        do {   // while music plays, the neural engine looks only at the covers of the queue
            let file = index.appendingPathExtension("quiet"), q = MusicLibrary(file: file, wait: .zero); defer { try? FileManager.default.removeItem(at: file); Things.only(nil) }
            func named() -> Set<String> { Set(q.albums.filter { $0.look?.things != nil }.map(\.title)) }
            let all = Set(l.albums.filter { $0.look != nil }.map(\.title)), blue = Set(album("Blue One").songs.map { $0.path })
            check(all.count > 2 && l.albums.allSatisfy { $0.look == nil || $0.look!.things != nil }, "covers are looked at while the songs are read")
            await q.done(); q.hear = { _, _ in nil }; q.playing = ["/other/song.flac"]; q.add([music]); await q.done()
            check(q.albums.count == 6 && Set(q.albums.filter { $0.look != nil }.map(\.title)) == all && named().isEmpty, "not while other music plays, though their colours are there: \(named())")
            q.playing = blue; await q.done(); check(named() == ["Blue One"], "but those in the queue: \(named())")
            q.playing = nil; await q.done(); check(named() == all, "and the others after the music: \(named())")
            check(Set(MusicLibrary(file: file).albums.filter { $0.look?.things != nil }.map(\.title)) == all, "and that is saved")
        }
        do {   // an index from before songs had a format: opens as it is, and gets only that
            let dir = index.appendingPathExtension("formats"), file = dir.appending(path: "library.json"); defer { try? FileManager.default.removeItem(at: dir) }
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            var old = try JSONSerialization.jsonObject(with: Data(contentsOf: index)) as! [String: Any]
            check((old.removeValue(forKey: "format") as? [Int])?.filter { $0 >= 0 }.count == 9 && old.removeValue(forKey: "formats") != nil, "every song's format is saved")
            old["whole"] = nil
            old["date"] = (old["dated"] as! [String]).map { var st = stat(); stat($0, &st); return Double(st.st_mtimespec.tv_sec) + Double(st.st_mtimespec.tv_nsec) / 1e9 }   // folders this new are looked through again
            try JSONSerialization.data(withJSONObject: old).write(to: file)
            let q = MusicLibrary(file: file, wait: .zero); q.playing = ["/other/song.flac"]
            nonisolated(unsafe) var read = 0; q.look = { _, _ in read += 1; return nil }; q.hear = { _, _ in read += 1; return nil }
            func with() -> Set<String> { Set(q.albums.filter { !$0.format.isEmpty }.map(\.title)) }
            check(q.albums.count == 6 && with().isEmpty, "opens an index without formats")
            await q.done(); check(with().isEmpty, "whose songs wait while other music plays")
            q.playing = Set(album("Blue One").songs.map(\.path)); await q.done(); check(with() == ["Blue One"], "but not those in the queue: \(with())")
            q.playing = nil; await q.done()
            check(Set(q.albums) == Set(l.albums) && read == 0, "and has all of them after the music, without another look at covers or listen for tempo")
            check(Set(MusicLibrary(file: file).albums) == Set(l.albums), "and that is saved")
        }
        for old in ["1.2.6", "1.2.10", "1.2.11"] {   // indexes as they wrote them: open at once, are filled in quietly, and are this version's afterwards
            let dir = index.appendingPathExtension("from" + old), file = dir.appending(path: "library.json"), copy = dir.appending(path: "library.before.json"); defer { try? FileManager.default.removeItem(at: dir) }
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            var had = try JSONSerialization.jsonObject(with: Data(contentsOf: index)) as! [String: Any]
            for k in ["format", "formats", "version", "whole", "key", "day", "small"] + (old == "1.2.10" ? ["things"] : []) { had[k] = nil }
            had["year"] = (had["year"] as! [Any]).map { $0 as? Int == 1997 ? 2017 : $0 }   // that of the edition, as they read it
            let date = (had["dated"] as! [String]).map { var st = stat(); stat($0, &st); return Double(st.st_mtimespec.tv_sec) + Double(st.st_mtimespec.tv_nsec) / 1e9 }
            had["date"] = date
            var bytes = try JSONSerialization.data(withJSONObject: had)
            if old == "1.2.6" {
                struct Old: Codable { var folders: [String], songs: [String: LibrarySong], looks: [String: Look], dates: [String: Double]? }
                let songs = l.albums.flatMap(\.songs).map { s in var s = s; s.format = nil; s.key = nil; s.day = nil; return s }
                bytes = try JSONEncoder().encode(Old(folders: l.folders, songs: Dictionary(uniqueKeysWithValues: songs.map { ($0.path, $0) }), looks: Dictionary(uniqueKeysWithValues: l.albums.compactMap { a in a.look.map { (a.id, Look(hue: $0.hue, light: $0.light, things: nil)) } }), dates: Dictionary(uniqueKeysWithValues: zip(had["dated"] as! [String], date))))
            }
            try bytes.write(to: old == "1.2.6" ? dir.appending(path: "index.json") : file)
            let q = MusicLibrary(file: file, wait: .milliseconds(250)), look = q.look, hear = q.hear   // look starts after the hooks below are set
            nonisolated(unsafe) var looks: [String] = [], heard = 0; let one = NSLock(); q.look = { u, t in one.withLock { looks.append(u.path) }; return look(u, t) }; q.hear = { one.withLock { heard += 1 }; return await hear($0, $1) }
            var said: Set<String> = []; let listen = q.$doing.sink { if let d = $0 { said.insert(d) } }; defer { listen.cancel() }
            check(q.folders == l.folders && Set(q.albums.map(\.id)) == Set(l.albums.map(\.id)) && q.albums.allSatisfy { $0.format.isEmpty } && q.doing == nil && looks.isEmpty, "opens the index of \(old) with its folders and songs, reading nothing")
            let first = album("Red").id; q.near = [first]; await q.done()
            check(Set(q.albums) == Set(l.albums) && heard == l.albums.map { min($0.songs.count, 3) }.reduce(0, +) && looks.count == (old == "1.2.6" ? l.albums.filter { $0.look != nil } : l.albums).count, "fills in what it lacks, and only that: \(looks.count) covers, \(heard) keys, \(Set(q.albums).subtracting(l.albums).map(\.title)) differ")
            check(old != "1.2.6" || looks.first == album("Red").songs[0].path, "what is on screen first")
            check(said.contains("Updating library, 1 of 6") && said.allSatisfy { $0.hasPrefix("Updating library, ") || $0.hasPrefix("Finding musical keys, ") } && q.doing == nil, "and says so: \(said)")
            check(old == "1.2.6" ? (try? Data(contentsOf: copy)) == nil && (try? Data(contentsOf: dir.appending(path: "index.json"))) == bytes : (try? Data(contentsOf: copy)) == bytes, "the old file is beside it")
            let now = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as! [String: Any], saved = try Data(contentsOf: file)
            check(now["whole"] as? Bool == true && now["version"] as? Int == 2, "and it is marked as whole")
            let again = MusicLibrary(file: file, wait: .zero); again.look = { _, _ in one.withLock { looks.append("again") }; return nil }; await again.done()
            check(Set(again.albums) == Set(l.albums) && looks.last != "again" && (try? Data(contentsOf: file)) == saved, "so that the next start has nothing to do")

            if old == "1.2.6" { continue }
            try Data("{\"folders\":[".utf8).write(to: file)   // cut short
            let d = MusicLibrary(file: file, wait: .zero)
            check(d.folders == l.folders && Set(d.albums.map(\.id)) == Set(l.albums.map(\.id)), "a damaged index: opens the copy")
            await d.done()
            let aside = try FileManager.default.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil).filter { $0.lastPathComponent.hasPrefix("library.damaged") }
            check(aside.count == 1 && (try? String(contentsOf: aside[0], encoding: .utf8)) == "{\"folders\":[" && (try? Data(contentsOf: copy)) == bytes && Set(MusicLibrary(file: file).albums) == Set(l.albums), "keeps the damaged one and the copy, and is whole again")
        }
        do {   // what is in the files, against what ffmpeg was told to write
            for (t, want) in [("Blue One", "FLAC"), ("Red", "WAV"), ("Box", "ALAC"), ("Aiff", "AIFF")] { let f = album(t).songs[0].format!; check(f.kind == want && f.rate == 44100 && f.bits >= 16 && SoundFormat.read(album(t).songs[0].url) == f, "\(t): \(f.kind) \(f.label)") }
            func file(_ name: String, _ b: [UInt8]) throws -> URL { let u = index.appendingPathExtension(name); try Data(b + [UInt8](repeating: 0, count: 200)).write(to: u); return u }
            func le(_ n: Int, _ size: Int) -> [UInt8] { (0..<size).map { UInt8(n >> (8 * $0) & 255) } }
            func be(_ n: Int, _ size: Int) -> [UInt8] { le(n, size).reversed() }
            let t = { (s: String) -> [UInt8] in Array(s.utf8) }, rate = 11_289_600
            let dsfBytes: [[UInt8]] = [t("DSD "), le(28, 8), le(0, 8), le(0, 8), t("fmt "), le(52, 8), le(1, 4), le(0, 4), le(2, 4), le(2, 4), le(rate, 4), le(1, 4), le(rate * 3, 8)]
            let dsf = try file("dsf", Array(dsfBytes.joined()))
            let dffBytes: [[UInt8]] = [t("FRM8"), be(300, 8), t("DSD "), t("PROP"), be(42, 8), t("SND "), t("FS  "), be(4, 8), be(rate, 4), t("CHNL"), be(10, 8), be(2, 2), t("SLFTSRGT"), t("DSD "), be(rate / 8 * 2 * 3, 8)]
            let dff = try file("dff", Array(dffBytes.joined()))
            let none = try file("wav", t("nothing")); defer { for u in [dsf, dff, none] { try? FileManager.default.removeItem(at: u) } }
            for (u, kind) in [(dsf, "DSF"), (dff, "DFF")] { let h = SongTags(u); check(h?.format == SoundFormat(kind: kind, rate: rate, bits: 1) && h?.format.label == "DSD256" && h?.channels == 2 && h?.seconds == 3, "\(kind): \(h?.format.label ?? "-")") }
            check(SoundFormat.read(none) == SoundFormat() && SoundFormat.read(URL(filePath: "/not/here.flac")) == nil, "no format, and no file")
        }
        do {   // albums with the same cover are one
            let cd = SoundFormat(kind: "FLAC", rate: 44100, bits: 16), hires = SoundFormat(kind: "FLAC", rate: 96000, bits: 24), dsd = SoundFormat(kind: "DSF", rate: 2822400, bits: 1)
            nonisolated func pic(_ n: Int, _ off: Int = 0) -> Data { Data((0..<432).map { (i: Int) -> UInt8 in let v = (i * n * 37 + n * 90) % 200; return UInt8(i == 7 ? v + off : v) }) }
            func on(_ dir: String, _ title: String, _ songs: [String], _ f: SoundFormat?, artist: String = "Odalys", pic p: Data? = pic(1), from: Int = 1, longer: Double = 0) -> Album {
                let s = songs.enumerated().map { i, t in LibrarySong(path: "/m/\(dir)/\(i + from)", changed: 0, title: t, artist: artist, album: title, track: i + from, seconds: Double(200 + i) + longer, format: f) }
                return Album(id: s[0].albumID, songs: s, look: p.map { Look(hue: nil, light: 0.5, small: $0) })
            }
            func one(_ a: [Album], away: String = "-") -> [Album] { Album.together(a) { $0.id.hasPrefix(away) }.albums.sorted { $0.id < $1.id } }
            func titles(_ a: Album) -> [String] { a.songs.map(\.title) }
            let plain = on("a", "Blue", ["North Window", "Stairwell"], cd)
            var g = one([plain, on("b", "Blue", ["North Window", "Stairwell"], cd), on("c", "Blue (Deluxe)", ["North Window", "Stairwell", "Take 2"], cd, pic: pic(1, 25))])
            check(g.count == 1 && titles(g[0]) == ["North Window", "Stairwell", "Take 2"] && g[0].versions == [0], "three albums with one cover are one, with each song once: \(g.map(titles))")
            g = one([plain, on("d", "Blue", ["North Window", "Stairwell"], dsd, longer: 1), on("h", "Blue", ["North Window", "Stairwell"], hires)])
            check(g.count == 1 && g[0].songs.map(\.format) == [dsd, dsd, hires, hires, cd, cd] && g[0].versions == [0, 2, 4] && g[0].version(of: 3) == 2..<4 && g[0].version(of: 5) == 4..<6, "other formats stay, the best first, and each plays by itself")
            g = one([on("a", "Box (Disc Two)", ["C", "D", "E"], cd), on("z", "Box (Disc 1)", ["A", "B"], cd)])
            check(g.count == 1 && g[0].title == "Box" && titles(g[0]) == ["A", "B", "C", "D", "E"], "disc 1 comes first, whatever the folders are called: \(g.map(titles))")
            g = one([on("a", "Box (Disc 2)", ["B"], cd, from: 2), on("z", "Box (Disc 1)", ["A"], cd, from: 1), on("y", "Box (Disc 1)", ["A2"], cd, from: 3)])
            check(titles(g[0]) == ["A", "A2", "B"], "and tracks don't mix across discs: \(g.map(titles))")
            check(titles(one([plain, on("b", "Blue", ["North Window", "Stairwell"], cd, longer: 60)])[0]).count == 4, "another recording is no duplicate")
            check(one([on("a", "Blue", ["North Window"], nil), on("b", "Blue", ["North Window"], nil)])[0].songs.count == 2, "nor is one whose format isn't known yet")
            check(one([on("a", "Live in Paris", ["A"], cd), on("b", "Live in Tokyo", ["B"], cd, pic: pic(1, 9))]).count == 2 && one([on("a", "Live in Paris", ["A"], cd), on("b", "Live in Tokyo", ["B"], cd)]).count == 1, "covers that differ in a word or two are two, unless the titles say the same")
            check(one([on("a", "Blue Volume 1", ["A"], cd), on("b", "Blue Volume 10", ["B"], cd, pic: pic(1, 9))]).count == 2, "Volume 10 isn't Volume 1")
            g = one([on("a", "Volume 10 More", ["C"], cd, artist: "Eighties", pic: nil), on("b", "Volume 1 (1980-1982)", ["A"], cd, artist: "Eighties", pic: nil), on("c", "Volume 2 1982-1984", ["B"], cd, artist: "Eighties", pic: nil)])
            check(g.count == 1 && g[0].title == "Eighties" && titles(g[0]) == ["A", "B", "C"] && g[0].versions == [0], "volumes without a name or a cover are one box, in order: \(g.map(\.title))")
            check(one([plain, on("b", "Other", ["X"], cd, artist: "Shop"), on("c", "Third", ["Y"], cd, artist: "Else")]).count == 3, "the same picture on everything makes no one album")
            check(one([plain, on("b", "Blue", ["B"], cd, pic: pic(2)), on("e", "Blue", ["E"], cd, pic: Data())]).count == 3, "another cover is another album")
            do {   // copies in one folder
                let mp3 = SoundFormat(kind: "MP3", rate: 44100)
                func song(_ file: String, _ title: String, _ track: Int?, _ kbps: Int?, _ f: SoundFormat? = nil, longer: Double = 0) -> LibrarySong { LibrarySong(path: "/m/f/\(file)", changed: 0, title: title, artist: "Odalys", album: "Blue", track: track, seconds: 200 + longer, format: f ?? mp3, kbps: kbps) }
                func names(_ s: [LibrarySong]) -> [String] { let a = Album(id: s[0].albumID, songs: s, look: nil); let o = one([a]); return o.count == 1 ? o[0].songs.map(\.name) : [] }
                check(names([song("1", "A", 1, 256), song("1b", "A", 1, 320, longer: 1), song("2", "B", 2, 256)]) == ["1b", "2"] && names([song("1", "A", 1, 320), song("1b", "A", 1, 256)]) == ["1"], "of two copies in a folder the one with the higher bitrate")
                check(names([song("1", "A", 1, 256), song("1b", "B", 1, 320), song("1c", "A", 1, 320, longer: 60), song("2", "A", 2, 320), song("3", "C", nil, 256), song("3b", "C", nil, 320), song("4", "A", 1, nil, cd)]).count == 7, "but not another song, length, number or format, nor without a number")
                let a = Album(id: "x", songs: [song("1", "A", 1, 256), song("1b", "A", 1, 320)], look: Look(hue: nil, light: 0.5, small: pic(1))), o = one([a])[0]
                check(o.pictured.lastPathComponent == "1" && o.twin(of: a.songs[0])?.name == "1b", "its cover stays, and the hidden copy leads to the one that shows")
            }
            for c in ["0", "c"] {
                let a = one([plain, on("b", "Blue", ["B"], cd, pic: pic(2)), on(c, "Blue", ["North Window", "Stairwell"], cd, pic: nil)])
                check(a.count == 2 && a.allSatisfy { $0.look != nil && !$0.pictured.path.hasPrefix("/m/\(c)/") }, "a copy without its picture joins one of them, shows that cover, and keeps different ones apart")
            }
            check(one([on("a", "Blue", ["A"], cd, pic: nil), on("b", "Blue", ["A"], cd, pic: nil)]).count == 1 && one([on("a", "Blue", ["A"], cd, artist: "", pic: nil), on("b", "Blue", ["B"], cd, artist: "", pic: nil)]).count == 2, "two copies without a picture are one, but not two albums whose artist isn't known")
            g = one([on("m", "Green Room (Mono)", ["A", "B"], cd), on("s", "Green Room (Stereo)", ["A", "B"], cd)])
            check(g.count == 1 && g[0].songs.count == 4 && g[0].versions.map(g[0].heading) == ["44.1 kHz / 16-bit · FLAC · Green Room (Mono)", "44.1 kHz / 16-bit · FLAC · Green Room (Stereo)"], "mono and stereo both stay, by name")
            // Editions are one album, whatever their covers.
            let four = ["A", "B", "C", "D"], st = on("s", "Undertow [2009 Stereo Remaster]", four, cd), mo = on("t", "Undertow [2009 Mono Remaster]", four, cd, pic: pic(2), longer: 5)
            g = one([st, mo, on("u", "Undertow", four, dsd, pic: pic(3), longer: 9)])
            check(g.count == 1 && g[0].title == "Undertow" && g[0].versions.map(g[0].heading) == ["44.1 kHz / 16-bit · FLAC · Undertow [2009 Stereo Remaster]", "44.1 kHz / 16-bit · FLAC · Undertow [2009 Mono Remaster]", "DSD64"] && g[0].version(of: 5) == 4..<8, "stereo, mono and DSD with three covers are one album, each edition by name: \(g.map(\.title)) \(g[0].versions.map(g[0].heading))")
            g = one([on("s", "Undertow", four, cd), on("t", "Undertow [Mono]", four, cd, pic: pic(2))]); check(g.count == 1 && g[0].versions == [0, 4], "mono stays, as long as the other or not")
            var some = on("t", "Undertow [2009 Remaster]", four, cd, pic: pic(2)); some = Album(id: some.id, songs: some.songs.enumerated().map { i, s in var s = s; if i > 1 { s.seconds += 5 }; return s }, look: some.look)
            g = one([on("s", "Undertow", four, cd), some]); check(g.count == 1 && g[0].versions == [0, 4] && titles(g[0]) == four + four, "a remaster stays whole, though some of its songs are as long")
            g = one([on("s", "Undertow", four, cd), on("t", "Undertow (Deluxe Edition)", four + ["A (Mono)", "B (Mono)"], cd, pic: pic(2))]); check(g.count == 1 && g[0].versions == [0] && g[0].songs.count == 6, "what only the deluxe edition has belongs to it")
            g = one([on("s", "Undertow", four, hires), on("t", "Undertow [2009 Remaster]", four.map { $0 + " - Remastered 2009" }, cd, pic: pic(2))]); check(g.count == 1 && g[0].versions == [0, 4], "songs that say so too are the same songs")
            let own = [st, mo, on("u", "Undertow", four, dsd, longer: 1), on("v", "Undertow", four, cd)], each = Album.together(own, editions: false)
            check(each.albums.map(\.title).sorted() == ["Undertow", "Undertow [2009 Mono Remaster]", "Undertow [2009 Stereo Remaster]"] && each.home[own[3].id] == each.home[own[2].id] && Album.together(own).albums.count == 1, "or each edition by itself, with its formats: \(each.albums.map(\.title))")
            do {   // two discs in three editions, with the disc's number before the edition
                let two = ["P", "Q", "R", "S"], w = "The Beacons (Paper Album)"
                let set = [on("a1", w + " [Disc 1] [2009 Stereo Remaster]", four, cd), on("a2", w + " [Disc 2] [2009 Stereo Remaster]", two, cd, pic: pic(2)), on("b1", w + " [Disc 1] [2009 Mono Remaster]", four, cd, pic: pic(3), longer: 5), on("b2", w + " [Disc 2] [2009 Mono Remaster]", two, cd, pic: pic(4), longer: -5),
                           on("c1", "Paper Album (Disk 1) [MFSL]", four, hires, pic: nil), on("c2", "Paper Album (Disk 2) [MFSL]", two, hires, pic: nil)]
                g = one(set)
                check(g.count == 1 && g[0].versions == [0, 8, 16] && [0, 8, 16].allSatisfy { i in titles(g[0])[i..<(i + 8)] == (four + two)[...] && Set(g[0].songs[i..<(i + 8)].map { $0.album.suffix(8) }).count == 1 }, "the Paper Album is one, with both discs of each edition together: \(g.map(\.title)) \(g[0].versions) \(titles(g[0]))")
                let own = Album.together(set, editions: false).albums.map(\.title).sorted()
                check(own == ["Paper Album [MFSL]", w + " [2009 Mono Remaster]", w + " [2009 Stereo Remaster]"], "or three, by name: \(own)")
                g = one([on("a", "Green Room", four, dsd), on("b", "Green Room [2009 Remaster]", four, hires, pic: pic(2)), on("c", "Green Room [MFSL]", four, cd, pic: pic(3)), on("d", "Green Room (Deluxe Edition)", four, cd)])
                check(g.count == 1 && g[0].title == "Green Room" && g[0].look?.small == pic(3) && g[0].versions.map { g[0].songs[$0].album } == ["Green Room [MFSL]", "Green Room [2009 Remaster]", "Green Room", "Green Room (Deluxe Edition)"], "MFSL is first with its cover, then the remaster, the normal ones last: \(g[0].versions.map { g[0].heading($0) })")
                check(g[0].heading(0).hasSuffix("Green Room [MFSL]"), "and says so, though no other has its format")
                g = one([on("a", "Green Room", four, cd), on("b", "Green Room [MFSL]", four, cd)]); check(g.count == 1 && g[0].versions == [0, 4] && g[0].songs[0].album.hasSuffix("[MFSL]"), "both masterings stay, though they are as long")
                g = one([on("a", "Green Room", four, cd), on("MFSL/b", "Green Room", four, cd)]); check(g.count == 1 && g[0].versions == [0, 4] && g[0].songs[0].path.contains("MFSL") && g[0].heading(0).hasSuffix("MFSL"), "also if only the folder says it is MFSL")
                g = one([on("a", "Velvet Parallax - The Complete Studio Recordings -1971 Velvet Parallax IV", four, cd, pic: nil, longer: 3), on("b", "Velvet Parallax IV", four, cd, pic: pic(2))])
                check(g.count == 1 && g[0].title == "Velvet Parallax IV" && g[0].versions == [0, 4], "an album from a box is the same, and has the shorter name: \(g.map(\.title))")
                for other in ["Citrus Hours [RM 1999]", "Citrus Hours (Gold)", "Citrus Hours - RCA", "Citrus Hours (Black)"] {
                    g = one([on("a", "Citrus Hours", four, cd), on("b", other, four, cd)]); check(g.count == 1 && g[0].title == "Citrus Hours" && g[0].versions == [0, 4] && g[0].songs[0].album == other && g[0].heading(4).hasSuffix("Citrus Hours"), "\(other) stays whole, before the normal one: \(g[0].versions.map(g[0].heading))")
                }
                g = one([on("a", "Citrus Hours", four, cd), on("b", "Citrus Hours", four, cd)]); check(g.count == 1 && g[0].songs.count == 4, "a copy with the same title is still hidden")
                g = one([on("a", "Velvet Parallax - The Complete Studio Recordings -1971 Velvet Parallax IV", four, cd), on("b", "Velvet Parallax IV (Deluxe Edition)", (four + two).map { "x " + $0 }.enumerated().map { "\($0.offset + 1) " + $0.element.dropFirst(2) }, cd, pic: pic(2), longer: 9)])
                check(g.count == 1 && g[0].title == "Velvet Parallax IV", "also by the name after the year, with other lengths and numbers before the songs: \(g.map(\.title))")
                g = one([on("a", "1967: Citrus Weather 1/2", four, cd), on("b", "Citrus Weather - Disc 2", two, cd, pic: pic(2))]); check(g.count == 1 && titles(g[0]) == four + two, "a disc with the year before its name and one without: \(g.map(\.title))")
                g = one([on("a1", "1967: Citrus Weather 1/2", four, cd), on("a2", "1967: Citrus Weather 2/2", two, cd), on("b", "1967 - Citrus Weather", four + two, cd, pic: pic(2), longer: 3)]); check(g.count == 1 && g[0].versions == [0, 8] && g[0].title.hasSuffix("Weather"), "1/2 is a disc: \(g.map(\.title)) \(g[0].versions)")
            }
            let concert = on("t", "Undertow (Live)", four.map { $0 + " (Live)" }, hires, pic: pic(2), longer: 60), remixed = on("u", "Undertow (2022 Mix)", four, cd, pic: pic(3))
            g = one([concert, st, remixed]); check(g.count == 1 && g[0].title == "Undertow" && g[0].versions == [0, 4, 8] && g[0].songs[0].album == st.songs[0].album && g[0].heading(8).count > 8, "a concert and a special mix are in the album, after it: \(g.map(\.title)) \(g[0].versions.map(g[0].heading))")
            check(Album.together([concert, st, remixed], editions: false).albums.count == 3, "and by themselves with the switch")
            g = one([st, on("t", "Undertow (Live)", ["P", "Q", "R", "S"], cd, pic: pic(2))]); check(g.count == 1 && g[0].versions == [0, 4], "a concert with other songs, but the album's name, has its own heading")
            g = one([on("s", "Undertow", four, cd), on("t", "Undertow (Bonus Disc)", ["P", "Q"], cd, pic: pic(2), from: 5)]); check(g.count == 1 && g[0].title == "Undertow" && g[0].versions == [0] && titles(g[0]) == four + ["P", "Q"], "a bonus disc belongs to the album")
            g = one([on("s", "Undertow", four, cd), on("t", "Undertow Live", four, hires, pic: pic(2), longer: 60)]); check(g.count == 1 && g[0].title == "Undertow" && g[0].versions == [0, 4] && g[0].songs[0].album == "Undertow", "live without brackets is after the album too: \(g.map(\.title))")
            check(one([on("s", "Odalys", four, cd), on("t", "Odalys", ["E", "F", "G", "H"], cd, pic: pic(2)), on("u", "Odalys (Deluxe Edition)", ["P", "Q", "R"], cd, pic: pic(3))]).count == 3, "albums with only the artist's name stay apart, and nothing joins them")
            g = one([on("s", "Partners", four, cd, artist: "Finch, Marlow"), on("t", "Partners", four, hires, artist: "Marlow Finch", pic: pic(2), longer: 4)]); check(g.count == 1 && g[0].artist == "Marlow Finch" && g[0].initial == "M", "the artist's name either way round: \(g.map(\.artist))")
            g = one([on("w2", "The Pier [Disc 2 of 2]", ["C"], cd), on("w1", "The Pier (Disc 1)", ["A", "B"], cd)]); check(g.count == 1 && g[0].title == "The Pier" && titles(g[0]) == ["A", "B", "C"], "discs with their number in the title are one album: \(g.map(\.title))")
            check(one([on("a", "CD 1", ["A"], cd), on("b", "CD 2", ["B"], cd)])[0].title == "CD 1", "a name that is nothing else stays")
            func old(_ a: Album, _ light: Double) -> Album { Album(id: a.id, songs: a.songs, look: Look(hue: 0.1, light: light)) }
            let copy = on("b", "Blue", ["North Window", "Stairwell"], cd)
            check(one([old(plain, 0.7267), old(copy, 0.7267)]).count == 1 && one([old(plain, 0.7267), old(on("b", "Blue", ["X", "Y"], cd), 0.7268)]).count == 2, "in an index from before that, exact copies are one at once")
            g = one([on("x", "Hits", ["C"], cd, artist: "Z", from: 3), on("y", "Hits", ["A"], cd, artist: "Y"), on("z", "Hits", ["B"], cd, artist: "X", from: 2)])
            check(g.count == 1 && titles(g[0]) == ["A", "B", "C"] && g[0].artist == "Various Artists" && g[0].versions == [0], "a compilation in a folder for each artist is one, in its order")
            g = one([on("cd2", "Box", ["C", "D"], cd), on("cd1", "Box", ["A", "B"], cd)]); check(titles(g[0]) == ["A", "B", "C", "D"], "discs stay one after the other")
            g = one([plain, on("b", "Blue", ["North Window", "Stairwell"], cd)], away: "/m/a"); check(g[0].songs.allSatisfy { $0.path.hasPrefix("/m/b") }, "of two the one that can be read now")
            do {
                let f = cd
                func intro(_ d: String, _ disc: Int, _ n: Int) -> LibrarySong { LibrarySong(path: "/m/\(d)\(disc)/\(n).flac", changed: 0, title: "Intro", artist: "X", album: "Box (Disc \(disc))", track: n, seconds: 60, format: f) }
                let box = Album(id: "box", songs: [intro("a", 1, 1), intro("a", 1, 9), intro("a", 2, 1)], look: nil, sorted: true)
                check([intro("b", 2, 1), intro("b", 1, 9), intro("b", 1, 5)].map { box.twin(of: $0)?.path } == ["/m/a2/1.flac", "/m/a1/9.flac", "/m/a1/1.flac"], "each disc's Intro is its own")
            }
            // One album tag is one album, whatever the covers.
            check(one([plain, on("b", "Blue", ["North Window", "Stairwell", "Take 2"], cd, pic: pic(2))]).count == 1 && one([plain, on("b", "Blue", ["X"], cd, pic: pic(2), from: 3)]).count == 1, "another cover, but the same songs or the missing ones: one album")
            check(one([on("a", "Hits", ["A"], cd, artist: "Kestrel"), on("b", "Hits", ["B"], cd, artist: "Arlo", pic: pic(2))]).count == 2, "Greatest Hits of two artists are two")
            let five = ["a", "b", "c", "d", "e"].enumerated().map { on($1, "Name \($0)", ["X", "Y", "Z"], cd, artist: "Artist \($0)", pic: pic($0 + 1)) }
            check(one(five).count == 1 && one([five[0], on("b", "Name 1", ["X", "Y", "Z"], cd, artist: "B", pic: pic(2), longer: 9)]).count == 2, "five albums with the same songs are one, but not a concert with them")
            let kaleido = [on("Unsorted/Loose songs/Red", "Kaleido", ["A", "B", "C"], cd), on("Unsorted/Loose songs/Blue", "Kaleido", ["D", "E", "F"], cd, pic: pic(2))]
            check(one(kaleido).count == 2 && one(kaleido + [on("Unsorted/Loose songs/0", "Kaleido", ["G"], cd, pic: pic(2), from: 7)]).map(\.songs.count).sorted() == [3, 4], "two albums with one name are two among the loose songs too")
            check(one([on("a", "Mile", ["A", "B", "C"], cd), on("b", "Nowhere", ["D", "E"], cd, pic: pic(2)), on("c", "Mile", ["G"], cd, pic: pic(2), from: 7)]).map(\.songs.count).sorted() == [2, 4], "a song with the tag of one album and the cover of another doesn't join the two")
            let u = "Unsorted/Mixes/F01", mix = [on(u, "Fever", ["A"], cd, artist: "P"), on("Unsorted/Mixes/F02", "Fever", ["B"], cd, artist: "Q", pic: pic(2)), on(u + "/x", "", ["C", "D", "E"], cd, artist: "R", pic: nil), on("Unsorted/Loose songs", "Alone", ["F"], cd, artist: "A", pic: pic(3)), on("Artist/Single", "Single", ["G"], cd, pic: pic(4))]
            let m = Album.together(mix), last = Order.allCases.map { o in o.sort(m.albums).last!.title }
            check(m.albums.count == 3 && m.albums.first { $0.title == "Fever" }?.songs.count == 2, "songs of a mix with one album tag are one album, whatever the artist: \(m.albums.map(\.title))")
            check(m.albums.first(where: \.isSingles).map(titles) == ["F", "C", "D", "E"] && m.home[mix[3].id] == Album.singles && m.home[mix[4].id] == mix[4].id, "loose ones left over are in Singles, a single in its artist's folder isn't")
            let salt = on("Salt_Pine/Back", "Back", ["Harbour Bells", "Back by Tide"], cd, artist: "Salt/Pine"), stray = { (t: String, artist: String, f: SoundFormat, longer: Double) in on("Unsorted/Missing tags/\(t)", "", [t], f, artist: artist, pic: nil, longer: longer) }
            let known = Album.together([salt, stray("Back by Tide", "", cd, 2)]), better = Album.together([salt, stray("Back by Tide", "", hires, 1)]), live = Album.together([salt, stray("Back by Tide", "", cd, 60)]), other = Album.together([salt, stray("Back by Tide", "Cover Band", cd, 1)])
            check(known.albums.count == 1 && Set(known.home.values) == [salt.id] && known.albums[0].songs.count == 2, "a loose song without an artist that one album has stands behind it")
            let folder = { (songs: [String]) in on("Unsorted/Mixes/F03", "", songs, cd, artist: "Salt/Pine", pic: nil) }
            let all = Album.together([salt, folder(["Harbour Bells", "Back by Tide"])]), most = Album.together([salt, folder(["Harbour Bells", "Z"])])
            check(all.albums.count == 1 && Set(all.home.values) == [salt.id], "a mix whose songs all have an album is found in that one")
            check(most.albums.contains(where: \.isSingles) && most.home[folder(["Z"]).id] == Album.singles, "with one left over it is in Singles")
            check([better, live, other].allSatisfy { $0.albums.contains(where: \.isSingles) }, "a better copy, another recording and another artist's stay in Singles")
            check(Album.together([salt, on("Cover", "Cover", ["Back by Tide"], cd, artist: "Cover Band", from: 2, longer: 1), stray("Back by Tide", "", cd, 1)]).albums.contains(where: \.isSingles), "and one that two artists have")
            check(last.allSatisfy { $0 == "Singles" } && Strip(Order.genre.sort(m.albums), .genre).names.last?.text == "Singles", "at the end in every order: \(last)")
            func odd(_ a: Album) -> [Int]? { a.odd.map { [Int($0.kind), Int($0.number), Int($0.songs)] } }
            func ones(_ album: String, _ titles: [String]) -> Album { Album(id: "o", songs: titles.enumerated().map { i, t in LibrarySong(path: "/m/o/\(i).mp3", changed: 0, title: t, album: album, track: 1) }, look: nil) }
            check(odd(plain) == nil && odd(on("a", "Blue", ["A", "B"], cd, from: 1403)) == [Int(ETA_ODD_HIGH), 1404, 0] && odd(ones("X", ["A", "B", "C"])) == [Int(ETA_ODD_SAME), 1, 3], "track numbers that look wrong")
            check(odd(ones("X", ["Só", "so", "SO"])) == nil && odd(ones("", ["A", "B", "C"])) == nil, "not three files of one song, nor loose songs")
            let back = Album.together([plain, on("b", "Blue", ["X"], cd)]); check(Set(back.home.values) == [back.albums[0].id] && back.home.count == 2, "each is found in the one it is in")
            var many = (0..<10_000).map { on("\($0)", "T\($0)", ["A"], cd, artist: "Same", pic: pic($0 + 3)) }; many.append(plain)
            let t = Date(); _ = Album.together(many); check(-t.timeIntervalSinceNow < 3, "10,000 albums of one artist in \(Int(-t.timeIntervalSinceNow * 1000)) ms")
        }
        do {   // a red picture in the song, a blue one beside it, which goes first; where two albums share the folder, only if it was chosen
            let fm = FileManager.default, dir = fm.temporaryDirectory.appending(path: "library-chosen-\(getpid())"); defer { try? fm.removeItem(at: dir) }
            let blue = try Data(contentsOf: music.appending(path: "Blue/cover.jpg")), marked = blue.prefix(2) + Data([0xFF, 0xFE, 0, 18]) + Data("ETA chosen cover".utf8) + blue.dropFirst(2)
            var seen: [String?] = []
            for (n, d) in [("usual", blue), ("shared", blue), ("chosen", marked)] {
                let a = dir.appending(path: n), file = index.appendingPathExtension(n); defer { try? fm.removeItem(at: file) }
                try fm.createDirectory(at: a, withIntermediateDirectories: true); try fm.copyItem(at: music.deletingLastPathComponent().appending(path: "art.flac"), to: a.appending(path: "1.flac")); try d.write(to: a.appending(path: "cover.jpg"))
                if n != "usual" { try fm.copyItem(at: music.appending(path: "Blue/01.flac"), to: a.appending(path: "2.flac")) }
                let q = MusicLibrary(file: file, wait: .zero); q.add([a]); await q.done(); seen.append(q.parts.first { $0.songs[0].name == "1.flac" }?.look?.name)
            }
            check(seen == ["Blue", "Red", "Blue"], "the cover in an album's folder goes before the one in the song: \(seen)")
        }
        do {   // all the pictures of an album: its own only, each once
            let fm = FileManager.default, dir = fm.temporaryDirectory.appending(path: "library-art-\(getpid())").resolvingSymlinksInPath(); defer { try? fm.removeItem(at: dir) }
            func put(_ from: String, _ to: String, _ more: String = "") throws {   // `more` after its end: other bytes, the same picture
                let u = dir.appending(path: to); try fm.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true); try (Data(contentsOf: music.appending(path: from)) + Data(more.utf8)).write(to: u)
            }
            let red = "../art.flac"   // with a red picture in it
            for (f, t, m) in [("Blue/01.flac", "Box/CD 1/1.flac", ""), (red, "Box/CD 2/1.flac", ""), ("Red/cover.jpg", "Box/CD 2/z.jpg", "x"), ("Red/cover.jpg", "Box/CD 2/AlbumArtSmall.jpg", "y"), ("Blue/cover.jpg", "Box/Scans/Page 10.jpg", "a"), ("Blue/cover.jpg", "Box/Scans/Page 2.JPG", "b"), ("Blue/cover.jpg", "Box/cover.jpg", ""), ("Blue/cover.jpg", "Box/Art/cover.jpg", "d"), ("Blue/cover.jpg", "Box/Scans/copy.jpg", ""),
                              ("Blue/cover.jpg", "Box/@eaDir/no.jpg", "c"), ("Red/01.wav", "Box/note.txt", ""), (red, "Artist/loose.flac", ""), ("Blue/cover.jpg", "Artist/me.jpg", ""), ("Blue/01.flac", "Artist/Album/CD1/1.flac", ""), ("Blue/cover.jpg", "Artist/Album/cover.jpg", ""), (red, "Mixed/CD1/1.flac", ""), ("Blue/cover.jpg", "Mixed/no.jpg", ""), (red, "Mixed/Other/1.flac", "")] { try put(f, t, m) }
            let taken = Art.taken(Set(["Box/CD 1", "Box/CD 2", "Artist", "Artist/Album/CD1", "Mixed/CD1", "Mixed/Other"].map { dir.appending(path: $0).path }))
            func names(_ songs: String...) async -> [String] { let u = songs.map { dir.appending(path: $0) }, f = Art.files(u, taken: taken); return (f + (await Art.inside(u, files: f))).map(\.name) }
            let box = await names("Box/CD 1/1.flac", "Box/CD 2/1.flac"); check(Art.files([dir.appending(path: "Box/CD 1/1.flac")], taken: taken).first?.id == dir.appending(path: "Box/cover.jpg").path && box == ["cover.jpg", "cover.jpg", "z.jpg", "Page 2.JPG", "Page 10.jpg"], "an album's pictures, and the one in a song is there already: \(box)")
            let loose = await names("Artist/loose.flac"); check(loose == ["me.jpg", "In “loose.flac”"], "not those of the albums below: \(loose)")
            let mixed = await names("Mixed/CD1/1.flac"); check(mixed == ["In “1.flac”"], "nor of a folder with other albums: \(mixed)")
            SongTags.shared = [dir.appending(path: "Artist").path]; let shared = await names("Artist/loose.flac"); SongTags.shared = []; check(shared == ["In “loose.flac”"], "where albums share a folder, only those in the songs: \(shared)")
            check(Art(id: dir.appending(path: "Box/cover.jpg").path, name: "").image()?.width == 300 && Art(id: dir.appending(path: "Box/note.txt").path, name: "").image() == nil, "and they can be shown")
        }
        do {   // the same with files: a copy of Blue in another folder, its cover smaller, and once more in 24 bits
            let fm = FileManager.default, dir = fm.temporaryDirectory.appending(path: "library-same-\(getpid())"), file = index.appendingPathExtension("same"); defer { try? fm.removeItem(at: dir); try? fm.removeItem(at: file) }
            try fm.createDirectory(at: dir, withIntermediateDirectories: true)
            for d in ["A", "B"] { try fm.createDirectory(at: dir.appending(path: d), withIntermediateDirectories: true); for f in ["01.flac", "02.flac", "cover.jpg"] { try fm.copyItem(at: music.appending(path: "Blue/" + f), to: dir.appending(path: d + "/" + f)) } }
            let q = MusicLibrary(file: file, wait: .zero); q.add([dir]); await q.done()
            check(q.albums.count == 1 && q.parts.count == 2 && q.albums[0].songs.count == 2, "two folders with the same album show as one")
            let hidden = q.parts.first { p in p.songs[0].path != q.albums[0].songs[0].path }!
            check(q.album(of: [hidden.songs[0].url.deletingLastPathComponent()]) == q.albums[0].id, "a drop of the copy's folder opens it")
            q.show(hidden.id); check(q.opened == q.albums[0].id, "and so does its ID")
            q.opened = nil; check(q.show(song: hidden.songs[1].path) && q.opened == q.albums[0].id && q.albums[0].songs.contains { $0.path == q.sought && $0.title == hidden.songs[1].title }, "and a song of it that plays: the one that stands for it is looked for")
            q.show(q.albums[0].id); check(q.sought == nil, "only that song is looked for in the list")
            do {   // the index as 2.0.1 wrote it, opened while music plays: nothing is double from the start, and one read does for both
                let was = index.appendingPathExtension("same2"); defer { try? fm.removeItem(at: was) }
                var had = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as! [String: Any]; had["small"] = nil; had["whole"] = nil
                had["date"] = (had["dated"] as! [String]).map { var st = stat(); stat($0, &st); return Double(st.st_mtimespec.tv_sec) + Double(st.st_mtimespec.tv_nsec) / 1e9 }
                try JSONSerialization.data(withJSONObject: had).write(to: was)
                let o = MusicLibrary(file: was, wait: .zero), look = o.look, one = NSLock(); nonisolated(unsafe) var n = 0; o.look = { u, t in one.withLock { n += 1 }; return look(u, t) }; o.playing = ["/other/song.flac"]
                check(o.albums.count == 1 && o.parts.count == 2, "an older index shows no copies either")
                await o.done(); check(n == 1 && o.parts.allSatisfy { $0.look?.small != nil && $0.look?.things != nil }, "and gets what it lacks while music plays, with \(n) read")
                o.playing = nil; await o.done(); Things.only(nil)
            }
            check(MusicLibrary(file: file).albums == q.albums && fm.fileExists(atPath: hidden.songs[0].path), "also at the next start, and no file is touched")
            try fm.removeItem(at: q.albums[0].songs[0].url.deletingLastPathComponent()); q.scan(everyFile: true); await q.done()
            check(q.albums.count == 1 && q.albums[0].songs.map(\.path) == hidden.songs.map(\.path), "with the first one deleted, the copy shows")
        }
        do {   // by format
            func on(_ id: String, _ all: [SoundFormat?], artist: String = "X", year: Int? = nil) -> Album { Album(id: id, songs: all.enumerated().map { var s = LibrarySong(path: "/\(id)/\($0)", changed: 0); s.format = $1; s.artist = artist; s.year = year; return s }, look: nil) }
            func pcm(_ khz: Double, _ bits: Int) -> SoundFormat { SoundFormat(kind: "FLAC", rate: Int(khz * 1000), bits: bits) }
            let best = [1024, 512, 256, 128, 64].map { SoundFormat(kind: "DSF", rate: $0 * 44100, bits: 1) } + [pcm(384, 32), pcm(192, 24), pcm(96, 24), pcm(48, 24), pcm(44.1, 24), pcm(48, 16), pcm(44.1, 16), SoundFormat(kind: "AAC", rate: 44100), SoundFormat(), nil]
            let row = Order.format.sort(best.enumerated().map { on("\($0)", [$1]) }.reversed())
            check(row.map(\.format) == ["DSD1024", "DSD512", "DSD256", "DSD128", "DSD64", "384 kHz / 32-bit", "192 kHz / 24-bit", "96 kHz / 24-bit", "48 kHz / 24-bit", "48 kHz / 16-bit", "44.1 kHz / 24-bit", "44.1 kHz / 16-bit", "AAC 44.1 kHz", "", ""], "by format, high to low, unknown last: \(row.map(\.format))")
            check(on("a", [pcm(44.1, 16), pcm(96, 24), pcm(44.1, 16)]).format == "44.1 kHz / 16-bit" && on("b", [pcm(44.1, 16), pcm(96, 24), nil]).format == "96 kHz / 24-bit", "the format of most songs, else the better one")
            check(Order.format.sort([on("a", [pcm(96, 24)], artist: "B", year: 1960), on("b", [pcm(96, 24)], artist: "A"), on("c", [pcm(96, 24)], artist: "A", year: 1970), on("d", [pcm(96, 24)], artist: "A", year: 1959)]).map(\.id) == ["d", "c", "b", "a"], "within a format by artist, then year")
            let types = [("a", "FLAC", 44100, 16), ("b", "WAV", 44100, 24), ("c", "FLAC", 44100, 24), ("d", "WAV", 48000, 16), ("e", "MP3", 48000, 0), ("f", "PCM", 5644800, 32), ("g", "DSF", 0, 1), ("h", "DSF", 2822400, 1)].map { on($0.0, [SoundFormat(kind: $0.1, rate: $0.2, bits: $0.3)]) }
            check(Order.format.sort(types).map(\.id) == ["h", "g", "f", "d", "c", "a", "b", "e"], "DSD above everything; then the sample rate counts first, then the type, and the bits last")
            let small = Order.format.sort([("a", "MP3", 48000), ("b", "AAC", 44100), ("c", "MP3", 44100), ("d", "AAC", 48000), ("e", "FLAC", 8000)].map { on($0.0, [SoundFormat(kind: $0.1, rate: $0.2, bits: $0.1 == "FLAC" ? 16 : 0)]) } + [on("f", [SoundFormat()])])
            check(small.map(\.id) == ["e", "d", "b", "a", "c", "f"] && small.map(Order.format.shelf) == ["8 kHz", "AAC", "AAC", "MP3", "MP3", "No format"], "MP3 and AAC each in one section, after everything lossless")
            let bar = Strip(row, .format)
            let tints = [44.1, 48, 88.2, 96, 176.4, 192, 352.8, 384, 768].map { SoundFormat.tint(pcm($0, 24).section) } + [SoundFormat.tint(row[2].section)]
            check(!tints.contains(nil) && Set(tints).count == 10 && SoundFormat.tint(row[0].section) == SoundFormat.tint(row[4].section), "a colour for each sample rate, and one for all DSD")
            check(SoundFormat.tint(SoundFormat(kind: "MP3", rate: 44100).section) == nil && SoundFormat.tint("") == nil, "none for MP3, or when it isn't known")
            check(row.map(Order.format.shelf) == ["DSD1024", "DSD512", "DSD256", "DSD128", "DSD64"] + ["384 kHz", "192 kHz", "96 kHz", "48 kHz", "48 kHz", "44.1 kHz", "44.1 kHz", "AAC", "No format", "No format"], "in sections: \(row.map(Order.format.shelf))")
            check(bar.shelves.count == 12 && bar.shelves[8] == 8..<10 && bar.at.first == 0.5 / 15 && bar.album(0.001) == 0 && bar.album(0.07) == 1 && bar.album(0.55) == 8 && bar.album(0.65) == 9 && bar.album(9) == 14, "each as long as it has albums, and a click finds an album of the section it is in")
            func find(_ q: String) -> [String] { Search(q).albums(in: row, by: .format).map(\.format) }
            check(find("format:dsd").count == 5 && find("format:dsd256") == ["DSD256"] && find("format:hi-res").count == 5 && find("format:cd") == ["48 kHz / 16-bit", "44.1 kHz / 16-bit"] && find("format:flac").count == 7 && find("format:").count == 15, "format: finds Hi-Res, CD, DSD and file types")
            func lists(_ q: String) -> [String] { Search.hints(q, row).map(\.label) }
            check(lists("format:") == ["DSD1024", "DSD512", "DSD256", "DSD128", "DSD64", "Hi-Res", "CD", "384 kHz", "192 kHz", "96 kHz", "48 kHz", "44.1 kHz", "FLAC"] && Search.hints("format:h", row).map(\.query) == ["format:hi-res "] && Search.hints("format:", row).map(\.count) == [1, 1, 1, 1, 1, 5, 2, 1, 1, 1, 2, 3, 7], "and lists what is there, high to low: \(lists("format:"))")
            check(lists("form") == ["Format"] && lists("dsd").count == 5 && lists("dsd256") == ["DSD256"] && lists("flac") == ["FLAC"] && lists("alac") == [], "which suggest themselves")
            check(["44.1", "44.1k", "44.1KHz", "44.1 kHz", "44", "44."].allSatisfy { q in Search.hints("odalys " + q, row).isEmpty && Search.hints(q, row).map { [$0.label, $0.query, "\($0.count)"] } == [["44.1 kHz", "format:44.1 ", "3"]] }, "a sample rate suggests itself, among the albums with the other words")
            check(find("format:48") == ["48 kHz / 24-bit", "48 kHz / 16-bit"] && find("format:44.1") == ["44.1 kHz / 24-bit", "44.1 kHz / 16-bit", "AAC 44.1 kHz"] && find("format:\"44.1 kHz\"").count == 3 && find("format:384").count == 1 && find("format:38").isEmpty, "and is exact")
        }
        for n in [140_000, 700_001, 1_323_000] {   // 6 s, half a minute, a minute
            let x = (0..<n).map { Float(sin(Double($0) * 0.07) * exp(-Double($0 % 9_000) / 900)) + Float.random(in: -0.02...0.02) }
            guard let chip = Spectra.chip else { print("skip  no graphics chip to compare"); break }
            let a = Tempo.starts(x)!, b = chip.starts(x)!
            check(a.count == b.count && zip(a, b).allSatisfy { abs($0 - $1) < 0.001 * a.max()! }, "the graphics chip hears what the processor hears, \(n) samples")
        }
        do {   // an index without keys, while music plays
            let file = index.appendingPathExtension("keys"); defer { try? FileManager.default.removeItem(at: file) }
            var old = try JSONSerialization.jsonObject(with: Data(contentsOf: index)) as! [String: Any]; old["key"] = nil
            old["date"] = (old["dated"] as! [String]).map { var st = stat(); stat($0, &st); return Double(st.st_mtimespec.tv_sec) + Double(st.st_mtimespec.tv_nsec) / 1e9 }
            try JSONSerialization.data(withJSONObject: old).write(to: file)
            let q = MusicLibrary(file: file, wait: .zero); q.playing = Set(album("Tagged").songs.map(\.path)); await q.done()
            check(q.albums.filter { $0.key != nil }.map(\.title) == ["Tagged"], "while music plays only the queue's keys are heard")
            q.playing = nil; await q.done(); check(Set(q.albums) == Set(l.albums), "and the others after it")
        }
        do {   // the key: I, IV, V, I in every one, a little out of tune
            func song(_ key: Int) -> [Float] {
                let minor = key >= 12, chords = [0, 5, 7, 0].map { r in [r - 24, r, r + (minor && r != 7 ? 3 : 4), r + 7] }
                return (0..<Int(12 * Tempo.rate)).map { i in
                    let t = Double(i) / Tempo.rate
                    var v = 0.0
                    for n in chords[Int(t / 0.75) % 4] { let f = 264.2 * pow(2, Double(n + key % 12) / 12); for h in 1...4 { v += sin(2 * .pi * f * Double(h) * t) / Double(h * h) } }
                    return Float(v / 8)
                }
            }
            let got = (0..<24).map { Tempo.key(song($0)) }
            check(got == Array(0..<24), "hears all 24 keys: \(got.map { $0.map(Camelot.name) ?? "-" })")
            check(Tempo.key([Float](repeating: 0, count: 200_000)) == nil && Tempo.key([0, 1]) == nil, "no key in silence")
            check([0, 21, 7, 4, 19, 5].map(Camelot.name) == ["8B", "8A", "9B", "12B", "6A", "7B"] && Set((0..<24).map(Camelot.place)) == Set(0..<24), "as Camelot numbers them")
            check(l.albums.allSatisfy { $0.songs[0].key != nil } && Set(MusicLibrary(file: index).albums.map(\.key)) == Set(l.albums.map(\.key)), "keys are heard and saved, also where a tag has the tempo")
        }
        var drone: [Double?] = []   // many times: macOS's reader never gives quite the same samples
        for _ in 0..<20 { drone.append(await Tempo.hear(music.appending(path: "Drone/01.wav"), seconds: 40)?.bpm) }
        check(album("Drone").bpm == nil && drone.allSatisfy { $0 == nil }, "no tempo without a beat, 20 times")
        check(album("Blue One").look?.name == "Blue" && album("Red").look?.name == "Red" && album("Tagged").look?.name == "Green", "the covers' colours")

        func find(_ q: String) -> Set<String> { let s = Search(q); return Set(l.albums.filter { !s.songs(in: $0).isEmpty }.map(\.title)) }
        check(find("bloma first") == ["Blue One"], "every word, in any field, without accents")
        check(find("BLO\u{308}MA") == ["Blue One"] && Search.plain("각") == Search.plain("\u{1100}\u{1161}\u{11a8}"), "however its accents are written")
        check(find("artist:bloma") == ["Blue One"] && find("title:tag") == ["Tagged"], "a field, with accents and without")
        func id(_ path: String) -> String { LibrarySong(path: path, changed: 0, album: "A").albumID }
        check(id("/m/Box/CD 1/a.flac") == "/m/Box\na" && id("/m/Box/Disc_02 é/a.flac") == "/m/Box\na" && id("/m/CD 1a/a.flac") == "/m/CD 1a\na", "which folders are discs of a box")
        check(LibrarySong(path: "/a.flac", changed: 0).folder == "/" && LibrarySong(path: "/m/é/ü.flac", changed: 0).name == "ü.flac", "a song's folder and file name")
        check(Search("second").songs(in: album("Blue One")).map(\.title) == ["Second"], "only the songs that fit")
        check(find("bloma nothing").isEmpty, "no album when a word is missing")
        check(find("color:blue") == ["Blue One"] && find("colour:RED") == ["Red"], "by colour")
        do {   // a colour is the cover's first, then a word like any other
            func a(_ id: String, _ title: String, _ hue: Double, songs: [String] = ["One", "Two"], genre: String = "Jazz", year: Int = 1959) -> Album {
                Album(id: id, songs: songs.enumerated().map { i, t in var s = LibrarySong(path: "/\(id)/\(i).flac", changed: 0); s.title = t; s.album = title; s.artist = "X"; s.genre = genre; s.year = year; return s }, look: Look(hue: hue, light: 0.5))
            }
            check(a("9", "Old Index", 0, year: 90).year == nil, "a year that isn't one, kept by an older version")
            let all = [a("1", "Harbour of Blue", 0), a("2", "Sky", 7.5 / 12, year: 1974), a("3", "Fire", 0, songs: ["Blue Shift", "Ash"], genre: "Hip Hop"), a("4", "Fire Too", 0)]
            for q in ["blue", "color:blue"] {
                let f = Search(q).found(in: all)
                check(Search(q).albums(in: all, by: .tempo).map(\.id).first == "2" && Search(q).albums(in: all, by: .tempo).count == 3, "\(q): blue covers first, then names")
                check(f.covers.map(\.id) == ["2"] && f.albums.map(\.id) == ["1"] && f.songs.flatMap(\.songs).map(\.title) == ["Blue Shift"], "\(q): what the bubble lists")
            }
            check(Search("color:bl").albums(in: all, by: .tempo).map(\.id) == ["2"], "half a colour finds covers only")
            check(Search("color:blue sky").albums(in: all, by: .tempo).map(\.id) == ["2"], "every word still counts")
            func hints(_ q: String) -> [String] { Search.hints(q, all).map(\.query) }
            check(hints("") == ["color:", "cover:", "genre:", "year:", "bpm:", "artist:"] && hints("odalys ") == [] && hints("c") == [], "filters to start with")
            do {   // an artist, however it is typed
                func by(_ artist: String, _ n: Int) -> Album { var s = LibrarySong(path: "/\(artist)/\(n)", changed: 0); s.artist = artist; s.album = "\(artist) \(n)"; return Album(id: s.album, songs: [s], look: nil) }
                let some = [by("Sol Aveline", 1), by("Sol Aveline", 2), by("Odalys Verne", 1), by("Arlo", 1)]
                for q in ["sol a", "Sol Aveline", "solaveline", "saveline", "so aveline", "aveline", "sol aveline "] { let h = Search.hints(q, some).first; check(h?.query == "artist:\"Sol Aveline\" " && h?.label == "artist:\"Sol Aveline\"" && h?.count == 2, "\(q) suggests the artist: \(h?.query ?? "")") }
                check(Search.hints("sol aveline stay", some).first?.query == "artist:\"Sol Aveline\" stay" && Search.hints("format:flac arlo", some).isEmpty && Search.hints("arlo", some).first?.query == "artist:Arlo ", "and goes on doing so")
                check(!Search.hints("artist:Arlo oda", some).contains { $0.query.contains("Odalys") } && !Search.hints("stay", some).contains { $0.query.contains("artist:") }, "but only one, and only when it is one")
            }
            check(hints("odalys col") == ["odalys color:"] && hints("co") == ["color:", "cover:", "composer:"], "a filter suggests itself")
            check(hints("jazz color:") == ["jazz color:red ", "jazz color:blue "] && hints("color:b") == ["color:blue "] && hints("color:blue ") == [], "the colours of the library, most albums first")
            check(Search.hints("color:", all).map(\.count) == [3, 1] && Search.hints("hop color:", all).map(\.count) == [1] && Search.hints("artist:", all).map(\.count) == [4], "albums are counted, not songs, and only those that fit the rest")
            func tint(_ q: String) -> String? { Search.tint(q, Search.hints(q, all))?.name }
            check(tint("color:") == "Red" && tint("color:b") == "Blue" && tint("color:blue ") == "Blue" && tint("blue") == "Blue" && tint("color:red color:blue ") == "Blue" && tint("") == nil && tint("genre:") == nil, "the bubble's colour: the leading one")
            for q in ["", "odalys", "odalys color:", "color:bl", "odalys color:blue ", "color:blue genre:\"Hip Hop\" fl", "odalys color:blue  x y"] { let b = Search.boxes(q); check(b.boxes.joined() + b.text == q, "\(q): boxes and text are the search again") }
            check(Search.boxes("color:bl") == (["color:"], "bl") && Search.boxes("color:blue ") == (["color:blue "], "") && Search.boxes("odalys color:blue x") == (["odalys ", "color:blue "], "x"), "filters go into boxes")
            do {
                func on(_ id: String, _ things: [String]) -> Album { var s = LibrarySong(path: "/\(id)/1", changed: 0); s.album = id; return Album(id: id, songs: [s], look: Look(hue: nil, light: 0, things: things)) }
                let some = [on("Hat Trick", []), on("A", ["hat", "people"]), on("B", ["people", "musical instrument"])], ids = { (q: String) in Search(q).matches(in: some).map(\.album.id) }
                check(ids("cover:hat") == ["A"] && ids("hat") == ["Hat Trick"] && ids("cover:instr") == ["B"] && ids("cover:at") == [], "things on covers, and names")
                check(Search.hints("cover:", some).map(\.label) == ["People", "Hat", "Musical instrument"] && Search.hints("hat", some).map(\.query) == ["cover:hat "], "which suggest themselves")
            }
            do {   // the word list, on the graphics chip and in C, finds what the songs' text does
                var many: [Album] = []
                for i in 0..<400 { var s = LibrarySong(path: "/\(i)/1", changed: 0); s.title = ["Morning", "Müde Nacht", "North Window", "Symphony", "Blue Shift"][i % 5] + " \(i * 7919 % 1000)"; s.album = "Album \(i % 37)"; many.append(Album(id: "\(i)", songs: [s, s], look: Look(hue: Double(i % 12) / 12, light: 0.5))) }
                let chip = WordList(many, chip: true), c = WordList(many, chip: false)
                for q in ["morning", "mornign", "simphony", "mude", "müde", "blue", "791", "zzzzzzzz", "green color:red", "alb", "什么"] {
                    let want = Search(q).matches(in: many).map(\.album.id)
                    check(Search(q).matches(in: many, words: chip).map(\.album.id) == want && Search(q).matches(in: many, words: c).map(\.album.id) == want, "word list: \(q)")
                    for o in Order.allCases where Search(q).albums(in: many, words: c, by: o).map(\.id) != Search(q).albums(in: many, by: o).map(\.id) { check(false, "word list, in order: \(q) \(o)") }
                }
            }
            check(hints("genre:") == ["genre:Jazz ", "genre:\"Hip Hop\" "] && hints("genre:\"hip h") == ["genre:\"Hip Hop\" "] && hints("year:") == ["year:1950-1959 ", "year:1970-1979 "], "genres and decades")
            check(Search("one").found(in: all).albums.isEmpty && Search("one").found(in: all).songs.count == 3 && Search("x").found(in: all).albums.count == 4 && Search("x").found(in: all).songs.isEmpty, "an album is one line")
        }
        do {   // typos: only when nothing fits as it is written
            func near(_ q: String) -> Set<String> { Set(Search(q).matches(in: l.albums).map(\.album.title)) }
            check(near("blmoa frist").isEmpty && near("blma") == [] && near("blooma") == ["Blue One"] && near("artist:blooma") == ["Blue One"], "a letter wrong, missing or too many, from 5 letters")
            check(near("bloma") == ["Blue One"] && near("blooma nothing").isEmpty && Search("blooma").songs(in: album("Blue One")).isEmpty, "every word still counts")
            check(near("electrnicc") == near("electronic") && !near("electronic").isEmpty, "two typos in a long word")
            check(near("비욬크크").isEmpty, "not ASCII: as it is written")
        }
        check(find("bpm:120-130") == ["Blue One"] && find("bpm:>150") == ["Tagged"] && find("bpm:<95") == ["Red"], "by tempo")
        check(find("year:1990-1999") == ["Blue One"] && find("year:1997 genre:electro") == ["Blue One"], "by year and genre")
        check(find("artist:\"the box\"") == ["Box"], "quotes keep words together")
        check(find("bpm:").count == 6 && find("bpm:x").count == 6 && find("").count == 6, "an unfinished field hides nothing")

        let t = Order.tempo.sort(l.albums).map(\.title), c = Order.colour.sort(l.albums).map(\.title)
        check(t.first == "Red" && t.suffix(2) == ["Tagged", "Drone"], "by tempo, unknown last")
        check(Array(c.prefix(3)) == ["Red", "Tagged", "Blue One"], "by colour: red, green, blue, then none")
        func made(_ id: String, _ bpm: Double, _ hue: Double?) -> Album { var s = LibrarySong(path: "/\(id)/1", changed: 0); s.bpm = bpm; return Album(id: id, songs: [s], look: Look(hue: hue, light: 0.5)) }
        func keyed(_ id: String, _ bpm: Double?, _ key: Int?...) -> Album { Album(id: id, songs: key.enumerated().map { var s = LibrarySong(path: "/\(id)/\($0)", changed: 0); s.bpm = bpm; s.key = $1; return s }, look: nil) }
        let k = Order.tempo.sort([keyed("a", 121, -1), keyed("b", 122, 0), keyed("c", 129, 21), keyed("d", 124, 21), keyed("e", 131, 21), keyed("f", 119, 4, 0, 4), keyed("g", nil, 21)])
        check(k.map(\.id) == ["f", "d", "c", "b", "a", "e", "g"] && k[0].key == 4 && k[4].key == nil, "by tempo: in each 10 BPM round the wheel, then slow to fast, no key last")
        let wheel = Order.key.sort(k)
        check(wheel.map(\.id) == ["d", "c", "e", "g", "b", "f", "a"] && wheel.map(Order.key.shelf) == ["8A", "8A", "8A", "8A", "8B", "12B", "No key"], "by key: round the wheel, each slow to fast, no key last")
        var trail = Trail(); trail.went(0.6)
        check(trail.last(on: 0.6) == nil, "the dot has no hue before there was another")
        trail.went(nil); check(trail.last(on: nil) == 0.6, "on grey the last hue")
        trail.went(0.01); check(trail.last(on: 0.01) == 0.6 && trail.last(on: 0.97) == 0.6, "on red the blue before it")
        trail.went(0.08); trail.went(0.99); check(trail.last(on: 0.99) == 0.6, "red, orange and red again are one")
        trail.went(0.33); check(trail.last(on: 0.33) == 0.99, "on green the red before it")
        check(Trail.hue([1, 0, 0]) == 0 && Trail.hue([0, 0, 1]) == 2.0 / 3 && Trail.hue([0.5, 0.5, 0.5]) == nil, "the hue of a colour")
        check(Strip(wheel, .key).shelves == [0..<4, 4..<5, 5..<6, 6..<7], "each key as long as it has albums")
        check(Strip(k, .tempo).shelves == [0..<1, 1..<5, 5..<6, 6..<7], "each 10 BPM as long as it has albums")
        func tagged(_ id: String, _ genres: String...) -> Album { Album(id: id, songs: genres.enumerated().map { var s = LibrarySong(path: "/\(id)/\($0)", changed: 0); s.artist = id; s.genre = $1; return s }, look: nil) }
        let g = Order.genre.sort([tagged("a", ""), tagged("b", "Rock"), tagged("c", "hip hop"), tagged("d", "House"), tagged("e", "Hip-Hop", "Rock", "HipHop"), tagged("f", "; Jazz; Fusion"), tagged("g", "Électro"), tagged("h", "演歌")])
        check(g.map(\.id) == ["g", "c", "e", "d", "f", "b", "h", "a"], "by genre, however it is spelled, then by artist, unknown last")
        check(g.map(Order.genre.shelf) == ["Électro", "hip hop", "Hip-Hop", "House", "Jazz", "Rock", "演歌", "No genre"], "each on the shelf of most of its songs")
        check(album("Blue One").genre == "Electronic", "a genre that only one song has")
        let c2 = CGContext(data: nil, width: 100, height: 100, bitsPerComponent: 8, bytesPerRow: 400, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        c2.setFillColor(.white); c2.fill(CGRect(x: 0, y: 0, width: 100, height: 100))
        c2.setFillColor(CGColor(red: 0.8, green: 0.6, blue: 0.1, alpha: 1)); c2.fill(CGRect(x: 20, y: 20, width: 40, height: 15))
        check(Look.of(c2.makeImage()!).name == "White", "a white cover with a little gold is white")
        check(Look(hue: 0.99, light: 0).name == "Red", "red goes round the wheel")

        // The slab: by tempo and colour each album has the same share.
        let slow = (0..<30).map { made("s\($0)", 100 + Double($0) / 10, 0.6) }, fast = [made("x", 150, 0.1), made("y", 200, 0.3), Album(id: "z", songs: [LibrarySong(path: "/z/1", changed: 0)], look: nil)]
        func both(_ id: String, _ genre: String, _ rate: Double?) -> Album { var s = LibrarySong(path: "/\(id)/1", changed: 0); s.genre = genre; s.format = rate.map { SoundFormat(kind: "FLAC", rate: Int($0 * 1000), bits: 16) }; return Album(id: id, songs: [s], look: nil) }
        let mix = Order.both.sort([both("a", "", 192), both("b", "Rock", 44.1), both("c", "Jazz", 48), both("d", "Rock", 96), both("e", "Jazz", 192), both("f", "Jazz", nil)])
        check(mix.map(\.id) == ["e", "c", "f", "d", "b", "a"] && Order.both.shelf(mix[0]) == "Jazz · 192 kHz" && Strip(mix, .both).shelves == [0..<3, 3..<5, 5..<6], "by both: each genre by format, no genre last")
        func genred(_ id: String, _ genre: String, _ hue: Double?) -> Album { var s = LibrarySong(path: "/\(id)/1", changed: 0); s.genre = genre; s.artist = id; return Album(id: id, songs: [s], look: Look(hue: hue, light: 0)) }
        check(album("Blue One").released == "Sep 22, 1997", "the day of release, where one song knows it")
        func out(_ id: String, _ artist: String, _ d: Int?) -> Album { Album(id: id, songs: [LibrarySong(path: "/\(id)", changed: 0, artist: artist, album: id, year: d.map { $0 / 10000 }, day: d.map { $0 % 10000 })], look: nil) }
        let shop = [out("a", "The Beacons", 19650806), out("b", "Beacons", 19630322), out("c", "blöma", 1997_0000), out("d", "", 19970922), out("e", "ARLO", nil), out("f", "The Beacons", 19651203), out("g", "2nd Tide", 19650000)]
        check(Order.artist.sort(shop).map(\.id) == ["g", "e", "b", "a", "f", "c", "d"], "by artist, without The, each from first to last: \(Order.artist.sort(shop).map(\.id))")
        check(Order.date.sort(shop).map(\.id) == ["b", "g", "a", "f", "c", "d", "e"] && Strip(Order.date.sort(shop), .date).shelves == [0..<4, 4..<6, 6..<7], "by release, to the day")
        let genres = Order.genre.sort([genred("a", "Rock", 0.6), genred("b", "Jazz", nil), genred("c", "Jazz", 0.3), genred("d", "Rock", 0.1), genred("e", "Jazz", 0)])
        check(genres.map(\.id) == ["e", "c", "b", "d", "a"] && Strip(genres, .genre).shelves == [0..<3, 3..<5], "in each genre by colour, black last")
        // The names of the sections along the bar.
        let line = Strip(Order.date.sort(shop), .date)
        check(line.names == [.init(text: "1960s", albums: 0..<4), .init(text: "1990s", albums: 4..<6), .init(text: "No date", albums: 6..<7)] && Strip(Order.artist.sort(shop), .artist).names.map(\.text) == ["#", "A", "B", "No artist"], "by date the decades, never single years; by artist the letters")
        func shown(_ s: Strip, _ width: Double, _ length: Double, _ here: Int) -> [String] { s.labels(s.names.map { _ in width }, along: length, here: here).sorted { $0.x < $1.x }.map { s.names[$0.i].text } }
        check(shown(line, 40, 700, 0) == ["1960s", "1990s", "No date"] && shown(line, 40, 100, 0) == ["1960s", "1990s"] && shown(line, 40, 100, 6) == ["1960s", "No date"], "what has room, and always the one you are in")
        let spelled = Strip(g, .genre)
        check(spelled.names.map(\.text) == ["Électro", "hip hop", "House", "Jazz", "Rock", "演歌", "No genre"] && Strip(mix, .both).names.map(\.text) == ["Jazz", "Rock", "No genre"] && Strip(k, .tempo).names.isEmpty && Strip([], .genre).names.isEmpty, "a genre has one name, however it is spelled")
        check((0..<8).allSatisfy { i in shown(spelled, 90, 300, i).contains(spelled.names[spelled.shelves.firstIndex { $0.contains(i) }!].text) }, "the one you are in always shows")
        check(Order(rawValue: "Genre + Format") == .both && Order(rawValue: "Tempo") == .tempo && Order(rawValue: "Date") == .date && Order.date.label == "Decade", "the setting reads as before")
        for o in [Order.tempo, .key, .colour] {
            let row = o.sort(slow + fast), strip = Strip(row, o)
            check(zip(strip.at, strip.at.dropFirst()).allSatisfy { abs($1 - $0 - 1 / 33) < 1e-9 }, "the same share for each album by \(o.rawValue), however far apart they are")
            check(strip.album(0.5) == 16 && strip.album(-1) == 0 && strip.album(2) == 32 && strip.stretch(0.6, 0.4) == strip.stretch(0.4, 0.6), "a place is the album nearest to it, also past the ends")
            check((0..<33).allSatisfy { abs(strip.place(strip.at[$0]) - Double($0)) < 1e-9 }, "the bubble stays with its album")
        }
        let mixed = [made("r", 1, 0), made("g", 1, 0.33), made("b", 1, 0.6)] + [Look(hue: nil, light: 1), Look(hue: nil, light: 0), nil].map { Album(id: "n", songs: [LibrarySong(path: "/n/1", changed: 0)], look: $0) }
        for o in Order.allCases { let r = o.sort(mixed + slow + fast + g), at = Strip(r, o).at; check(at.count == r.count && at == at.sorted() && at.allSatisfy { 0...1 ~= $0 }, "the slab by \(o.rawValue)") }
        var m = Momentum(), clock = 0.0
        func scroll(_ d: Double, _ n: Int) -> Double { (0..<n).reduce(0) { sum, _ in clock += 0.01; return sum + m.step(d, now: clock) } }
        check(abs(scroll(0.5, 40) - 20) < 1e-9, "scrolls 20 albums as the fingers go")
        let sped = [scroll(0.5, 40), scroll(0.5, 40)], most = [scroll(0.5, 200), scroll(0.5, 40)][1]
        check(sped[0] > 30 && sped[1] > sped[0] && abs(most - 200) < 1e-9, "then faster and faster, up to ten times: \(sped)")
        check(scroll(-0.5, 2) == -1, "turning back is precise at once"); _ = scroll(0.5, 200); clock += 0.6
        check(scroll(0.5, 2) == 1, "and so is scrolling after a rest")
        check(Strip([], .genre).at.isEmpty && Strip([], .colour).place(0.5) == 0, "a slab with nothing in it")
        let row = Order.tempo.sort(l.albums), ids = row.map(\.id)
        l.drag(1...3, of: row, middle: 5)
        check(l.narrow(row).map(\.id) == Array(ids[1...3]) && l.picked == ids[3], "shows only the selected albums, at the one nearest to where it was")
        check(l.nearest(0, in: row) == ids[1] && l.nearest(2, in: row) == ids[2], "a click outside goes to the nearest selected one")
        check(l.narrow(row.reversed()).map(\.id) == ids[1...3].reversed(), "another order keeps the selection")
        check(l.narrow(Array(row[3...])).map(\.id) == [ids[3]] && l.narrow([]).isEmpty && l.chosen.count == 3, "so does a search with one of them, or with nothing")
        l.drag(0...1, of: row, middle: 2)
        check(l.chosen.isEmpty && l.narrow(row) == row && l.picked == ids[2], "a second drag shows all again, at the same album")
        l.drag(1...3, of: row, middle: 2)
        check(l.narrow(Array(row[4...])).map(\.id) == Array(ids[4...]) && l.chosen.isEmpty, "a search with other albums clears it")
        l.drag(1...3, of: row, middle: 2); l.show(ids[5])
        check(l.narrow(row) == row && l.picked == ids[5], "a dropped album shows whatever was selected")
        func dropped(_ p: String...) -> String? { l.album(of: p.map { link.appending(path: $0) }).flatMap { id in l.albums.first { $0.id == id }?.title } }
        check(dropped("Box") == "Box" && dropped("Blue/01.flac") == "Blue One" && dropped("Box", "Blue") == nil && dropped("") == nil && dropped("Blue", "New") == nil
              && l.album(of: [music.deletingLastPathComponent()]) == nil && l.opened == ids[5], "one album that is here already opens when dropped; several or new ones don't")
        l.query = "blue"; check(l.opened == ids[5], "an open album stays while you search")
        check(!l.show(song: "/not/here.flac") && l.query == "blue" && l.opened == ids[5] && l.album(with: "/not/here.flac") == nil, "a song that isn't in the library leads nowhere")
        l.chosen = [ids[0]]; check(l.show(song: row[2].songs[0].path) && l.query.isEmpty && l.chosen.isEmpty && l.opened == ids[2] && l.picked == ids[2], "the song that plays opens its album, whatever was searched for or selected")
        l.show(ids[5])
        l.query = ""; l.drag(0...1, of: row, middle: 0)
        l.query = "blue"; l.near = [ids[3], ids[2]]; l.opened = nil; l.picked = ids[1]; l.leave()
        check(l.query.isEmpty && l.picked == ids[3], "out of the search: the album in the middle stays there")
        l.near = []; l.query = "nothing like it"; l.leave(); check(l.query.isEmpty && l.picked == ids[3], "out of one that found nothing: the album from before")
        l.opened = ids[4]; l.toCovers(); check(l.opened == nil && l.picked == ids[4], "from an open album to the covers, with it in the middle")
        l.query = "blue"; l.chosen = [ids[0]]; l.opened = ids[0]; l.start(at: row[2].songs[0].path)
        check(l.query.isEmpty && l.chosen.isEmpty && l.opened == nil && l.picked == ids[2], "a player opens with the last played album in the middle")
        l.start(at: "/not/here.flac"); check(l.picked == nil, "or with the first one, if that isn't in the library any more")
        l.show(ids[5])
        check(!l.show(artist: "Box") && !l.show(artist: "") && l.opened == ids[5] && l.query.isEmpty, "part of an artist's name, or nobody, leads nowhere")
        check(l.show(artist: "the box") && l.opened == nil && l.chosen.isEmpty && Search(l.query).matches(in: l.albums).map(\.album.title) == ["Box"] && Search.shown(l.query) == "artist:\"the box\"", "an artist's name shows only their albums: \(l.query)")
        l.query = ""

        // Opened again: only folders that changed are read, and nothing is written when none did.
        func written() -> Date { try! FileManager.default.attributesOfItem(atPath: index.path)[.modificationDate] as! Date }
        func age(_ f: String) throws { try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSinceNow: -3600)], ofItemAtPath: music.appending(path: f).path) }
        for f in [""] + (FileManager.default.subpaths(atPath: music.path) ?? []).reversed() { try age(f) }   // files made just now count as still being copied
        l.scan(everyFile: true); await l.done()
        func opened() async -> [Album] { let m = MusicLibrary(file: index, wait: .zero); await m.done(); return m.parts }   // by folder: a copy is no album of its own
        let first = written()
        var n = await opened()
        check(n.count == 6 && written() == first, "nothing changed: nothing written")
        let tagged = music.appending(path: "Tagged/01.flac"), blue = music.appending(path: "Blue/01.flac"), kept = try Data(contentsOf: tagged)
        let h = try FileHandle(forWritingTo: tagged); try h.truncate(atOffset: 0); try h.write(contentsOf: Data(contentsOf: blue)); try h.close()   // the folder keeps its date
        n = await opened()
        check(n.contains { $0.title == "Tagged" }, "takes a file to be as it was")
        l.scan(everyFile: true); await l.done()
        check(!l.albums.contains { $0.title == "Tagged" }, "every file: finds one that was only written to")
        let new = music.appending(path: "New/Deep"); try FileManager.default.createDirectory(at: new, withIntermediateDirectories: true)
        try FileManager.default.copyItem(at: music.appending(path: "Aiff/01.aiff"), to: new.appending(path: "01.aiff"))
        n = await opened()
        check(n.contains { $0.id.contains("/New/Deep\n") }, "finds a new folder in a new folder")
        try FileManager.default.removeItem(at: new.appending(path: "01.aiff"))
        n = await opened()
        check(!n.contains { $0.id.contains("/New/Deep\n") }, "forgets a song deleted deep inside")
        try FileManager.default.removeItem(at: music.appending(path: "New"))
        let q = MusicLibrary(file: FileManager.default.temporaryDirectory.appending(path: "quick.json")); q.add([music]); q.remove(q.folders[0]); await q.done()
        check(q.albums.isEmpty && q.folders.isEmpty, "a folder removed before it was read leaves nothing")
        let extra = music.appending(path: "Blue/03.flac"); try FileManager.default.copyItem(at: blue, to: extra)
        n = await opened(); check(n.first { $0.title == "Blue One" && $0.id.contains("/Blue\n") }?.songs.count == 3, "finds a new song")
        try FileManager.default.removeItem(at: extra)
        n = await opened(); check(n.first { $0.title == "Blue One" && $0.id.contains("/Blue\n") }?.songs.count == 2, "forgets it when it goes again at once, and nothing else")
        try FileManager.default.setAttributes([.posixPermissions: 0], ofItemAtPath: blue.path); l.scan(again: true); await l.done(); _ = await opened()
        try FileManager.default.setAttributes([.posixPermissions: 0o644], ofItemAtPath: blue.path)
        n = await opened(); check(n.first { $0.id.contains("/Blue\n") }?.songs.count == 2, "a song that couldn't be read is still there later")
        try kept.write(to: tagged); l.scan(everyFile: true); await l.done()
        check(l.albums.count == 6, "all as before")

        // Covers that change while the library is open. Each was shown before, so ETA Player's Cover has the old one, or that there was none.
        func shows(_ t: String) async -> String? { await Cover.of(album(t).cover)?.cgImage(forProposedRect: nil, context: nil, hints: nil).map { Look.of($0).name } }
        func over(_ f: String, _ d: Data) throws { let h = try FileHandle(forWritingTo: music.appending(path: f)); try h.truncate(atOffset: 0); try h.write(contentsOf: d); try h.close() }   // the folder keeps its date
        for t in ["Blue One", "Red", "Tagged", "Aiff"] { _ = await shows(t) }
        let blueCover = try Data(contentsOf: music.appending(path: "Blue/cover.jpg")), redCover = try Data(contentsOf: music.appending(path: "Red/cover.jpg")), added = music.appending(path: "Aiff/cover.jpg")
        try over("Blue/cover.jpg", redCover); try over("Red/cover.jpg", blueCover)
        try over("Tagged/01.flac", Data(contentsOf: music.deletingLastPathComponent().appending(path: "art.flac")))
        l.scan(everyFile: true); await l.done()
        var seen = await [shows("Blue One"), shows("Red"), shows("Tagged")]
        check(album("Blue One").look?.name == "Red" && seen[0] == "Red", "a new picture in the folder of a FLAC: \(album("Blue One").look?.name ?? "-"), shows \(seen[0] ?? "-")")
        check(album("Red").look?.name == "Blue" && seen[1] == "Blue", "of a WAV: \(album("Red").look?.name ?? "-"), shows \(seen[1] ?? "-")")
        check(album("Tagged").look?.name == "Green" && seen[2] == "Green", "a new picture in the song doesn't go before the one in its folder: \(album("Tagged").look?.name ?? "-"), shows \(seen[2] ?? "-")")
        try redCover.write(to: added); l.scan(); await l.done()
        seen = await [shows("Aiff")]
        check(album("Aiff").look?.name == "Red" && seen[0] == "Red", "a first picture: \(album("Aiff").look?.name ?? "-"), shows \(seen[0] ?? "-")")
        try blueCover.write(to: added, options: .atomic); l.scan(); await l.done()
        check(album("Aiff").look?.name == "Blue", "another one in its place, without looking at every file: \(album("Aiff").look?.name ?? "-")")
        try FileManager.default.removeItem(at: added); l.scan(); await l.done()
        seen = await [shows("Aiff")]
        check(album("Aiff").look == nil && seen[0] == nil, "and none again")
        try over("Blue/cover.jpg", blueCover); try over("Red/cover.jpg", redCover); try over("Tagged/01.flac", kept)
        l.scan(everyFile: true); await l.done()
        check(album("Blue One").look?.name == "Blue" && album("Red").look?.name == "Red" && album("Tagged").look?.name == "Green", "and back")

        // The index of ETA Player 1.2.6, with an object for each song, and the new one next to it.
        struct Old: Codable { var folders: [String], songs: [String: LibrarySong], looks: [String: Look], dates: [String: Double]? }
        let full = LibrarySong(path: "/away/1.flac", changed: 1.5, title: "t", artist: "a", album: "b", albumArtist: "c", genre: "g", composer: "k", year: 1999, track: 3, seconds: 61.25, bpm: 120.5, heard: true), bare = LibrarySong(path: "/away/é/2.flac", changed: 2)
        let dir = index.appendingPathExtension("old"), before = dir.appending(path: "index.json"), after = dir.appending(path: "library.json")
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true); defer { try? FileManager.default.removeItem(at: dir) }
        let was = try JSONEncoder().encode(Old(folders: ["/away"], songs: [full.path: full, bare.path: bare], looks: [full.albumID: Look(hue: 0.5, light: 0.25, things: nil)], dates: ["/away": 5]))
        try was.write(to: before)
        let o = MusicLibrary(file: after, wait: .zero), had = Set(o.albums); await o.done()
        check(Set(had.flatMap(\.songs)) == [full, bare] && had.contains { $0.look?.hue == 0.5 }, "opens the index of ETA Player 1.2.6")
        check(had.allSatisfy { $0.look == nil || $0.look!.things == nil }, "whose covers nobody has named")
        check(try Data(contentsOf: before) == was, "and leaves it as it was, for that version")
        try Data().write(to: before)   // now only the new one has them
        let now = try JSONSerialization.jsonObject(with: Data(contentsOf: after)) as! [String: Any], reopened = MusicLibrary(file: after)
        check(now["dated"] as? [String] == ["/away"] && Set(reopened.albums) == had && reopened.folders == ["/away"], "saves it anew at the first look, with every field")

        let calm = MusicLibrary(file: index, wait: .seconds(1)); try await Task.sleep(for: .seconds(0.5))
        check(calm.albums.count == 6 && calm.doing == nil && calm.missing.isEmpty, "opens without looking at the folders")
        calm.scan(); let asked = Date(); await calm.done()
        check(-asked.timeIntervalSinceNow < 0.5, "looks at once when asked to")

        l.add([music.appending(path: "Red")]); await l.done()
        check(l.folders.count == 1 && l.albums.count == 6, "a folder inside a music folder is there already")
        let part = MusicLibrary(file: index.appendingPathExtension("part")); defer { try? FileManager.default.removeItem(at: index.appendingPathExtension("part")) }
        part.add([music.appending(path: "Red")]); await part.done(); part.add([music]); await part.done()
        check(part.folders == l.folders && part.albums.count == 6, "the folder around it takes its place")

        // What was found stays while a NAS is off, and goes when a file is deleted.
        let away = music.appendingPathExtension("off")
        try FileManager.default.moveItem(at: music, to: away)
        let again = MusicLibrary(file: index, wait: .zero); await again.done()
        check(again.albums.count == 6 && again.missing == l.folders, "keeps the albums of a folder that is away")
        again.scan(again: true); await again.done()
        check(again.albums.count == 6, "also when everything is read again")
        try FileManager.default.moveItem(at: away, to: music)
        try FileManager.default.removeItem(at: music.appending(path: "Drone"))
        again.scan(); await again.done()
        check(again.albums.count == 5 && again.missing.isEmpty, "forgets a deleted album")
        again.remove(l.folders[0]); await again.done()
        check(again.albums.isEmpty && again.folders.isEmpty, "a removed folder's albums are gone")
        let back = MusicLibrary(file: index, wait: .zero); await back.done()
        check(back.albums.isEmpty, "also when opened again")
        try FileManager.default.removeItem(at: music.appending(path: "Tagged")); try FileManager.default.moveItem(at: music, to: away)
        back.add([away]); await back.done(); back.remove(back.folders[0]); await back.done()   // another folder comes and goes meanwhile
        try FileManager.default.moveItem(at: away, to: music)
        back.look = { _, _ in Look(hue: 0.123, light: 0.5) }; back.hear = { _, _ in Heard(bpm: 199) }   // what is read anew would show
        back.add([music]); await back.done()
        check(back.albums.count == 4 && back.albums.allSatisfy { a in l.albums.contains { $0.id == a.id && $0.bpm == a.bpm && ($0.look == nil || $0.look == a.look) } }, "added again: only what had no cover is read again, and what was deleted meanwhile is gone")

        // What is heard goes into the file together, and closing the player saves the rest.
        do {
            let file = index.appendingPathExtension("closing"); defer { try? FileManager.default.removeItem(at: file) }
            let q = MusicLibrary(file: file), first = Claimed()
            q.look = { _, _ in Look(hue: 0, light: 0.5) }; q.hear = { _, _ in if first.take() { return Heard(bpm: 99, key: 3) }; try? await Task.sleep(for: .seconds(60)); return nil }
            q.add([music])
            let began = Date(); while !first.taken, -began.timeIntervalSinceNow < 20 { try await Task.sleep(for: .seconds(0.1)) }
            try await Task.sleep(for: .seconds(0.5))
            let heard = { MusicLibrary(file: file).albums.flatMap(\.songs).filter { $0.bpm == 99 && $0.key == 3 }.count }
            check(heard() == 0, "one tempo isn't worth writing the whole file")
            NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil)
            check(heard() == 1, "closing the player saves it")
        }

        // Covers and sounds that never answer, more of them than Swift has threads.
        let stuck = music.appendingPathExtension("stuck"); defer { try? FileManager.default.removeItem(at: stuck) }
        try? FileManager.default.removeItem(at: stuck)
        for i in 0..<20 { try FileManager.default.createDirectory(at: stuck.appending(path: "\(i)"), withIntermediateDirectories: true); try FileManager.default.copyItem(at: blue, to: stuck.appending(path: "\(i)/01.flac")) }
        let s = MusicLibrary(file: index.appendingPathExtension("stuck")); defer { try? FileManager.default.removeItem(at: index.appendingPathExtension("stuck")) }
        let look = s.look, hear = s.hear
        s.patience = 1
        s.look = { if $0.path.contains(".stuck/") { Thread.sleep(forTimeInterval: 60) }; return look($0, $1) }
        s.hear = { u, n in if u.path.contains(".stuck/") { await onThread { Thread.sleep(forTimeInterval: 60) } }; return await hear(u, n) }
        var began = Date(); s.add([stuck]); await s.done()
        check(s.parts.count == 20 && s.albums.count == 1 && s.doing == nil && -began.timeIntervalSinceNow < 15, "covers and sounds that hang cost no song, and it ends: \(-began.timeIntervalSinceNow) s")
        s.scan(); try await Task.sleep(for: .seconds(0.7)); began = Date(); s.add([music.appending(path: "Red"), music.appending(path: "Blue")])
        while !s.albums.contains(where: { $0.look?.name == "Blue" }), -began.timeIntervalSinceNow < 10 { try await Task.sleep(for: .seconds(0.1)) }
        check(-began.timeIntervalSinceNow < 5, "music added meanwhile shows after \(-began.timeIntervalSinceNow) s"); await s.done()
        s.look = { _, _ in Look(hue: 0, light: 0.5) }; s.hear = { _, _ in Heard(bpm: 99) }; s.scan(); await s.done()
        check(s.parts.filter { $0.look?.name == "Red" && $0.bpm == 99 }.count >= 20, "what hung is looked at and heard next time")
        let huge = CGContext(data: nil, width: 8000, height: 8000, bitsPerComponent: 8, bytesPerRow: 8000, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!.makeImage()!
        let at = stuck.appending(path: "0/cover.png"), png = CGImageDestinationCreateWithURL(at as CFURL, "public.png" as CFString, 1, nil)!
        CGImageDestinationAddImage(png, huge, nil); check(CGImageDestinationFinalize(png) && look(at.deletingLastPathComponent().appending(path: "01.flac"), nil) == nil, "a cover of 64 million pixels isn't opened")
        let shown = await Cover.of(at.deletingLastPathComponent().appending(path: "01.flac")); check(shown == nil, "nor to show it")
        began = Date(); let none: Void? = await within(0.3) { await onThread { Thread.sleep(forTimeInterval: 5) } }
        check(none == nil && -began.timeIntervalSinceNow < 2, "a job that hangs is left behind")

        // A file that never answers holds up nobody else; when nearly all do, the folder counts as away.
        let many = music.appendingPathExtension("many")
        try? FileManager.default.removeItem(at: many)
        try FileManager.default.createDirectory(at: many, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: many) }
        for i in 0..<200 { try Data().write(to: many.appending(path: "\(i).wav")) }
        func timed(_ hangs: @escaping @Sendable (Int) -> Bool) async -> (read: Int, found: Int?, seconds: Double, most: Int) {
            await Task.detached {
                nonisolated(unsafe) var now = 0, most = 0; let one = NSLock()   // how many are read at once
                let s = FolderScan(many.path, kinds: ["wav"], known: [:], patience: 0.5, workers: 8) { u, _ -> Int? in
                    let n = Int(u.deletingPathExtension().lastPathComponent)!
                    one.withLock { now += 1; most = max(most, now) }; defer { one.withLock { now -= 1 } }
                    Thread.sleep(forTimeInterval: hangs(n) ? 20 : 0.02); return n
                }
                var read = 0; let t = Date(), f = try? s.run { new, _, _ in read += new.count }
                return (read, f?.files.count, -t.timeIntervalSinceNow, one.withLock { most })
            }.value
        }
        let all = await timed { _ in false }, two = await timed { $0 == 3 || $0 == 7 }, half = await timed { $0 >= 100 }
        check(all.read == 200 && all.most >= 8 && all.seconds < 4, "reads side by side: \(all.most) at once, 4 s of waiting in \(all.seconds) s")   // one by one takes 4 s at least; a busy Mac took 2
        check(two.read == 198 && two.found == 200 && two.seconds < 4, "goes on without two files that hang")
        check(half.found == nil && half.seconds < 8, "gives up when nearly everything hangs")

        let flac = try Data(contentsOf: music.appending(path: "Blue/01.flac")), cut = many.appending(path: "cut.flac")
        for n in Array(0..<300) + [1000, 5000] { try flac.prefix(n).write(to: cut); _ = SongTags(cut, picture: true) }
        for i in 0..<400 { var d = flac.prefix(9000); d[4 + i] = 255; try d.write(to: cut); _ = SongTags(cut, picture: true) }
        check(true, "damaged FLAC files do no harm")

        do {
            // A cover that comes and goes while it is read, as when one is saved or a network drive drops out.
            let song = many.appending(path: "1.wav"), art = many.appending(path: "cover.png"), gone = many.appending(path: "away.png"), tags = SongTags(music.appending(path: "Blue/01.flac"))
            let paper = CGContext(data: nil, width: 60, height: 60, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
            let png = CGImageDestinationCreateWithURL(art as CFURL, "public.png" as CFString, 1, nil)!; CGImageDestinationAddImage(png, paper.makeImage()!, nil); check(CGImageDestinationFinalize(png), "a cover")
            let cover = MusicLibrary(file: many.appending(path: "l.json"), wait: .zero).look
            Things.only([]); defer { Things.only(nil) }   // no recognition: it is about the file
            let end = Date() + 1.5, moves = Task.detached { while Date() < end { rename(art.path, gone.path); usleep(50); rename(gone.path, art.path); usleep(50) } }
            let seen = await Task.detached { var n = (with: 0, none: 0); while Date() < end { if cover(song, tags) == nil { n.none += 1 } else { n.with += 1 }; _ = SongTags.chosen(song) }; return n }.value
            await moves.value
            check(seen.with > 0 && seen.none > 0, "a cover that comes and goes does no harm: \(seen)")
        }
        do {
            // What the library read for the colour is kept: the row shows it with the NAS gone.
            let nas = FileManager.default.temporaryDirectory.appending(path: "library-test-nas-\(getpid())"); defer { try? FileManager.default.removeItem(at: nas) }
            try FileManager.default.createDirectory(at: nas, withIntermediateDirectories: true); try FileManager.default.copyItem(at: music.appending(path: "Blue"), to: nas.appending(path: "Blue"))
            let q = MusicLibrary(file: nas.appendingPathExtension("json"), wait: .zero); defer { try? FileManager.default.removeItem(at: nas.appendingPathExtension("json")) }
            q.add([nas]); await q.done(); try FileManager.default.removeItem(at: nas)
            let a = q.albums[0], small = await Cover.of(a.cover), large = await Cover.large(a.cover)
            check(a.look != nil && max(small?.size.width ?? 0, small?.size.height ?? 0) > 0 && large == nil, "the small cover is kept as the library looks for its colour: \(small?.size ?? .zero)")
        }
        if failed { exit(1) }
    }
}

/// True for the first who asks.
final class Claimed: @unchecked Sendable {
    private let lock = NSLock(); private var gone = false
    var taken: Bool { lock.withLock { gone } }
    func take() -> Bool { lock.withLock { defer { gone = true }; return !gone } }
}
