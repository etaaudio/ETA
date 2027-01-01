// Release Dates, on the screen of Tidy Up Library: finds when each album first came out, and adds that date to the songs the user ticks, beside the year they have. It has
// an ETA Meta of its own, which runs while this shows. Only Search Online and Search Again ask the internet, and only Save Dates writes. SPDX-License-Identifier: MIT
import AppKit
import SwiftUI

// MARK: - What it does

@MainActor final class ReleaseDates: ObservableObject {
    enum State { case off, reading, ready, ended }
    enum Job { case search, save, undo }
    typealias Find = FoundDates.Find
    struct Row: Identifiable {
        let id: Int                 // the engine's number
        let year, artist, title, folder: String, shared: Bool
        var known: Album?           // the same one in the library
        var find = Find()
        var key: String { folder + "\n" + title.lowercased() }   // as Album.ID
        var name: String { title.isEmpty ? (folder as NSString).lastPathComponent : title }
        var check: Bool { find.asked == .found && !find.look.isEmpty || !find.why.isEmpty }
        var canTick: Bool { find.asked == .found }
    }

    @Published private(set) var state = State.off
    @Published private(set) var count = ""
    @Published private(set) var note = "" { didSet { if !note.isEmpty { AccessibilityNotification.Announcement(note).post() } } }
    @Published private(set) var bad = false             // the note is about something that didn't work
    @Published private(set) var rows: [Row] = []        // by artist and title, without those that have a date or can't get one
    @Published private(set) var have = 0
    @Published private(set) var cannot = 0
    @Published private(set) var job: Job?
    @Published private(set) var at: Int?                // the album it is busy with
    @Published private(set) var stopping = false
    @Published private(set) var progress = (done: 0, of: 0, left: "")
    @Published private(set) var saves: [[String]] = []  // the keys of each go of Save Dates; the last one is undone first
    @Published private(set) var cut = false             // a change of before was cut off: Undo is offered
    @Published var shown: Int?                          // the album with its details
    var changed: ([String]) -> Void = { _ in }          // songs in these folders were written to
    var library: () -> [Album] = { [] }
    static var kept = FoundDates.read(file)     // by folder and title
    static var file = URL.applicationSupportDirectory.appending(path: "ETA Library/release-dates.json")
    private var stored = Date()
    private func store() { stored = Date(); FoundDates.write(Self.kept, Self.file) }

    private let exe: URL
    private var eng: MetaEngine?
    private var folder = "", orders: [String] = [], coming: [Row] = [], place: [Int: Int] = [:]
    private var todo: [Int] = [], again: Set<Int> = [], busy = 0, began = Date(), asked = 0, why = "", undone = 0, wrote = 0, not = 0, written: [String] = [], failed = 0

    init(_ exe: URL) { self.exe = exe }

    /// About a second for each album at MusicBrainz, and some for the way.
    static let pace = 1.2
    var open: [Int] { rows.filter { $0.find.asked == .no || $0.find.asked == .busy }.map(\.id) }
    var ticked: [Row] { rows.filter { $0.find.on && $0.canTick } }

    // MARK: buttons

