// Random runs of 2.8.1's own ReleaseDates and FoundDates: what is pressed, what ETA Meta says, and all that shows after each step.
import Foundation

enum Clk { nonisolated(unsafe) static var now = Date(timeIntervalSinceReferenceDate: 800_000_000) }
struct Album { var id: String }
func eta_date_name(_ y: Int32, _ day: Int32, _ out: UnsafeMutablePointer<CChar>) { }   // the words are compared by themselves
/// A stand-in that writes down its orders.
final class MetaEngine {
    nonisolated(unsafe) static var sent: [[String]] = [], takes = true, starts = true, now: MetaEngine?
    let hears: ([String], Data?) -> Void
    init?(_ exe: URL, hears: @escaping ([String], Data?) -> Void) { self.hears = hears; if !Self.starts { return nil }; Self.now = self; Self.sent.append(["start"]) }
    func send(_ f: String...) -> Bool { if Self.takes { Self.sent.append(f) }; return Self.takes }
    func end() { Self.now = nil; Self.sent.append(["end"]) }
    static func mismatch(_ exe: URL) -> String { "Other version." }
}

struct Dice: RandomNumberGenerator { var s: UInt64; mutating func next() -> UInt64 { s = s &* 6364136223846793005 &+ 1442695040888963407; return (s ^ (s >> 31)) &* 0x9E3779B97F4A7C15 } }
nonisolated(unsafe) var dice = Dice(s: UInt64(CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "1")!)
func n(_ k: Int) -> Int { Int((dice.next() >> 20) % UInt64(k)) }
func pick<T>(_ a: [T]) -> T { a[n(a.count)] }

let whys = ["no-folder", "unread", "no-title", "no-format", "no-date", "no-album", "not-moved", "key-refused", "odd", "A sentence already."]
let albums: [[String]] = (0..<9).map { i in [pick(["Bright Cartography", "bright cartography", "Copper Fable", "Élan Vert", "elan vert", "Velvet 2", "Velvet 10", ""]), pick(["Harbor", "Harbor Vol. 2", "Harbor Vol. 10", "ULTRAMARINE", "Low Tide", "Ätna", ""]) , pick(["1998", "0", "2004"]), "/Music/\(i % 7)/"] }
var pending: [[String]] = [], heardSent = 0
var changed: [String] = [], outage = false
let d = ReleaseDates(URL(fileURLWithPath: "/x")); d.changed = { changed += $0 }

func look(_ f: ReleaseDates.Find) -> String {
    [f.asked.rawValue, "\(f.on)", f.date, f.by, f.name, f.musicbrainz, f.discogs, f.look.joined(separator: ","), f.words.joined(separator: ","), f.why, f.tags.joined(separator: ","), f.when.map { "\(Int($0.timeIntervalSinceReferenceDate.rounded()))" } ?? "none", f.page ?? "none"].joined(separator: "|")
}
func dump() -> String {
    var o = ["\(d.state) \(d.count) \(d.bad) \(d.have) \(d.cannot) \(d.job.map { "\($0)" } ?? "none") \(d.at.map(String.init) ?? "none") \(d.stopping) \(d.cut)", d.note, "\(d.progress.done) \(d.progress.of) \(d.progress.left)"]
    o += d.saves.map { "save " + $0.joined(separator: ";") }
    o += d.rows.map { "\($0.id)|\($0.year)|\($0.artist)|\($0.title)|\($0.folder)|\($0.name)|\($0.check)|\($0.canTick)|" + look($0.find) }
    o += ["open \(d.open) ticked \(d.ticked.map(\.id))", "changed " + changed.joined(separator: ";")]
    o += FoundDates.read(ReleaseDates.file).sorted { $0.key < $1.key }.map { "kept \($0.key)|" + look($0.value) }
    o += MetaEngine.sent.map { "sent " + $0.joined(separator: "\t") }
    return o.joined(separator: "\n")
}
func fnv(_ s: String) -> String { var h: UInt64 = 0xcbf29ce484222325; for b in s.utf8 { h = (h ^ UInt64(b)) &* 0x100000001b3 }; return String(h) }

