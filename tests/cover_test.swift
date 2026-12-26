// mac/App/Cover.swift: which colour a cover gives the window. make -C mac test-app
// SPDX-License-Identifier: MIT
import AppKit

@main struct Test {
    static func main() {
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
        func dsf(_ frames: [UInt8]) -> DSDTags.Tags {
            let n = frames.count, size = [21, 14, 7, 0].map { UInt8(n >> $0 & 127) }
            let file = Array("DSD ".utf8) + [UInt8](repeating: 0, count: 16) + [28, 0, 0, 0, 0, 0, 0, 0] + Array("ID3".utf8) + [3, 0, 0] + size + frames
            let u = FileManager.default.temporaryDirectory.appendingPathComponent("eta-cover-test-\(getpid()).dsf")
            try! Data(file).write(to: u); defer { try? FileManager.default.removeItem(at: u) }
            return DSDTags.read(u)
        }
        let mime = Array("image/png".utf8) + [0]
        let back = frame("APIC", [0] + mime + [4] + Array("Back".utf8) + [0, 7, 7]), front = frame("APIC", [1] + mime + [3, 0xff, 0xfe, 65, 0, 0, 0, 9, 0, 9])
        let t = dsf(frame("TIT2", [0] + Array("Song".utf8)) + back + front)
        ck("the front cover, and the title beside it", t.picture == Data([9, 0, 9]) && t.title == "Song")
        ck("another picture where there is no front", dsf(back).picture == Data([7, 7]))
        ck("a broken picture gives none", dsf(frame("APIC", [1] + mime + [3, 65])).picture == nil && dsf(frame("APIC", [0, 65])).picture == nil)
        print(bad == 0 ? "ok   a cover's colour" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
