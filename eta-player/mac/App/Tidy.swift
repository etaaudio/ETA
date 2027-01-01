// Tidy Up Library: lets ETA Meta look through a music folder, shows what it found, and does what the user ticks. ETA Meta is a program of its own
// (MetaEngine.swift). It is started by the buttons here and by nothing else, and ends when it's done. SPDX-License-Identifier: MIT
import AppKit
import Combine
import SwiftUI

// MARK: - What it does

@MainActor final class Tidy: ObservableObject {
    enum Step: Int, CaseIterable {
        case unpack, doubles, merge, fix, sort, covers, rest
        var name: String { ["Unpack", "Duplicates", "Merge", "Fix tags", "Sort", "Covers", "To Be Sorted"][rawValue] }
        var about: String {
            ["Takes music out of .zip files", "Moves extra copies to another folder", "Joins albums split over several folders",
             "Asks MusicBrainz for missing names", "Puts songs in folders: Artist / Album / Song", "Finds missing covers, and puts those inside songs beside them", "Puts wrong track numbers and lost songs right"][rawValue]
        }
        var key: String { "tidy" + ["Unpack", "Doubles", "Merge", "Fix", "Sort", "Covers", "Rest"][rawValue] }
        /// What it asks ETA Meta for, one after the other.
        var lists: [String] { [["archives"], ["dupes"], ["merges"], ["tags"], ["sort", "pictures", "leftovers"], ["covers"], ["renumber", "strays"]][rawValue] }
        var icon: Int { self == .rest ? Step.sort.rawValue : rawValue }   // in steps.h; the two behind the steps' are Album Art and Release Dates
    }
    enum State { case idle, looking, review, doing }
    enum Key { case asking, none, kept, good, refused, unsure, failed }
    struct Item: Identifiable {
        let id: Int                 // the engine's number; less than 0: only a line about the item `under`
        var under: Int?
        var songs = 0, on = true, doubt = false, found = false
        var head = "", sub = "", folder = "", picture: NSImage?
        var copy: CoverCopy?        // its cover is inside the songs already; the engine knows nothing of it
    }

    @Published private(set) var state = State.idle { didSet { if turns != was { turnedNow() } } }
    @Published private(set) var step: Step?
    @Published private(set) var on: [Bool]
    @Published private(set) var results = [String](repeating: "", count: Step.allCases.count)
    @Published private(set) var head = "Ready"
    @Published private(set) var count = ""
    @Published private(set) var note = ""
    @Published private(set) var stopping = false
    enum Page { case art, dates }
    @Published private(set) var page: Page?     // Album Art or Release Dates, each with an engine of its own
    let art: ArtPicker, dates: ReleaseDates
    let hasDates: Bool
    @Published var folder = ""
    @Published private(set) var items: [Item] = []
    @Published private(set) var part = 0        // of the step's lists
    @Published private(set) var key = Key.none
    @Published private(set) var keyPage = false
    @Published private(set) var keyThere = false
    @Published var typed = ""                   // the key, in its field until ETA Meta has answered
    var written: ([String]) -> Void = { _ in }  // the library has to look again: files have moved, and songs or covers in these folders were written to
    var albums: () -> [CoverCopy] = { [] }      // those in the library
    private var finding: Task<Void, Never>?

    private let exe: URL, settings: UserDefaults
    private var eng: MetaEngine?
    private var place: [Int: Int] = [:]         // where in items a number is
    private var waiting = 0, opened = false, done = 0, closed = 0, keepNote = false, archive = "", root = ""
    private var news: Set<String>?              // for `written`, at the end; nil: nothing has changed
    private enum Asked { case look, tryIt, remove }
    private var asked = Asked.look

    var list: String { step?.lists[part] ?? "" }
    var writes: Bool { list == "tags" || list == "renumber" }   // tags; the other lists move files or save covers
    var runs: Bool { eng != nil }

    /// An ETA Meta built without the part that asks MusicBrainz and Discogs: what needs them isn't shown.
    let online: Bool
    private let hasRest: Bool   // an older one doesn't know To Be Sorted
    var steps: [Step] { Step.allCases.filter { $0 == .rest ? hasRest : online || $0 != .fix && $0 != .covers } }

    init(_ exe: URL, settings: UserDefaults = .standard, dates: Bool? = nil, online: Bool? = nil) {
        let net = online ?? dates ?? MetaEngine.knows("options-online", exe); self.online = net
        self.exe = exe; self.settings = settings; art = ArtPicker(exe); self.dates = ReleaseDates(exe); hasDates = net && (dates ?? MetaEngine.knows("dated", exe))
        art.online = net
        hasRest = net && MetaEngine.sorts(exe)
        on = Step.allCases.map { settings.object(forKey: $0.key) as? Bool ?? true }
        art.changed = { [weak self] in self?.written($0) }; self.dates.changed = { [weak self] in self?.written($0) }
    }

    // The CD turns while it works, and goes on from where it stood.
    private(set) var turned = 0.0, since = Date()
    private var was = false
    var turns: Bool { state == .looking || state == .doing }
    func angle(_ now: Date) -> Double { turned + (turns ? now.timeIntervalSince(since) * 150 : 0) }
    private func turnedNow() {
        if turns { since = Date() } else { turned = (turned + Date().timeIntervalSince(since) * 150).truncatingRemainder(dividingBy: 360) }
        was = turns
    }

    // MARK: buttons

