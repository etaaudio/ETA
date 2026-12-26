// What the widget shows, and from when. ETA Player works it out in the same way, to know when the widget is wrong. SPDX-License-Identifier: MIT
import Foundation

/// The song that plays and the ones after it, from ETA Player for its widget: etad knows only the files' names.
struct Coming: Codable {
    struct Song: Codable { var file = "", title = "", artist = "", album = "", seconds = 0.0, cover: Int? }
    struct Cover: Codable { var picture: Data, hue: Double? }
    var songs: [Song] = [], covers: [Cover] = []

    static let folder = "Library/Application Support/ETA Player"   // Widget.entitlements lets the widget read it
    /// The user's own: the widget's home is a folder of its own.
    static var file: URL { URL(fileURLWithPath: String(cString: getpwuid(getuid()).pointee.pw_dir)).appendingPathComponent(folder).appendingPathComponent("widget.json") }
    static func read() -> Coming { (try? JSONDecoder().decode(Coming.self, from: Data(contentsOf: file))) ?? Coming() }
}

struct Moment {
    var date: Date, tell: Tell, receiver = ""
    var song: Coming.Song?, cover: Coming.Cover?
    var playing = false, at = 0.0
    var start: Date { date.addingTimeInterval(-at) }

    /// Now, and each song that follows by itself: macOS lets a widget look only now and then.
    static func all(_ st: [String: Any], _ c: Coming, now: Date = .now) -> [Moment] {
        var m = Moment(date: now, tell: Tell.of(st, recent: nil, wifi: nil, smooth: false), receiver: st["receiver"] as? String ?? "")
        guard let pl = st["player"] as? [String: Any], let file = pl["track"] as? String else { return [m] }
        let i = c.songs.firstIndex { $0.file == file }
        var s = i.map { c.songs[$0] } ?? Coming.Song(file: file, title: (file as NSString).deletingPathExtension)
        if let d = pl["duration_s"] as? Double, d > 0 { s.seconds = d }
        func set(_ s: Coming.Song) { m.song = s; m.cover = s.cover.flatMap { c.covers.indices.contains($0) ? c.covers[$0] : nil } }
        set(s); m.at = pl["position_s"] as? Double ?? 0; m.playing = pl["state"] as? String == "playing"
        var all = [m]
        guard m.playing, let i else { return all }
        for next in c.songs[(i + 1)...] {
            guard let last = m.song?.seconds, last > 0 else { break }   // a length nobody knows: what follows has no time
            m.date = m.start.addingTimeInterval(last); m.at = 0; set(next); all.append(m)
        }
        return all
    }

    /// Whether this is what the other has come to by now.
    func follows(_ o: Moment) -> Bool {
        guard song?.file == o.song?.file, song?.title == o.song?.title, (cover == nil) == (o.cover == nil), playing == o.playing, receiver == o.receiver, tell.kind == o.tell.kind, tell.lost == o.tell.lost else { return false }
        return playing ? abs(start.timeIntervalSince(o.start)) < 3 : abs(at - o.at) < 3
    }
}
