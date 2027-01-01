// SPDX-License-Identifier: MIT
import AppKit
// What Tidy Up Library tells the library, and Stop during an undo, with a script in ETA Meta's place. Run by mac/App/build.mk (test-app), after Tidy.swift's first part.

// Stand-ins for the two pages and the covers
@MainActor final class ArtPicker { var online = true, changed: ([String]) -> Void = { _ in }; init(_ exe: URL) {}; func start(_ folder: String) {}; func close() {} }
typealias ReleaseDates = ArtPicker
@MainActor enum Cover { static var forgotten = 0; static func forget() { forgotten += 1 }; nonisolated static let names = ["cover.jpg", "cover.png"]; nonisolated static func of(_ u: URL) async -> NSImage? { nil }; nonisolated static func small(_ s: CGImageSource?, _ most: Int) -> NSImage? { s.flatMap { CGImageSourceCreateImageAtIndex($0, 0, nil) }.map { NSImage(cgImage: $0, size: .zero) } } }

@main struct TidyTest {
    @MainActor static func main() async throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-tidy-\(getpid())"), exe = dir.appendingPathComponent("eta-meta")
        try FileManager.default.createDirectory(at: dir.appendingPathComponent("music"), withIntermediateDirectories: true)
        let suite = "eta-tidy-test", settings = UserDefaults(suiteName: suite)!
        settings.removePersistentDomain(forName: suite)
        defer { try? FileManager.default.removeItem(at: dir); settings.removePersistentDomain(forName: suite) }
        let root = realpath(dir.appendingPathComponent("music").path, nil).map { r in defer { free(r) }; return String(cString: r) } ?? ""
        try #"""
        #!/bin/sh
        printf 'eta-meta\t1\n'
        while IFS= read -r l; do
            case "$l" in
            open*) printf 'done\topen\n';;
            covers) printf 'album\t1\topen\t\tArtist\tOne\tROOT/One\nalbum\t2\topen\t\tArtist\tTwo\tROOT/Two\ndone\tcovers\n';;
            search*) printf 'found\t1\tx\t4\nabcd\nfound\t2\tx\t4\nabcd\ndone\tsearch\n';;
            save*1) printf 'saved\t1\tROOT/One\ndone\tsave\n';;
            save*2) printf 'saved\t2\tROOT/Two\ndone\tsave\n';;
            tags) printf 'fix\t1\t2\t9\t\tArtist\tOne\tROOT/One\nfix\t2\t1\t9\tlook\tArtist\tTwo\tROOT/Two\ndone\ttags\n';;
            renumber) if [ -e 'ROOT/../busy' ]; then printf 'failed\trenumber\tbusy\n'; continue; fi;;
            strays) if [ -e 'ROOT/../none' ]; then printf 'done\tstrays\n'; continue; fi;;
            esac
            case "$l" in
            renumber) printf 'fix\t1\t2\t2\trenumbered\tArtist\tOne\tROOT/One\nfix\t2\t1\t9\trenumbered look\tArtist\tTwo\tROOT/Two\nfix\t3\t1\t9\trenumbered names\tArtist\tThree\tROOT/Three\ntag\t2\tROOT/Two/a.flac\t\t\t\t3\t1999\t1405\ndone\trenumber\n';;
            strays) printf 'place\t0\tstray\t1\tROOT/F01/AB.mp3\tROOT/Ann/One/03 C.mp3\tjoins\tAnn\tOne\nplace\t1\tstray-mix\t1\tROOT/M/D.mp3\tROOT/Ann/Two/01 D.mp3\tnew\tAnn\tTwo\ndone\tstrays\n';;
            move*strays*0) printf 'moved\t1\ndone\tmove\n';;
            write*) printf 'wrote\t2\ndone\twrite\n';;
            undo*) if [ -e 'ROOT/../whole' ]; then printf 'undone\t5\ndone\tundo\n'; else printf 'at\tmoved\t1\t5\n'; fi;;
            stop) printf 'failed\tundo\tstopped\n';;
            key*) sleep 0.4; printf 'failed\tkey\tno-key\n';;
            try*right) printf 'done\ttry\n';;
            try*wrong) printf 'failed\ttry\tkey-refused\n';;
            try*) exit;;
            esac
        done
        """#.replacingOccurrences(of: "ROOT", with: root).write(to: exe, atomically: true, encoding: .utf8)
        chmod(exe.path, 0o755)

        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        func wait(_ what: String, _ done: () -> Bool) async throws {
            for _ in 0..<100 where !done() { try await Task.sleep(nanoseconds: 50_000_000) }
            check(done(), what)
        }
        var told: [[String]] = []
        func tidy(_ step: Tidy.Step?) -> Tidy {
            let t = Tidy(exe, settings: settings, dates: true, online: true)
            for s in Tidy.Step.allCases where t.on[s.rawValue] != (s == step) { t.flip(s) }
            t.folder = root; t.written = { told.append($0.sorted()) }
            return t
        }

        let c = tidy(.covers)
        c.start(); try await wait("two covers are found") { c.state == .review && c.items.count == 2 }
        c.tick(2); c.doIt(); try await wait("one is saved") { c.state == .idle }
        check(c.results[Tidy.Step.covers.rawValue] == "1 saved" && told == [[root + "/One"]] && Cover.forgotten == 1, "the library looks at that album again, and the player at its covers: \(told)")
        c.start(); try await wait("once more") { c.state == .review }
        c.stop(); check(c.head == "Stopped" && told.count == 1, "nothing was changed: nothing is told")

        // A cover that is only inside the songs: shown with the others, and saved beside them, but the library's covers stay as they are.
        func made(_ name: String, in at: String) throws -> CoverCopy {
            let d = URL(fileURLWithPath: at).appendingPathComponent(name), song = d.appendingPathComponent("1.dsf"); try FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
            let g = CGContext(data: nil, width: 64, height: 64, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!, png = NSMutableData()
            let w = CGImageDestinationCreateWithData(png, "public.png" as CFString, 1, nil)!; CGImageDestinationAddImage(w, g.makeImage()!, nil); CGImageDestinationFinalize(w)
            let art = Array("\0image/png\0\u{3}\0".utf8) + [UInt8](png as Data), n = art.count + 10
            var b = Array("DSD ".utf8) + [UInt8](repeating: 0, count: 16) + [80, 0, 0, 0, 0, 0, 0, 0] + Array("fmt ".utf8)
            b += [52, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 0, 0x11, 0x2b, 0, 1] + [UInt8](repeating: 0, count: 19)
            let tag: [UInt8] = [21, 14, 7, 0].map { UInt8(n >> $0 & 127) }, size: [UInt8] = [24, 16, 8, 0].map { UInt8(art.count >> $0 & 255) }
            b += Array("ID3".utf8) + [3, 0, 0] + tag
            b += Array("APIC".utf8) + size + [0, 0] + art
            try Data(b).write(to: song)
            return CoverCopy(folder: d.path, title: name, artist: "Artist", song: song, cover: song)
        }
        func there(_ c: CoverCopy) -> Bool { FileManager.default.fileExists(atPath: c.folder + "/cover.png") }
        let three = try made("Three", in: root), four = try made("Four", in: root), other = try made("Other", in: root + "-other"); defer { try? FileManager.default.removeItem(atPath: root + "-other") }
        let i = tidy(.covers); i.albums = { [three, four, other] }
        i.start(); try await wait("two more are inside songs, one is in another folder") { i.state == .review && i.items.count == 4 }
        check(!there(three) && !there(four), "nothing is written before a yes")
        for x in i.items where x.head != "Three" { i.tick(x.id) }
        i.doIt(); try await wait("one is saved beside its songs") { i.state == .idle }
        check(there(three) && !there(four) && !there(other) && i.results[Tidy.Step.covers.rawValue] == "1 saved" && told.count == 1 && Cover.forgotten == 1, "only the one with a tick, and no song is read again")
        chmod(four.folder, 0o555); i.start(); try await wait("the rest") { i.state == .review && i.items.count == 3 }
        for x in i.items where x.head != "Four" { i.tick(x.id) }
        i.doIt(); try await wait("a locked folder") { i.state == .idle }
        chmod(four.folder, 0o755); check(!there(four) && i.note.hasPrefix("1 cover couldn't be saved"), "says so: \(i.note)")

        let f = tidy(.fix)
        f.start(); try await wait("two albums lack tags") { f.state == .review && f.ticked.count == 1 }
        f.doIt(); try await wait("one is written") { f.state == .idle }
        check(told.last == [root + "/One"] && told.count == 2, "its songs are read again: a folder's date needn't change when a song is written to")

        check(!tidy(nil).steps.contains(.rest), "an older ETA Meta has no To Be Sorted")
        let script = try String(contentsOf: exe, encoding: .utf8)
        try (Data((script + "\nexit\n").utf8) + Data("\0strays\0renumber\0".utf8)).write(to: exe); chmod(exe.path, 0o755)
        let y = tidy(.rest)
        y.start(); try await wait("To Be Sorted begins with the track numbers") { y.state == .review && y.list == "renumber" && y.head == "To Be Sorted" }
        check(y.steps.last == .rest && y.ticked.map(\.id) == [1] && y.items[0].sub.hasPrefix("MusicBrainz has these songs"), "it is the last step, and only what is sure is ticked: \(y.items.map(\.sub))")
        check(y.items.contains { $0.sub == "number 3 instead of 1405, year 1999" } && y.items.contains { $0.sub.hasPrefix("Check this one: the file names") && !$0.on } && y.items.contains { $0.sub.hasPrefix("Check this one: not every") && !$0.on }, "old and new number, and why the others need a look")
        y.doIt(); try await wait("then the songs that lost their album") { y.state == .review && y.list == "strays" }
        check(y.results[Tidy.Step.rest.rawValue] == "2 put right", "the numbers are written")
        check(y.items.map(\.on) == [true, false] && y.items[0].head == "03 C, to One, Ann" && y.items[0].sub.hasPrefix("This album lacks it. ") && y.items[1].sub.hasPrefix("Check this one: it is part of a mix. A new album. "), "each says why, and a mix isn't ticked: \(y.items.map(\.sub))")
        y.doIt(); try await wait("only what is ticked moves") { y.state == .idle }
        check(y.results[Tidy.Step.rest.rawValue] == "3 put right" && told.last == [root + "/One"], "and the library looks again: \(told)")
        told.removeLast()
        y.start(); try await wait("again") { y.state == .review }
        y.skip(); try await wait("Skip goes on to the second list") { y.state == .review && y.list == "strays" }
        y.skip(); check(y.state == .idle && y.results[Tidy.Step.rest.rawValue] == "Skipped", "and nothing is written or moved")

        let busy = dir.appendingPathComponent("busy"), none = dir.appendingPathComponent("none")
        try Data().write(to: busy); try Data().write(to: none)
        y.start(); try await wait("MusicBrainz is busy, and no song lost its album") { y.state == .idle }
        check(y.results[Tidy.Step.rest.rawValue] == "Not everything was checked", "the second list doesn't hide that: \(y.results[Tidy.Step.rest.rawValue])")
        try FileManager.default.removeItem(at: none)
        y.start(); try await wait("busy again, but a song did") { y.state == .review && y.list == "strays" }
        y.doIt(); try await wait("it moves") { y.state == .idle }
        check(y.results[Tidy.Step.rest.rawValue] == "Not everything was checked", "nor does what was moved: \(y.results[Tidy.Step.rest.rawValue])")
        try FileManager.default.removeItem(at: busy)
        told.removeLast()

        let o = tidy(.covers)
        o.offer(rest: root + "/One")
        check(o.state == .idle && !o.runs && o.folder == root + "/One" && o.on == Tidy.Step.allCases.map { $0 == .rest }, "a suggestion chooses the folder and To Be Sorted, and starts nothing")
        check(tidy(.covers).on == Tidy.Step.allCases.map { $0 == .covers } && Tidy(exe, settings: settings, dates: true, online: true).on == Tidy.Step.allCases.map { $0 == .covers }, "the switches are kept as they were")
        o.start(); try await wait("only Start does") { o.state == .review && o.step == .rest }
        o.offer(rest: root); check(o.folder == root + "/One" && o.state == .review, "what runs isn't disturbed")
        o.stop()

        let u = tidy(nil)
        u.undo(); try await wait("files go back") { u.count == "1 of 5 files moved" }
        u.stop(); check(u.stopping, "Stop"); try await wait("the undo stops") { u.state == .idle }
        check(told.last == [root] && told.count == 3, "the library learns of the files that are back already")
        check(u.head == "Stopped" && u.count == "Some files may not be back yet. To go on, press Undo Last Move" && !u.stopping, "and so does the user: \(u.head), \(u.count)")
        u.undo(); try await wait("again") { u.count == "1 of 5 files moved" }
        u.close(); check(u.state == .idle && told.count == 4, "also when the window is closed meanwhile")
        FileManager.default.createFile(atPath: dir.appendingPathComponent("whole").path, contents: nil)
        u.undo(); try await wait("a whole undo") { u.state == .idle }
        check(u.head == "Undone" && u.count == "5 files moved back" && told.count == 5, "says so: \(u.head), \(u.count)")

        // The Discogs key stays in its field until ETA Meta has answered.
        let k = tidy(nil)
        func save(_ s: String) async throws { k.typed = s; k.saveKey(); try await wait("an answer") { k.key != .asking } }
        k.openKey(); k.typed = "right"; k.saveKey(); check(k.key == .asking && k.typed == "right", "Save while it still looks for the old key: the new one stays")
        try await wait("there was no old one") { k.key == .none }; check(k.typed == "right", "and is still there then")
        try await save("ends"); check(k.key == .failed && k.typed == "ends", "ETA Meta ended: Save can be pressed again")
        try await save("wrong"); check(k.key == .refused && k.typed.isEmpty, "refused: the field is free for another one")
        try await save(" right\n"); check(k.key == .good && k.typed.isEmpty, "saved: it leaves the field")
        k.typed = "right"; k.closeKey(); check(k.typed.isEmpty, "Back takes it out, too")
    }
}
