// mac/App/FoundDates.swift: which found release dates are kept until the next start. make -C mac test-app
// SPDX-License-Identifier: MIT
import Foundation

@main struct Test {
    static func main() {
        var bad = 0
        func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
        typealias Find = FoundDates.Find
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-dates-\(getpid())"), file = dir.appendingPathComponent("new/dates.json"); defer { try? FileManager.default.removeItem(at: dir) }
        let now = Date(), tags = ["Artist", "Album", "1998"]
        ck("no file yet", FoundDates.read(file).isEmpty)
        let sure = Find(asked: .found, on: false, date: "1977-02-04", by: "musicbrainz", why: "No room", tags: tags, when: now), doubt = Find(asked: .found, on: true, date: "1971", look: ["live"], tags: tags, when: now), none = Find(asked: .nothing, tags: tags, when: now)
        ck("written", FoundDates.write(["sure": sure, "doubt": doubt, "none": none, "busy": Find(asked: .busy, tags: tags, when: now), "saved": Find(asked: .saved, date: "1980", tags: tags, when: now), "error": Find(asked: .nothing, tags: tags)], file))
        let r = FoundDates.read(file)
        ck("only answers are kept, no saved ones", Set(r.keys) == ["sure", "doubt", "none"])
        ck("ticks are as after a search, and old errors are gone", r["sure"]?.on == true && r["sure"]?.why == "" && r["sure"]?.date == "1977-02-04" && r["doubt"]?.on == false && r["none"]?.on == false)
        ck("the same songs", FoundDates.holds(sure, tags, now + 400 * 86400) && FoundDates.holds(none, tags, now + 29 * 86400))
        ck("not found is asked for again after 30 days", !FoundDates.holds(none, tags, now + 31 * 86400))
        for t in [["Other", "Album", "1998"], ["Artist", "ALBUM", "1998"], ["Artist", "Album", ""]] { ck("other tags: \(t)", !FoundDates.holds(sure, t, now)) }
        let theirs = Find(asked: .found, date: "1971", by: "discogs", musicbrainz: "", discogs: "1971", tags: tags, when: now, page: "https://www.discogs.com/master/1"), both = Find(asked: .found, date: "1970", by: "musicbrainz", musicbrainz: "1970", discogs: "1971", tags: tags, when: now, page: "https://www.discogs.com/master/1")
        FoundDates.write(["theirs": theirs, "both": both], file); let w = FoundDates.read(file)
        ck("nothing of Discogs is written down", Set(w.keys) == ["both"] && w["both"]?.date == "1970" && w["both"]?.discogs == "again" && w["both"]?.page == nil && !(try! String(contentsOf: file, encoding: .utf8)).contains("1971"))
        ck("without it, its album is asked for again", FoundDates.own(theirs).asked == .no && FoundDates.own(sure) == sure)
        try! Data("{broken".utf8).write(to: file); ck("a broken file counts as none", FoundDates.read(file).isEmpty)
        print(bad == 0 ? "ok   found release dates" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