    func flip(_ s: Step) {
        on[s.rawValue].toggle()
        settings.set(on[s.rawValue], forKey: s.key)
        if state == .idle { results[s.rawValue] = "" }
    }
    /// From a suggestion: this folder, and only To Be Sorted. The user still has to press Start, and the switches are kept as they were. Not while something runs.
    func offer(rest folder: String) {
        closeKey()
        guard state == .idle, eng == nil else { return }
        closePage()
        self.folder = folder; on = Step.allCases.map { $0 == .rest }
        results = results.map { _ in "" }; head = "Ready"; count = ""; note = ""
    }
    private var quick = false           // started with Quick Scan: the engine's dupes only glances at the songs
    func start(quick: Bool = false) {
        closeKey()
        guard eng == nil, state == .idle, page == nil else { return }
        self.quick = quick
        results = results.map { _ in "" }; note = ""
        if folder.isEmpty { head = "First, choose a folder"; return }
        if !steps.contains(where: { on[$0.rawValue] }) { head = "First, switch on a step"; return }
        guard begin() else { head = "ETA Meta didn't start"; return }
        step = nil; opened = false
        next(skip: false)
    }
    func stop() {
        if state == .review { if let step { results[step.rawValue] = "Skipped" }; finish("Stopped", "Earlier changes stay") }
        else if turns, !stopping { stopping = true; finding?.cancel(); _ = eng?.send("stop") }
    }
    func skip() {
        guard state == .review, let step else { return }
        if done == 0 { results[step.rawValue] = "Skipped" }
        next(skip: true)
    }
    func undo() {
        closeKey()
        guard state == .idle, eng == nil, !folder.isEmpty else { return }
        guard begin(MetaEngine.own) else { head = "ETA Meta didn't start"; return }
        note = ""; step = nil; head = "Undo"; count = "Putting files back"
        changed(root)   // whatever comes of it; it doesn't say where it was
        order("undo", folder)   // to the player's own, whatever the add-on is
        state = .doing
    }
    func tick(_ id: Int) { if state == .review, let i = place[id], items[i].under == nil { items[i].on.toggle() } }
    func tickAll() {
        guard state == .review else { return }
        let all = !allTicked
        for i in items.indices { items[i].on = all && items[i].under == nil }
    }
    var ticked: [Item] { items.filter { $0.under == nil && $0.on } }
    var allTicked: Bool { items.allSatisfy { $0.under != nil || $0.on } }
    func isOn(_ i: Item) -> Bool { i.under.flatMap { place[$0] }.map { items[$0].on } ?? i.on }

    func doIt() {
        guard state == .review, let step else { return }
        let t = ticked, l = t.map { String($0.id) }.joined(separator: ",")
        guard !t.isEmpty else { return }
        waiting = 0; note = ""
        switch step {
        case .unpack: order("unpack", l); count = "Unpacking"
        case .covers: count = "Saving"; t.forEach { if $0.copy == nil { order("save", String($0.id)) } }; save(t.compactMap(\.copy))
        default:
            if writes { order("write", l); count = "Writing" } else { order("move", list, allTicked ? "all" : l); count = "Moving" }
        }
        if waiting > 0 { state = .doing } else { note = "The list is too long. Select fewer items." }
    }

    /// Album Art and Release Dates are no steps: only a button or a menu item opens them, and they start with the folder.
    func open(_ p: Page) {
        closeKey()
        guard state == .idle, eng == nil, page == nil else { return }
        page = p
        startPage()
    }
    func startPage() { if !folder.isEmpty { if page == .art { art.start(folder) } else if page == .dates { dates.start(folder) } } }
    func closePage() { art.close(); dates.close(); page = nil }

    /// The window goes: whatever runs stops, and what had moved in this step goes back.
    func close() { closePage(); closeKey(); if eng != nil { finish("Ready", "") }; note = "" }

    // MARK: the key for Discogs. It is only ever in its field, and on its way to ETA Meta, which keeps it

    func openKey() { guard online, state == .idle, eng == nil else { return }; keyPage = true; keyThere = false; askKey(.look) }
    func closeKey() { guard keyPage else { return }; stopEngine(); keyPage = false; typed = "" }
    func saveKey() { let k = typed.trimmingCharacters(in: .whitespacesAndNewlines); if !k.isEmpty { askKey(.tryIt, k) } }
    func removeKey() { if keyThere { askKey(.remove) } }
    private func askKey(_ a: Asked, _ k: String = "") {
        guard eng == nil else { return }
        asked = a; key = .asking
        guard begin() else { key = .failed; return }
        switch a {
        case .look: order("key", "discogs")
        case .tryIt: order("try", "discogs", k)
        case .remove: order("key", "discogs", "")
        }
    }
    private func keyEnded(_ ok: Bool, _ why: String) {
        stopEngine()
        if why == "key-refused" { key = .refused }
        else if asked == .remove { if ok { keyThere = false }; key = ok ? .none : .failed }
        else if why == "no-key" { keyThere = false; key = .none }
        else if ok || why == "busy" { keyThere = true; key = !ok ? .unsure : asked == .tryIt ? .good : .kept }
        else { key = .failed }
        if asked == .tryIt, key != .failed { typed = "" }
    }

    // MARK: the engine

