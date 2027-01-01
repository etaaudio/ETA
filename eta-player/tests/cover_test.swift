// mac/App/Cover.swift: which colour a cover gives the window, and which covers are too big. make -C mac test-app
// SPDX-License-Identifier: MIT
import AppKit

@main struct Test {
    static func main() async {
        var bad = 0
        func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
        func px(_ parts: (Int, [UInt8])...) -> [UInt8] { parts.flatMap { n, c in (0..<n).flatMap { _ in c + [255] } } }
        func near(_ a: Double, _ b: Double) -> Bool { let d = abs(a - b); return min(d, 1 - d) < 0.02 }
        let black: [UInt8] = [0, 0, 0], grey: [UInt8] = [128, 128, 128], red: [UInt8] = [220, 30, 30], blue: [UInt8] = [30, 60, 220], gold: [UInt8] = [230, 180, 30]

        func gives(_ px: [UInt8], _ want: Double) -> Bool { CoverHue.strongest(px).map { near($0, want) } ?? false }
        ck("black and grey give none", CoverHue.strongest(px((300, black), (276, grey))) == nil)
        ck("a small gold seal on black gives gold", gives(px((560, black), (16, gold)), 0.125))
        ck("the bigger colour wins", gives(px((400, red), (176, blue)), 0) && gives(px((176, red), (400, blue)), 0.64))
        ck("red on both sides of zero is one red", gives(px((200, [220, 30, 45]), (200, [220, 45, 30]), (300, blue)), 0))

        // The picture inside a DSF file: a back cover, then the front one, described in Latin-1 and in UTF-16.
        func be(_ n: Int) -> [UInt8] { (0..<4).map { UInt8(n >> (24 - 8 * $0) & 255) } }
        func frame(_ id: String, _ b: [UInt8]) -> [UInt8] { Array(id.utf8) + be(b.count) + [0, 0] + b }
        func dsf(_ frames: [UInt8]) -> SongTags { let u = FileManager.default.temporaryDirectory.appendingPathComponent("eta-cover-test-\(getpid()).dsf"); defer { try? FileManager.default.removeItem(at: u) }; write(frames, u); return SongTags(u, picture: true)! }
        func write(_ frames: [UInt8], _ u: URL) {
            let n = frames.count, size = [21, 14, 7, 0].map { UInt8(n >> $0 & 127) }
            let parts: [[UInt8]] = [Array("DSD ".utf8), [UInt8](repeating: 0, count: 16), [80, 0, 0, 0, 0, 0, 0, 0], Array("fmt ".utf8),   // as one sum, older Swift gave up type-checking it
                                    [52, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 0, 0x11, 0x2b, 0, 1], [UInt8](repeating: 0, count: 19), Array("ID3".utf8), [3, 0, 0], size, frames]
            let file = Array(parts.joined())
            try! Data(file).write(to: u)
        }
        let mime = Array("image/png".utf8) + [0]
        let back = frame("APIC", [0] + mime + [4] + Array("Back".utf8) + [0, 7, 7]), front = frame("APIC", [1] + mime + [3, 0xff, 0xfe, 65, 0, 0, 0, 9, 0, 9])
        let t = dsf(frame("TIT2", [0] + Array("Song".utf8)) + back + front)
        ck("the front cover, and the title beside it", t.picture == Data([9, 0, 9]) && t.title == "Song")
        ck("another picture where there is no front", dsf(back).picture == Data([7, 7]))
        ck("a broken picture gives none", dsf(frame("APIC", [1] + mime + [3, 65])).picture == nil && dsf(frame("APIC", [0, 65])).picture == nil)

        Cover.samples = FileManager.default.temporaryDirectory.appendingPathComponent("eta-samples-\(getpid())"); let nas = Cover.samples.appendingPathExtension("nas")
        defer { for d in [Cover.samples, nas] { try? FileManager.default.removeItem(at: d) } }
        // A cover in the album's folder: shown, unless opening it would need too much memory.
        func cover(_ side: Int) async -> NSImage? {
            let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-cover-test-\(getpid())-\(side)")
            try! FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true); defer { try? FileManager.default.removeItem(at: dir) }
            let c = CGContext(data: nil, width: side, height: side, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
            let d = CGImageDestinationCreateWithURL(dir.appendingPathComponent("cover.png") as CFURL, "public.png" as CFString, 1, nil)!
            CGImageDestinationAddImage(d, c.makeImage()!, nil)
            precondition(CGImageDestinationFinalize(d))
            return await Cover.of(dir.appendingPathComponent("song.wav"))
        }
        let normal = await cover(600), huge = await cover(8000)
        ck("a normal cover is shown, small", normal?.size == NSSize(width: 160, height: 160))
        ck("one of 64 million pixels counts as none", huge == nil)
        // The library's covers are kept on this Mac: shown while the NAS is off, and anew when the cover is another.
        try? FileManager.default.removeItem(at: Cover.samples)
        try! FileManager.default.createDirectory(at: nas, withIntermediateDirectories: true)
        let c = CGContext(data: nil, width: 600, height: 600, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!, file = nas.appendingPathComponent("cover.png")
        let d = CGImageDestinationCreateWithURL(file as CFURL, "public.png" as CFString, 1, nil)!; CGImageDestinationAddImage(d, c.makeImage()!, nil); precondition(CGImageDestinationFinalize(d))
        let song = nas.appendingPathComponent("song.wav"), old = URL(string: "#0.1,0.5", relativeTo: song)!.absoluteURL, new = URL(string: "#0.7,0.5", relativeTo: song)!.absoluteURL
        func files() -> Int { (try? FileManager.default.contentsOfDirectory(atPath: Cover.samples.path).count) ?? 0 }
        let first = await Cover.of(old), plain = await Cover.of(song); ck("a library's cover is kept, one of a song that isn't there isn't", first != nil && plain != nil && files() == 1)
        // The song that played last, with its disk away: it keeps its cover, small and large. Another song doesn't get it.
        do {
            let far = nas.appendingPathExtension("far"), played = far.appendingPathComponent("song.wav"), other = far.appendingPathComponent("other.wav"); defer { try? FileManager.default.removeItem(at: far) }
            try! FileManager.default.createDirectory(at: far, withIntermediateDirectories: true); try! FileManager.default.copyItem(at: file, to: far.appendingPathComponent("cover.png")); try! Data().write(to: played)
            await Cover.keep(played); try! FileManager.default.removeItem(at: far); Cover.kept.removeAllObjects()
            await Cover.keep(played)   // after a restart
            let small = await Cover.of(played), large = await Cover.large(played), none = await Cover.of(other)
            ck("the last song keeps its cover while its disk is away", small?.size.width == 160 && (large?.size.width ?? 0) >= 600 && none == nil)
            await Cover.keep(nil); let gone = await Cover.of(played); ck("only the last one does", gone == nil)
            for f in (try? FileManager.default.contentsOfDirectory(at: Cover.samples, includingPropertiesForKeys: nil)) ?? [] { try? FileManager.default.removeItem(at: f) }
            Cover.kept.removeAllObjects(); _ = await Cover.of(old)
        }
        try! FileManager.default.removeItem(at: file); Cover.kept.removeAllObjects()
        let off = await Cover.of(old), other = await Cover.of(new); ck("it shows without the NAS, and only for the cover it was", off?.size == NSSize(width: 160, height: 160) && other == nil && files() == 1)
        func picture(_ side: Int, _ type: String) -> Data {
            let c = CGContext(data: nil, width: side, height: side, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!, o = NSMutableData()
            let d = CGImageDestinationCreateWithData(o, type as CFString, 1, nil)!; CGImageDestinationAddImage(d, c.makeImage()!, nil); precondition(CGImageDestinationFinalize(d)); return o as Data
        }
        // Its drive is away at first, then back; one that has none isn't looked for again.
        let far = nas.appendingPathExtension("far"), there = far.appendingPathComponent("song.wav"), before = await Cover.of(there); try! FileManager.default.createDirectory(at: far, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: far) }
        try! picture(90, "public.png").write(to: far.appendingPathComponent("cover.png")); let after = await Cover.of(there); ck("no cover isn't final while the drive is away", before == nil && after?.size.width == 90)
        let bare = nas.appendingPathComponent("bare.wav"), nothing = await Cover.of(bare); try! picture(90, "public.png").write(to: file); let still = await Cover.of(bare); ck("but it is, where there is none", nothing == nil && still == nil); try! FileManager.default.removeItem(at: file)
        // One read keeps both, and with an album's address they show without the NAS.
        func once() async {
            let dir = nas.appendingPathComponent("Once"), cover = dir.appendingPathComponent("cover.png"), a = URL(string: "1.wav#0.4,0.5", relativeTo: dir.appendingPathComponent("x"))!.absoluteURL
            try! FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true); try? FileManager.default.removeItem(at: Cover.samples); Cover.kept.removeAllObjects()
            write([1], dir.appendingPathComponent("1.wav")); try! picture(900, "public.png").write(to: cover)
            let q = CoverQueue(); await MainActor.run { q.near = [a] }
            let small = await Cover.of(a, turn: q); try! FileManager.default.removeItem(at: dir); Cover.kept.removeAllObjects()
            let again = await Cover.of(a), large = await Cover.large(a), other = await Cover.large(URL(string: "#0.5,0.5", relativeTo: a)!.absoluteURL)
            ck("the middle one's read keeps the small and the large one: \(small?.size.width ?? 0) \(again?.size.width ?? 0) \(large?.size.width ?? 0) \(other == nil)", small?.size.width == 160 && again?.size.width == 160 && large?.size.width == 700 && other == nil)
        }
        await once()
        // Another cover is saved, and undone. The list reads each before the library has seen it, so still under the address of the one before.
        func save(_ side: Int) { try! picture(side, "public.png").write(to: file) }
        try? FileManager.default.removeItem(at: Cover.samples)
        save(100); let a = URL(string: "#0.2,0.5", relativeTo: song)!.absoluteURL, b = URL(string: "#0.3,0.5", relativeTo: song)!.absoluteURL
        func wide(_ u: URL) async -> CGFloat? { Cover.kept.removeAllObjects(); return await Cover.of(u)?.size.width }
        let one = await wide(a); save(50); Cover.forget(a); let two = (await wide(a), await wide(b)); save(100); Cover.forget(b); let three = (await wide(b), await wide(a)); save(50); Cover.forget(a); let four = (await wide(a), await wide(b))
        ck("a cover saved, undone and saved again: \(one ?? 0) \(two) \(three) \(four)", one == 100 && two == (50, 50) && three == (100, 100) && four == (50, 50))
        ck("no wrong one is kept for the next start", files() == 0)
        let next = URL(string: "other.wav#0.2,0.5", relativeTo: song)!.absoluteURL; _ = await Cover.of(next); ck("other albums keep theirs", files() == 1)
        Cover.forget(); _ = await Cover.of(next); ck("after an undo of anything, none is kept", files() == 0)

        // Large ones are kept, too, and never shown once the cover is another, whoever changed it and however.
        func large() async {
            let dir = nas.appendingPathComponent("Large"), cover = dir.appendingPathComponent("cover.png"), song = dir.appendingPathComponent("1.dsf"), next = dir.appendingPathComponent("2.dsf")
            try! FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true); try? FileManager.default.removeItem(at: Cover.samples)
            func inside(_ side: Int, _ u: URL) { write(frame("APIC", [0] + mime + [3, 0] + [UInt8](picture(side, "public.png"))), u) }
            func wide(_ u: URL, _ most: Int = 700) async -> CGFloat { await Cover.large(u, most)?.size.width ?? 0 }
            inside(900, song); inside(900, next)
            let one = (await wide(song), await wide(next), await wide(song, 320))
            ck("a large cover is kept, one file for two songs: \(one), \(files())", one == (700, 700, 320) && files() == 3)
            // What is shown now comes from the Mac: another picture under the sample's name is shown.
            for f in try! FileManager.default.contentsOfDirectory(at: Cover.samples, includingPropertiesForKeys: nil) { try! picture(33, "public.jpeg").write(to: f) }
            let kept = await wide(song); ck("and isn't read again", kept == 33)
            inside(500, song); let new = (await wide(song), await wide(next)); ck("another cover in the song: \(new)", new == (500, 33))
            write([], song); try! picture(400, "public.png").write(to: cover); let beside = await wide(song)
            try! picture(300, "public.png").write(to: cover); let over = await wide(song)   // the same file, so its folder has the date it had
            ck("another cover beside it: \(beside) \(over)", beside == 400 && over == 300)
            Cover.forget(); let forgot = await wide(song); ck("forgotten, it is read again", forgot == 300)
            try! FileManager.default.removeItem(at: dir); let away = await wide(song); ck("none while the drive is away", away == 0)
        }

