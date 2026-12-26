// mac/App/MediaKeys.swift: when macOS is told again what plays. make -C mac test-app
// SPDX-License-Identifier: MIT
import Foundation

@main struct Test {
    static func main() {
        var bad = 0
        func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
        let t0 = Date()
        func told(_ state: String, _ at: Double, after: Double, title: String = "One") -> Told {
            Told(["state": state, "position_s": at, "duration_s": 200.0, "track": "one.flac"], title: title, artist: nil, album: nil, cover: nil, now: t0 + after)!
        }
        let one = told("playing", 10, after: 0)
        ck("nothing loaded gives nothing", Told(nil, title: nil, artist: nil, album: nil, cover: nil) == nil)
        ck("without tags the file's name", Told(["track": "a.flac"], title: nil, artist: nil, album: nil, cover: nil)?.title == "a.flac")
        ck("playing on is no news", told("playing", 40.4, after: 30).follows(one))
        ck("a jump is", !told("playing", 90, after: 30).follows(one))
        ck("a pause is", !told("paused", 40, after: 30).follows(one))
        ck("staying paused isn't", told("paused", 40, after: 90).follows(told("paused", 40, after: 30)))
        ck("another song is", !told("playing", 40, after: 30, title: "Two").follows(one))
        print(bad == 0 ? "ok   what macOS is told" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