    private func begin(_ exe: URL? = nil) -> Bool {
        eng = MetaEngine(exe ?? self.exe) { [weak self] f, body in self?.hear(f, body) }
        waiting = 0; stopping = false
        root = folder
        if let p = realpath(folder, nil) { root = String(cString: p); free(p) }   // it answers with the folder's real path
        return eng != nil
    }
    private func order(_ a: String, _ b: String? = nil, _ c: String? = nil) {
        let sent = c != nil ? eng?.send(a, b ?? "", c!) : b != nil ? eng?.send(a, b!) : eng?.send(a)
        if sent == true { waiting += 1 }
    }
    // The engine's `covers` are only the albums without any cover; its `use` would write into songs. So these two are the player's own, and count as orders.
    private func findCopies() {
        let e = eng, all = albums().filter { ($0.folder + "/").hasPrefix(root + "/") }
        waiting += 1
        finding = Task {
            let found = await Self.aside { CoverCopy.lacking(all) }
            guard let e, eng === e else { return }   // the window is closed
            for c in found { var i = Item(id: -1 - items.count); i.head = c.title; i.sub = c.artist; i.folder = c.folder; i.found = true; i.copy = c; add(i) }
            ended(true, "copies", "")
        }
    }
    private func save(_ copies: [CoverCopy]) {
        if copies.isEmpty { return }
        let e = eng; var bad = 0
        waiting += 1
        Task {
            // Nobody is told: the covers look as before, and the library sees the new dates of the folders at its next look.
            for c in copies where !stopping && eng === e { if await Self.aside({ c.save() }) { done += 1; say("\(done) saved") } else { bad += 1 } }
            guard let e, eng === e else { return }
            if bad > 0 { keepNote = true; note = "\(bad) cover\(bad == 1 ? "" : "s") couldn't be saved beside the songs. Is the folder write-protected?" }
            ended(true, "copies", "")
        }
    }
    /// Not on one of Swift's few threads: a NAS can take long.
    private nonisolated static func aside<R: Sendable>(_ job: @escaping @Sendable () -> R) async -> R { await withCheckedContinuation { c in DispatchQueue.global(qos: .userInitiated).async { c.resume(returning: autoreleasepool { job() }) } } }
    private func stopEngine() { finding?.cancel(); eng?.end(); eng = nil; waiting = 0 }
    private func clear() { items = []; place = [:] }
    private func finish(_ title: String, _ more: String) {
        stopEngine()
        if keyPage { key = .failed }
        opened = false; stopping = false; step = nil
        clear()
        head = title; count = more; state = .idle
        if let news { self.news = nil; Cover.forget(); written(Array(news)) }
    }
    private func next(skip: Bool) {
        clear()
        if let step, part + 1 < step.lists.count, !skip || step == .rest { part += 1 }   // its two lists have nothing to do with each other
        else {
            part = 0; done = 0
            var i = (step?.rawValue ?? -1) + 1
            while let s = Step(rawValue: i), !on[i] || !steps.contains(s) { results[i] = "Skipped"; i += 1 }
            guard let s = Step(rawValue: i) else { finish("Finished", ""); return }
            step = s
        }
        guard let step else { return }
        head = step.name; count = "Reading the folder"
        if !keepNote { note = "" }
        keepNote = false; archive = ""; closed = 0; waiting = 0
        if !opened { if quick { order("open", folder, "quick") } else { order("open", folder) } }
        order(list)
        if step == .covers { order("search", "musicbrainz"); findCopies() }
        state = .looking
    }

    private func relative(_ p: String) -> String { p.hasPrefix(root + "/") ? String(p.dropFirst(root.count + 1)) : p }
    private func name(_ p: String) -> String { (p as NSString).lastPathComponent }
    private func songs(_ n: Int) -> String { "\(n) song\(n == 1 ? "" : "s")" }
    private func size(_ bytes: String) -> String { String(format: "%.1f MB", (Double(bytes) ?? 0) / 1e6) }
    private func add(_ i: Item) { if let at = place[i.id] { items[at] = i } else { place[i.id] = items.count; items.append(i) } }
    private func changed(_ folders: String...) { news = (news ?? []).union(folders.filter { !$0.isEmpty }) }
    private static let gaps = "Not everything was checked"
    private func say(_ s: String) { if let step, results[step.rawValue] != Self.gaps || stopping { results[step.rawValue] = s } }   // what a later list did doesn't hide that