        // Whose turn it is to be read.
        @MainActor func turns() async {
            let q = CoverQueue(), u = (0..<6).map { URL(string: "file:///\($0)")! }; var got: [Int] = [], left: [Int] = [], ids: [Int] = []
            func ask(_ i: Int) -> Task<Void, Never> { Task { if let id = await q.wait(u[i]) { got.append(i); ids.append(id) } else { left.append(i) } } }
            func soon(_ s: Double = 0.05) async { try? await Task.sleep(for: .seconds(s)) }
            q.near = [u[3], u[2], u[4], u[1], u[5]]
            let all = (0..<6).map(ask); await soon(0.03); let rushing = got; await soon(0.4)
            ck("none while the row rushes by, then two, the middle first: \(got)", rushing == [] && got == [3, 2])
            all[4].cancel(); await soon(); q.done(ids[0]); q.done(ids[0]); await soon()
            ck("one that left the row isn't read, and one more is: \(got) \(left)", got == [3, 2, 1] && left == [4])
            let twice = ask(1); q.done(ids[1]); await soon(); q.done(ids[3]); await soon()
            ck("the same one isn't read twice at once: \(got)", got == [3, 2, 1, 5, 0])
            q.done(ids[2]); await soon(); ck("but afterwards", got == [3, 2, 1, 5, 0, 1]); _ = twice
        }

