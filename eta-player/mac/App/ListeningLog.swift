// The listening log: which songs were played on this Mac, when and for how long. It stays on this Mac, in one file. SPDX-License-Identifier: MIT
//
// More has its Pause and Clear. What the menu bar shows comes from `ListeningLog.shared`: `stats(for:)` has the song's plays and today's time, `top(_:)` the songs played most. Mix has `played(_:)`, and `entries` for its cards.
import AppKit
import Combine
import SwiftUI

@MainActor final class ListeningLog: ObservableObject {
    /// One song played: a line of the file.
    struct Play: Codable, Equatable {
        var key, title, artist, album: String, start: Date, seconds = 0.0

        init(_ t: Track, start: Date) {
            (key, title, artist, album, self.start) = (Self.key(t), t.title, t.artist, t.album, start)
        }

        /// The same after a restart, and for another file with the same tags. Without an artist and an album it is the file's path: "Track 01" may be any album's.
        static func key(_ t: Track) -> String {
            t.artist.isEmpty && t.album.isEmpty ? t.url.path : [t.artist, t.album, t.title].joined(separator: "\u{1f}").lowercased()
        }
    }

    struct Stats: Equatable {
        let plays: Int            // of the song asked about
        let today: TimeInterval   // seconds, of all songs
    }

    /// What became of one of ETA's choices: a line of the file, too. A version that doesn't know it passes over it.
    struct Choice: Codable, Equatable {
        enum End: String, Codable { case heard, skipped }
        var choice: End, path, title, artist, album: String, mood: Mood, time: Date, seconds: Double?   // seconds: of one that was skipped, how much was heard
    }

    struct Top: Equatable { let title, artist: String, plays: Int, seconds: TimeInterval }

    /// The song that plays or played last. It is in `plays`, as the last one, once enough of it was heard.
    private struct Now {
        var play: Play, at: Double
        var seen: Date?   // when it was at `at`; nil: it doesn't play, and where it goes on is no listening
        var counts = false, saved = 0.0
    }

    static let shared = ListeningLog(URL(fileURLWithPath: NSHomeDirectory() + "/Library/Application Support/ETA Player/listening.jsonl"))
    @Published private(set) var paused: Bool
    private(set) var plays: [Play]
    private(set) var choices: [Choice]
    private var times: [String: (plays: Int, last: Date)] = [:]   // of each song, by its key: a list asks for many
    private(set) var changes = 0   // of what the cards show, but for the seconds of the song that plays
    private var now: Now?
    private let file: URL, settings: UserDefaults
    private var follow: AnyCancellable?

    // ponytail: all plays are read at the start and stay in memory, about 250 bytes each. Add up old years if that gets slow
    init(_ file: URL, settings: UserDefaults = .standard) {
        (self.file, self.settings, paused) = (file, settings, settings.bool(forKey: "listeningLogPaused"))
        (plays, choices) = Self.read(file)
        for p in plays { count(p) }
        now = plays.last.map { Now(play: $0, at: .infinity, counts: true, saved: $0.seconds) }   // the player goes on with its last song after a restart, and that is no new play
    }

    /// Nil: show no stats, as the log is paused or empty. A song has 0 plays until it counts as one.
    // ponytail: a song that plays over midnight belongs to the day it began
    func stats(for song: Track?, on day: Date = .now) -> Stats? {
        guard !paused, !plays.isEmpty, let today = Calendar.current.dateInterval(of: .day, for: day) else { return nil }
        let key = song.map(Play.key), hours = today.start ..< today.end   // the interval's own contains() takes the next midnight, too
        return Stats(plays: plays.count { $0.key == key }, today: plays.reduce(0) { $0 + (hours.contains($1.start) ? $1.seconds : 0) })
    }

    var speaks: Bool { !paused && !(plays.isEmpty && choices.isEmpty) }
    /// For the cards of Mix. Nil: the log is paused or empty.
    var entries: (plays: [Insights.Play], ends: [Insights.End])? {
        !speaks ? nil : (plays.map { .init(key: $0.key, title: $0.title, artist: $0.artist, album: $0.album, start: $0.start, seconds: $0.seconds) }, choices.map { .init(time: $0.time, heard: $0.choice == .heard) })
    }

    private func count(_ p: Play) { times[p.key] = ((times[p.key]?.plays ?? 0) + 1, p.start) }

    /// How often a song was played, and when last. Nil: the log is paused, or doesn't have it.
    func played(_ t: Track) -> (plays: Int, last: Date)? { paused ? nil : times[Play.key(t)] }

    /// One of ETA's choices was heard to its end, or skipped.
    func chose(_ h: Outcome, _ row: ETAList.Row, time: Date = .now) {
        guard !paused, let mood = row.mood else { return }
        var part: Double?
        if case .skip(let s) = h.kind { part = s }
        let t = row.track, c = Choice(choice: part == nil ? .heard : .skipped, path: h.path, title: t.title, artist: t.artist, album: t.album, mood: mood, time: time, seconds: part)
        choices.append(c); add(c)
        changes += 1; objectWillChange.send()
    }
    /// What ETA learns from after a restart.
    var learnt: [Outcome] { choices.suffix(100).map { Outcome(path: $0.path, kind: $0.choice == .heard ? .listen : .skip(played: $0.seconds ?? 0)) } }