    private func hear(_ f: [String], _ body: Data?) {
        guard eng != nil else { return }
        guard let what = f.first else { finish("ETA Meta stopped", "There was a problem. Press Start to try again"); return }
        func n(_ i: Int) -> Int { i < f.count ? Int(f[i]) ?? 0 : 0 }
        func t(_ i: Int) -> String { i < f.count ? f[i] : "" }
        var i = Item(id: n(1))
        switch what {
        case "eta-meta": if t(1) != "1" { finish("Different versions", MetaEngine.mismatch(exe)) }
        case "at":
            let of = ["archives": "archives", "files": "files", "folders": "folders checked", "written": "songs written", "songs": "songs read", "moved": "files moved"][t(1)] ?? (t(1) == "albums" ? "albums checked" : "songs compared")
            count = "\(archive)\(t(2)) of \(t(3)) \(of)"
        case "unfinished": keepNote = true; note = "The last change didn't finish. Press Stop, then Undo Last Move."
        case "looks": count = "\(t(2)) of \(t(3)) albums"
        case "again": count = "MusicBrainz is busy. Trying \(t(1)) again\u{2026}"
        case "twice":
            i.songs = n(2); i.head = relative(t(4)); i.sub = "\(songs(i.songs)), \(size(t(3))). Stays in \(relative(t(5)))"
            if t(6) == "quick" { i.doubt = true; i.on = false; i.sub = "Probably the same: only the start and the end were compared. " + i.sub }   // a quick scan; not ticked beforehand
            add(i)
        case "merge":
            i.songs = n(2); i.doubt = !t(3).isEmpty; i.on = !i.doubt   // two editions, perhaps: the user has to tick it
            i.head = "\(t(5)), \(t(4))"
            i.sub = "\(i.songs) file\(i.songs == 1 ? "" : "s") to \(relative(t(6)))"
            if i.doubt { i.sub = (t(3).contains("years") ? "Check this one: the years differ. " : "Check this one: the folder names differ. ") + i.sub }
            add(i)
        case "archive":
            if t(2) == "closed" { closed += 1 }
            guard t(2) == "can" || t(2) == "left-over" else { break }
            i.songs = 1; i.head = relative(t(7))
            if t(2) == "left-over" { i.sub = "You already have all its songs. Only the .zip file moves" }
            else {
                if n(3) > 0 { i.sub = songs(n(3)) + ", " }
                i.sub += size(t(6))
                if n(4) > 0 { i.sub += ", \(n(4)) songs are already there" }
                if n(5) > 0 { i.sub += ", with .zip files inside" }
            }
            add(i)
        case "unpacking": archive = "Archive \(t(1)) of \(t(2)): "
        case "unpacked": changed(); done += 1; say("\(done) unpacked")
        case "not-unpacked": keepNote = true; note = t(3); if done == 0 { say("Not unpacked") }
        case "fix":
            let sure = t(4) == "renumbered"   // the same songs at MusicBrainz, or the files' names agree with it
            i.songs = n(2); i.doubt = !t(4).isEmpty && !sure; i.on = !i.doubt
            i.head = "\(t(6)), \(t(5))"
            i.sub = "\(i.songs) of \(t(3)) songs, in \(relative(t(7)))"; i.folder = t(7)
            if i.doubt { i.sub = (t(4) == "renumbered names" ? "Check this one: the file names have other numbers. " : "Check this one: not every song matches. ") + i.sub }
            if sure { i.sub = "MusicBrainz has these songs with other numbers. " + i.sub }
            add(i)
        case "tag":
            guard place[n(1)] != nil else { break }
            var row = Item(id: -1 - items.count)
            row.under = n(1); row.on = false; row.head = name(t(2))
            var new: [String] = []
            for (k, w) in ["title", "artist", "album"].enumerated() where !t(3 + k).isEmpty { new.append("\(w) “\(t(3 + k))”") }
            for (k, w) in ["number", "year"].enumerated() where n(6 + k) > 0 { new.append("\(w) \(n(6 + k))" + (k == 0 && n(8) > 0 ? " instead of \(n(8))" : "")) }
            row.sub = new.joined(separator: ", ")
            add(row)
        case "wrote": ticked.forEach { changed($0.folder) }; done += n(1); say("\(done) \(step == .rest ? "put right" : "written")")
        case "untagged": keepNote = true; note = "\(name(t(1))) was not changed: \(t(2))"
        case "place":
            i.songs = 1
            let from = relative(t(4)), to = relative(t(5))
            if t(2).hasPrefix("stray") {   // album artist title, and whether the album is here
                i.doubt = t(2) == "stray-mix"; i.on = !i.doubt
                i.head = "\((name(to) as NSString).deletingPathExtension), to \(t(8)), \(t(7))"
                i.sub = (i.doubt ? "Check this one: it is part of a mix. " : "") + (t(6) == "joins" ? "This album lacks it" : "A new album") + ". Its tags and MusicBrainz agree. It is now \(from)"
            } else if t(2) == "album" { i.head = to; i.sub = "\(songs(n(3))), now in \(from)" }
            else {
                let why = ["aside": "Its tags don't say where it belongs. Moves, for you to check, ", "archive": "It is not in an album's folder. Moves ", "cover": "Its album is not here. Moves "][t(2)] ?? ""
                i.head = from; i.sub = why + "to \(to)"
            }
            add(i)
        case "album":
            guard t(2) == "open" else { break }
            i.head = t(5).isEmpty ? name(t(6)) : t(5); i.sub = t(4)
            add(i)
        case "found":
            if let body, let at = place[n(1)] { items[at].found = true; items[at].picture = NSImage(data: body) }
        case "moved": done += n(1); say("\(done) \(step == .rest ? "put right" : "moved")")
        case "saved": changed(t(2)); done += 1; say("\(done) saved")
        case "unmoved": note = t(1)
        case "undone": count = n(1) > 0 ? "\(n(1)) files moved back" : "There was nothing to undo"
        case "done", "failed": ended(what == "done", t(1), t(2))
        default: break
        }
    }
    private func reason(_ r: String) -> String {
        ["busy": "Some songs or albums couldn't be looked up. MusicBrainz is busy, or there is no internet. Try again later.", "no-key": "To search Discogs too, add your own key with the Discogs Key button.",
         "key-refused": "Discogs doesn't accept your key.", "no-folder": "Can't find the folder.", "unread": "Nothing was moved, because some of the folder can't be read.",
         "not-same": "Nothing was moved. A song that the quick scan took for a copy isn't the same. Start again without Quick Scan to see which."][r] ?? "It didn't work (\(r))."
    }
    private func ended(_ ok: Bool, _ o: String, _ why: String) {   // an order did
        if keyPage { keyEnded(ok, why); return }
        if waiting > 0 { waiting -= 1 }
        if o == "open" { opened = ok }
        if o == "move", ok { opened = false; changed() }
        if o == "unpack" || (o == "write" && ok) { opened = false }
        if !ok, !["not-all", "stopped", "not-open"].contains(why), !(why == "not-moved" && !note.isEmpty) { note = reason(why) }
        if waiting > 0 { return }
        if o == "undo" { finish(ok ? "Undone" : stopping ? "Stopped" : "Couldn't undo", ok ? count : stopping ? "Some files may not be back yet. To go on, press Undo Last Move" : ""); return }
        let one = step == .covers || step == .unpack   // what is done stays, one by one; the others do all or nothing
        if stopping {
            say("Stopped")
            finish("Stopped", state != .doing ? "Nothing was changed in this step" : !one && !ok ? "All moved files are back in their place" : "Earlier changes stay")
            return
        }
        if state == .doing {
            if !ok, !one { state = .review } else { next(skip: false) }   // review: all is back; the note says why
            return
        }
        if !opened { finish("It didn't work", note); return }
        if step == .covers {   // those that were found
            items.removeAll { !$0.found }
        } else if writes {       // a Mac's disk lists files in no order
            let under = Dictionary(grouping: items.filter { $0.under != nil }) { $0.under ?? 0 }
            items = items.filter { $0.under == nil }.flatMap { a in [a] + (under[a.id] ?? []).sorted { $0.head.localizedStandardCompare($1.head) == .orderedAscending } }
        }
        place = Dictionary(uniqueKeysWithValues: items.enumerated().map { ($1.id, $0) })
        if items.isEmpty {
            if closed > 0 { say("\(closed) can't be opened") } else if done == 0, !note.isEmpty { say(Self.gaps) }
            else if done == 0, let step, results[step.rawValue].isEmpty { say("Nothing to do") }   // else an earlier list of this step has said more
            next(skip: false)
            return
        }
        count = ""; state = .review
    }
}