        // Tidy Up's Covers: the picture inside the songs goes beside them as it is, and nothing that is there changes.
        func copies() {
            let png = picture(900, "public.png"), jpeg = picture(80, "public.jpeg"), top = nas.appendingPathComponent("Albums")
            func album(_ name: String, _ art: Data, _ there: [String] = []) -> CoverCopy {
                let d = top.appendingPathComponent(name), song = d.appendingPathComponent("1.dsf"); try! FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
                write(frame("APIC", [0] + mime + [3, 0] + [UInt8](art)), song); for n in there { try! Data("mine".utf8).write(to: d.appendingPathComponent(n)) }
                return CoverCopy(folder: d.path, title: name, artist: "", song: song, cover: song)
            }
            func list(_ c: CoverCopy) -> [String] { try! FileManager.default.contentsOfDirectory(atPath: c.folder).sorted() }
            func found(_ all: [CoverCopy]) -> [String] { CoverCopy.lacking(all).map(\.title) }
            let a = album("A", png), b = album("B", jpeg), text = album("Text", Data("no picture".utf8)), shared = album("Shared", png)
            var plain = album("Plain", png); plain.cover = nil
            let have = ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg", "Cover.JPG", "Folder.jpg"].enumerated().map { album("Has \($0)", png, [$1]) }
            let away = CoverCopy(folder: top.path + "/Away", title: "Away", artist: "", song: top.appendingPathComponent("Away/1.dsf"), cover: a.song)
            ck("only albums of their own with a cover, and none beside it", found([a, b, shared, shared, plain, away] + have) == ["A", "B"])

            // The library reads such a folder's list once more, no song, and then never again.
            struct None {}
            func old() { for d in [top.path, a.folder, b.folder] { var t = [timeval(tv_sec: time(nil) - 99, tv_usec: 0), timeval(tv_sec: time(nil) - 99, tv_usec: 0)]; utimes(d, &t) } }
            func scan(_ known: [String: Double], _ dates: [String: Double]) -> (listed: Set<String>, read: [String: Double], dates: [String: Double]) {
                let s = FolderScan<(String, Double)>(top.path, kinds: ["dsf"], known: known, dates: dates) { ($0.path, $1) }; var read: [String: Double] = [:]
                let f = try! s.run { n, _, _ in for (p, c) in n { read[p] = c } }; return (f.listed, read, f.dates)
            }
            for c in [a, b] { try! FileManager.default.setAttributes([.modificationDate: Date() - 300], ofItemAtPath: c.song.path) }
            for d in try! FileManager.default.subpathsOfDirectory(atPath: top.path) + [""] { var t = [timeval(tv_sec: time(nil) - 200, tv_usec: 0), timeval(tv_sec: time(nil) - 200, tv_usec: 0)]; utimes(top.path + "/" + d, &t) }
            let before = scan([:], [:])
            ck("saved", a.save() && b.save()); old()
            ck("the very bytes: \(list(a)) \(list(b))", (try? Data(contentsOf: URL(fileURLWithPath: a.folder + "/cover.png"))) == png && (try? Data(contentsOf: URL(fileURLWithPath: b.folder + "/cover.jpg"))) == jpeg && list(a) == ["1.dsf", "cover.png"] && list(b) == ["1.dsf", "cover.jpg"])
            let after = scan(before.read, before.dates), later = scan(before.read, after.dates)
            ck("no scan without end: \(after.listed.count) \(after.read.count) \(later.listed.count)", after.listed.isSuperset(of: [a.folder, b.folder]) && after.listed.count <= 3 && after.read.isEmpty && later.listed.isEmpty)

            ck("not twice, and it isn't offered again", !a.save() && found([a, b]).isEmpty)
            for c in have { let l = list(c); ck("\(l[1]) stays", !c.save() && list(c) == l && (try? Data(contentsOf: URL(fileURLWithPath: c.folder + "/" + l.first { $0 != "1.dsf" }!))) == Data("mine".utf8)) }
            ck("what is no picture isn't saved", !text.save() && list(text) == ["1.dsf"])
            chmod(shared.folder, 0o555); ck("nor into a locked folder", !shared.save() && list(shared) == ["1.dsf"]); chmod(shared.folder, 0o755)
            ck("nor into one that is away", !away.save() && !FileManager.default.fileExists(atPath: away.folder))
            // A link to nowhere has the name, though nothing can be read there: it isn't followed
            let link = album("Link", png); symlink(top.path + "/elsewhere.png", link.folder + "/cover.png")
            ck("nor through a link", !link.save() && !FileManager.default.fileExists(atPath: top.path + "/elsewhere.png"))
        }

