// Album Art, on the screen of Tidy Up Library: shows the cover of every album, and lets the user pick another one. It has an ETA Meta of its own, which runs while
// this shows. Only Search Online and the magnifying glass on an album ask the internet, and only Use This Cover writes. SPDX-License-Identifier: MIT
import AppKit
import SwiftUI
import UniformTypeIdentifiers

// MARK: - What it does

@MainActor final class ArtPicker: ObservableObject {
    enum State { case off, reading, ready, ended }
    struct Entry: Identifiable {
        let id: Int                 // the engine's number
        var has: Bool
        let shared: Bool, artist, title, folder: String
        let find: String            // what the search looks through
        var doubt = ""              // why its cover may be wrong: only a hint
        var turn = 0                // one more with every new cover
        var known: Album?           // the same one in the library
        var pictures: Int?          // without a cover: how many it has to choose from; nil: not counted yet
        var first: String?          // the file of the likeliest one, which the grid shows faded
        var key: String { folder + "\n" + title.lowercased() }   // as Album.ID
        var name: String { title.isEmpty ? (folder as NSString).lastPathComponent : title }
    }
    struct Choice: Identifiable {
        let id: Int                 // the engine's number; less than 0: the user's own file
        let kind, from, size: String
        var picture: NSImage?, file: URL?
    }
    private struct Order { let what: String, album: Int, visit: Int, choice: Int }
    private struct Saved { let album: Int, had: Bool, doubt: String }

    var online = true                                   // false: this ETA Meta has no search online
    @Published private(set) var state = State.off
    @Published private(set) var count = ""
    @Published private(set) var note = "" { didSet { if !note.isEmpty { AccessibilityNotification.Announcement(note).post() } } }
    @Published private(set) var bad = false             // the note is about something that didn't work
    @Published private(set) var albums: [Entry] = []    // those that may have a wrong cover first, then those without one
    @Published private(set) var open: Int?              // the album on screen: where in albums
    @Published private(set) var inside: AlbumInside?    // its songs, and what to search for; nil: not read yet
    @Published private(set) var choices: [Choice] = []
    @Published private(set) var present: Int?           // the choice that is the cover now
    @Published var picked: Int?
    @Published private var orders: [Order] = []         // those without an end yet; the first one is at work
    @Published private var saved: [Saved] = []          // the last one is undone first
    @Published private(set) var cut = false            // a change of before was cut off: Undo is offered
    @Published private(set) var tour: CoverTour?        // Pick Covers
    var changed: ([String]) -> Void = { _ in }         // songs in these folders were written to
    var library: () -> [Album] = { [] }

    private let exe: URL
    private var eng: MetaEngine?
    private var folder = "", coming: [Entry] = [], visit = 0, own = 0, had = 0, why = "", undone = 0, checked = false
    private var beside: String?                         // the folder that got the cover, as it couldn't go into the songs
    private var counting: Task<Void, Never>?

    init(_ exe: URL) { self.exe = exe }

    var album: Entry? { open.map { albums[$0] } }
    var looking: Bool { orders.contains { $0.what == "options" && $0.visit == visit } }
    var searching: Bool { orders.contains { $0.what == "options-online" && $0.visit == visit } }
    var checking: Bool { orders.contains { $0.what == "check-art" } }
    var saving: Bool { orders.contains { $0.what.hasPrefix("use") || $0.what == "undo" } }
    var shown: Choice? { choices.first { $0.id == picked } }
    /// Albums without a cover whose pictures aren't counted yet, and those that have some.
    var uncounted: Int { albums.reduce(0) { $0 + (!$1.has && $1.pictures == nil ? 1 : 0) } }
    var choosable: Int { albums.reduce(0) { $0 + (!$1.has && $1.pictures ?? 0 > 0 ? 1 : 0) } }
    var canUse: Bool { !saving && picked != nil && picked != present }
    /// The album whose cover Undo puts back: here only the open one.
    var undoes: Entry? { saved.last.flatMap { s in albums.first { $0.id == s.album } }.flatMap { a in open == nil || album?.id == a.id ? a : nil } }

    // MARK: buttons

    func start(_ folder: String) {
        close()
        self.folder = folder
        state = .reading; count = "Reading the folder"
        eng = MetaEngine(exe) { [weak self] f, body in self?.hear(f, body) }
        order("open", folder); order("arts")
        if orders.count < 2 { finish("ETA Meta didn't start.") }
    }
    func close() {
        eng?.end(); eng = nil
        counting?.cancel(); tour = nil
        visit += 1
        orders = []; saved = []; cut = false; checked = false; albums = []; coming = []; choices = []; open = nil; inside = nil; note = ""; state = .off
    }
    /// online: asks MusicBrainz at once, with the names from the files and folder if the tags don't have them.
    func show(_ id: Int, online: Bool = false) {
        guard state == .ready, !saving, let at = albums.firstIndex(where: { $0.id == id }) else { return }
        away()
        open = at
        order("options", String(id))
        let b = albums[at], known = !b.artist.isEmpty && !b.title.isEmpty
        if online, known { search(Self.query(b.artist), Self.query(b.title)) }
        Task { [visit] in
            var i = await onThread { AlbumInside.read(b.folder, artist: b.artist, title: b.title, shared: b.shared, kinds: LibrarySong.kinds) }
            guard visit == self.visit else { return }
            if b.title.isEmpty { i.others = others(i) }
            inside = i
            if online, !known { search(Self.query(i.artist), Self.query(i.title)) }
        }
    }
    /// Other titles for an album without one: its folder's name, and the albums by the same artist.
    private func others(_ i: AlbumInside) -> [String] {
        let who = Self.plain(i.artist)
        let theirs = who.isEmpty ? [] : albums.filter { Self.plain($0.artist) == who }.map(\.title) + library().filter { Self.plain($0.artist) == who }.map(\.title)
        var seen: Set = ["", Self.plain(i.title)]
        return Array((i.others + theirs).map(Self.query).filter { seen.insert(Self.plain($0)).inserted }.prefix(6))
    }
    /// Pick Covers: one album without a cover after the other, those with the most pictures first. Those without any are left out.
    func pickCovers() {
        guard state == .ready, !saving, uncounted == 0 else { return }
        tour = CoverTour(albums.filter { !$0.has }.map { (id: $0.id, pictures: $0.pictures ?? 0) })
        step()
    }
    func skip() { guard !saving else { return }; tour?.skip(); step() }
    func back() { guard !saving else { return }; tour?.back(); step() }
    func endTour() { guard !saving else { return }; tour = nil; leave() }
    private func step() { if let id = tour?.album { show(id) } else { leave() } }   // at the end: what was done

