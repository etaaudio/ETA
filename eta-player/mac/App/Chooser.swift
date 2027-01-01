// Chooses the songs of ETA's list (ETAList.swift): asks the suggestions add-on for the mood that is chosen, and shuffles the library without it. SPDX-License-Identifier: MIT
import Foundation

@MainActor final class Chooser: ObservableObject {
    @Published private(set) var mood = UserDefaults.standard.string(forKey: "etaMood").flatMap(Mood.init) ?? .balanced
    @Published private(set) var note: String?   // why the songs aren't by the mood, or why there are none
    var heard: [Outcome] = []   // the last ones, the oldest first: what it learns from. The listening log has those of before a restart
    weak var p: Player?
    // The window sets these, and the test has its own.
    var library: @MainActor () -> @Sendable () -> [MixSong] = { { [] } }   // called here, and what it gives back elsewhere: that may take a while
    var addOn: @Sendable () throws -> URL = { try SuggestAddon.find(trusted: { MetaEngine.signed($0) }) }
    var log: (Outcome, ETAList.Row) -> Void = { _, _ in }

    private var jobs: [Bool: Task<Void, Never>] = [:]   // true: the library's shuffle, which doesn't wait for a slow add-on
    nonisolated private static let many = 25, limit = 10.0   // seconds, for reading the files

    /// Other songs to come. What plays, and what the listener chose, stays.
    func choose(_ m: Mood) {
        mood = m; note = nil
        UserDefaults.standard.set(m.rawValue, forKey: "etaMood")
        ask(fresh: true, again: true)
    }

    /// A new list by the same mood. Asked again while one is being made, it goes on with that.
    func refresh() { if let p, !p.list.renews { ask(fresh: true, again: true) } }

    /// One of its own songs was left, or is over. After a skip it chooses anew.
    func left(_ row: ETAList.Row, _ h: Outcome) {
        heard = heard.suffix(99) + [h]
        log(h, row)
        if case .skip = h.kind { ask(fresh: true) } else { more() }
    }

    /// Fills the list when few songs are left. Asked twice, it does so once.
    func more() { if let p, p.list.unfinished || p.list.ahead < ETAList.few { ask(fresh: p.list.unfinished) } }

    private func ask(fresh: Bool, instead: Bool = false, again: Bool = false) {
        guard let p else { return }
        let first = instead || p.list.next.isEmpty   // an empty list doesn't wait for the engine
        guard let q = p.list.ask(first ? .shuffle : mood, fresh: fresh, instead: instead, again: again) else { return }
        let own = q.mood.engine == nil, before = jobs[own], library = library(), addOn = addOn, heard = heard, dice = p.list.dice
        let seed = p.list.at.map { p.list.rows[$0].track } ?? p.last.flatMap { $0.station == nil ? $0 : nil } ?? p.list.rows.first?.track, after = p.list.rows.first { $0.id == q.after }?.track ?? seed
        jobs[own] = Task.detached {
            await before?.value   // Next pressed ten times doesn't start ten of them
            guard await p.list.question == q else { return }
            let found = Result { try own ? Self.shuffled(q, after, heard, library()) : Self.suggested(q, seed, dice, heard, addOn()) }
            await self.came(found, q)
        }
    }

    private func came(_ found: Result<[ETAList.Row], Error>, _ q: ETAList.Question) {
        guard let p, p.list.take((try? found.get()) ?? [], for: q) else { return }
        if case .failure(let e) = found {
            let said = (e as? SuggestAddon.Failure ?? .failed).said
            if q.mood.engine != nil { note = said + (e as? SuggestAddon.Failure == .missing ? ". Until it's installed, your library is shuffled." : ". Your library is shuffled instead."); return ask(fresh: q.fresh, instead: true) }
            note = said + "."
        } else if !q.instead { note = nil }
        p.came()
        if case .success = found, q.mood != mood, !q.instead { ask(fresh: true) }   // the shuffle was only for the start
    }

    // MARK: looking for them. Slow

    private nonisolated static func suggested(_ q: ETAList.Question, _ seed: Track?, _ dice: Int, _ heard: [Outcome], _ exe: URL) throws -> [ETAList.Row] {
        let songs = try SuggestAddon.ask(exe, .init(seed: seed?.url.path ?? "", mood: q.mood.engine ?? "", count: many, dice: dice, played: q.played, feedback: heard))
        let found = playable(songs.map(\.path), by: .now + limit), rows = songs.compactMap { s in found[s.path].map { ETAList.Row(track: $0, from: .mix(q.mood), why: s.why) } }
        if rows.isEmpty { throw SuggestAddon.Failure.nothing }
        return rows
    }

    private nonisolated static func shuffled(_ q: ETAList.Question, _ last: Track?, _ heard: [Outcome], _ library: [MixSong]) throws -> [ETAList.Row] {
        let told = Set(heard.map(\.path) + [last?.url.path].compactMap { $0 }), some = Dictionary(library.lazy.filter { told.contains($0.path) }.map { ($0.path, $0) }) { a, _ in a }
        var after = last.map { t in some[t.url.path] ?? MixSong(path: t.url.path, title: t.title, artist: t.artist, album: t.album, genre: "", bpm: nil) }
        var chance = SystemRandomNumberGenerator()
        let taste = Taste(heard, in: some), end = Date.now + limit
        var all: [Track] = [], from = library, used = Set(q.played), gone: Set<String>
        repeat {
            let picked = Shuffle.pick(many - all.count, from: from, after: after, used: used, taste: taste, using: &chance), found = playable(picked.map(\.path), by: end)
            gone = []
            var gap = false
            for s in picked {
                guard let t = found[s.path] else { gone.insert(s.path); gap = true; continue }
                if gap, let after, s.near(after) { continue }   // the song that stood between them can't be played
                gap = false; after = s; used.insert(s.path); all.append(t)
            }
            from.removeAll { gone.contains($0.path) }
        } while !gone.isEmpty && all.count < many && end > .now
        if all.isEmpty { throw library.count == 1 ? SuggestAddon.Failure.nothing : .library }
        return all.map { ETAList.Row(track: $0, from: .mix(.shuffle)) }
    }

    /// Those of these files that can be played. One that doesn't answer in time, on a drive that has gone, can't: its thread is left to wait alone.
    private nonisolated static func playable(_ paths: [String], by end: Date) -> [String: Track] {
        final class Found: @unchecked Sendable { let lock = NSLock(); var tracks: [String: Track] = [:] }
        let found = Found(), done = DispatchSemaphore(value: 0), paths = Set(paths)
        for path in paths {
            Thread.detachNewThread {
                let t = Track(URL(fileURLWithPath: path, isDirectory: false))
                if t.playable { found.lock.withLock { found.tracks[path] = t } }
                done.signal()
            }
        }
        let limit = DispatchTime.now() + max(0, end.timeIntervalSinceNow)
        for _ in paths where done.wait(timeout: limit) == .timedOut { break }
        return found.lock.withLock { found.tracks }
    }
}