        // cover.jpg goes before the picture in a song. Where several albums share the folder, only one chosen in Album Art does.
        let mark = Data("ETA chosen cover".utf8), jpeg = picture(80, "public.jpeg"), png = picture(80, "public.png"), at = png.startIndex + 33
        var text = Data([0, 0, 0, 24]) + Data("tEXtComment\0".utf8) + mark
        let bit = { (x: UInt32, _: Int) -> UInt32 in x & 1 == 1 ? x >> 1 ^ 0xEDB8_8320 : x >> 1 }
        let crc = ~text.dropFirst(4).reduce(~UInt32(0)) { (c: UInt32, b: UInt8) -> UInt32 in (0..<8).reduce(c ^ UInt32(b), bit) }
        text += Data([24, 16, 8, 0].map { UInt8(crc >> $0 & 255) })
        let dsd = nas.appendingPathComponent("song.dsf"); write(frame("APIC", [0] + mime + [3, 0] + [UInt8](picture(40, "public.png"))), dsd)   // 40 wide in the song, 80 beside it
        var jpegChosen = Data(jpeg.prefix(2)); jpegChosen += Data([0xFF, 0xFE, 0, 18]); jpegChosen += mark; jpegChosen += jpeg.dropFirst(2)
        var pngChosen = Data(png[..<at]); pngChosen += text; pngChosen += png[at...]
        try? FileManager.default.removeItem(at: file)
        for (name, usual, chosen) in [("cover.jpg", jpeg, jpegChosen), ("cover.png", png, pngChosen)] {
            let f = nas.appendingPathComponent(name); defer { try? FileManager.default.removeItem(at: f) }
            for (shared, data, side) in [(false, usual, 80), (false, chosen, 80), (false, Data(chosen.prefix(20)), 40), (true, usual, 40), (true, chosen, 80)] {
                SongTags.shared = shared ? [nas.path] : []; try! data.write(to: f); let i = await Cover.large(dsd); ck("\(name), \(data.count) bytes, \(shared): \(i?.size.width ?? 0), not \(side) wide", i?.size.width == CGFloat(side))
            }
            SongTags.shared = []
        }
        await large(); await turns(); copies()
        print(bad == 0 ? "ok   a cover's colour" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