    func leave() {
        guard !saving else { return }
        away()
        if state == .ready, !checked, !checking { order("check-art") }   // a click on an album had stopped it
    }
    private func away() {
        stop()
        visit += 1
        open = nil; inside = nil; choices = []; present = nil; picked = nil; say("")
    }
    func search(_ artist: String, _ title: String) {
        guard let album, !searching, !saving else { return }
        say(""); had = choices.count
        order("options-online", String(album.id), artist, title)
    }
    func stop() { if looking || searching || checking { _ = eng?.send("stop") } }
    func use() {
        guard canUse, let album, let c = shown else { return }
        stop()   // the search has shown enough
        say(""); beside = nil; why = ""
        if let f = c.file { order("use-file", String(album.id), f.path, choice: c.id) } else { order("use", String(album.id), String(c.id), choice: c.id) }
    }
    func undo() {
        guard undoes != nil || cut && open == nil, !saving else { return }
        stop()
        say(""); undone = 0; why = ""
        order("undo", folder)
    }

    /// The user's own picture joins the others, and is picked. Nothing is written yet.
    func take(_ file: URL) {
        guard open != nil, !saving else { return }
        let here = visit
        Task {
            let (choice, wrong) = await Task.detached { () -> (Choice?, String) in
                guard ((try? file.resourceValues(forKeys: [.fileSizeKey]))?.fileSize ?? 0) <= 20_000_000 else { return (nil, "too-large") }
                guard let d = try? Data(contentsOf: file), let s = CGImageSourceCreateWithData(d as CFData, nil), let type = CGImageSourceGetType(s) as String?,
                      [UTType.jpeg.identifier, UTType.png.identifier].contains(type), let p = CGImageSourceCopyPropertiesAtIndex(s, 0, nil) as? [CFString: Any],
                      let w = p[kCGImagePropertyPixelWidth] as? Int, let h = p[kCGImagePropertyPixelHeight] as? Int else { return (nil, "no-picture") }
                guard w * h <= 50_000_000 else { return (nil, "too-large") }
                guard let i = Cover.small(s, 600) else { return (nil, "no-picture") }
                return (Choice(id: 0, kind: "own", from: file.path, size: Self.size(w, h), picture: i, file: file), "")
            }.value
            guard here == visit, !saving else { return }
            guard let c = choice else { say(Self.reason(wrong), bad: true); return }
            own -= 1; say("")
            choices.insert(Choice(id: own, kind: c.kind, from: c.from, size: c.size, picture: c.picture, file: c.file), at: present == choices.first?.id ? min(1, choices.count) : 0)
            picked = own
        }
    }

    /// The albums that fit, in their order.
    func fits(_ words: String, bare: Bool) -> [Entry] {
        let w = Self.plain(words).split(separator: " ")
        return albums.filter { a in (!bare || !a.has) && w.allSatisfy { a.find.contains($0) } }
    }

    // MARK: the engine

    private func order(_ what: String, _ rest: String..., choice: Int = 0) {
        let l = [what] + rest, sent: Bool?
        switch l.count { case 1: sent = eng?.send(l[0]); case 2: sent = eng?.send(l[0], l[1]); case 3: sent = eng?.send(l[0], l[1], l[2]); default: sent = eng?.send(l[0], l[1], l[2], l[3]) }
        if sent == true { orders.append(Order(what: what, album: open.map { albums[$0].id } ?? -1, visit: visit, choice: choice)) }
    }
    private func say(_ s: String, bad: Bool = false) { self.bad = bad; note = s }
    private func finish(_ s: String) { close(); state = .ended; say(s, bad: true) }

    private func hear(_ f: [String], _ body: Data?) {
        guard eng != nil else { return }
        guard let what = f.first else { finish("ETA Meta stopped. There was a problem."); return }
        func t(_ i: Int) -> String { i < f.count ? f[i] : "" }
        func n(_ i: Int) -> Int { Int(t(i)) ?? 0 }
        switch what {
        case "eta-meta": if t(1) != "1" { finish(MetaEngine.mismatch(exe)) }
        case "at": if t(1) == "songs" { count = "\(t(2)) of \(t(3)) songs read" }
        case "art": coming.append(Entry(id: n(1), has: t(2) != "none", shared: t(2) == "shared", artist: t(4), title: t(5), folder: t(6), find: Self.plain("\(t(4)) \(t(5)) \((t(6) as NSString).lastPathComponent)")))
        case "option":
            guard let o = orders.first, o.visit == visit, let body else { break }   // else it is for the album before
            let id = n(1)
            if t(2) == "now" { present = id }
            choices.append(Choice(id: id, kind: t(2), from: t(3), size: Self.size(n(4), n(5))))
            if picked == nil { picked = present }
            Task { [visit] in
                let i = await Task.detached { Cover.small(CGImageSourceCreateWithData(body as CFData, nil), 600) }.value
                if visit == self.visit, let at = choices.firstIndex(where: { $0.id == id }) { choices[at].picture = i }
            }
        case "saved": if t(3) == "beside" { beside = t(2) }
        case "unsaved": why = t(3)
        case "unfinished": cut = true
        case "doubt": if let at = albums.firstIndex(where: { $0.id == n(1) }) { albums[at].doubt = t(2) }
        case "unmoved": why = t(1)
        case "undone": undone = n(1)
        case "done", "failed": if !orders.isEmpty { ended(orders.removeFirst(), what == "done" ? "" : t(2)) }
        default: break
        }
    }

