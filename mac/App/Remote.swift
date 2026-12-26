// The iPhone remote's side on the Mac: shows the code to scan, tells the phone what plays, and does what its buttons say.
// Off until it is switched on. SPDX-License-Identifier: MIT
import CoreImage.CIFilterBuiltins
import ImageIO
import Network
import SwiftUI

@MainActor final class Remote: ObservableObject {
    static let shared = Remote()
    /// Until the app is out, only a Mac where the remote was switched on or off before shows it. Or: defaults write com.etaaudio.player iphoneRemote -bool true
    static var used: Bool { UserDefaults.standard.object(forKey: "iphoneRemote") != nil }
    @Published private(set) var phones = 0
    @Published private(set) var trouble: String?
    @Published private(set) var key: Data
    @Published var on: Bool { didSet { UserDefaults.standard.set(on, forKey: "iphoneRemote"); on ? listen() : stop() } }

    var p: Player? { didSet { if p != nil, on, listener == nil { listen() } } }
    private var listener: NWListener?
    private var wires: [ObjectIdentifier: Wire<Press>] = [:]
    private var timer: Timer?, awake: NSObjectProtocol?
    private let bell = RemoteBell()
    let shelf = RemoteLibrary()
    private var sentAt = Date()
    private let music = MusicApp(), queue = DispatchQueue(label: "com.etaaudio.player.music")
    private var sent = Now(), songs: [Song] = [], pictures: [Source: News] = [:]
    private var musicNow = Playing(), asking = false
    private var was = (files: false, music: false), want: Want?
    private var left: (id: Track.ID, at: Double)?   // where a file stopped to let Music play

    private init() {
        let d = UserDefaults.standard
        // ponytail: in this user's own settings, not the keychain, which would ask again after every update of an app without Apple's signature.
        key = d.data(forKey: "iphoneRemoteKey").flatMap { $0.count == 32 ? $0 : nil } ?? Link.newKey()
        on = d.bool(forKey: "iphoneRemote")
        d.set(key, forKey: "iphoneRemoteKey")
    }

    /// A new key: phones that scanned the old code are out.
    func forgetPhones() {
        key = Link.newKey()
        UserDefaults.standard.set(key, forKey: "iphoneRemoteKey")
        if on { stop(); listen() }
    }

    private func listen() {
        guard listener == nil, p != nil else { return }
        trouble = nil
        guard let l = try? NWListener(using: Link.parameters(key)) else { trouble = "The remote couldn't start"; return }
        l.service = NWListener.Service(name: Link.name(key), type: Link.service)
        l.newConnectionHandler = { c in MainActor.assumeIsolated { self.take(c) } }
        l.stateUpdateHandler = { s in
            MainActor.assumeIsolated {
                guard l === self.listener else { return }
                switch s {
                case .failed(let e), .waiting(let e): self.trouble = "The remote can't use the network: \(e.localizedDescription)"
                case .ready: self.trouble = nil
                default: break
                }
            }
        }
        listener = l
        l.start(queue: .main)
        bell.changed = { [weak self] in MainActor.assumeIsolated { self?.count() } }
        bell.start(Link.service(key))
    }

    private func stop() {
        listener?.cancel(); listener = nil
        bell.stop()
        wires.values.forEach { $0.c.cancel() }; wires = [:]
        count()
    }

    private func take(_ c: NWConnection) {
        guard wires.count < 8 else { return c.cancel() }
        let w = Wire<Press>(c, most: 1 << 12), me = ObjectIdentifier(w)
        wires[me] = w
        w.state = { [weak self] s in
            MainActor.assumeIsolated {
                guard let self, self.wires[me] != nil else { return }
                switch s {
                case .ready:
                    w.send(News(now: self.sent, songs: self.songs))
                    self.pictures.values.forEach { w.send($0) }
                    self.count()
                case .failed, .cancelled: self.wires[me] = nil; self.shelf.gone(me); self.count()
                default: break
                }
            }
        }
        w.got = { [weak self, weak w] k in MainActor.assumeIsolated { if let w { self?.press(k, w) } } }
        w.start()
        DispatchQueue.main.asyncAfter(deadline: .now() + 10) { if c.state != .ready { c.cancel() } }   // a stranger without the key
    }

    private func count() {
        phones = wires.values.filter { $0.c.state == .ready }.count
        let busy = phones > 0 || !bell.listening.isEmpty
        p?.watched = busy   // status goes on while the window is hidden
        if busy, timer == nil {
            awake = ProcessInfo.processInfo.beginActivity(options: .userInitiatedAllowingIdleSystemSleep, reason: "iPhone remote")
            timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { _ in MainActor.assumeIsolated { self.tick() } }
            tick()
        } else if !busy, let t = timer {
            t.invalidate(); timer = nil
            awake.map(ProcessInfo.processInfo.endActivity); awake = nil
        }
    }