// MARK: - How it looks

/// The CD: three pictures, one above the other. Only the disc turns; light and shadow stay where the lamp is.
struct Disc: View {
    @ObservedObject var t: Tidy
    @Environment(\.accessibilityReduceMotion) private var still
    static let side = 191.0
    private static let layers: [CGImage?] = [CD_SHADOW, CD_DISC, CD_SHINE].map { layer in
        let n = Int(side * 2)
        var px = [UInt8](repeating: 0, count: n * n * 4)
        cd_draw(&px, Int32(n), layer)
        guard let data = CGDataProvider(data: Data(px) as CFData) else { return nil }
        return CGImage(width: n, height: n, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: n * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue), provider: data, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
    }
    @ViewBuilder private func layer(_ i: Int) -> some View {
        if let c = Self.layers[i] { Image(decorative: c, scale: 2).resizable().frame(width: Self.side, height: Self.side) }
    }
    var body: some View {
        ZStack {
            layer(0)
            TimelineView(.animation(paused: !t.turns || still)) { time in layer(1).rotationEffect(.degrees(still ? 0 : t.angle(time.date))) }
            layer(2)
        }
        .accessibilityHidden(true)
    }
}

/// An icon of steps.h, in the lines and colours of ETA's logo.
struct StepIcon: View {
    let step: Int   // its place there
    @Environment(\.colorScheme) private var scheme
    private static let shapes: [[Path]] = withUnsafeBytes(of: STEP_ICON) { b in
        b.bindMemory(to: step_icon.self).map { [path($0.line), path($0.faint), path($0.gold)] }
    }
    private static func path(_ s: UnsafePointer<CChar>?) -> Path {
        var p = Path(), w = (s.map { String(cString: $0) } ?? "").split(separator: " ")[...]
        func n() -> Double { Double(w.popFirst() ?? "0") ?? 0 }
        func at() -> CGPoint { let x = n(); return CGPoint(x: x, y: n()) }
        while let c = w.popFirst() {
            switch c {
            case "M": p.move(to: at())
            case "L": p.addLine(to: at())
            case "C": let a = at(), b = at(); p.addCurve(to: at(), control1: a, control2: b)
            case "Z": p.closeSubpath()
            case "O": let m = at(), r = n(); p.addEllipse(in: CGRect(x: m.x - r, y: m.y - r, width: 2 * r, height: 2 * r))
            case "A":
                let m = at(), r = n(), a = n() * .pi / 180, b = n() * .pi / 180
                p.move(to: CGPoint(x: m.x + r * cos(a), y: m.y + r * sin(a)))
                p.addArc(center: m, radius: r, startAngle: .radians(a), endAngle: .radians(b), clockwise: false)
            default: break
            }
        }
        return p
    }
    var body: some View {
        let dark = scheme == .dark, line = dark ? Color(red: 0.78, green: 0.76, blue: 0.96) : Color(red: 0.18, green: 0.165, blue: 0.43)
        let gold = dark ? Color(red: 0.91, green: 0.785, blue: 0.447) : Color(red: 0.79, green: 0.635, blue: 0.247)
        Canvas { c, size in
            c.scaleBy(x: size.width / 48, y: size.height / 48)
            let p = Self.shapes[step]
            func draw(_ p: Path, _ ink: Color, _ wide: Double) { c.stroke(p, with: .color(ink), style: StrokeStyle(lineWidth: wide, lineCap: .round, lineJoin: .round)) }
            draw(p[0], line, 2.6); draw(p[1], line.opacity(0.7), 2.6); draw(p[2], gold, 3)
        }
        .frame(width: 32, height: 32).accessibilityHidden(true)
    }
}

struct TidyView: View {
    @ObservedObject var t: Tidy
    let folders: [String]           // the library's
    @State private var sure = false // undo?
    @FocusState private var inKey: Bool
    @Environment(\.colorScheme) private var scheme
    private let ground: AnyView   // the player's colour
    init(t: Tidy, folders: [String] = [], ground: AnyView = AnyView(Wash(url: nil))) { self.t = t; self.folders = folders; self.ground = ground }
    static func warning(_ s: ColorScheme) -> Color { s == .dark ? Color(red: 1, green: 0.75, blue: 0.3) : Color(red: 0.4, green: 0.16, blue: 0) }   // on the window's colour, whichever it is
    private var warning: Color { Self.warning(scheme) }

