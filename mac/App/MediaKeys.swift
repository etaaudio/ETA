// Apple's own media controls for ETA Player: Now Playing in Control Center, the media keys, headphone buttons. SPDX-License-Identifier: MIT
//
// etad makes the sound, not this app, so macOS can't see it: the app says itself what plays, and whether it does.
import AppKit
import Combine
import MediaPlayer

/// What macOS is told. It runs the clock itself, so a new message is needed only for a change or a jump.
struct Told: Equatable {
    var title = "", artist = "", album = "", of = 0.0, at = 0.0, playing = false, cover: URL?
    var time = Date()

    init?(_ player: [String: Any]?, title: String?, artist: String?, album: String?, cover: URL?, now: Date = .now) {
        guard let player else { return nil }   // nothing loaded: the keys belong to other players
        self.title = title ?? player["track"] as? String ?? ""
        self.artist = artist ?? ""; self.album = album ?? ""; self.cover = cover
        of = player["duration_s"] as? Double ?? 0; at = player["position_s"] as? Double ?? 0
        playing = player["state"] as? String == "playing"
        time = now
    }
    func follows(_ o: Told) -> Bool {
        var o = o
        guard abs(at - (o.at + (o.playing ? time.timeIntervalSince(o.time) : 0))) < 2 else { return false }
        (o.at, o.time) = (at, time)
        return o == self
    }
}

extension Player {
    /// The song that plays. After a restart of ETA Player its queue is unknown here: then by the file's name.
    var track: Track? {
        guard let pl = player else { return nil }
        if let r = currentRow { return tracks.indices.contains(r) ? tracks[r] : nil }
        return tracks.first { $0.url.lastPathComponent == pl["track"] as? String }
    }
}

@MainActor final class MediaKeys {
    static let shared = MediaKeys()
    var p: Player? { didSet { if p !== oldValue { start() } } }
    private var follow: AnyCancellable?, told: Told?, art: (url: URL, picture: MPMediaItemArtwork)?
    private var keys: [MPRemoteCommand] = []

    private func start() {
        follow = p?.$status.receive(on: RunLoop.main).sink { [weak self] _ in MainActor.assumeIsolated { self?.tell() } }
        guard keys.isEmpty else { return }
        let c = MPRemoteCommandCenter.shared()
        on(c.playCommand) { p, _ in p.run("play resume") }
        on(c.pauseCommand) { p, _ in p.run("play pause") }
        on(c.togglePlayPauseCommand) { p, _ in p.run("play toggle") }
        on(c.nextTrackCommand) { p, _ in p.run("play next") }
        on(c.previousTrackCommand) { p, _ in p.run("play prev") }
        on(c.changePlaybackPositionCommand) { p, at in if let at, at.isFinite, at >= 0 { p.run("play seek \(at)") } }
        keys.forEach { $0.isEnabled = false }
    }

    private func on(_ c: MPRemoteCommand, _ f: @escaping @MainActor (Player, Double?) -> Void) {
        keys.append(c)
        Self.listen(c) { [weak self] at in if let p = self?.p, p.player != nil { f(p, at) } }
    }
    // Outside the main actor: MediaPlayer calls both of these on queues of its own.
    private nonisolated static func listen(_ c: MPRemoteCommand, _ f: @escaping @MainActor (Double?) -> Void) {
        c.addTarget { e in
            let at = (e as? MPChangePlaybackPositionCommandEvent)?.positionTime
            DispatchQueue.main.async { f(at) }
            return .success
        }
    }
    private nonisolated static func artwork(_ i: NSImage) -> MPMediaItemArtwork { MPMediaItemArtwork(boundsSize: i.size) { _ in i } }

    private func tell() {
        let t = p?.track
        let new = Told(p?.player, title: t?.title, artist: t?.artist, album: t?.album, cover: t?.url)
        if let new, let told, new.follows(told) { return }
        guard new != nil || told != nil else { return }
        told = new
        let c = MPNowPlayingInfoCenter.default()
        keys.forEach { $0.isEnabled = new != nil }
        guard let n = new else { c.nowPlayingInfo = nil; c.playbackState = .stopped; return }
        var i: [String: Any] = [MPMediaItemPropertyTitle: n.title, MPMediaItemPropertyArtist: n.artist, MPMediaItemPropertyAlbumTitle: n.album,
                                MPMediaItemPropertyPlaybackDuration: n.of, MPNowPlayingInfoPropertyElapsedPlaybackTime: n.at,
                                MPNowPlayingInfoPropertyPlaybackRate: n.playing ? 1.0 : 0.0, MPNowPlayingInfoPropertyMediaType: MPNowPlayingInfoMediaType.audio.rawValue]
        if let u = n.cover {
            if art?.url == u { i[MPMediaItemPropertyArtwork] = art?.picture } else {
                Task {
                    guard let picture = await Cover.large(u), told?.cover == u else { return }
                    let a = Self.artwork(picture)
                    art = (u, a)
                    c.nowPlayingInfo?[MPMediaItemPropertyArtwork] = a
                }
            }
        }
        c.nowPlayingInfo = i
        c.playbackState = n.playing ? .playing : .paused
    }
}
