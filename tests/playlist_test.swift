// The saved playlist shows as it is read, and a change made meanwhile loses nothing. Run by mac/App/build.mk (test-app), after ETAPlayer.swift's model.

func release(_ s: String) { let fd = open(s, O_RDWR | O_NONBLOCK); usleep(700_000); close(fd) }

@main struct PlaylistTest {
    @MainActor static func main() async throws {
        _ = NSApplication.shared
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-playlist-\(getpid())")
        try FileManager.default.createDirectory(at: dir.appendingPathComponent("@eaDir"), withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: dir); UserDefaults.standard.removeObject(forKey: "playlist") }
        func file(_ name: String) -> String { let p = dir.appendingPathComponent(name).path; FileManager.default.createFile(atPath: p, contents: Data()); return p }
        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        func wait(_ what: String, _ done: () -> Bool) async throws {
            for _ in 0..<100 where !done() { try await Task.sleep(nanoseconds: 100_000_000) }
            check(done(), what)
        }

        let a = file("a.wav"), junk = file("@eaDir/a.wav"), c = file("c.wav"), more = file("more.wav")
        let slow = (0..<3).map { dir.appendingPathComponent("slow\($0).wav").path }   // pipes: reading one waits, as on a slow NAS, until it is opened here
        for s in slow { mkfifo(s, 0o600) }

        UserDefaults.standard.set([a, junk, slow[0], slow[1], slow[2], c], forKey: "playlist")
        let p = Player()
        await Task.detached { release(slow[0]) }.value
        try await wait("songs show while others are still read") { !p.tracks.isEmpty && p.loading > 0 }
        check(p.tracks.first?.url.path == a, "the first song is first")
        p.add(urls: [URL(fileURLWithPath: more)])
        try await wait("a song can be added meanwhile") { p.tracks.contains { $0.url.path == more } }
        let kept = Set(UserDefaults.standard.stringArray(forKey: "playlist") ?? [])
        check(kept.isSuperset(of: [a, more, slow[1], slow[2], c]), "what is not read yet stays saved")
        await Task.detached { release(slow[1]); release(slow[2]) }.value
        try await wait("everything is read") { p.loading == 0 }
        check(p.tracks.count == 6 && !p.tracks.contains { $0.url.path == junk }, "all songs, without a Synology's own copies")
        p.save()
        check(UserDefaults.standard.stringArray(forKey: "playlist") == p.tracks.map(\.url.path), "saved as it shows")

        // A folder removed from the library, while one of its songs hangs.
        let nas = dir.appendingPathComponent("nas").path, near = file("nas.wav")
        try FileManager.default.createDirectory(atPath: nas, withIntermediateDirectories: true)
        let n1 = file("nas/1.wav"), n2 = file("nas/2.wav"), hung = nas + "/hung.wav", slow3 = dir.appendingPathComponent("slow3.wav").path
        for s in [hung, slow3] { mkfifo(s, 0o600) }
        UserDefaults.standard.set([a, n1, slow3, hung, n2, near, c], forKey: "playlist")
        let q = Player()
        await Task.detached { release(slow3) }.value
        try await wait("reads up to the song that hangs") { q.tracks.count == 3 && q.loading == 1 }
        q.remove(folder: nas)
        check(!q.tracks.contains { $0.url.path == n1 }, "its songs leave the playlist at once")
        try await wait("and the others are read, without waiting for it") { q.loading == 0 }
        check(q.tracks.map(\.url.path) == [a, slow3, near, c] && UserDefaults.standard.stringArray(forKey: "playlist") == [a, slow3, near, c], "only its songs are gone, for good")
        await Task.detached { release(hung) }.value; try await Task.sleep(nanoseconds: 300_000_000)
        check(q.tracks.count == 4 && q.loading == 0, "also when it answers after all")
    }
}