    var body: some View {
        Group {
            if t.page == .art { ArtView(a: t.art, folder: t.folder, folders: folderMenu) { t.closePage() } }
            else if t.page == .dates { DatesView(d: t.dates, folder: t.folder, folders: folderMenu) { t.closePage() } } else {
                HStack(spacing: 0) {
                    left.frame(width: 260)
                    Divider().padding(.vertical, 16)
                    Group { if t.keyPage { keyPage } else if !t.items.isEmpty, t.state == .review || t.state == .doing { review } else { steps } }
                        .padding(20).padding(.trailing, 8).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                }
            }
        }
        .background { ground }
        .buttonBorderShape(.capsule)
        .frame(minWidth: 700, minHeight: 500)
        .confirmationDialog("Undo the last move?", isPresented: $sure) { Button("Undo") { t.undo() } } message: { Text("This moves the files from the last move back. It puts back one .zip file at a time.") }
    }

    private var left: some View {
        VStack(spacing: 6) {
            Disc(t: t).padding(.top, 12)
            Text(t.head).font(.title3.weight(.semibold))
            Text(t.state == .review ? "Check the list, then choose" : t.count.isEmpty ? "Nothing changes until you press Start" : t.count)
                .font(.callout).foregroundStyle(.secondary).multilineTextAlignment(.center).monospacedDigit().lineLimit(2, reservesSpace: true)
            if t.state == .idle {
                Text("Warning: you could lose music. Make a backup before you start.").font(.callout.weight(.medium)).foregroundStyle(warning).multilineTextAlignment(.center).fixedSize(horizontal: false, vertical: true).padding(.vertical, 4)
                Button { t.start() } label: { Text("Start").frame(width: 96) }.buttonStyle(Filled(main: true)).controlSize(.large)
                Button { t.start(quick: true) } label: { Text("Quick Scan").frame(width: 96) }.buttonStyle(Filled()).controlSize(.large)
                    .help("Faster on a large library on a network share: duplicates are compared by their start and end only, and shown as probably the same, not ticked. Moving them compares them fully first.")
                Button("Undo Last Move") { sure = true }.buttonStyle(Filled()).disabled(t.folder.isEmpty)
            } else {
                Button { t.stop() } label: { Text(t.stopping ? "Stopping…" : "Stop").frame(width: 96) }.buttonStyle(Filled()).controlSize(.large).disabled(t.stopping)
            }
            if !t.note.isEmpty { Text(t.note).font(.callout).foregroundStyle(warning).multilineTextAlignment(.center).lineLimit(6).padding(.top, 8) }
            Spacer(minLength: 0)
            folderMenu.menuStyle(.borderlessButton)
        }
        .padding(.horizontal, 20).padding(.bottom, 18)
    }
    private var folderMenu: some View {
        Menu {
            ForEach(folders, id: \.self) { f in Button(f) { pick(f) } }
            if !folders.isEmpty { Divider() }
            Button("Another Folder…") { choose() }
        } label: { Label(t.folder.isEmpty ? "Choose a folder" : (t.folder as NSString).lastPathComponent, systemImage: "folder").lineLimit(1) }
            .fixedSize(horizontal: false, vertical: true).disabled(t.state != .idle).help(t.folder)
    }
    private func pick(_ f: String) { t.folder = f; t.startPage() }
    private func choose() {
        let p = NSOpenPanel()
        p.canChooseDirectories = true; p.canChooseFiles = false; p.prompt = "Choose"
        if p.runModal() == .OK, let u = p.url { pick(u.path) }
    }