    func start(_ folder: String) {
        close()
        self.folder = folder
        state = .reading; count = "Reading the folder"
        eng = MetaEngine(exe) { [weak self] f, _ in self?.hear(f) }
        order("open", folder); order("dated")
        if orders.count < 2 { finish("ETA Meta didn't start.") }
    }
    func close() {
        if !written.isEmpty { changed(written) }
        if job != nil { store() }
        eng?.end(); eng = nil
        orders = []; rows = []; coming = []; place = [:]; todo = []; written = []; saves = []; job = nil; at = nil; cut = false; stopping = false; shown = nil; note = ""; state = .off
    }
    func tick(_ id: Int) { if job != .save, job != .undo { put(id) { if $0.asked == .found { $0.on.toggle() } } } }
    /// Those that weren't asked for yet; those where a service was busy get another turn at the end.
    func search() {
        guard state == .ready, job == nil, !open.isEmpty else { return }
        begin(.search, open)
    }
    /// One album, with other words. While all are searched, it is the next one.
    func search(_ id: Int, _ artist: String, _ title: String) {
        guard state == .ready, job == nil || job == .search, !stopping else { return }
        put(id) { $0.words = [artist, title]; $0.asked = .no; $0.on = false; $0.why = ""; $0.when = nil }
        if job == nil { begin(.search, [id]) } else { todo.removeAll { $0 == id }; todo.insert(id, at: 0); progress.of = max(progress.of, progress.done + 1 + todo.count) }
    }
    func save() {
        guard state == .ready, job == nil, !ticked.isEmpty else { return }
        saves.append([]); failed = 0
        begin(.save, ticked.map(\.id))
    }
    func undo() {
        guard state == .ready, job == nil else { return }
        if let last = saves.last { let ids = Dictionary(rows.map { ($0.key, $0.id) }) { a, _ in a }; begin(.undo, last.reversed().map { ids[$0] ?? -1 }) } else if cut { begin(.undo, [-1]) }
    }
    /// An undo ends the album it is at first.
    func stop() {
        guard job != nil, !stopping else { return }
        stopping = true
        if job != .undo { _ = eng?.send("stop") }
    }

    // MARK: one album after the other

    private func begin(_ j: Job, _ ids: [Int]) {
        job = j; todo = ids; again = []; busy = 0; asked = 0; began = Date(); stopping = false; say("")
        progress = (0, ids.count, "")
        next()
    }
    private func next() {
        guard let job else { return }
        if stopping || todo.isEmpty { over(job); return }
        let pace = asked < 3 ? Self.pace : Date().timeIntervalSince(began) / Double(asked)
        progress = (max(0, progress.of - todo.count), progress.of, job == .search ? Self.time(pace * Double(todo.count)) : "")
        let id = todo.removeFirst()
        at = id; why = ""; undone = 0; wrote = 0; not = 0; asked += 1
        guard job != .undo else { order("undo", folder); return }
        guard let f = place[id].map({ rows[$0].find }) else { next(); return }
        if job == .save { order("write-released", String(id), f.date) } else if f.words.isEmpty { order("released", String(id)) } else { order("released", String(id), f.words[0], f.words[1]) }
        if orders.isEmpty { finish("ETA Meta stopped. There was a problem.") }
    }
    private func over(_ j: Job, _ wrong: String = "") {
        let stopped = stopping
        store()
        job = nil; at = nil; stopping = false; todo = []
        switch j {
        case .search:
            let late = again.filter { id in place[id].map { rows[$0].find.asked == .busy } ?? false }.count
            if !wrong.isEmpty { say(wrong, bad: true) }
            else if stopped { say("Stopped. Search Online goes on from here.") }
            else if late > 0 { say("\(Self.albums(late)) couldn't be looked up. MusicBrainz or Discogs is busy. Try again later.", bad: true) }
            else if progress.of > 1 { say("Search finished. Check the dates, then save them.") }
        case .save:
            let n = saves.last?.count ?? 0
            if n == 0 { saves.removeLast() }
            say([(stopped ? "Stopped. " : "") + (n == 0 ? "Nothing was saved." : "Saved \(Self.albums(n))."), failed > 0 ? "\(Self.albums(failed)) couldn't be saved. The list says why." : "", wrong].filter { !$0.isEmpty }.joined(separator: " "), bad: failed > 0 || !wrong.isEmpty)
        case .undo:
            if saves.last?.isEmpty == true { saves.removeLast() }
            say(wrong.isEmpty ? stopped ? "Stopped. Undo goes on from here." : "Undone. Your songs are as they were before." : wrong, bad: !wrong.isEmpty)
            order("open", folder); order("dated")   // the engine wants that after an undo
        }
        if !written.isEmpty { changed(written); written = [] }
    }

