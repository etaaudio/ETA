// SPDX-License-Identifier: MIT
// When an open album offers to scan its folder, and when no longer. Run by mac/App/build.mk (test-app), after OddNumbers.swift's first part.

@main struct OddNumbersTest {
    static func main() {
        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        let suite = "eta-odd-test", settings = UserDefaults(suiteName: suite)!
        settings.removePersistentDomain(forName: suite); defer { settings.removePersistentDomain(forName: suite) }
        func album(_ folder: String, _ tracks: [Int], title: String = "Song") -> Album {
            let s = tracks.enumerated().map { i, t in LibrarySong(path: "/m/\(folder)/\(i).mp3", changed: 0, title: "\(title) \(i)", artist: "A", album: "X", track: t) }
            return Album(id: s[0].albumID, songs: s, look: nil)
        }
        func odd(_ a: Album) -> OddNumbers? { OddNumbers(a, settings: settings) }
        let high = album("High", [1403, 1404]), ones = album("Ones", [1, 1, 1])
        check(odd(album("Fine", [1, 2, 3])) == nil, "nothing to say about 1, 2, 3")
        check(odd(high)?.text == "The track numbers look wrong: they go up to 1404." && odd(ones)?.text == "The track numbers look wrong: 3 songs have number 1.", "it says what looks wrong")
        check(odd(high)?.folder == "/m/High" && odd(album("Box/CD 1", [500, 501]))?.folder == "/m/Box", "its folder; of a disc, the album's")
        odd(high)?.close(settings)
        check(odd(high) == nil && odd(ones) != nil, "closed: not again for this album, but for others")
        check(odd(album("High", [1404, 1403].reversed())) == nil, "nor at the next start, with the same tags")
        check(odd(album("High", [1403, 1405])) != nil && odd(album("High", [1403, 1404], title: "Other")) != nil, "again once its tags have changed")
        let single = album("Unsorted/x", [1]), line = OddNumbers(singles: single, in: "/m", settings: settings)
        check(line?.folder == "/m", "Singles: the whole music folder"); line?.close(settings); check(OddNumbers(singles: single, in: "/m", settings: settings) == nil, "and it can be closed")
        odd(ones)?.close(settings); check(odd(high) == nil && odd(ones) == nil, "closing one keeps the others closed")
    }
}
