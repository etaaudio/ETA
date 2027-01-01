// The release dates that were found, kept on this Mac until they are saved: a search of a big library takes an hour, and can go on another day. SPDX-License-Identifier: MIT
import Foundation

enum FoundDates {
    enum Asked: String, Codable { case no, busy, nothing, found, saved }
    /// What is known about an album.
    struct Find: Codable, Equatable {
        var asked = Asked.no, on = false
        var date = "", by = "", name = "", musicbrainz = "", discogs = "", look: [String] = []
        var words: [String] = []    // the artist and title to ask for, if the user corrected them
        var why = ""                // it wasn't saved, or nobody could be asked
        var tags: [String] = []     // artist, title and year in the songs, when it was asked for
        var when: Date?             // a service answered; none: nothing to keep
        var page: String? = nil     // at Discogs
    }

    /// Beside the library's own file: never with the music.
    static func read(_ file: URL) -> [String: Find] {
        guard let d = try? Data(contentsOf: file), let all = try? JSONDecoder().decode([String: Find].self, from: d) else { return [:] }
        return all.mapValues { var f = $0; f.on = f.asked == .found && f.look.isEmpty; return f }   // ticked as after a search
    }
    @discardableResult static func write(_ all: [String: Find], _ file: URL) -> Bool {
        var keep: [String: Find] = [:]
        for (k, f) in all { var f = own(f); if f.when != nil, f.asked == .found || f.asked == .nothing { f.on = false; f.why = ""; keep[k] = f } }
        try? FileManager.default.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
        return (try? JSONEncoder().encode(keep).write(to: file, options: .atomic)) != nil
    }
    /// Without what Discogs said: its terms want nothing shown that is hours older than theirs, so that isn't written down.
    static func own(_ f: Find) -> Find {
        guard f.asked == .found, f.discogs.first?.isNumber == true || f.by == "discogs" else { return f }
        var g = f; g.discogs = "again"; g.page = nil
        if f.by == "discogs" { g.asked = .no; g.date = ""; g.by = ""; g.name = ""; g.look = []; g.on = false; g.when = nil }
        return g
    }
    /// Not if the songs say something else by now. What wasn't found may be there after a month.
    static func holds(_ f: Find, _ tags: [String], _ now: Date = Date()) -> Bool {
        if f.asked == .saved || f.when == nil { return true }   // of this session
        return f.tags == tags && !(f.asked == .nothing && now.timeIntervalSince(f.when!) > 30 * 86400)
    }
}
