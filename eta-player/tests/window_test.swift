// SPDX-License-Identifier: MIT
// The window closed and opened again shows the same library, also while that one is still being filled. Run by mac/App/build.mk (test-app) with the whole app, in a home of its own.

@main struct WindowTest {
    @MainActor static func main() async throws {
        func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }
        _ = NSApplication.shared
        let home = URL.applicationSupportDirectory.path
        check(home.contains("/tmp") || home.contains("/T/"), "not this user's own library: \(home)")
        let dir = FileManager.default.temporaryDirectory.appending(path: "eta-window-\(getpid())")
        defer { try? FileManager.default.removeItem(at: dir) }
        func folder(_ n: String) throws -> URL {
            let u = dir.appending(path: n); try FileManager.default.createDirectory(at: u, withIntermediateDirectories: true)
            FileManager.default.createFile(atPath: u.appending(path: "Harbor.wav").path, contents: Data())
            return URL(fileURLWithPath: MusicLibrary.real(u))
        }
        func opened() async throws -> (NSWindow, MusicLibrary) {
            Remote.shared.shelf.library = nil
            let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1240, height: 760), styleMask: [.titled, .closable], backing: .buffered, defer: false)
            w.isReleasedWhenClosed = false; w.contentView = NSHostingView(rootView: ContentView(parts: SystemParts())); w.orderFront(nil)
            for _ in 0..<100 where Remote.shared.shelf.library == nil { try await Task.sleep(for: .milliseconds(100)) }
            guard let l = Remote.shared.shelf.library else { check(false, "the window opens"); exit(1) }
            return (w, l)
        }
        let a = try folder("Atlas"), b = try folder("Ultramarine")

        let (first, filling) = try await opened()
        filling.add([a])
        first.close(); first.contentView = nil
        let (second, library) = try await opened()
        library.add([b])
        check(library.folders == [a.path, b.path] && filling.folders == library.folders, "a folder added in the new window is one of the library still being filled: \(filling.folders)")
        library.remove(a.path)
        check(filling.folders == [b.path], "and one that is removed is gone there, too: \(filling.folders)")
        filling.scan()   // the old window's work ends, and is saved
        for _ in 0..<100 where filling.doing != nil { try await Task.sleep(for: .milliseconds(100)) }
        NotificationCenter.default.post(name: NSApplication.willTerminateNotification, object: nil)
        check(MusicLibrary().folders == [b.path], "the next start has the folders as they were left")
        second.close()
    }
}