    // MARK: the engine

    private func order(_ f: String...) {
        let sent: Bool?
        switch f.count { case 1: sent = eng?.send(f[0]); case 2: sent = eng?.send(f[0], f[1]); case 3: sent = eng?.send(f[0], f[1], f[2]); default: sent = eng?.send(f[0], f[1], f[2], f[3]) }
        if sent == true { orders.append(f[0]) }
    }
    private func say(_ s: String, bad: Bool = false) { self.bad = bad; note = s }
    private func finish(_ s: String) { close(); state = .ended; say(s, bad: true) }
    private func put(_ id: Int, _ change: (inout Find) -> Void) {
        guard let i = place[id] else { return }
        change(&rows[i].find)
        Self.kept[rows[i].key] = rows[i].find
    }

    private func hear(_ f: [String]) {
        guard eng != nil else { return }
        guard let what = f.first else { finish("ETA Meta stopped. There was a problem."); return }
        func t(_ i: Int) -> String { i < f.count ? f[i] : "" }
        func n(_ i: Int) -> Int { Int(t(i)) ?? 0 }
        switch what {
        case "eta-meta": if t(1) != "1" { finish(MetaEngine.mismatch(exe)) }
        case "at": if t(1) == "songs" { count = "\(t(2)) of \(t(3)) songs read" }
        case "unfinished": cut = true
        case "dated":
            let key = t(7) + "\n" + t(6).lowercased(), tags = [t(5), t(6), t(2) == "0" ? "" : t(2)]
            let old = Self.kept[key].flatMap { FoundDates.holds($0, tags) ? -($0.when ?? Date()).timeIntervalSinceNow > 5 * 3600 ? FoundDates.own($0) : $0 : nil }
            if old == nil { Self.kept[key] = nil }
            if t(3) == "have", old?.asked != .saved { have += 1; break }
            if t(3) == "no-format" { cannot += 1; break }
            var r = Row(id: n(1), year: t(2) == "0" ? "" : t(2), artist: t(5), title: t(6), folder: t(7), shared: false)
            r.find = old ?? Find()
            if t(3) == "none", r.find.asked == .saved { r.find.asked = .found; r.find.on = true }   // another program took it out, or an undo
            if t(3) == "no-title", r.find.asked == .no, r.find.words.isEmpty { r.find.asked = .nothing; r.find.why = Self.why("no-title") }
            coming.append(r)
        case "first":
            put(n(1)) { g in
                g.date = t(3); g.by = t(4); g.look = t(5).split(separator: ",").map(String.init); g.musicbrainz = t(6); g.discogs = t(7); g.name = t(12); g.page = t(13)
                g.asked = g.date.isEmpty ? .nothing : .found
                g.on = !g.date.isEmpty && g.look.isEmpty
                g.why = ""; g.when = Date()
            }
            if let i = place[n(1)] { let w = rows[i]; put(w.id) { $0.tags = [w.artist, w.title, w.year] } }
        case "untagged": not += 1; if not == 1 { why = "\((t(1) as NSString).lastPathComponent): \(Self.why(t(2)))" }
        case "wrote": wrote = n(1)
        case "unmoved": why = t(1)
        case "undone": undone = n(1)
        case "done", "failed": if !orders.isEmpty { ended(orders.removeFirst(), what == "done" ? "" : t(2)) }
        default: break
        }
    }