    private var steps: some View { ScrollView { list.padding(.trailing, 6) }.scrollBounceBehavior(.basedOnSize) }   // all of it fits, but for the smallest window
    private var place: some View { Toggle("", isOn: .constant(false)).toggleStyle(.switch).labelsHidden().hidden() }   // as wide as a switch
    private var list: some View {
        VStack(alignment: .leading, spacing: 14) {
            ForEach(t.steps, id: \.self) { s in
                HStack(spacing: 14) {
                    Toggle(s.name, isOn: Binding(get: { t.on[s.rawValue] }, set: { _ in t.flip(s) })).toggleStyle(.switch).labelsHidden()
                    StepIcon(step: s.icon).opacity(t.on[s.rawValue] ? 1 : 0.45)
                    VStack(alignment: .leading, spacing: 1) {
                        Text(s.name).font(.headline)
                        Text(s.about).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer(minLength: 8)
                    Text(t.step == s && t.state != .idle ? "Looking…" : t.results[s.rawValue]).font(.callout).foregroundStyle(.secondary)
                }
            }
            if t.state == .idle {
                Divider()
                opens("Album Art", "See every album's cover, and pick another one", icon: 0, .art)
                if t.hasDates { opens("Release Dates", "When albums first came out", icon: 1, .dates) }
                if t.online { HStack(spacing: 14) {
                    place; Color.clear.frame(width: 32, height: 1)
                    VStack(alignment: .leading, spacing: 8) {
                        Button("Discogs Key…") { t.openKey() }.buttonStyle(Filled())
                        Text("Fix tags, Covers and To Be Sorted search MusicBrainz. Release Dates also asks Discogs if you add a key. They send only the names of artists and albums, never your music files.")
                            .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                    }
                } }
            }
        }
    }

    /// No step: nothing in it happens by itself.
    private func opens(_ name: String, _ about: String, icon: Int, _ p: Tidy.Page) -> some View {
        HStack(spacing: 14) {
            place
            StepIcon(step: Tidy.Step.rest.rawValue + icon)
            VStack(alignment: .leading, spacing: 1) {
                Text(name).font(.headline)
                Text(about).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            Button("Open") { t.open(p) }.buttonStyle(Filled()).accessibilityLabel("Open \(name)")
        }
    }

    private var title: String {
        switch t.step {
        case .covers:
            let n = t.items.count, inside = t.items.filter { $0.copy != nil }.count
            return "\(n) cover\(n == 1 ? "" : "s") found\(inside == 0 ? "" : ", \(inside) of them inside the songs"). Clear the ones that are wrong."
        case .fix: return "This adds only what is missing. It keeps the originals."
        case .unpack: return "The music goes to Unsorted/Unpacked. You can sort it next."
        case .doubles: return "You have two copies of these. Nothing is deleted."
        case .merge: return "These folders hold parts of one album. Nothing is overwritten."
        case .rest where t.writes: return "The track numbers of these albums look wrong. The old tags are kept."
        case .rest: return "These songs lost their album. Nothing is overwritten."
        case .sort where t.part == 1: return "The albums of these covers are in another folder"
        case .sort where t.part == 2: return "These folders have no music. They move to Unsorted."
        default: return "Each album moves to its artist's folder. Nothing is overwritten."
        }
    }
    private var verb: String {
        let n = t.ticked.count, files = t.ticked.reduce(0) { $0 + $1.songs }
        if t.writes { return "Write \(files) Song\(files == 1 ? "" : "s")" }
        switch t.step {
        case .covers: return "Save \(n) Cover\(n == 1 ? "" : "s")"
        case .unpack: return "Unpack \(n)"
        case .sort, .rest: return "Move \(n)"
        default: return "Move \(files) File\(files == 1 ? "" : "s")"
        }
    }
    private var review: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text(title).font(.headline)
                Spacer()
                Button(t.allTicked ? "Clear All" : "Select All") { t.tickAll() }.buttonStyle(Filled())
            }
            ScrollView {
                if t.step == .covers {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 124), spacing: 12, alignment: .top)], spacing: 14) { ForEach(t.items) { cover($0) } }
                } else {
                    LazyVStack(alignment: .leading, spacing: 8) { ForEach(t.items) { row($0) } }
                }
            }
            HStack {
                Spacer()
                Button(t.ticked.isEmpty ? "Go On" : "Skip") { t.skip() }.buttonStyle(Filled())
                if !t.ticked.isEmpty { Button(verb) { t.doIt() }.buttonStyle(Filled(main: true)) }
            }
            .controlSize(.large)
        }
        .disabled(t.state != .review)
    }
    private func box(_ i: Tidy.Item) -> Binding<Bool> { Binding(get: { i.on }, set: { _ in t.tick(i.id) }) }
    @ViewBuilder private func row(_ i: Tidy.Item) -> some View {
        let words = VStack(alignment: .leading, spacing: 1) {
            Text(i.head).font(i.under == nil ? .body.weight(.medium) : .callout).lineLimit(1).truncationMode(.middle)
            Text(i.sub).font(.callout).foregroundStyle(i.doubt ? AnyShapeStyle(warning) : AnyShapeStyle(.secondary)).lineLimit(2)
        }
        if i.under == nil { Toggle(isOn: box(i)) { words.padding(.leading, 6) }.toggleStyle(.checkbox).help(i.sub) }
        else {   // what changes in one song; in the shade when its album isn't ticked
            words.padding(.leading, 12).overlay(alignment: .leading) { Rectangle().fill(.quaternary).frame(width: 2) }.padding(.leading, 30).opacity(t.isOn(i) ? 1 : 0.5)
        }
    }
    private func cover(_ i: Tidy.Item) -> some View {
        Button { t.tick(i.id) } label: {
            VStack(alignment: .leading, spacing: 2) {
                Group { if let p = i.picture { Image(nsImage: p).resizable().scaledToFill() } else if let u = i.copy?.cover { Kept(url: u) } else { Rectangle().fill(.quaternary) } }
                    .frame(width: 124, height: 124).clipShape(RoundedRectangle(cornerRadius: 6)).opacity(i.on ? 1 : 0.35)
                    .overlay(alignment: .topTrailing) { Image(systemName: i.on ? "checkmark.circle.fill" : "circle").symbolRenderingMode(.palette).foregroundStyle(.white, .blue).font(.title3).padding(6) }
                Text(i.head).font(.callout.weight(.medium)).lineLimit(1)
                Text(i.sub).font(.caption).foregroundStyle(.secondary).lineLimit(1)
            }
            .frame(width: 124)
        }
        .buttonStyle(.plain).help(i.folder).accessibilityLabel("\(i.head), \(i.sub)").accessibilityAddTraits(i.on ? .isSelected : [])
    }

    private var says: String {
        switch t.key {
        case .asking: return "One moment…"
        case .none: return "You haven't added a key yet."
        case .kept: return "You have a saved key. A new key replaces it."
        case .good: return "The key works and is saved."
        case .refused: return "Discogs doesn't accept that key. Nothing was changed."
        case .unsure: return "The key is saved, but Discogs can't be reached now to check it."
        case .failed: return "That didn't work. Please try again."
        }
    }
    private var keyPage: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Discogs key").font(.title3.weight(.semibold))
            Text("Release Dates also asks Discogs when an album first came out. It is free, but you need your own key.").foregroundStyle(.secondary)
            Text("1.  Sign in at Discogs and press “Generate new token”.").fontWeight(.medium).padding(.top, 10)
            Button("Open discogs.com") { NSWorkspace.shared.open(URL(string: "https://www.discogs.com/settings/developers")!) }.buttonStyle(Filled())
            Text("2.  Copy the token and paste it here.").fontWeight(.medium).padding(.top, 10)
            SecureField("Token", text: $t.typed).modifier(Paled()).focused($inKey).onSubmit { t.saveKey() }
            HStack {
                Button("Save") { t.saveKey() }.buttonStyle(Filled(main: true)).disabled(t.key == .asking)
                if t.keyThere { Button("Remove Key") { t.removeKey() }.buttonStyle(Filled()) }
                Spacer()
                Button("Back") { t.closeKey() }.buttonStyle(Filled()).keyboardShortcut(.cancelAction)
            }
            .controlSize(.large)
            Text(says).fontWeight(.medium).foregroundStyle(t.key == .refused || t.key == .failed ? AnyShapeStyle(warning) : AnyShapeStyle(.primary)).padding(.top, 6)
            Text("Your Mac saves the key in your keychain and sends it only to Discogs.").font(.callout).foregroundStyle(.secondary)
            DiscogsNotice()
        }
        .frame(maxWidth: 460, alignment: .leading)
        .onAppear { inKey = true }
    }
}