let full = CommandLine.arguments.count > 3
func step(_ what: [String]) {
    changed = []; MetaEngine.sent = []
    let a = what
    switch a[0] {
    case "start": d.start(a[1])
    case "close": d.close(); pending = []
    case "tick": d.tick(Int(a[1])!)
    case "search": d.search()
    case "for": d.search(Int(a[1])!, a[2], a[3])
    case "save": d.save()
    case "undo": d.undo()
    case "stop": d.stop()
    case "wait": Clk.now += Double(a[1])!
    case "takes": MetaEngine.takes = a[1] == "1"
    case "starts": MetaEngine.starts = a[1] == "1"
    default: MetaEngine.now?.hears(Array(a.dropFirst()), nil)
    }
    for s in MetaEngine.sent { if s[0] == "start" || s[0] == "end" { pending = [] } else if s[0] != "stop" { pending.append(s) } }
    let all = dump()
    print(String(decoding: try! JSONEncoder().encode(what + [full ? all : fnv(all)]), as: UTF8.self))
}
func hear(_ f: String...) { step(["hear"] + f) }

/// What an engine might answer to the oldest order.
func answer() {
    let o = pending.removeFirst()
    func end() { if n(12) == 0 { hear("failed", o[0], pick(whys + ["stopped", "busy"])) } else { hear("done", o[0]) } }
    switch o[0] {
    case "open": if n(4) == 0 { hear("unfinished") }; hear("at", "songs", "\(n(99))", "99"); end()
    case "dated":
        for (i, a) in albums.enumerated() where n(8) > 0 {
            hear("dated", "\(i + 1)", n(12) == 0 ? "2001" : a[2], a[1].isEmpty && a[0].isEmpty ? "no-title" : pick(["none", "none", "none", "none", "none", "have", "no-format", "no-title"]), "", a[0], a[1], a[3])
        }
        if n(15) == 0 { hear("failed", "dated", pick(["unknown", "unread"])) } else { hear("done", "dated") }
    case "released":
        if n(9) == 0 { hear("at", "x") }
        let r = outage ? 6 : n(10)
        if outage { hear("failed", o[0], "busy") } else if r < 6 {
            let date = pick(["1977-02-04", "1977", "1980-05", "", "1977-02-04"]), by = pick(["musicbrainz", "discogs"])
            hear("first", o[1], "0", date, by, pick(["", "", "sources,live", "later", ","]), pick(["1977", "", "busy"]), pick(["", "1980", "no-key", "busy"]), "", "", "", "", "Harbor – Name", pick(["", "https://x/1"]))
            if r == 5 { hear("failed", o[0], "busy") } else { hear("done", o[0]) }
        } else if r < 9 { hear("failed", o[0], pick(["busy", "busy", "busy", "stopped"] + whys)) } else { end() }
    case "write-released":
        for _ in 0..<pick([0, 0, 0, 1, 2]) { hear("untagged", "/Music/a/\(pick(["Song.flac", "Lied ü.dsf"]))", pick(whys)) }
        if n(5) > 0 { hear("wrote", "\(n(3))") }
        if n(9) == 0 { hear("failed", o[0], pick(["no-room", "stopped", "not-moved"])) } else { end() }
    case "undo":
        if n(6) == 0 { hear("unmoved", pick(whys)) }
        if n(12) > 0 { hear("undone", "\(1 + n(5))") }
        end()
    default: end()
    }
}
let steps = Int(CommandLine.arguments.count > 2 ? CommandLine.arguments[2] : "1000")!
step(["start", "/Music"])
for _ in 0..<steps {
    let r = n(100)
    if !pending.isEmpty, r < 62 { answer(); continue }
    switch r % 25 {
    case 0..<6: outage = n(5) == 0; step(["search"])
    case 6..<9: step(["save"])
    case 9..<12: step(["undo"])
    case 12, 13: step(["tick", "\(n(10))"])
    case 14, 15: step(["for", "\(n(10))", pick(["Copper Fable", ""]), "Other Title"])
    case 16: step(["stop"])
    case 17, 18, 19: step(["wait", "\(pick([1, 5, 28, 31, 40, 40, 3600, 20_000, 2_000_000, 3_000_000]))"])
    case 20: if n(4) == 0 { step(["close"]) }; if d.state == .off || d.state == .ended { step(["start", "/Music"]) }
    case 21: if n(6) == 0 { step(["takes", "0"]); step([pick(["search", "save", "undo"])]); step(["takes", "1"]) }
    case 22: if n(12) == 0 { step(["starts", "0"]); step(["start", "/Music"]); step(["starts", "1"]); step(["start", "/Music"]) }
    case 23: if n(8) == 0 { pick([{ step(["hear"]) }, { hear("eta-meta", "2") }, { hear("eta-meta", "1") }, { hear("done", "x") }, { hear("first", "99") }, { hear("new", "word") }])() }
    default: if d.state == .off || d.state == .ended { step(["start", "/Music"]) }
    }
}
