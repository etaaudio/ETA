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
        print(bad == 0 ? "ok   a cover's colour" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