    /// The songs played most since the log began, each with the title and artist of its latest play. Of two with as many plays the one heard longer comes first, then it goes by title and artist. None while the log is paused.
    func top(_ most: Int) -> [Top] {
        guard !paused else { return [] }
        return Array(Dictionary(grouping: plays, by: \.key).values
            .map { p in Top(title: p.last!.title, artist: p.last!.artist, plays: p.count, seconds: p.reduce(0) { $0 + $1.seconds }) }
            .sorted { ($1.plays, $1.seconds, $0.title, $0.artist) < ($0.plays, $0.seconds, $1.title, $1.artist) }
            .prefix(most))
    }

    /// Stops recording, or goes on with it. What is there stays.
    func pause(_ on: Bool) {
        rest()
        paused = on
        settings.set(on, forKey: "listeningLogPaused")
    }

    /// Deletes what is recorded. False: the file couldn't be deleted, and nothing was cleared.
    func clear() -> Bool {
        do { try FileManager.default.removeItem(at: file) } catch CocoaError.fileNoSuchFile {} catch { return false }
        (plays, choices, times, now) = ([], [], [:], nil)
        changes += 1; objectWillChange.send()
        return true
    }

    /// Each new status of the player. Radio isn't recorded: a station isn't a song. At 0 nothing was heard yet: a song that goes on where it was is there until it has been wound.
    func follow(_ p: Player) {
        follow = p.$status.receive(on: DispatchQueue.main).sink { [weak self, weak p] _ in   // the queue, not the run loop: also while a menu is open
            MainActor.assumeIsolated {
                guard let p, let pl = p.player, pl["state"] as? String == "playing", let t = p.playing, t.station == nil,
                      let at = pl["position_s"] as? Double, at > 0 else { self?.hear(nil); return }
                self?.hear(t, at: at, of: pl["duration_s"] as? Double ?? 0)
            }
        }
    }

    /// The song that plays and where it is, about once a second; nil: none does. It counts as a play once 30 seconds of it were heard, or half of a shorter one.
    func hear(_ song: Track?, at: Double = 0, of long: Double = 0, time: Date = .now) {
        guard !paused else { return }
        guard let song else { return rest() }
        if var n = now, goesOn(n, song, at, time) {
            let step = at - n.at
            if let seen = n.seen, step > 0, step < time.timeIntervalSince(seen) + 2 { n.play.seconds += step }   // more is a jump in the song
            (n.at, n.seen) = (at, time)
            now = n
        } else {
            save()
            now = Now(play: Play(song, start: time), at: at, seen: time)
        }
        guard let n = now else { return }
        if n.counts { plays[plays.count - 1] = n.play }
        else if n.play.seconds >= (long > 0 ? min(30, long / 2) : 30) { plays.append(n.play); count(n.play); now?.counts = true; save(); changes += 1; objectWillChange.send() }
    }

    /// Not another song, one that began again, or one left on another day.
    private func goesOn(_ n: Now, _ song: Track, _ at: Double, _ time: Date) -> Bool {
        n.play.key == Play.key(song) && !(at < 3 && n.at >= 3) && (n.seen != nil || Calendar.current.isDate(n.play.start, inSameDayAs: time))
    }

    private func rest() { save(); now?.seen = nil }

    /// Adds a line. A play that went on after it was saved has several, and the last one counts.
    private func save() {
        guard let n = now, n.counts, n.play.seconds != n.saved else { return }
        if add(n.play) { now?.saved = n.play.seconds }
    }

    @discardableResult private func add(_ line: some Encodable) -> Bool {
        do {
            try FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
            let fd = open(file.path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0o600)
            guard fd >= 0 else { throw POSIXError(.init(rawValue: errno) ?? .EIO) }
            let coder = JSONEncoder()
            coder.dateEncodingStrategy = .iso8601
            try FileHandle(fileDescriptor: fd, closeOnDealloc: true).write(contentsOf: Data("\n".utf8) + coder.encode(line))   // the line's end comes first: a line that was cut off spoils no other
            return true
        } catch { NSLog("ETA Player: the listening log can't be written (%@)", "\((error as NSError).domain) \((error as NSError).code)"); return false }
    }

    private static func read(_ file: URL) -> (plays: [Play], choices: [Choice]) {
        let coder = JSONDecoder()
        coder.dateDecodingStrategy = .iso8601
        return ((try? Data(contentsOf: file)) ?? Data()).split(separator: UInt8(ascii: "\n")).reduce(into: ([], [])) { all, line in
            guard let p = try? coder.decode(Play.self, from: line) else { if let c = try? coder.decode(Choice.self, from: line) { all.choices.append(c) }; return }
            if let l = all.plays.last, l.key == p.key, l.start == p.start { all.plays[all.plays.count - 1] = p } else { all.plays.append(p) }
        }
    }
}

/// In More.
struct ListeningLogMenu: View {
    @ObservedObject private var log = ListeningLog.shared

    var body: some View {
        Menu("Listening Log") {
            Toggle("Pause", isOn: Binding { log.paused } set: { log.pause($0) })
            Button("Clear…") { clear() }
        }
    }

    private func clear() {
        let a = NSAlert()
        a.messageText = "Clear the listening log?"
        a.informativeText = "This deletes the list of songs you played, which is only on this Mac. Your music stays as it is."
        a.addButton(withTitle: "Clear")
        a.addButton(withTitle: "Cancel")
        a.buttons[0].hasDestructiveAction = true
        guard a.runModal() == .alertFirstButtonReturn else { return }
        if !log.clear() { Player.shared.message = "The listening log couldn't be deleted." }
    }
}