    /// No reason: it is done.
    private func ended(_ what: String, _ wrong: String) {
        let id = at ?? -1, i = place[id]
        switch what {
        case "open": if !wrong.isEmpty { finish(Self.why(wrong)) } else { have = 0; cannot = 0; coming = [] }
        case "dated":
            if !wrong.isEmpty { finish(wrong == "unknown" ? "Please update ETA: this version of ETA Meta has no release dates yet." : Self.why(wrong)); return }
            let known = Dictionary(library().map { ($0.id, $0) }) { a, _ in a }
            rows = coming.sorted { a, b in
                let c = a.artist.localizedStandardCompare(b.artist)
                return (c == .orderedSame ? a.title.localizedStandardCompare(b.title) : c) == .orderedAscending
            }
            coming = []
            for i in rows.indices { rows[i].known = known[rows[i].key] }
            place = Dictionary(rows.enumerated().map { ($1.id, $0) }) { a, _ in a }
            state = .ready
        case "released":
            if wrong == "stopped" { break }
            if wrong == "busy", let i, rows[i].find.date.isEmpty {
                put(id) { $0.asked = .busy }
                busy += 1
                if busy == 5 { again.insert(id); over(.search, "MusicBrainz or Discogs is busy, or there is no internet. What was found stays. Try again later."); return }
                if again.insert(id).inserted { todo.append(id) }
            } else {
                busy = 0
                if !wrong.isEmpty, wrong != "busy" { put(id) { $0.asked = .nothing; $0.date = ""; $0.why = Self.why(wrong); $0.when = nil } }
            }
            if Date().timeIntervalSince(stored) > 30 { store() }   // the player may be closed at any time
            next()
            return
        case "write-released":
            if wrong == "stopped" { break }
            guard let i else { break }
            if wrong.isEmpty, wrote > 0 || not == 0 {
                let some = not == 0 ? "" : "\(not) song\(not == 1 ? "" : "s") couldn't be changed. \(why)"
                put(id) { $0.asked = .saved; $0.on = false; $0.why = some }
                saves[saves.count - 1].append(rows[i].key); written.append(rows[i].folder)   // also if every song had it: it is an undo as well
            } else {
                let w = Self.why(why.isEmpty ? wrong : why)
                if wrong == "no-room" { over(.save, w); return }
                failed += 1; put(id) { $0.on = false; $0.why = w }
            }
        case "undo":
            if !wrong.isEmpty || undone == 0 { over(.undo, wrong.isEmpty ? "There was nothing to undo." : "Undo didn't work for “\(i.map { rows[$0].name } ?? "the last change")”, and stopped there. \(Self.why(why.isEmpty ? wrong : why))"); return }
            if saves.isEmpty { cut = false; written.append(folder) } else {
                saves[saves.count - 1].removeLast()
                if let i { put(id) { $0.asked = .found; $0.on = true; $0.why = "" }; written.append(rows[i].folder) }
            }
        default: break
        }
        if job != nil, orders.isEmpty { next() }
    }

    // MARK: words

    static func why(_ r: String) -> String {
        ["no-folder": "Can't find the folder.", "unread": "Some of the folder can't be read.", "no-title": "The files have no artist or album name. Click to type them.",
         "no-format": "This kind of file can't keep the date.", "no-date": "That date can't be right. It must be from 1860 to next year.", "no-room": "There isn't enough room on the disk.", "no-album": "That album isn't there any more.",
         "not-moved": "The files couldn't be changed. Is the disk write-protected?", "key-refused": "Discogs doesn't accept your key."][r] ?? (r.contains(" ") ? r : "It didn't work (\(r)).")   // some are sentences already
    }
    static func look(_ l: [String]) -> String {
        l.map { ["sources": "The two sources disagree", "compilation": "Compilation", "live": "Live album", "match": "Not a sure match", "later": "Later than the year in your files", "changes": "Would replace another date"][$0] ?? "Check this one" }.joined(separator: ". ")
    }
    /// "Feb 4, 1977" of 1977-02-04, as the library writes it.
    static func words(_ date: String) -> String {
        let p = date.split(separator: "-").compactMap { Int32($0) }
        guard let y = p.first else { return date }
        var b = [CChar](repeating: 0, count: 24)
        eta_date_name(y, (p.count > 1 ? p[1] * 100 : 0) + (p.count > 2 ? p[2] : 0), &b)
        return String(cString: b)
    }
    static func albums(_ n: Int) -> String { "\(n.formatted()) album\(n == 1 ? "" : "s")" }
    static func time(_ s: Double) -> String {
        let m = Int((s / 60).rounded())
        return m < 1 ? "less than a minute" : m < 90 ? "about \(m) minute\(m == 1 ? "" : "s")" : "about \(String(format: "%g", (s / 1800).rounded() / 2)) hours"
    }
}