    /// No reason: it is done.
    private func ended(_ o: Order, _ failed: String) {
        let here = o.visit == visit
        switch o.what {
        case "open": if !failed.isEmpty { finish(Self.reason(failed)) }
        case "arts":
            if !failed.isEmpty { finish(failed == "unknown" ? "Please update ETA: this version of ETA Meta has no album art yet." : Self.reason(failed)); return }
            // After an undo: mostly the same albums with the same numbers, and the page stays.
            let same = Dictionary(coming.map { ($0.id, $0) }) { a, _ in a }
            if state == .ready, coming.count == albums.count, albums.allSatisfy({ same[$0.id]?.key == $0.key }) {
                for i in albums.indices { albums[i].has = same[albums[i].id]!.has }
                coming = []
                if open == nil, !checked { order("check-art") }
                break
            }
            if open != nil { visit += 1; open = nil; inside = nil; choices = [] }
            saved = []
            albums = coming.sorted { a, b in
                if a.has != b.has { return !a.has }
                let c = a.artist.localizedStandardCompare(b.artist)
                return (c == .orderedSame ? a.title.localizedStandardCompare(b.title) : c) == .orderedAscending
            }
            coming = []
            let known = Dictionary(library().map { ($0.id, $0) }) { a, _ in a }
            for i in albums.indices { albums[i].known = known[albums[i].key] }
            state = .ready; tour = nil
            order("check-art")   // from the disk alone
            countPictures()
        case "check-art":   // an older ETA Meta doesn't know it: no marks then
            if failed == "stopped" { break }
            checked = true
            if open == nil { albums = albums.filter { !$0.doubt.isEmpty } + albums.filter { $0.doubt.isEmpty } }
        case "options", "options-online":
            guard here, !saving else { break }
            if o.what == "options" {
                had = choices.count   // a search may be waiting already
                if let open, !albums[open].has { albums[open].pictures = choices.filter { $0.kind == "disk" || $0.kind == "songs" }.count }   // as the engine counts
                if tour != nil, picked == nil, choices.count == 1 { picked = choices[0].id }   // one click uses it
            }
            if o.what == "options-online", failed.isEmpty, choices.count == had {
                say(choices.reduce(0) { $0 + ($1.id < 0 ? 0 : 1) } < 24 ? "Nothing new was found online. Try another artist or title." : "You have 24 pictures, which is the limit. To start again, go back and click the album.")
            }
            else if failed == "stopped" { say("Stopped") }
            else if !failed.isEmpty { say(Self.reason(failed), bad: true) }
        case "use", "use-file":
            if !failed.isEmpty || !why.isEmpty { say(Self.reason(why.isEmpty ? failed : why), bad: true); break }
            guard let at = albums.firstIndex(where: { $0.id == o.album }) else { break }
            saved.append(Saved(album: o.album, had: albums[at].has && !(albums[at].shared && present == nil), doubt: albums[at].doubt))   // "shared" doesn't say whether it has one
            present = o.choice; albums[at].doubt = ""   // the user has looked
            new(at, true)
            let file = beside.map { FileManager.default.fileExists(atPath: $0 + "/cover.jpg") ? "cover.jpg" : "cover.png" }
            say(file.map { "Saved as \($0) in the album's folder. Other apps may still show the picture inside the songs." } ?? "Saved. This is the album's cover now.")
            if tour != nil, o.album == album?.id { tour?.chose(o.album); step() }
        case "undo":
            cut = false
            // The engine wants to open the folder again now, and numbers the pictures anew. Those from the internet are gone: nobody is asked again by itself.
            order("open", folder); order("arts")
            if let album { choices.removeAll { $0.id >= 0 }; present = nil; picked = nil; order("options", String(album.id)) }
            guard failed.isEmpty else { say(Self.reason(why.isEmpty ? failed : why), bad: true); break }
            if saved.isEmpty, undone > 0 { Cover.forget(); changed([folder]); say("Undone. Your songs are as they were before."); break }
            guard let s = saved.popLast(), undone > 0, let at = albums.firstIndex(where: { $0.id == s.album }) else { say("There was nothing to undo."); break }
            new(at, s.had); albums[at].doubt = s.doubt; tour?.undone(s.album)
            say(s.had ? "The old cover is back." : "The album has no cover again, as before.")
        default: break
        }
    }
    /// The disk has another cover for this album.
    private func new(_ at: Int, _ has: Bool) {
        ArtCell.kept.removeObject(forKey: albums[at].key as NSString)
        albums[at].has = has; albums[at].turn += 1
        Cover.forget(albums[at].known?.cover)
        changed([albums[at].folder])
    }