    // MARK: What plays

    private func tick() {
        guard let p else { return }
        if !asking {   // Music can be slow: one question at a time
            asking = true
            queue.async { [music] in
                let m = music.read() ?? Playing(title: "Music is closed", note: "Press play to open it")
                DispatchQueue.main.async { MainActor.assumeIsolated { self.asking = false; self.musicNow = m; self.tell() } }
            }
        }
        if var w = want {   // a play mode on its way, as EtaPanel does it
            let e = EtaPanel(p: p)
            if w.done(e.bufferUs, e.cycleUs, e.ahead) { want = nil } else {
                if let cmd = w.next(e.bufferUs, e.cycleUs, e.ahead) { p.run(cmd) }
                want = w
            }
        }
        tell()
        shelf.tell(wires.values.filter { $0.c.state == .ready })
    }

    private func tell() {
        guard let p else { return }
        let e = EtaPanel(p: p), pl = p.player
        let t = p.track
        var n = Now()
        n.music = musicNow
        if pl != nil {
            n.files = Playing(playing: !p.paused, title: t?.title ?? pl?["track"] as? String ?? "", artist: t?.artist ?? "", album: t?.album ?? "", note: p.quality ?? "",
                              at: pl?["position_s"] as? Double ?? 0, of: pl?["duration_s"] as? Double ?? 0, cover: t.map { "f\($0.id)" } ?? "", song: t?.id.uuidString)
        } else if let l = left, let t = p.tracks.first(where: { $0.id == l.id }) {
            n.files = Playing(title: t.title, artist: t.artist, album: t.album, note: t.format, at: l.at, of: t.seconds, cover: "f\(t.id)", song: t.id.uuidString)
        }
        // One plays at a time, also when it was started on the Mac: the one that began last.
        let new = (files: n.files.playing && !was.files, music: n.music.playing && !was.music)
        was = (n.files.playing, n.music.playing)
        if n.files.playing && n.music.playing { if new.files { pauseMusic() } else if new.music { leaveFiles() } }

        n.receiver = p.status["paired"] as? Bool == true ? p.status["receiver"] as? String ?? "" : ""
        n.receivers = e.receiverChoices.map { Receiver(id: $0.id, name: $0.name, on: $0.on) }
        n.mode = e.mode(want)?.name
        let tell = e.tell
        n.trouble = tell.kind == .bad ? "\(tell.title). \(tell.text)" : nil
        let list = p.tracks.map { Song(id: $0.id.uuidString, title: $0.title, artist: $0.artist, format: $0.format, seconds: $0.seconds, playable: $0.playable) }
        if n != sent || list != songs { broadcast(News(now: n, songs: list == songs ? nil : list)) }
        if n.files.cover != sent.files.cover { picture(.files, n.files.cover, t?.url ?? p.tracks.first { "f\($0.id)" == n.files.cover }?.url) }
        if n.music.cover != sent.music.cover { picture(.music, n.music.cover, nil) }
        if n.news(since: sent, after: Date.now.timeIntervalSince(sentAt)) { bell.ring() }
        (sent, songs, sentAt) = (n, list, .now)
    }

    private func broadcast(_ n: News) { wires.values.filter { $0.c.state == .ready }.forEach { $0.send(n) } }

    private func picture(_ s: Source, _ name: String, _ url: URL?) {
        let show = { (d: Data?) in
            guard name == (s == .files ? self.sent.files.cover : self.sent.music.cover) else { return }   // another song by now
            self.pictures[s] = News(cover: name, picture: d.flatMap(Self.jpeg))
            self.broadcast(self.pictures[s]!)
        }
        pictures[s] = nil
        if s == .music { musicCover(name, 0, show) }
        else if let url { Task { show(await Cover.large(url)?.tiffRepresentation) } }
    }

    /// A streamed song's cover can come a moment after the song.
    private func musicCover(_ name: String, _ tries: Int, _ show: @escaping @MainActor (Data?) -> Void) {
        queue.asyncAfter(deadline: .now() + [0.0, 1, 2, 4][tries]) { [music] in
            let d = music.cover()
            DispatchQueue.main.async { MainActor.assumeIsolated {
                if d == nil, tries < 3, name == self.sent.music.cover { self.musicCover(name, tries + 1, show) } else { show(d) }
            } }
        }
    }

