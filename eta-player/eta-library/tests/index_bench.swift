// How long the library's index takes to load and save. Reads your index, never writes to it. SPDX-License-Identifier: MIT
//   make index-bench                  the index of this Mac's library, and a made-up one of 50,000 songs
//   make index-bench INDEX=<file>     another index
import Foundation

/// The same as MusicLibrary's own, which is private.
private struct Kept: Codable, Equatable {
    var folders: [String] = [], songs: [String: LibrarySong] = [:], looks: [String: Look] = [:]
    var dates: [String: Double]?
}

@main struct IndexBench {
    @MainActor static func main() throws {
        let args = CommandLine.arguments.dropFirst()
        let index = args.first.map { URL(fileURLWithPath: $0) } ?? URL.applicationSupportDirectory.appending(path: "ETA Library/index.json")
        if FileManager.default.fileExists(atPath: index.path) {
            try measure("Your library", Data(contentsOf: index))
        } else { print("No index of your own was found. Give its place with INDEX=<file>.\n") }
        try measure("Made up", JSONEncoder().encode(madeUp(albums: 5_000)))
    }

    @MainActor static func measure(_ name: String, _ json: Data) throws {
        let copy = FileManager.default.temporaryDirectory.appending(path: "index-bench-\(getpid()).json")
        defer { try? FileManager.default.removeItem(at: copy) }
        try json.write(to: copy)
        let k = try JSONDecoder().decode(Kept.self, from: json)
        print("\(name): \(k.songs.count) songs, \(k.looks.count) covers, \(k.dates?.count ?? 0) folders, \(json.count / 1024) KB")
        print("                                  first   middle of 7 (ms)")

        time("Opening, all of it (blocks)") { MusicLibrary(file: copy, wait: .seconds(3600)) }   // an hour: it never looks at the folders
        time("  read the file") { try! Data(contentsOf: copy) }
        time("  decode JSON") { try! JSONDecoder().decode(Kept.self, from: json) }
        time("  make the albums") { Album.gather(k.songs.values, looks: k.looks) }
        time("Saving, all of it (background)") { try! JSONEncoder().encode(k).write(to: copy, options: .atomic) }
        time("  encode JSON") { try! JSONEncoder().encode(k) }

        let e = PropertyListEncoder(); e.outputFormat = .binary
        let list = try e.encode(k)
        time("Instead: decode a binary list") { try! PropertyListDecoder().decode(Kept.self, from: list) }
        time("Instead: encode a binary list") { try! e.encode(k) }
        print("  (\(list.count / 1024) KB, \(try PropertyListDecoder().decode(Kept.self, from: list) == k ? "the same" : "NOT THE SAME") when read again)\n")
    }

    @MainActor static func time<T>(_ what: String, _ job: () -> T) {
        let all = (0..<7).map { _ in
            let t = DispatchTime.now().uptimeNanoseconds
            withExtendedLifetime(job()) {}
            return Double(DispatchTime.now().uptimeNanoseconds - t) / 1e6
        }
        print(what.padding(toLength: 32, withPad: " ", startingAt: 0) + String(format: "%8.1f %8.1f", all[0], all.sorted().middle!))
    }

    /// Ten songs an album, with tags about as long as real ones.
    private static func madeUp(albums: Int) -> Kept {
        var k = Kept(folders: ["/Volumes/music"], dates: ["/Volumes/music": 1])
        for a in 0..<albums {
            let folder = "/Volumes/music/The Artist \(a / 4)/\(1960 + a % 60) - An Album of Blöma \(a)"
            k.dates![folder] = 780_000_000.123 + Double(a)
            for n in 1...10 {
                var s = LibrarySong(path: "\(folder)/\(n) - A Song With a Title \(a * n).flac", changed: 780_000_000.456 + Double(a))
                s.title = "A Song With a Title \(a * n)"; s.artist = "The Artist \(a / 4)"; s.album = "An Album of Blöma \(a)"; s.albumArtist = s.artist
                s.genre = "Electronic; Jazz"; s.composer = "A Composer"; s.year = 1960 + a % 60; s.track = n; s.seconds = 201.37 + Double(n); s.bpm = Double(80 + a % 90)
                k.songs[s.path] = s
                if n == 1 { k.looks[s.albumID] = Look(hue: Double(a % 360) / 360, light: 0.517) }
            }
        }
        return k
    }
}