    static func reason(_ r: String) -> String {
        ["busy": "Some covers couldn't be looked up. MusicBrainz is busy, or there is no internet. You can still use the ones here.",
         "no-folder": "Can't find the folder.", "unread": "Some of the folder can't be read.",
         "no-picture": "That isn't a JPEG or PNG picture, or it is damaged.", "too-large": "That picture is too large. The limit is 20 MB and 50 million pixels.",
         "no-title": "First, type a title to search for.", "no-album": "That album isn't there any more.",
         "shared": "Other albums are in the same folder, and would get this cover too. Nothing was changed.",
         "not-saved": "The cover can't be saved. Is the disk full or write-protected? Nothing was changed.",
         "no-room": "The disk is full. Nothing was changed.",
         "not-moved": "The old cover couldn't be put back.",
         "not-shown": "That picture isn't there any more. Go back and click the album again."][r] ?? (r.contains(" ") ? "Nothing was changed. \(r)" : "It didn't work (\(r)).")   // some are sentences already
    }
    /// How many pictures each album without a cover has, three at a time: from a NAS each takes a while. Only the names of files are read, and those of the same size.
    private func countPictures() {
        counting?.cancel()
        let all = albums.map(\.folder), job: @Sendable (Int, String) async -> (Int, [String]) = { id, f in (id, await onThread { AlbumInside.pictures(f, among: all, kinds: LibrarySong.kinds) }) }
        let bare = albums.filter { !$0.has }.map { ($0.id, $0.folder) }
        counting = Task { [weak self] in
            var left = bare[...]
            await withTaskGroup(of: (Int, [String]).self) { g in
                for _ in 0..<3 { if let a = left.popFirst() { g.addTask { await job(a.0, a.1) } } }
                for await (id, files) in g {
                    guard let self, !Task.isCancelled else { g.cancelAll(); return }
                    if let at = self.albums.firstIndex(where: { $0.id == id }) {
                        var b = self.albums[at]   // one change, not two: each draws the grid
                        b.first = files.first
                        if b.pictures == nil { b.pictures = files.count }
                        self.albums[at] = b
                    }
                    if let a = left.popFirst() { g.addTask { await job(a.0, a.1) } }
                }
            }
        }
    }
    /// What MusicBrainz is asked for (art_query.c): without disc numbers, formats, remaster and edition notes.
    nonisolated static func query(_ s: String) -> String { var b = Array(s.utf8CString); art_query(&b); return String(cString: b) }
    nonisolated private static func size(_ w: Int?, _ h: Int?) -> String { w ?? 0 > 0 && h ?? 0 > 0 ? "\(w!) × \(h!)" : "" }
    private static func plain(_ s: String) -> String { s.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: nil) }
}

// MARK: - How it looks