/// What opens it, in the player's menu of folders: a section of its own, with the CD as an outline. Not there without ETA Meta.
struct TidyItem: View {
    let library: MusicLibrary, ground: AnyView
    var body: some View {
        if MetaEngine.here != nil {
            Section {
                Button { TidyWindow.shared.show(library, ground: ground) } label: { Label { Text("Tidy Up Library (Beta)…") } icon: { Image(nsImage: Self.mark) } }.labelStyle(.titleAndIcon)
            }
        }
    }
    /// Drawn on a square of 168.
    static let mark = NSImage(size: NSSize(width: 18, height: 18), flipped: false) { b in
        let dark = NSAppearance.currentDrawing().bestMatch(from: [.aqua, .darkAqua]) == .darkAqua, m = NSPoint(x: b.midX, y: b.midY), one = b.width / 168
        func ring(_ r: Double, _ from: Double, _ to: Double, _ wide: Double, _ ink: NSColor) {
            let p = NSBezierPath()
            p.appendArc(withCenter: m, radius: r * one, startAngle: from, endAngle: to)
            p.lineWidth = wide * one; p.lineCapStyle = .round
            ink.setStroke(); p.stroke()
        }
        let line = dark ? NSColor(srgbRed: 0.78, green: 0.76, blue: 0.96, alpha: 1) : NSColor(srgbRed: 0.18, green: 0.165, blue: 0.43, alpha: 1)
        ring(76, 0, 360, 11, line); ring(20, 0, 360, 11, line)
        ring(48, 18, 72, 12, dark ? NSColor(srgbRed: 0.91, green: 0.785, blue: 0.447, alpha: 1) : NSColor(srgbRed: 0.79, green: 0.635, blue: 0.247, alpha: 1))
        return true
    }
}

/// A cover the library has, from this Mac.
private struct Kept: View {
    let url: URL
    @State private var image: NSImage?
    var body: some View { ZStack { Rectangle().fill(.quaternary); if let image { Image(nsImage: image).resizable().scaledToFill() } }.task { image = await Cover.of(url) } }
}

/// Its window. Closing it stops what runs.
@MainActor final class TidyWindow: NSObject, NSWindowDelegate {
    static let shared = TidyWindow()
    private var window: NSWindow?, tidy: Tidy?, title: AnyCancellable?

    /// rest: a folder to look through with To Be Sorted, once the user presses Start.
    func show(_ library: MusicLibrary, ground: AnyView, rest: String? = nil) {
        if let window { if let rest { tidy?.offer(rest: rest) }; window.makeKeyAndOrderFront(nil); return }
        guard let exe = MetaEngine.here else { return }
        let t = Tidy(exe), folders = library.folders
        t.folder = folders.count == 1 ? folders[0] : ""   // of several, the user chooses
        if let rest { t.offer(rest: rest) }
        t.written = { library.scan(in: $0) }; t.art.library = { library.parts }; t.dates.library = { library.parts }
        t.albums = { library.parts.flatMap { a in Dictionary(a.songs.map { ($0.folder, $0.url) }) { first, _ in first }.map { CoverCopy(folder: $0, title: a.title, artist: a.artist, song: $1, cover: a.look == nil ? nil : a.cover) } } }
        let w = NSWindow(contentViewController: NSHostingController(rootView: TidyView(t: t, folders: folders, ground: ground)))
        w.styleMask.insert(.fullSizeContentView); w.titlebarAppearsTransparent = true
        title = t.$page.sink { [weak w] in w?.title = $0 == .art ? "Album Art" : $0 == .dates ? "Release Dates" : "Tidy Up Library (Beta)"; w?.titleVisibility = $0 == nil ? .visible : .hidden }   // the pages have a heading
        w.isReleasedWhenClosed = false; w.isRestorable = false; w.delegate = self
        w.setContentSize(NSSize(width: 860, height: 630)); w.center()
        window = w; tidy = t
        w.makeKeyAndOrderFront(nil)
    }
    func windowWillClose(_ n: Notification) { tidy?.close(); tidy = nil; window = nil; title = nil }
}
