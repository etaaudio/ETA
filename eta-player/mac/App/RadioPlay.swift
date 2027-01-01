// Radio in ETA Player: a station plays as a queue of one song without an end. The app decodes it (eta-radio), and etad, or the second process for this Mac's
// own outputs, reads it from a pipe. Pause and Stop both end it: Play connects anew, to what is on then. SPDX-License-Identifier: MIT
import Foundation

extension Track {
    /// `url` leads nowhere: a station has no file, no cover and no album.
    init(_ s: Station, format: String? = nil, song: String = "") {
        self.init(url: URL(fileURLWithPath: "/dev/null").appending(path: s.name.replacingOccurrences(of: "/", with: "-")), title: song.isEmpty ? s.name : song, artist: song.isEmpty ? s.place : s.name, format: format ?? s.codec)
        station = s
    }
}

extension Player {
    /// What the station says it plays.
    var song: String { (playing ?? starting).flatMap { t in t.station.map { $0.name == t.title ? "" : t.title } } ?? "" }

    func play(_ s: Station) {
        if here == nil, status["ok"] as? Bool == true, status["live"] as? Bool != true { message = "ETA's background service is too old to play radio on a receiver. Update ETA, or choose one of this Mac's outputs under Play To."; return }
        hush()
        asked += 1; starting = Track(s); stopped = nil
        let mine = asked, stream = RadioStream(s.url, agent: Directory.agent) { n in Task { @MainActor in self.radio(s, mine, n) } }
        radio = (stream, mine, false, nil)
        stream.start()
    }

    func radio(_ s: Station, _ mine: Int, _ n: RadioStream.News) {
        guard let on = radio, on.asked == mine else { return }   // something else plays meanwhile
        switch n {
        case .ready(let format): begin(s, mine, format)
        case .title(let t): change(s) { Track($0.station!, format: $0.format, song: t) }
        case .kbits(let k):
            Stations.shared.real(s.id, k)
            change(s) { old in var new = old; new.station!.real(s.id, k); return new }
        case .lost, .back: waiting = n == .lost
        case .over(let why):
            guard let why else { return }
            message = "\(s.name): \(why)"; hush()
            if !on.ready, player != nil, playing?.station == nil { starting = nil }   // the song before it plays on
            else if opening != asked { stop() }   // an album that is still being read comes all the same
        }
    }

    private func change(_ s: Station, _ f: (Track) -> Track) {
        if let old = starting, old.station?.id == s.id { starting = f(old) }
        if let old = list.given.first, old.station?.id == s.id { list.gave([f(old)]) }
    }

    private func begin(_ s: Station, _ mine: Int, _ format: String) {
        guard let radio = radio?.stream, let t = starting else { return }
        let dir = here == nil ? nil : FileManager.default.temporaryDirectory.appending(path: "eta-radio-\(UUID().uuidString)")
        self.radio?.ready = true; self.radio?.dir = dir
        let s = t.station ?? s   // with its bitrate by now
        starting = Track(s, format: format, song: t.title == s.name ? "" : t.title)
        Directory.played(s)
        let send = send, moving = moving
        let started = { @MainActor in self.list.gave([self.named(s, format)]) }
        Task.detached {
            await moving?.value
            let job: @Sendable () -> String?
            if let dir {
                let pipe = dir.appending(path: "pipe").path, ticket = dir.appending(path: Track(s).url.lastPathComponent)
                try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
                guard mkfifo(pipe, 0o600) == 0, (try? Data("ETA-LIVE\n\(pipe)".utf8).write(to: ticket)) != nil else { return await self.done(mine, "ETA Player couldn't start the radio.", started) }
                radio.write { let f = open(pipe, O_WRONLY | O_NONBLOCK | O_CLOEXEC); if f >= 0 { try? FileManager.default.removeItem(at: dir) }; return f < 0 ? nil : f }   // once the player has opened its end
                job = { Here.shared.play([ticket], start: 0) }
            } else {
                var ends: [Int32] = [-1, -1]
                guard Darwin.pipe(&ends) == 0 else { return await self.done(mine, "ETA Player couldn't start the radio.", started) }
                let (from, to) = (ends[0], ends[1])
                for f in ends { _ = fcntl(f, F_SETFD, FD_CLOEXEC) }
                radio.write { to }
                job = { send([(s.name, from)], 0) }   // it closes this end
            }
            guard let r = await self.sending(mine, job) else { dir.map { try? FileManager.default.removeItem(at: $0) }; return radio.stop() }
            let e = await r.value
            if e != nil { radio.stop(); dir.map { try? FileManager.default.removeItem(at: $0) } }
            await self.done(mine, e, started)
        }
    }

    /// With what it has said by now. Another song may be on its way already.
    func named(_ s: Station, _ format: String) -> Track { starting.flatMap { $0.station?.id == s.id ? $0 : nil } ?? Track(s, format: format) }

    /// A station without a sound in the player: it was paused, or it connects. For macOS both are a pause, so that the media keys stay its.
    var quiet: Track? { player != nil ? nil : starting?.station != nil ? starting : rests ? stopped : nil }

    /// A command for the player while a station is on: false if it isn't, or if it goes on to the player.
    func radio(_ cmd: String) -> Bool {
        guard let s = (starting ?? playing ?? quiet)?.station else { return false }
        let held = starting == nil && (paused || player == nil)   // paused: by `eta`, so the player still has it
        switch cmd {
        case "play toggle" where held, "play resume" where held: play(s)
        case "play pause" where held: break
        case "play toggle", "play pause": stop(rest: true)
        case "play next": Stations.shared.beside(s, 1).map(play)
        case "play prev": Stations.shared.beside(s, -1).map(play)
        case "play resume": break
        default: return cmd.hasPrefix("play seek ")
        }
        return true
    }
}