struct ArtView<Folders: View>: View {
    @ObservedObject var a: ArtPicker
    let folder: String, folders: Folders, back: () -> Void
    @State private var words = ""
    @State private var bare = false
    @State private var artist = ""
    @State private var title = ""
    @State private var over = false // a picture is held above it
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        ZStack {
            // It stays while an album is open, and so is where it was.
            all.opacity(a.open == nil ? 1 : 0).disabled(a.open != nil).accessibilityHidden(a.open != nil)
            if let album = a.album { page(album) }
        }
        .onChange(of: a.open) { artist = ArtPicker.query(a.album?.artist ?? ""); title = ArtPicker.query(a.album?.title ?? "") }
        .onChange(of: a.inside) {   // not over what the user has typed
            guard let i = a.inside else { return }
            if artist.isEmpty { artist = ArtPicker.query(i.artist) }
            if title.isEmpty { title = ArtPicker.query(i.title) }
        }
    }

    @ViewBuilder private var says: some View {
        if !a.note.isEmpty { Text(a.note).font(.callout).foregroundStyle(a.bad ? AnyShapeStyle(TidyView.warning(scheme)) : AnyShapeStyle(.primary)).fixedSize(horizontal: false, vertical: true) }
    }

    // MARK: all albums

    private var all: some View {
        Group {
            switch a.state {
            case .ready: if let t = a.tour, t.album == nil { summary(t) } else { grid }
            case .reading: TidyMiddle { ProgressView().controlSize(.small); Text(a.count).foregroundStyle(.secondary).monospacedDigit() }
            case .ended: TidyMiddle { says; Button("Try Again") { a.start(folder) } }
            case .off: TidyMiddle { Text("Choose the folder with your music").foregroundStyle(.secondary) }
            }
        }
        .bars {
            TidyTop(folders: folders, back: back) {} go: {}
            if a.state == .ready {
                HStack(spacing: 12) {
                    Picker("Show", selection: $bare) { Text("All (\(a.albums.count))").tag(false); Text("No Cover (\(a.albums.reduce(0) { $0 + ($1.has ? 0 : 1) }))").tag(true) }.pickerStyle(.segmented).labelsHidden().fixedSize().padding(.horizontal, 6).modifier(Pilled())
                    if a.tour == nil { pick }
                    Spacer(minLength: 0)
                    HStack(spacing: 8) { Image(systemName: "magnifyingglass").fontWeight(.semibold).accessibilityHidden(true); TextField("Search", text: $words, prompt: Text("Artist or album")).textFieldStyle(.plain) }.padding(.horizontal, 14).modifier(Pilled()).frame(maxWidth: 240)
                }
            }
        } foot: { if a.state == .ready { foot } }
    }
    private var grid: some View {
        let some = a.fits(words, bare: bare)
        return Group {
            if some.isEmpty { TidyMiddle { Text(a.albums.isEmpty ? "No music in this folder" : bare && words.isEmpty ? "Every album has a cover" : "No album fits").foregroundStyle(.secondary) } } else {
                ScrollView {
                    Text("Album Art").font(.system(size: 28, weight: .bold)).frame(maxWidth: .infinity, alignment: .leading).padding(.bottom, 10).accessibilityAddTraits(.isHeader)
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 140, maximum: 190), spacing: 16, alignment: .top)], spacing: 16) { ForEach(some) { b in
                        ArtCell(album: b) { a.show(b.id) }.overlay(alignment: .topTrailing) { if a.online { glass(b) } }
                    } }
                }
                .sides()
            }
        }
    }
    private var pick: some View {
        let n = a.uncounted
        return Button { a.pickCovers() } label: {
            HStack(spacing: 6) {
                if n > 0 { ProgressView().controlSize(.mini) } else { Image(systemName: "rectangle.stack").fontWeight(.semibold) }
                Text(n > 0 ? "Counting Pictures…" : "Pick Covers (\(a.choosable))").monospacedDigit()
            }
            .foregroundStyle(scheme == .dark ? .white : .black)   // as Filled: glass makes .primary paler
            .padding(.horizontal, 14).modifier(Pilled()).contentShape(Capsule())
        }
        .buttonStyle(.plain).disabled(n > 0 || a.choosable == 0 || a.saving)
        .help(n > 0 ? "Counting the pictures of \(n) albums without a cover" : "One album without a cover after the other, those with the most pictures first")
    }
    private func summary(_ t: CoverTour) -> some View {
        TidyMiddle {
            Text("Pick Covers is done").font(.title2.weight(.bold)).accessibilityAddTraits(.isHeader)
            Text("\(t.used.count) \(t.used.count == 1 ? "cover" : "covers") chosen, \(t.skipped) skipped.")
            if t.none > 0 { Text("\(t.none) \(t.none == 1 ? "album" : "albums") without a cover \(t.none == 1 ? "has" : "have") no picture on this Mac, so \(t.none == 1 ? "it wasn't" : "they weren't") in Pick Covers.\(a.online ? " The magnifying glass on an album searches online." : "")").foregroundStyle(.secondary) }
            HStack(spacing: 12) { Button("Previous") { a.back() }.buttonStyle(Filled()).disabled(t.ids.isEmpty || a.saving); Button("Done") { a.endTour() }.buttonStyle(Filled(main: true)).disabled(a.saving) }.padding(.top, 6)
        }
    }
    /// Where Tidy Up has its tick.
    private func glass(_ b: ArtPicker.Entry) -> some View {
        Button { a.show(b.id, online: true) } label: {
            Image(systemName: "magnifyingglass.circle.fill").symbolRenderingMode(.palette).foregroundStyle(.white, .blue).font(.title2).padding(6).contentShape(Rectangle())
        }
        .buttonStyle(.plain).disabled(a.saving).help("Search MusicBrainz for this cover. Sends the artist and album title, never a file.").accessibilityLabel("Search MusicBrainz for the cover of \(b.name)")
    }
    private var foot: some View {
        let u = a.open == nil ? a.undoes : nil
        return Foot {
            Group {
                if a.checking, u == nil { ProgressView().controlSize(.small) }
                if !a.note.isEmpty { says }
                else if let u { Text("“\(u.name)” has a new cover.").lineLimit(1) }
                else if a.cut { Text("The last change didn't finish. Undo puts your songs back as they were.").foregroundStyle(TidyView.warning(scheme)) }
                else { Text(a.checking ? "Click an album to see its cover. Looking for covers that may be wrong…" : "Click an album to see its cover, and others to choose from.") }
            }
            .font(.callout).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
            if u != nil || a.cut { Button("Undo") { a.undo() }.buttonStyle(Filled()).disabled(a.saving) }
        }
    }

    // MARK: one album

    private func page(_ album: ArtPicker.Entry) -> some View {
        HStack(alignment: .top, spacing: 24) {
            large(album).frame(width: 220).padding(.leading, 28)
            pictures.safeAreaInset(edge: .bottom, spacing: 0) { if a.online { online.padding(.trailing, 28).padding(.top, 8) } }
        }
        .bars {
            if let t = a.tour { steps(t) } else {
                Button { a.leave() } label: { Label("All Albums", systemImage: "chevron.left").padding(.horizontal, 14).modifier(Pilled()).contentShape(Capsule()) }.buttonStyle(.plain).keyboardShortcut(.cancelAction).disabled(a.saving)
            }
        } foot: {
            Foot {
                Button("Choose File…") { choose() }.buttonStyle(Filled()).disabled(a.saving).padding(.leading, -10)
                if a.saving { ProgressView().controlSize(.small); Text("Saving…").font(.callout) }
                else if a.note.isEmpty, a.tour != nil, a.choices.count == 1, a.picked != nil, a.present == nil { Text("The only picture on this Mac. Use This Cover takes it.").font(.callout) }
                else { says }
                Spacer(minLength: 0)
                if a.undoes != nil { Button("Undo") { a.undo() }.buttonStyle(Filled()).disabled(a.saving) }
                Button("Use This Cover") { a.use() }.buttonStyle(Filled(main: true)).disabled(!a.canUse)
            }
        }
        .contentShape(Rectangle())
        .overlay { if over { RoundedRectangle(cornerRadius: 10).strokeBorder(Color.accentColor, lineWidth: 3).padding(-8).allowsHitTesting(false) } }
        .onDrop(of: [.fileURL, .jpeg, .png], isTargeted: $over, perform: dropped)
    }
    /// Pick Covers, at the top of an album.
    private func steps(_ t: CoverTour) -> some View {
        HStack(spacing: 12) {
            Button { a.endTour() } label: { Label("End", systemImage: "xmark").padding(.horizontal, 14).modifier(Pilled()).contentShape(Capsule()) }.buttonStyle(.plain).keyboardShortcut(.cancelAction).disabled(a.saving)
                .help("Back to all albums. The covers chosen stay.")
            VStack(alignment: .leading, spacing: 5) {
                let n = t.album.flatMap { t.pictures[$0] } ?? 0
                Text("Pick Covers: album \(t.at + 1) of \(t.ids.count), \(n) \(n == 1 ? "picture" : "pictures")").font(.callout.weight(.semibold)).monospacedDigit()
                Done(part: Double(t.at) / Double(max(t.ids.count, 1))).frame(width: 220)
            }
            .accessibilityElement(children: .combine)
            Spacer(minLength: 0)
            Button("Previous") { a.back() }.buttonStyle(Filled()).disabled(t.at == 0 || a.saving)
            Button("Skip") { a.skip() }.buttonStyle(Filled()).disabled(a.saving).help("Leaves this album without a cover for now")
        }
    }
    private func large(_ album: ArtPicker.Entry) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            ArtPicture(picture: a.shown?.picture, sign: 48).aspectRatio(1, contentMode: .fit).shadow(color: .black.opacity(0.35), radius: 14, y: 8).accessibilityHidden(true)
            Text(album.name).font(.title2.weight(.bold)).lineLimit(2).padding(.top, 8).layoutPriority(1)
            let by = album.artist.isEmpty ? a.inside?.artist ?? "" : album.artist
            if !by.isEmpty { Text(by).font(.title3).lineLimit(1).layoutPriority(1) }
            // as it is on the disk, for the user to read the names themselves
            Text(album.folder).font(.caption).foregroundStyle(.secondary).lineLimit(4).fixedSize(horizontal: false, vertical: true).textSelection(.enabled)
                .help("The album's folder. Select it to copy it.").accessibilityLabel("Folder: \(album.folder)")
            Text(a.picked == nil ? a.looking ? "Looking on this Mac…" : "No cover" : a.picked == a.present ? "The cover now" : "Not used yet").font(.headline).padding(.top, 4)
            if let c = a.shown { Text(from(c)).font(.callout).foregroundStyle(.secondary).lineLimit(2).truncationMode(.middle).help(c.from) }
            if !album.doubt.isEmpty, a.picked == a.present {
                Text(["folder": "May be wrong: its folder has another front picture.", "copy": "May be wrong: a copy of this album has another cover."][album.doubt] ?? "May be wrong.").font(.callout).foregroundStyle(TidyView.warning(scheme)).fixedSize(horizontal: false, vertical: true)
            }
            if let i = a.inside, !i.songs.isEmpty { songs(i, album.folder) } else { Spacer(minLength: 0) }
        }
    }
    private func songs(_ i: AlbumInside, _ folder: String) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("\(i.songs.count) \(i.songs.count == 1 ? "song" : "songs") in “\((folder as NSString).lastPathComponent)”").font(.callout.weight(.semibold)).lineLimit(1).truncationMode(.middle).help(folder)
            ScrollView {
                LazyVStack(alignment: .leading, spacing: 5) {
                    ForEach(i.songs) { s in
                        HStack(spacing: 8) {
                            Text(s.name).lineLimit(1).truncationMode(.middle)
                            Spacer(minLength: 0)
                            if s.seconds >= 1 { Text(Duration.seconds(s.seconds), format: .time(pattern: .minuteSecond)).foregroundStyle(.secondary).monospacedDigit() }
                        }
                        .help((s.id as NSString).lastPathComponent).accessibilityElement(children: .combine)
                    }
                }
                .font(.callout)
            }
        }
        .padding(.top, 10)
    }
    private var pictures: some View {
        ScrollView {
            LazyVGrid(columns: [GridItem(.adaptive(minimum: 112, maximum: 150), spacing: 12, alignment: .top)], alignment: .leading, spacing: 14) { ForEach(a.choices) { tile($0) } }.padding(3)
            if a.choices.isEmpty, !a.looking, !a.searching { Text("No picture on this Mac. \(a.online ? "Search online, choose" : "Choose") a file, or drop a picture here.").foregroundStyle(.secondary).frame(maxWidth: 300).multilineTextAlignment(.center).padding(.top, 40).frame(maxWidth: .infinity) }
        }
        .contentMargins(.trailing, 28, for: .scrollContent).frame(maxHeight: .infinity)
    }
    private func tile(_ c: ArtPicker.Choice) -> some View {
        let on = a.picked == c.id, now = a.present == c.id
        return Button { a.picked = c.id } label: {
            VStack(alignment: .leading, spacing: 2) {
                ArtPicture(picture: c.picture, sign: 28).aspectRatio(1, contentMode: .fit)
                    .overlay(alignment: .topLeading) { if now { Pip(text: "Now") } }
                    .overlay { RoundedRectangle(cornerRadius: 8).strokeBorder(Color.accentColor, lineWidth: 3).padding(-3).opacity(on ? 1 : 0) }
                Text(source(c)).font(.callout.weight(.medium)).lineLimit(1).padding(.top, 3)
                Text(from(c)).font(.caption).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                Text(c.size).font(.caption).foregroundStyle(.secondary).monospacedDigit()
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain).disabled(a.saving).help(c.from)
        .accessibilityLabel("\(source(c)), \(from(c)), \(c.size)\(now ? ", the cover now" : "")").accessibilityAddTraits(on ? .isSelected : [])
    }
    private var online: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 8) {
                TextField("Artist", text: $artist).modifier(Paled()).accessibilityLabel("Artist to search for")
                TextField("Album", text: $title).modifier(Paled()).accessibilityLabel("Album to search for")
                if a.searching { ProgressView().controlSize(.small); Button("Stop") { a.stop() }.buttonStyle(Filled()) }
                else { Button("Search Online") { a.search(artist, title) }.buttonStyle(Filled()).keyboardShortcut(.return).disabled(title.isEmpty || a.saving).help("⌘Return") }
            }
            if let i = a.inside, i.guessed {
                Text("The songs' tags are incomplete, so this comes from the names of the files and the folder. Please check it.").font(.callout).fixedSize(horizontal: false, vertical: true)
                if !i.others.isEmpty {
                    ScrollView(.horizontal, showsIndicators: false) {
                        HStack(spacing: 8) {
                            Text("Or is it").font(.callout)
                            ForEach(i.others, id: \.self) { t in Button(t) { title = t }.buttonStyle(Filled()).accessibilityHint("Puts it in as the album to search for") }
                        }
                    }
                }
            }
            Text("Sends this artist and album title to MusicBrainz. Never a file.").font(.callout).fixedSize(horizontal: false, vertical: true)
        }
        .padding(14).modifier(Floating(shape: RoundedRectangle(cornerRadius: 24, style: .continuous)))
    }

    private func source(_ c: ArtPicker.Choice) -> String {
        ["now": "Cover now", "disk": "On this Mac", "songs": "Inside the songs", "musicbrainz": "MusicBrainz", "own": "Your file"][c.kind == "now" && a.present != c.id ? "" : c.kind] ?? "Cover before"
    }
    private func from(_ c: ArtPicker.Choice) -> String { c.from.hasPrefix("/") ? (c.from as NSString).lastPathComponent : c.from }

    private func choose() {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.jpeg, .png]; p.prompt = "Choose"
        if p.runModal() == .OK, let u = p.url { a.take(u) }
    }
    private func dropped(_ all: [NSItemProvider]) -> Bool {
        guard let p = all.first else { return false }
        if p.canLoadObject(ofClass: URL.self) { _ = p.loadObject(ofClass: URL.self) { u, _ in Task { @MainActor in if let u, u.isFileURL { a.take(u) } } }; return true }
        guard let type = [UTType.jpeg, .png].first(where: { p.hasItemConformingToTypeIdentifier($0.identifier) }) else { return false }   // from a browser: a picture without a file
        _ = p.loadDataRepresentation(for: type) { d, _ in
            let u = FileManager.default.temporaryDirectory.appendingPathComponent("Dropped \(UUID().uuidString.prefix(8)).\(type == .png ? "png" : "jpg")")
            if let d, (try? d.write(to: u)) != nil { Task { @MainActor in a.take(u) } }
        }
        return true
    }
}

