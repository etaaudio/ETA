// Tells the widget which songs come, and to look again when it shows something wrong. SPDX-License-Identifier: MIT
//
// macOS counts how often a widget looks again: some tens of times a day. So the widget knows the coming songs and
// runs by itself, and is told only of what it can't know: a pause, a jump, another album, a lost receiver.
import AppKit
import Combine
import WidgetKit

@MainActor final class WidgetFeed {
    static let shared = WidgetFeed()
    var p: Player? { didSet { if p !== oldValue { follow = p?.$status.receive(on: RunLoop.main).sink { [weak self] _ in MainActor.assumeIsolated { self?.look() } } } } }
    private var follow: AnyCancellable?, coming = Coming.read(), given: [Moment] = []
    private var urls: [URL] = [], art: Bool?, waiting = false, writing = false

    private var right: Bool {
        guard let p, let new = Moment.all(p.status, coming).first else { return true }
        return given.last { $0.date <= .now }.map(new.follows) ?? false
    }

    private func look() {
        guard let p, !p.status.isEmpty, !writing else { return }
        let songs = p.coming, on = UserDefaults.standard.object(forKey: "albumArt") as? Bool ?? true
        if !songs.isEmpty, songs.map(\.url) != urls || on != art { urls = songs.map(\.url); art = on; return write(songs) }
        guard !right, !waiting else { return }
        waiting = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { [self] in   // a start or a skip goes through several states
            waiting = false
            guard !right, let p = self.p else { return }
            given = Moment.all(p.status, coming)
            WidgetCenter.shared.reloadTimelines(ofKind: "player")
        }
    }

    private func write(_ songs: [Track]) {
        writing = true
        Task {
            var c = Coming(), known: [URL: Int?] = [:]
            for t in songs {
                let dir = t.url.deletingLastPathComponent()   // ponytail: one cover for each folder; songs with covers of their own in one folder share the first
                if art == true, known[dir] == nil {
                    known[dir] = .some(nil)
                    if let i = await Cover.large(t.url), let d = Self.jpeg(i) { known[dir] = c.covers.count; c.covers.append(.init(picture: d, hue: await Cover.hue(t.url))) }
                }
                c.songs.append(.init(file: t.url.lastPathComponent, title: t.title, artist: t.artist, album: t.album, seconds: t.seconds, cover: known[dir] ?? nil))
            }
            try? FileManager.default.createDirectory(at: Coming.file.deletingLastPathComponent(), withIntermediateDirectories: true)
            try? JSONEncoder().encode(c).write(to: Coming.file, options: .atomic)
            coming = c; writing = false
            look()
        }
    }

    /// 320 points of a picture: twice what the widget shows.
    private static func jpeg(_ i: NSImage) -> Data? {
        guard let r = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 320, pixelsHigh: 320, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0),
              let c = NSGraphicsContext(bitmapImageRep: r) else { return nil }
        NSGraphicsContext.saveGraphicsState(); defer { NSGraphicsContext.restoreGraphicsState() }
        NSGraphicsContext.current = c; c.imageInterpolation = .high
        let k = 320 / min(i.size.width, i.size.height), s = NSSize(width: i.size.width * k, height: i.size.height * k)   // filled, as in the window
        i.draw(in: NSRect(x: (320 - s.width) / 2, y: (320 - s.height) / 2, width: s.width, height: s.height))
        return r.representation(using: .jpeg, properties: [.compressionFactor: 0.8])
    }
}