    nonisolated static func jpeg(_ d: Data) -> Data? {
        guard let src = CGImageSourceCreateWithData(d as CFData, nil),
              let i = CGImageSourceCreateThumbnailAtIndex(src, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: 700] as CFDictionary) else { return nil }
        return NSBitmapImageRep(cgImage: i).representation(using: .jpeg, properties: [.compressionFactor: 0.8])
    }

    // MARK: Buttons

    private func pauseMusic() { queue.async { [music] in music.press(.pause, at: nil) } }

    /// A paused file keeps the Mac's own sound out of ETA (etad's source_override), so it stops, and its place is kept.
    private func leaveFiles() {
        guard let p, let pl = p.player else { return }
        if let t = p.track { left = (t.id, pl["position_s"] as? Double ?? 0) }
        p.run("play stop")
    }

    private func press(_ k: Press, _ w: Wire<Press>) {
        guard let p else { return }
        switch (k.key, k.source) {
        case (.receiver, _):
            if let c = EtaPanel(p: p).receiverChoices.first(where: { $0.id == k.id }) { p.run(c.command) }   // only one from the list
        case (.mode, _):
            guard let m = PlayMode.allCases.first(where: { $0.name == k.id }) else { return }
            let e = EtaPanel(p: p)
            if m == .ahead && (e.ahead == nil || e.aheadWhy != nil) { return }
            want = e.want(for: m)
            tick()
        case (.song, _):
            guard let r = p.tracks.firstIndex(where: { $0.id.uuidString == k.id }) else { return }
            pauseMusic(); left = nil
            p.play(row: r)
        case (.library, _), (.cover, _): shelf.asked(k, w)
        case (.album, _):
            guard let a = shelf.album(k.id) else { return }
            pauseMusic(); left = nil
            p.play(album: a.songs.map(\.url), from: k.at.flatMap { Int(exactly: $0) }.map { min(max($0, 0), a.songs.count - 1) } ?? 0)
        case (.add, _):
            guard let a = shelf.album(k.id) else { return }
            p.add(urls: (k.songs ?? Array(a.songs.indices)).filter(a.songs.indices.contains).map { a.songs[$0].url })
        case (.play, .files):
            pauseMusic()
            if p.player != nil { p.run("play resume") }
            else if let l = left, let r = p.tracks.firstIndex(where: { $0.id == l.id }) { p.play(row: r, at: l.at) }
            else { p.playPause(selected: nil) }
            left = nil
        case (_, .files) where p.player == nil: break   // nothing to steer
        case (.pause, .files): p.run("play pause")
        case (.next, .files): p.run("play next")
        case (.previous, .files): p.run("play prev")
        case (.seek, .files): if let at = k.at, at.isFinite, at >= 0 { p.run("play seek \(at)") }
        case (_, .music):
            if k.key == .play { leaveFiles() }
            queue.async { [music] in
                music.press(k.key, at: k.at)
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { MainActor.assumeIsolated { self.tick() } }
            }
        }
    }
}

/// The window under the ... menu.
struct RemoteView: View {
    @ObservedObject var r: Remote

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Toggle(isOn: $r.on) { Text("iPhone Remote").font(.headline) }.toggleStyle(.switch)
            if r.on {
                if let i = Self.code(Link.url(r.key)) {
                    Image(nsImage: i).interpolation(.none).resizable().frame(width: 200, height: 200).padding(12).background(.white, in: RoundedRectangle(cornerRadius: 12))
                        .frame(maxWidth: .infinity).accessibilityLabel("Code to scan with the iPhone")
                }
                Text("Scan this with your iPhone's camera, with the ETA Remote app installed. Both must be on the same network.").foregroundStyle(.secondary)
                if let t = r.trouble { Text(t).foregroundStyle(.orange) }
                HStack {
                    Text(r.phones == 0 ? "No phone connected" : "\(r.phones) phone\(r.phones == 1 ? "" : "s") connected").foregroundStyle(.secondary)
                    Spacer()
                    Button("Disconnect All") { r.forgetPhones() }.help("Phones must scan the new code")
                }
            } else {
                Text("Steer ETA Player and Apple Music from your iPhone. The music stays on your Mac.").foregroundStyle(.secondary)
            }
        }.fixedSize(horizontal: false, vertical: true).padding(18).frame(width: 300)
    }

    static func code(_ u: URL) -> NSImage? {
        let f = CIFilter.qrCodeGenerator()
        f.message = Data(u.absoluteString.utf8)
        return f.outputImage.flatMap { CIContext().createCGImage($0, from: $0.extent) }.map { NSImage(cgImage: $0, size: .zero) }
    }
}