// MARK: the look, as the player has it

/// A button in the player's look: filled as Play is, or pale as the one beside it.
struct Filled: ButtonStyle {
    var main = false
    func makeBody(configuration: Configuration) -> some View { Face(main: main, c: configuration) }
    private struct Face: View {
        let main: Bool, c: Configuration
        @Environment(\.isEnabled) private var on
        @Environment(\.colorScheme) private var scheme
        var body: some View {
            let ink = scheme == .dark ? Color.white : .black, paper = scheme == .dark ? Color.black : .white   // not .primary, which glass makes paler
            c.label.lineLimit(1).fixedSize().fontWeight(.semibold).foregroundStyle(main ? paper : ink).padding(.horizontal, 16).frame(height: 34)
                .background(ink.opacity(main ? 0.88 : 0.12), in: Capsule()).contentShape(Capsule()).opacity(!on ? 0.4 : c.isPressed ? 0.7 : 1)
        }
    }
}
/// Glass around something at the top, as around the buttons in the player's bar; pale where there is no glass.
struct Pilled: ViewModifier { func body(content: Content) -> some View { if #available(macOS 26, *) { content.modifier(Pill()) } else { content.frame(height: 34).background(.primary.opacity(0.09), in: Capsule()) } } }
/// A field, as that of the player's search.
struct Paled: ViewModifier {
    @Environment(\.colorScheme) private var scheme
    func body(content: Content) -> some View { content.textFieldStyle(.plain).padding(.horizontal, 14).frame(height: 34).background((scheme == .dark ? Color.white : .black).opacity(0.1), in: Capsule()) }
}

extension View {
    /// Below a list or a grid floats a bubble as the player does, and it scrolls through under that. With glass also under what stands at the top.
    func bars(@ViewBuilder top: () -> some View, @ViewBuilder foot: () -> some View) -> some View { modifier(Bars(top: top(), foot: foot())) }
    /// The list reaches to the window's edges, where its scroll bar is. table: what stands above it are words, which the system's harder edge keeps readable.
    func sides(table: Bool = false) -> some View { contentMargins(.horizontal, 28, for: .scrollContent).modifier(Edge(table: table)) }
}
private struct Bars<Top: View, Foot: View>: ViewModifier {
    let top: Top, foot: Foot
    private var head: some View { VStack(alignment: .leading, spacing: 12) { top }.frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, 28).padding(.top, 8).padding(.bottom, 12) }
    private func body(_ c: some View) -> some View {
        c.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            .safeAreaInset(edge: .bottom, spacing: 0) { foot.padding(.horizontal, 28).padding(.top, 8).padding(.bottom, 16) }
    }
    func body(content: Content) -> some View {
        if #available(macOS 26, *) { body(content).safeAreaBar(edge: .top, spacing: 0) { GlassEffectContainer(spacing: 0) { head } } } else { VStack(alignment: .leading, spacing: 0) { head; body(content) } }
    }
}
private struct Edge: ViewModifier { let table: Bool; func body(content: Content) -> some View { if #available(macOS 26, *) { content.scrollEdgeEffectStyle(table ? .hard : .soft, for: .top) } else { content } } }
/// The bubble at the bottom.
struct Foot<Content: View>: View {
    @ViewBuilder let content: Content
    var body: some View { HStack(spacing: 12) { content }.padding(.leading, 26).padding(.trailing, 16).padding(.vertical, 12).frame(maxWidth: .infinity, minHeight: 60).modifier(Floating()) }
}
/// How far it is, as the line of the song in the player.
struct Done: View {
    let part: Double
    @Environment(\.colorScheme) private var scheme
    private var ink: Color { scheme == .dark ? .white : .black }
    var body: some View {
        Capsule().fill(ink.opacity(0.2)).frame(height: 4).overlay { GeometryReader { g in Capsule().fill(ink.opacity(0.75)).frame(width: g.size.width * min(max(part, 0), 1)) } }
            .accessibilityElement().accessibilityValue("\(Int(part * 100)) percent")
    }
}

/// The top of Album Art and of Release Dates, which has its own buttons there. In a narrow window they need the title's place.
struct TidyTop<Folders: View, Show: View, Go: View>: View {
    var title = ""
    let folders: Folders, back: () -> Void
    @ViewBuilder var show: Show
    @ViewBuilder var go: Go
    var body: some View { ViewThatFits(in: .horizontal) { row(title); row("") } }
    private func row(_ title: String) -> some View {
        HStack(spacing: 12) {
            Button(action: back) { Label("Back", systemImage: "chevron.left").padding(.horizontal, 14).modifier(Pilled()).contentShape(Capsule()) }.buttonStyle(.plain)
            if !title.isEmpty { Text(title).font(.title2.weight(.bold)).fixedSize().accessibilityAddTraits(.isHeader) }
            show
            Spacer(minLength: 0)
            go
            folders.menuStyle(.borderlessButton).padding(.horizontal, 12).frame(maxWidth: 200, alignment: .trailing).fixedSize().modifier(Pilled())
        }
    }
}
/// Discogs' terms ask for these two, word for word: the first where the app uses it, the second beside what came from there.
struct DiscogsNotice: View {
    var body: some View { Text("This application uses Discogs' API but is not affiliated with, sponsored or endorsed by Discogs. 'Discogs' is a trademark of Zink Media, LLC.").font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true) }
}
struct DiscogsPage: View {
    let page: String?
    var body: some View { if let page, page.hasPrefix("https://www.discogs.com/"), let u = URL(string: page) { SwiftUI.Link("Data provided by Discogs.", destination: u).font(.callout).help(page) } }
}
/// What stands there instead of a list.
struct TidyMiddle<Content: View>: View {
    @ViewBuilder let content: Content
    var body: some View { VStack(spacing: 10) { content }.multilineTextAlignment(.center).frame(maxWidth: 420).frame(maxWidth: .infinity, maxHeight: .infinity) }
}

/// All of a picture, whatever its shape.
private struct ArtPicture: View {
    let picture: NSImage?, sign: CGFloat
    var body: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 8, style: .continuous).fill(.quaternary)
            if let picture { Image(nsImage: picture).resizable().scaledToFit() } else { Image(systemName: "music.note").font(.system(size: sign)).foregroundStyle(.secondary) }
        }
        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
    }
}