// MARK: - How it looks

struct DatesView<Folders: View>: View {
    @ObservedObject var d: ReleaseDates
    let folder: String, folders: Folders, back: () -> Void
    @State private var some = false // only those to check
    @State private var wide: CGFloat?   // the list without its scroll bar
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        Group {
            switch d.state {
            case .ready: list
            case .reading: TidyMiddle { ProgressView().controlSize(.small); Text(d.count).foregroundStyle(.secondary).monospacedDigit() }
            case .ended: TidyMiddle { says; Button("Try Again") { d.start(folder) } }
            case .off: TidyMiddle { Text("Choose the folder with your music").foregroundStyle(.secondary) }
            }
        }
        .bars {
            TidyTop(title: "Release Dates", folders: folders, back: back) {
                if d.state == .ready { Picker("Show", selection: $some) { Text("All (\(d.rows.count))").tag(false); Text("To Check (\(check.count))").tag(true) }.pickerStyle(.segmented).labelsHidden().fixedSize().padding(.horizontal, 6).modifier(Pilled()) }
            } go: {
                if d.state == .ready {
                    if d.job == .search { Button(d.stopping ? "Stopping…" : "Stop") { d.stop() }.buttonStyle(Filled()).disabled(d.stopping).fixedSize() } else { Button("Search Online") { d.search() }.buttonStyle(Filled()).disabled(d.job != nil || d.open.isEmpty).fixedSize() }
                }
            }.disabled(d.job == .save || d.job == .undo)
            if d.state == .ready { head }
        } foot: { if d.state == .ready { foot } }
    }
    private var check: [ReleaseDates.Row] { d.rows.filter(\.check) }
    private var shown: [ReleaseDates.Row] { some ? check : d.rows }
    private var says: some View { Text(d.note).font(.callout).foregroundStyle(d.bad ? AnyShapeStyle(TidyView.warning(scheme)) : AnyShapeStyle(.primary)).fixedSize(horizontal: false, vertical: true) }

    @ViewBuilder private var head: some View {
        let left = d.open.count
        HStack(alignment: .top, spacing: 14) {
            VStack(alignment: .leading, spacing: 3) {
                Text("Finds when each album first came out, so that a new edition of an old album is in the right decade.").font(.callout)
                Text("Sends artist and album title to MusicBrainz, and to Discogs if you added a key. Never a file.").font(.callout).foregroundStyle(.secondary)
            }
            .fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
            VStack(alignment: .trailing, spacing: 3) {
                Text([d.have > 0 ? "\(ReleaseDates.albums(d.have)) already \(d.have == 1 ? "has" : "have") the date" : "", d.cannot > 0 ? "\(d.cannot) can't keep one" : ""].filter { !$0.isEmpty }.joined(separator: ", "))
                if d.job == nil, left > 0 { Text("To search: \(ReleaseDates.albums(left)), \(ReleaseDates.time(Double(left) * ReleaseDates.pace))") }
            }
            .font(.callout).foregroundStyle(.secondary).multilineTextAlignment(.trailing)
        }
        if !shown.isEmpty {
            HStack(spacing: 12) { Text("Album"); Spacer(); Text("Year now").frame(width: 62, alignment: .leading); Text("First release").frame(width: 122, alignment: .leading) }
                .font(.caption).foregroundStyle(.secondary).frame(width: wide).frame(maxWidth: .infinity, alignment: .leading).padding(.bottom, -8).accessibilityHidden(true)
        }
    }
    @ViewBuilder private var list: some View {
        if shown.isEmpty { TidyMiddle { Text(some ? "Nothing to check" : d.have + d.cannot > 0 ? "No album needs a date" : "No music in this folder").foregroundStyle(.secondary) } } else {
            ScrollView {
                LazyVStack(spacing: 0) {
                    ForEach(shown) { r in
                        Divider()
                        DateRow(row: r, busy: d.at == r.id && d.job != .undo, open: d.shown == r.id, still: d.job == .save || d.job == .undo, tick: { d.tick(r.id) }, press: { d.shown = d.shown == r.id ? nil : r.id }) { d.search(r.id, $0, $1) }
                    }
                }
                .onGeometryChange(for: CGFloat.self) { $0.size.width } action: { wide = $0 }
            }
            .sides(table: true)
        }
    }

    @ViewBuilder private var foot: some View {
        let n = d.ticked.count
        Foot {
            if let j = d.job {
                VStack(alignment: .leading, spacing: 3) {
                    Done(part: Double(d.progress.done) / Double(max(1, d.progress.of))).accessibilityLabel(j == .search ? "Albums looked up" : j == .save ? "Albums saved" : "Albums put back")
                    Text("\(j == .search ? "Looking up" : j == .save ? "Saving" : "Undoing") \((d.progress.done + 1).formatted()) of \(ReleaseDates.albums(d.progress.of))\(d.progress.left.isEmpty ? "" : ", \(d.progress.left) left")").font(.callout).monospacedDigit()
                }
                if j != .search { Button(d.stopping ? "Stopping…" : "Stop") { d.stop() }.buttonStyle(Filled()).disabled(d.stopping) }
            } else {
                VStack(alignment: .leading, spacing: 3) {
                    if !d.note.isEmpty { says } else if d.cut, d.saves.isEmpty { Text("The last change didn't finish. Undo puts your songs back as they were.").font(.callout).foregroundStyle(TidyView.warning(scheme)).fixedSize(horizontal: false, vertical: true) }
                    if n > 0 || d.note.isEmpty { Text(n > 0 ? "Save adds the first release to the files. The year in them stays." : "Click an album for details, or to search again.").font(.callout).fixedSize(horizontal: false, vertical: true) }
                }
                Spacer(minLength: 0)
                if !d.saves.isEmpty || d.cut { Button("Undo") { d.undo() }.buttonStyle(Filled()) }
                Button(n == 0 ? "Save Dates" : "Save \(n.formatted()) Date\(n == 1 ? "" : "s")") { d.save() }.buttonStyle(Filled(main: true)).disabled(n == 0)
            }
        }
    }
}

