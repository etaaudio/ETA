// The library on its own, to try it without ETA Player. Plays through macOS, not bit-perfect. SPDX-License-Identifier: MIT
//   open "build/ETA Library.app"                                      your library
//   "build/ETA Library.app/Contents/MacOS/ETA Library" <folder>...    only these folders, nothing is kept
import AVFoundation
import SwiftUI

@main struct Demo: App {
    init() { UserDefaults.standard.register(defaults: ["NSTreatUnknownArgumentsAsOpen": "NO"]) }   // else a folder is a document, and no window opens
    @StateObject private var library: MusicLibrary = {
        let dirs = CommandLine.arguments.dropFirst().filter { !$0.hasPrefix("-") }.map { URL(fileURLWithPath: $0) }
        guard !dirs.isEmpty else { return MusicLibrary() }
        let l = MusicLibrary(file: .temporaryDirectory.appending(path: "eta-library-\(getpid()).json")); l.add(dirs); return l
    }()
    @State private var player = AVQueuePlayer()

    var body: some Scene {
        WindowGroup("ETA Library") {
            LibraryView(library: library) { urls, i in
                player.removeAllItems()
                for u in urls[i...] { player.insert(AVPlayerItem(url: u), after: nil) }
                player.play()
            }.frame(minWidth: 760, minHeight: 620)
        }.defaultSize(width: 1160, height: 780)
    }
}