/// Words on a picture.
private struct Pip: View {
    let text: String, sign: String?
    init(text: String, sign: String? = nil) { self.text = text; self.sign = sign }
    var body: some View {
        HStack(spacing: 3) { if let sign { Image(systemName: sign) }; Text(text) }
            .font(.caption.weight(.semibold)).lineLimit(1).padding(.horizontal, 7).padding(.vertical, 2).foregroundStyle(.white).background(.black.opacity(0.65), in: Capsule()).padding(6)
    }
}

/// An album among all: its cover is read when it comes into view. Without one, the first picture it has to choose from shows faded, as nobody has chosen it yet.
struct ArtCell: View {
    let album: ArtPicker.Entry, press: () -> Void
    @State private var picture: NSImage?
    @State private var preview: NSImage?
    private static let queue = CoverQueue()   // for previews, which can be large scans on a NAS
    static let kept: NSCache<NSString, NSImage> = { let c = NSCache<NSString, NSImage>(); c.countLimit = 250; return c }()

    var body: some View {
        Button(action: press) {
            VStack(alignment: .leading, spacing: 2) {
                Color.clear.aspectRatio(1, contentMode: .fit)
                    .overlay {
                        if let picture { Image(nsImage: picture).resizable().scaledToFill() } else {
                            Rectangle().fill(.quaternary)
                            if !album.has, album.pictures ?? 0 > 0, let preview { Image(nsImage: preview).resizable().scaledToFill().opacity(0.45) }
                            else { Image(systemName: "music.note").font(.system(size: 36)).foregroundStyle(.secondary) }
                        }
                    }
                    .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                    .overlay(alignment: .topLeading) {
                        if !album.doubt.isEmpty { Pip(text: "May be wrong", sign: "questionmark.circle") }
                        else if !album.has, let n = album.pictures, n > 0 { Pip(text: "\(n) \(n == 1 ? "picture" : "pictures")", sign: "photo.on.rectangle") }
                    }
                Text(album.name).font(.callout.weight(.medium)).lineLimit(1).padding(.top, 3)
                Text(album.artist).font(.caption).foregroundStyle(.secondary).lineLimit(1)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain).accessibilityLabel("\(album.name), \(album.artist)\(album.has ? "" : ", no cover")\(!album.has && album.pictures ?? 0 > 0 ? ", \(album.pictures!) to choose from" : "")\(album.doubt.isEmpty ? "" : ", may be wrong")")
        .task(id: Shows(turn: album.turn, has: album.has, first: album.first)) {
            if !album.has { picture = nil; await look(); return }
            let a = album, k = a.key as NSString
            if let i = Self.kept.object(forKey: k) { picture = i; return }
            // The library's small one at once, unless it is of the cover before; then a sharper one.
            if a.turn == 0, let c = a.known?.cover, let i = await Cover.of(c) { picture = i }
            guard (try? await Task.sleep(for: .seconds(0.1))) != nil else { return }   // not for those that rush by
            var u = a.known?.pictured
            if u == nil { u = await onThread { Self.song(a.folder, a.title, shared: a.shared) } }
            guard let u, let i = await Cover.large(u, 320) else { if a.turn > 0 { picture = nil }; return }
            if Task.isCancelled { return }
            Self.kept.setObject(i, forKey: k); picture = i
        }
    }

    private struct Shows: Equatable { let turn: Int, has: Bool, first: String? }
    private func look() async {
        guard let f = album.first else { preview = nil; return }
        if let i = Self.kept.object(forKey: f as NSString) { preview = i; return }
        let u = URL(fileURLWithPath: f)
        guard (try? await Task.sleep(for: .seconds(0.1))) != nil, let place = await Self.queue.wait(u) else { return }   // not for those that rush by
        let i = await onThread { Cover.small(CGImageSourceCreateWithURL(u as CFURL, nil), 320) }
        Self.queue.done(place)
        if let i { Self.kept.setObject(i, forKey: f as NSString) }
        if !Task.isCancelled { preview = i }
    }

    /// A song of an album that isn't in the library, which Cover can ask for its picture.
    // ponytail: among many loose songs only the first 60 are looked at; the engine could name a song
    nonisolated static func song(_ folder: String, _ title: String, shared: Bool) -> URL? {
        let found = AlbumInside.files(folder, LibrarySong.kinds)
        return shared ? found.prefix(60).first { SongTags($0)?.album == title } : found.first
    }
}
