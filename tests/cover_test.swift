// mac/App/Cover.swift: which colours a cover gives the window. make -C mac test-app
// SPDX-License-Identifier: MIT
import AppKit

@main struct Test {
    static func main() {
        var bad = 0
        func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
        func px(_ parts: (Int, [UInt8])...) -> [UInt8] { parts.flatMap { n, c in (0..<n).flatMap { _ in c + [255] } } }
        func near(_ a: Double, _ b: Double) -> Bool { let d = abs(a - b); return min(d, 1 - d) < 0.02 }
        let black: [UInt8] = [0, 0, 0], grey: [UInt8] = [128, 128, 128], red: [UInt8] = [220, 30, 30], blue: [UInt8] = [30, 60, 220], gold: [UInt8] = [230, 180, 30], yellow: [UInt8] = [230, 210, 30]

        ck("black and grey give none", Cover.vivid(px((300, black), (276, grey))).isEmpty)
        let seal = Cover.vivid(px((560, black), (16, gold)))
        ck("a small gold seal on black gives gold, and its neighbours", seal.count == 3 && near(seal[0], 0.125))
        let two = Cover.vivid(px((400, red), (176, blue)))
        ck("the bigger colour first", two.count == 2 && near(two[0], 0) && near(two[1], 0.64))
        ck("no two alike", Cover.vivid(px((300, gold), (200, yellow), (76, blue))).count == 2)
        ck("red on both sides of zero is one red", Cover.apart([0.98, 0.02, 0.5]) == [0.98, 0.5])
        print(bad == 0 ? "ok   a cover's colours" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