/// An album of the list: a box to tick, what is there and what was found; open, also how it was found, and another search.
private struct DateRow: View {
    let row: ReleaseDates.Row, busy: Bool, open: Bool, still: Bool, tick: () -> Void, press: () -> Void, search: (String, String) -> Void
    @State private var artist = ""
    @State private var title = ""
    @State private var picture: NSImage?
    @Environment(\.colorScheme) private var scheme
    private var f: ReleaseDates.Find { row.find }
    private var hint: String { f.why.isEmpty ? f.asked == .found ? ReleaseDates.look(f.look) : "" : f.why }
    private var found: String {
        switch f.asked { case .no: return busy ? "Looking…" : "Not looked up yet"; case .busy: return "Service busy"; case .nothing: return "Not found"; default: return ReleaseDates.words(f.date) }
    }
    private var source: String { f.asked == .saved ? "Saved" : f.asked == .found ? Self.name(f.by) : "" }
    private static func name(_ s: String) -> String { ["musicbrainz": "MusicBrainz", "discogs": "Discogs"][s] ?? s }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 10) {
                Toggle("Save the date of \(row.name)", isOn: Binding(get: { f.on }, set: { _ in tick() })).toggleStyle(.checkbox).labelsHidden().disabled(!row.canTick || still)
                Button(action: press) {
                    HStack(spacing: 12) {
                        ZStack { if let picture { Image(nsImage: picture).resizable().scaledToFill() } else { Rectangle().fill(.quaternary); Image(systemName: "music.note").foregroundStyle(.secondary) } }
                            .frame(width: 40, height: 40).clipShape(RoundedRectangle(cornerRadius: 4))
                        VStack(alignment: .leading, spacing: 1) {
                            Text(row.name).fontWeight(.medium).lineLimit(1)
                            if !row.artist.isEmpty { Text(row.artist).font(.callout).foregroundStyle(.secondary).lineLimit(1) }
                            if !hint.isEmpty { Text(hint).font(.callout).foregroundStyle(TidyView.warning(scheme)).fixedSize(horizontal: false, vertical: true) }
                        }
                        Spacer(minLength: 8)
                        Text(row.year.isEmpty ? "None" : row.year).foregroundStyle(.secondary).monospacedDigit().frame(width: 62, alignment: .leading)
                        VStack(alignment: .leading, spacing: 1) {
                            if f.asked == .found || f.asked == .saved { Text(found).fontWeight(.semibold).monospacedDigit(); HStack(spacing: 3) { if f.asked == .saved { Image(systemName: "checkmark") }; Text(source) }.font(.callout).foregroundStyle(.secondary) }
                            else { HStack(spacing: 5) { if busy { ProgressView().controlSize(.mini) }; Text(found) }.font(.callout).foregroundStyle(.secondary) }
                        }
                        .frame(width: 122, alignment: .leading)
                    }
                    .multilineTextAlignment(.leading).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("\(row.name), \(row.artist), year now \(row.year.isEmpty ? "none" : row.year), first release \(found)\(source.isEmpty ? "" : ", \(source)")\(hint.isEmpty ? "" : ". \(hint)")").accessibilityHint(open ? "Hides the details" : "Shows the details")
            }
            if open { details.padding(.leading, 78 + 4) }
        }
        .padding(.vertical, 7)
        .task(id: row.id) {
            if let c = row.known?.cover { picture = await Cover.of(c); return }
            guard (try? await Task.sleep(for: .seconds(0.1))) != nil else { return }   // not for those that rush by
            let r = row
            if let u = await onThread({ ArtCell.song(r.folder, r.title, shared: r.shared) }) { picture = await Cover.of(u) }
        }
        .onChange(of: open, initial: true) { if open { artist = f.words.first ?? row.artist; title = f.words.last ?? row.title } }
    }

    private var details: some View {
        VStack(alignment: .leading, spacing: 6) {
            if f.asked != .no {
                Text(["musicbrainz": f.musicbrainz, "discogs": f.discogs].sorted { $0.key > $1.key }.map { "\(Self.name($0)): \(says($1))" }.joined(separator: "   ")).font(.callout)
                DiscogsPage(page: f.page)
                if !f.name.isEmpty { Text("Found as “\(f.name)”").font(.callout).foregroundStyle(.secondary) }
            }
            HStack(spacing: 8) {
                TextField("Artist", text: $artist).modifier(Paled()).accessibilityLabel("Artist to search for")
                TextField("Album", text: $title).modifier(Paled()).accessibilityLabel("Album to search for")
                Button(f.asked == .no ? "Search" : "Search Again") { search(artist, title) }.buttonStyle(Filled()).disabled(title.isEmpty || still || busy || f.asked == .saved)
            }
            Text("Sends this artist and album title to MusicBrainz, and to Discogs if you added a key. Never a file.").font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            if f.page?.isEmpty == false { DiscogsNotice() }
        }
    }
    private func says(_ s: String) -> String { ["": "not found", "busy": "busy", "no-key": "no key", "key-refused": "doesn't accept your key", "again": "search again to see it"][s] ?? ReleaseDates.words(s) }
}
