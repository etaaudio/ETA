// The library as a row of covers to flick through, by colour, by tempo, by both, by genre, by format, by artist or by decade. SPDX-License-Identifier: MIT
import SwiftUI

struct LibraryView: View {
    @ObservedObject var library: MusicLibrary
    /// Play these songs, starting with this one.
    let play: ([URL], Int) -> Void
    /// What to do with files and folders dropped here; without it, the folders join the library.
    var drop: (([URL]) -> Void)?
    /// Told of a folder that was removed from the library, such as to take its songs off a playlist.
    var removed: ((String) -> Void)?
    /// False for a player with a SearchBar in its bar: with LibraryFolders and OrderSlider there too, the covers have the whole height.
    var field = true
    /// A SearchBubble is over the covers: the wheel is its own.
    var covered = false

    @AppStorage("libraryOrder") private var order = Order.tempo
    @State private var found: [Album] = []   // the whole row: what the search finds, in order
    @State private var strip = Strip([], .colour)   // the sections of the whole row: worked out once for each order and library
    @State private var widths: [Double] = []   // of their names
    @State private var shown: [Album] = []   // of these the selected ones, or all
    @State private var at = 0.0            // where the row is: 2.5 is between the third and the fourth cover
    @State private var from: Double?       // where a drag began
    @State private var picks = Set<LibrarySong.ID>()
    @State private var settle: Task<Void, Never>?
    @State private var momentum = Momentum()
    @State private var wheel: Any?
    @State private var clicked: Album?     // the cover of the last click, for a second one
    @State private var over = false
    @State private var under = Set<Album.ID>()   // the covers below the pointer
    @State private var beside = false      // the pointer is over the heading or the names
    @State private var bar = false         // the pointer is over the bar
    @State private var roll: Double?       // while scrolling on the bar: where the bubble is on it, 0 to 1
    @State private var turn = 0            // one more when covers may have changed
    @State private var glow: Glow?         // of the album that plays, once its cover is read
    @State private var ground: Look?       // the window's colour: that of the cover you stopped at, so that nothing flashes while you scroll
    @FocusState private var keys: Bool     // the covers have the arrow keys
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still

    private var query: String { library.query }
    private var middle: Int { min(max(Int(at.rounded()), 0), max(shown.count - 1, 0)) }
    private var album: Album? { shown.indices.contains(middle) ? shown[middle] : nil }
    private var opened: Album? { library.opened.flatMap { id in album?.id == id ? album : library.albums.first { $0.id == id } } }   // shown by itself, with its songs; it stays while you search for others
    private var place: Int { found.firstIndex { $0.id == album?.id } ?? 0 }   // the middle one's in the whole row

    var body: some View {
        VStack(spacing: 0) {
            if field { top }
            if let opened { page(opened).id(opened.cover).transition(.opacity) } else if let album {
                if order != .colour { heading.modifier(Empty(leave: leave, over: $beside)) }
                GeometryReader { g in row(side: min(g.size.height / (order == .colour ? 1.3 : 1.24), g.size.width * 0.4)).frame(width: g.size.width, height: g.size.height) }
                    .frame(minHeight: 150)
                about(album).frame(maxWidth: .infinity).modifier(Empty(leave: leave, over: $beside)).overlay(alignment: .bottomLeading) { if !library.chosen.isEmpty { selection } }
                Shelves(albums: found, order: order, strip: strip, chosen: library.chosen, shelf: order.shelfID(album), middle: place, roll: roll, go: jump) { follow($0) } drag: { library.drag($0, of: found, middle: place) }
                    .frame(height: 34).onHover { bar = $0 }.padding(.horizontal, 28).padding(.top, 14)
                VStack(spacing: 0) {   // the names and the heading take their room from the songs, not from the covers
                    if order.named { ShelfNames(strip: strip, widths: widths, middle: place, go: jump).padding(.horizontal, 28) }
                    songs(album).padding(.horizontal, 14).padding(.top, 8)
                }.frame(minHeight: order.named ? 92 : 70, idealHeight: order == .colour ? 170 : 134, maxHeight: order == .colour ? 190 : 154)
            } else { empty.frame(maxWidth: .infinity, maxHeight: .infinity).modifier(Empty(leave: leave, over: $beside)) }
        }
        // Escape: first what lies over the covers, then the open album, then the search. One button: with one for each, SwiftUI loses the key as they change places.
        .background { if opened != nil || !query.isEmpty { Button("Back") { if opened != nil { close() } else { library.leave() } }.keyboardShortcut(.cancelAction).disabled(covered).opacity(0).accessibilityHidden(true) } }
        .onChange(of: !query.isEmpty && !covered && opened == nil && (beside || over && under.isEmpty)) { library.leaving = $1 }
        .background { floor.ignoresSafeArea() }
        .task(id: album?.look) {
            if ground != nil { try? await Task.sleep(for: .seconds(0.3)) }   // the next cover starts this anew
            if !Task.isCancelled, library.front != album?.cover { library.front = album?.cover }
            if !Task.isCancelled, let look = album?.look { withAnimation(still || ground == nil ? nil : .easeInOut(duration: 0.8)) { ground = look } }
        }
        .onReceive(NotificationCenter.default.publisher(for: Cover.changed)) { _ in turn += 1 }
        .task(id: Lit(album: playing, turn: turn, missing: library.missing)) {
            guard let id = playing, let a = library.albums.first(where: { $0.id == id }) else { return }
            let i = await Cover.of(a.cover)?.cgImage(forProposedRect: nil, context: nil, hints: nil)
            if Task.isCancelled { return }
            var main = 2.0, c: [Float] = [0, 0, 0]   // from the picture itself: the library may still have the hue of the cover before
            let has = i.map { eta_glow_second(Look.pixels($0), 24, 24 * 4, 0, &main, &c) } ?? false; if i == nil { main = -1 }
            let new = Glow(of: id, main: main, second: has ? c : nil)
            if new != glow { withAnimation(still ? nil : .easeOut(duration: 0.25)) { glow = new } }
        }
        .onAppear { sort(); wheel = NSEvent.addLocalMonitorForEvents(matching: [.scrollWheel, .leftMouseDown]) { ($0.type == .scrollWheel ? scrolled($0) : twice($0)) ? nil : $0 } }
        .onDisappear { if let wheel { NSEvent.removeMonitor(wheel) }; wheel = nil; library.leaving = false }
        .onChange(of: library.albums) { sort(); turn += 1 }
        .onChange(of: order) { sort() }
        .onChange(of: library.query) { sort() }
        .onChange(of: library.asked) { sort() }
        .onChange(of: library.chosen) { sort() }
        .onChange(of: album?.id) { picks = []; near() }
        .dropDestination(for: URL.self) { urls, _ in
            let dirs = urls.filter(\.hasDirectoryPath)
            if let id = library.album(of: urls) { if !dirs.isEmpty { library.add(dirs) }; library.show(id); return true }   // here already: opens
            if let drop { drop(urls); return true }
            library.add(dirs); return !dirs.isEmpty
        }
    }

    /// The colour of the cover you stopped at, deep in dark mode and pale in light mode, as in ETA Player.
    private var floor: Color {
        let hue = ground?.hue, dark = scheme == .dark
        return Color(hue: hue ?? 0, saturation: hue == nil ? 0 : dark ? 0.75 : 0.34, brightness: dark ? (hue == nil ? 0.16 : 0.26) : 0.92)
    }

    /// When the glow is chosen anew: another album plays, a cover changed, or its drive is back.
    private struct Lit: Equatable { let album: Album.ID?, turn: Int, missing: [String] }
    private struct Glow: Equatable { let of: Album.ID, main: Double, second: [Float]? }
    private var playing: Album.ID? { library.now.flatMap { library.album(with: $0.path) } }

    /// The light around the cover that plays: its other colour, or one that stands out from the window's (LibraryCore.h). Unseen until the cover is read.
    private var light: Color.Resolved {
        let back = floor.resolve(in: EnvironmentValues()); var c: [Float] = [0, 0, 0]
        eta_glow_colour(glow?.main ?? -1, glow?.second, [back.red, back.green, back.blue], scheme == .dark, &c)
        return Color.Resolved(red: c[0], green: c[1], blue: c[2], opacity: glow != nil && glow?.of == playing ? 0.6 : 0)
    }

    // MARK: Parts

    private var top: some View {
        HStack(spacing: 12) {
            HStack(spacing: 6) {
                Image(systemName: "magnifyingglass").fontWeight(.semibold)
                TextField("Search", text: $library.query, prompt: Text("Search, or bpm:118-126  color:blue  year:1970-1979")).textFieldStyle(.plain).onExitCommand { library.leave() }
                if !query.isEmpty {
                    Button { library.leave() } label: { Image(systemName: "xmark.circle.fill") }.buttonStyle(.plain).foregroundStyle(library.leaving ? .primary : .secondary).accessibilityLabel("Clear Search")
                }
            }
            .padding(.horizontal, 10).frame(maxWidth: 420, minHeight: 30).background(.primary.opacity(0.08), in: Capsule())
            .help("Type words from titles, artists, albums, genres, composers or file names.\nTo search one field, type its name first: artist: title: album: genre: composer: year: bpm: color: format:\nExamples: artist:\"odalys verne\"  bpm:>140  year:1959  format:44.1")
            OrderSlider(away: opened != nil) { if opened != nil { withAnimation(still ? nil : .easeOut(duration: 0.2)) { library.toCovers() } } }
            EditionsButton(on: $library.editions)
            LibraryFolders(library: library, removed: removed).menuStyle(.borderlessButton).fixedSize()
            Spacer(minLength: 0)
        }.padding(.horizontal, 28).padding(.vertical, 12)
    }

    private func row(side: CGFloat) -> some View {
        Covers(at: at, floor: floor.resolve(in: EnvironmentValues()), glow: light, albums: shown, side: side, flat: still, lit: playing, sharp: 5, hover: { if $1 { under.insert($0) } else { under.remove($0) } }) { i in clicked = shown[i]; if i == middle { open() } else { go(Double(i)) } }
            .frame(maxWidth: .infinity, maxHeight: .infinity).contentShape(Rectangle()).mask { Rectangle().padding(.top, -side * 0.15) }   // the shadows and the glow reach above the row
            .onTapGesture { leave() }   // beside the covers, which have their own
            .onHover { over = $0; if !$0 { under = [] } }
            .gesture(DragGesture(minimumDistance: 4).onChanged {
                let start = from ?? at
                from = start
                go(start - $0.translation.width / (side * 0.3), animated: false)
            }.onEnded {
                go(((from ?? at) - $0.predictedEndTranslation.width / (side * 0.3)).rounded()); from = nil
            })
            .focusable().focused($keys).focusEffectDisabled()
            .onKeyPress(.leftArrow) { go((at - 1).rounded()); return .handled }
            .onKeyPress(.rightArrow) { go((at + 1).rounded()); return .handled }
            .onKeyPress(.home) { go(0); return .handled }
            .onKeyPress(.end) { go(Double(shown.count - 1)); return .handled }
            .onKeyPress(.return) { open(); return .handled }
            .accessibilityElement().accessibilityLabel("Albums").accessibilityValue(album.map { "\($0.title), \($0.artist), \(order.shelf($0)), \(middle + 1) of \(shown.count)" } ?? "")
            .accessibilityAdjustableAction { go((at + ($0 == .increment ? 1 : -1)).rounded()) }
            .accessibilityAction { open() }
    }

    /// The section you are in, large: the genre, the format, the artist's letter or the decade; by tempo or key the album's own.
    private var heading: some View {
        let name = order.keyed ? album.map { a in order == .key ? order.shelf(a) : a.bpm.map { bpm($0, false) } ?? order.shelf(a) } ?? "" : strip.names.first { $0.albums.contains(place) }?.text ?? ""
        return Text(name).font(.system(size: 28, weight: .semibold)).monospacedDigit().lineLimit(1).contentTransition(.opacity).animation(still ? nil : .easeOut(duration: 0.2), value: name)
            .frame(maxWidth: .infinity).frame(height: 38).padding(.horizontal, 28).accessibilityAddTraits(.isHeader)
    }

    /// The name leads to all of the artist's albums.
    private func artist(_ a: Album) -> some View {
        Button(a.artist) { withAnimation(still ? nil : .easeOut(duration: 0.2)) { _ = library.show(artist: a.artist) } }.buttonStyle(.plain).help("Show only this artist")
    }

    private func about(_ a: Album) -> some View {
        VStack(spacing: 2) {
            HStack(spacing: 8) {
                if let n = library.now, library.album(with: n.path) == a.id { sign(n).font(.body) }
                Text(a.title).font(.title2.bold())
            }
            artist(a).font(.title3)
        }.lineLimit(1).padding(.horizontal, 28)
    }

    private func sign(_ n: MusicLibrary.Now) -> some View { Image(systemName: n.paused ? "pause.fill" : "speaker.wave.2.fill").accessibilityLabel(n.paused ? "Paused" : "Playing") }

    /// By tempo or key its key, then its sample rate and its cover, each with its colour; then genre, tempo and year.
    private func facts(_ a: Album) -> some View {
        HStack(spacing: 6) {
            if order.keyed, let k = a.key { CoverGlass.drop(nil, 11, own: CoverGlass.key(a)); Text("≈ " + Camelot.name(k)); Text("·") }
            if let ink = CoverGlass.rate(a) { CoverGlass.drop(nil, 11, own: ink) }
            if let f = rate(a) { Text(f); Text("·") }
            if a.look?.hue != nil { CoverGlass.drop(a.look, 11) }
            Text(line(a))
        }.foregroundStyle(.secondary).monospacedDigit()
    }

    /// By format all of it, else only the rate, where that has a colour.
    private func rate(_ a: Album) -> String? {
        if !order.rated { return SoundFormat.tint(a.section) == nil ? nil : a.section }
        return (a.format.isEmpty ? "No format" : a.format) + (a.section == a.kind ? "" : " · " + a.kind)
    }

    private func line(_ a: Album) -> String {
        let all = [a.genre.isEmpty ? order == .genre || order == .both ? "No genre" : nil : a.genre, a.bpm.map { bpm($0, a.heard) } ?? "No tempo", a.look?.name, order == .date ? a.released ?? "No date" : a.year.map(String.init)]
        return all.compactMap { $0 }.joined(separator: " · ")
    }

    /// An open album, as ETA Player's playlist shows one. A click beside it goes back to the covers.
    private func page(_ a: Album) -> some View {
        songs(a, large: true)
            .overlay { Beside(click: close).ignoresSafeArea(edges: .bottom) }
    }

    private func header(_ a: Album) -> some View {
        HStack(spacing: 32) {
            PageCover(album: a, library: library)
            VStack(alignment: .leading, spacing: 4) {
                Group {
                    Text(a.title).font(.system(size: 28, weight: .bold)).lineLimit(3)
                    artist(a).font(.system(size: 24)).lineLimit(1)
                    facts(a).font(.callout.weight(.semibold)).lineLimit(1)
                }.onTapGesture {}
                Button { playSongs(a, 0) } label: {
                    Label("Play", systemImage: "play.fill").font(.title3.weight(.semibold))
                        .foregroundStyle(scheme == .dark ? .black : .white).frame(width: 130, height: 36).background(.primary, in: Capsule())
                }.buttonStyle(.plain).padding(.top, 24)
            }
            Spacer(minLength: 0)
        }.padding(.horizontal, 28).padding(.vertical, 16).contentShape(Rectangle()).onTapGesture { close() }
    }

    private var selection: some View {
        HStack(spacing: 6) {
            Text("\(shown.count.formatted()) of \(found.count.formatted()) albums").monospacedDigit()
            Button { library.picked = album?.id; library.chosen = [] } label: { Image(systemName: "xmark.circle.fill") }.buttonStyle(.plain).accessibilityLabel("Clear Selection")
        }.font(.callout).foregroundStyle(.secondary).padding(.leading, 28)
    }

    private func bpm(_ b: Double, _ heard: Bool) -> String { "\(heard ? "≈ " : "")\(Int(b.rounded())) BPM" }

    private func songs(_ a: Album, large: Bool = false) -> some View {
        let fit = Set(Search(query).matches(in: [a]).first?.songs.map(\.id) ?? [])
        let playing = library.now.flatMap { library.listed($0.path, in: a) }
        return ScrollViewReader { to in List(selection: $picks) {
            if large { header(a).listRowSeparator(.hidden).selectionDisabled().listRowInsets(EdgeInsets()) }
            ForEach(Array(a.songs.enumerated()), id: \.element.id) { i, s in
                if a.versions.count > 1, a.versions.contains(i) {   // the same songs in several formats
                    Text(a.heading(i)).font(.callout.weight(.semibold)).foregroundStyle(.secondary).padding(.top, i == 0 ? 0 : 14)
                        .listRowSeparator(.hidden).selectionDisabled().listRowInsets(large ? EdgeInsets(top: 0, leading: 28, bottom: 0, trailing: 28) : nil)
                }
                let now = playing == s.path
                HStack(spacing: 14) {
                    Group { if now, let n = library.now { sign(n) } else { Text("\(s.track ?? i + 1)").foregroundStyle(.secondary) } }.frame(width: 26, alignment: .trailing)
                    Text(s.title).fontWeight(now ? .semibold : .regular).frame(maxWidth: .infinity, alignment: .leading)
                    if s.artist != a.artist { Text(s.artist).foregroundStyle(.secondary).frame(maxWidth: 220, alignment: .leading) }
                    Text(s.bpm.map { bpm($0, s.heard) } ?? "").foregroundStyle(.secondary).frame(width: 80, alignment: .trailing)
                    Text(s.seconds > 0 ? Duration.seconds(s.seconds).formatted(.time(pattern: .minuteSecond)) : "").foregroundStyle(.secondary).frame(width: 52, alignment: .trailing)
                }.lineLimit(1).monospacedDigit().opacity(fit.isEmpty || fit.contains(s.id) ? 1 : 0.4).frame(minHeight: large ? 42 : nil).listRowInsets(large ? EdgeInsets(top: 0, leading: 28, bottom: 0, trailing: 28) : nil)
            }
            if large {
                Text("\(a.songs.count) song\(a.songs.count == 1 ? "" : "s"), \(Int(a.songs.map(\.seconds).reduce(0, +) / 60)) minutes").onTapGesture {}
                    .foregroundStyle(.secondary).padding(.horizontal, 28).padding(.vertical, 16).frame(maxWidth: .infinity, alignment: .leading)
                    .contentShape(Rectangle()).onTapGesture { close() }.listRowSeparator(.hidden).selectionDisabled().listRowInsets(EdgeInsets())
            }
        }
        .listStyle(.inset).scrollContentBackground(.hidden)
        .contextMenu(forSelectionType: LibrarySong.ID.self) { ids in if !ids.isEmpty { Button("Play") { playSong(a, ids) } } } primaryAction: { playSong(a, $0) }
        .onAppear { if large { seek(to) } }
        .onChange(of: library.asked) { if large { seek(to) } }
        }
    }

    /// To the song that was asked for, once the list is there.
    private func seek(_ to: ScrollViewProxy) {
        guard let s = library.sought else { return }
        library.sought = nil
        Task { to.scrollTo(s, anchor: .center) }   // not just to the edge: the player floats over it
    }

    @ViewBuilder private var empty: some View {
        if library.folders.isEmpty {
            ContentUnavailableView { Label("No music yet", systemImage: "square.stack") } description: { Text("Add the folder your music is in, on this Mac or on a NAS.") } actions: { Button("Add Folder…") { LibraryFolders(library: library).choose() } }
        } else if !query.isEmpty { ContentUnavailableView.search(text: query) } else if let d = library.doing { ProgressView(d) } else {
            ContentUnavailableView("No music found", systemImage: "square.stack", description: Text("The library can show FLAC, ALAC, WAV, AIFF, CAF, DSF and DFF files."))
        }
    }

    // MARK: Moves

    private func go(_ to: Double, animated: Bool = true) {
        let to = min(max(to, 0), Double(max(shown.count - 1, 0)))
        withAnimation(animated && !still ? .spring(duration: 0.45, bounce: 0.1) : nil) { at = to }
        library.picked = album?.id
    }

    /// To this album of the whole row, or the nearest that shows.
    private func jump(_ i: Int) {
        let id = library.nearest(i, in: found)
        if let i = shown.firstIndex(where: { $0.id == id }) { go(Double(i), animated: false) }
    }

    /// To where the bubble is held, between two covers too.
    private func follow(_ x: Double) {
        if library.chosen.isEmpty { go(x, animated: false); return }
        let id = library.nearest(Int(x.rounded()), in: found)
        if let i = shown.firstIndex(where: { $0.id == id }) { go(Double(i), animated: false) }
    }

    /// The second click of a double-click: the first one was for the other view.
    private var again: Bool { NSApp.currentEvent.map { [.leftMouseDown, .leftMouseUp].contains($0.type) && $0.clickCount > 1 } ?? false }

    private func open() {
        guard let album, !again else { return }
        settle?.cancel(); roll = nil; go(at.rounded()); over = false; bar = false
        withAnimation(still ? nil : .easeOut(duration: 0.2)) { library.opened = album.id }
    }

    private func close() {
        if again { return }
        withAnimation(still ? nil : .easeOut(duration: 0.2)) { library.opened = nil }
        Task { keys = true }
    }

    /// A click on empty space.
    private func leave() { if !query.isEmpty, !again { library.leave() } }

    private func sort() {
        let was = middle; under = []
        found = Search(query).albums(in: library.albums, words: library.words, by: order)
        strip = Strip(found, order); widths = ShelfNames.widths(strip)
        shown = library.narrow(found)
        at = Double(shown.firstIndex { $0.id == library.picked } ?? 0)   // not found in this search: the first, and back to it afterwards
        if let f = from { from = f + at - Double(was) }   // a drag goes on from the same album, also while others come in before it
        if library.opened != nil, opened == nil { library.opened = nil }
        near()
    }

    /// Tells the library what is on screen, from the middle out.
    private func near() {
        let near = (max(middle - 9, 0)..<max(min(middle + 10, shown.count), max(middle - 9, 0))).sorted { abs($0 - middle) < abs($1 - middle) }.map { shown[$0] }
        library.near = near.map(\.id); CoverQueue.row.near = near.map(\.cover)
    }

    /// Over the covers, two fingers or a wheel move the row, faster after 20 albums, over the bar the bubble; it comes to rest on a cover.
    private func scrolled(_ e: NSEvent) -> Bool {
        guard over || bar, !covered, opened == nil, let first = shown.first, let last = shown.last else { return false }
        let across = abs(e.scrollingDeltaX) > abs(e.scrollingDeltaY), d = across ? e.scrollingDeltaX : e.scrollingDeltaY
        if bar {
            let ends = [first, last].map { a in strip.at[found.firstIndex { $0.id == a.id } ?? 0] }
            let step = (across && e.isDirectionInvertedFromDevice ? d : -d) * (e.hasPreciseScrollingDeltas ? 1 : 8)   // sideways it goes with the fingers, down is on
            let x = min(max((roll ?? strip.at[place]) + step / max((e.window?.frame.width ?? 900) - 80, 1), ends[0]), ends[1])   // ponytail: as if the bar were as wide as the window, which it is in ETA Player
            roll = x; follow(strip.place(x))
        } else {
            let fine = e.hasPreciseScrollingDeltas, to = at - momentum.step(fine ? d / 70 : d == 0 ? 0 : d > 0 ? 1 : -1, now: e.timestamp)
            go(fine ? to : to.rounded(), animated: !fine)
        }
        settle?.cancel()
        settle = Task { try? await Task.sleep(for: .seconds(0.12)); if !Task.isCancelled { roll = nil; go(at.rounded()) } }
        return true
    }

    /// The second click of a double-click on a cover plays that album. By then the album is open, or its cover on the way to the middle.
    private func twice(_ e: NSEvent) -> Bool {
        defer { clicked = nil }
        guard e.clickCount == 2, let a = clicked else { return false }
        playSongs(a, 0)
        return true
    }

    private func playAlbum() { if let a = album { playSongs(a, 0) } }
    private func playSongs(_ a: Album, _ i: Int) { let v = a.version(of: i); play(a.songs[v].map(\.url), i - v.lowerBound) }
    private func playSong(_ a: Album, _ ids: Set<LibrarySong.ID>) { if let i = a.songs.firstIndex(where: { ids.contains($0.id) }) { playSongs(a, i) } }

}

/// Empty space around the covers: a click there leaves the search.
private struct Empty: ViewModifier {
    let leave: () -> Void
    @Binding var over: Bool
    func body(content: Content) -> some View { content.contentShape(Rectangle()).onTapGesture(perform: leave).onHover { over = $0 }.onDisappear { over = false } }
}

/// The cover on an album's page. A double-click shows all its pictures.
private struct PageCover: View {
    let album: Album, library: MusicLibrary
    @State private var all = false

    var body: some View {
        CoverArt(album: album, side: 230, sharp: true, wait: 0).shadow(color: .black.opacity(0.35), radius: 14, y: 8)
            .onTapGesture(count: 2) { all = true }.onTapGesture {}
            .help("Double-click to see all its pictures").accessibilityElement().accessibilityLabel("Cover").accessibilityAddTraits(.isButton).accessibilityAction { all = true }
            .popover(isPresented: $all, arrowEdge: .trailing) { ArtFlow(album: album, folders: Set(library.parts.flatMap { $0.songs.map(\.folder) })) }
    }
}

/// All the pictures of an album as a small row of covers: a click, a drag, two fingers, a wheel or the arrow keys go through them.
private struct ArtFlow: View {
    let album: Album, folders: Set<String>
    @State private var all: [Art] = []
    @State private var ready = false
    @State private var at = 0.0
    @State private var from: Double?
    @State private var over = false
    @State private var wheel: Any?
    @State private var settle: Task<Void, Never>?
    @FocusState private var keys: Bool
    @Environment(\.accessibilityReduceMotion) private var still
    private var middle: Int { min(max(Int(at.rounded()), 0), max(all.count - 1, 0)) }

    var body: some View {
        VStack(spacing: 10) {
            ZStack {
                if all.isEmpty { if ready { Text("No pictures") } else { ProgressView() } }
                ArtRow(at: at, all: all, side: 250, flat: still) { go(Double($0)) }
            }.frame(width: 640, height: 260).contentShape(Rectangle()).clipped().onHover { over = $0 }
                .gesture(DragGesture(minimumDistance: 4).onChanged { v in if from == nil { from = at }; go(from! - v.translation.width / 100, animated: false) }.onEnded { _ in from = nil; go(at.rounded()) })
            VStack(spacing: 2) {
                Text(all.isEmpty ? " " : all[middle].name).fontWeight(.semibold).lineLimit(1).truncationMode(.middle)
                Text(all.isEmpty ? " " : "\(middle + 1) of \(all.count)").font(.callout).foregroundStyle(.secondary).monospacedDigit()
            }.padding(.horizontal, 20)
        }
        .padding(.vertical, 18).focusable().focusEffectDisabled().focused($keys)
        .onKeyPress(.leftArrow) { go(at.rounded() - 1); return .handled }.onKeyPress(.rightArrow) { go(at.rounded() + 1); return .handled }
        .accessibilityElement(children: .combine).accessibilityAdjustableAction { go(at.rounded() + ($0 == .increment ? 1 : -1)) }
        .onAppear { keys = true; wheel = NSEvent.addLocalMonitorForEvents(matching: .scrollWheel) { scrolled($0) ? nil : $0 } }
        .onDisappear { if let wheel { NSEvent.removeMonitor(wheel) }; wheel = nil }
        .task {
            let songs = album.songs.map(\.url), folders = folders
            all = await onThread { Art.files(songs, taken: Art.taken(folders)) }
            let more = await Art.inside(songs, files: all)
            if !Task.isCancelled { all += more; ready = true }
        }
    }

    private func go(_ to: Double, animated: Bool = true) {
        withAnimation(animated && !still ? .spring(duration: 0.35, bounce: 0) : nil) { at = min(max(to, 0), Double(max(all.count - 1, 0))) }
    }

    private func scrolled(_ e: NSEvent) -> Bool {
        guard over else { return false }
        let d = abs(e.scrollingDeltaX) > abs(e.scrollingDeltaY) ? e.scrollingDeltaX : e.scrollingDeltaY, fine = e.hasPreciseScrollingDeltas
        go(fine ? at - d / 70 : at.rounded() - (d == 0 ? 0 : d > 0 ? 1 : -1), animated: !fine)
        settle?.cancel()
        settle = Task { try? await Task.sleep(for: .seconds(0.12)); if !Task.isCancelled { go(at.rounded()) } }
        return true
    }
}

private struct ArtRow: View, Animatable {
    var at: Double
    let all: [Art], side: CGFloat, flat: Bool, tap: (Int) -> Void
    var animatableData: Double { get { at } set { at = newValue } }

    var body: some View {
        ZStack {
            ForEach(all.indices.filter { abs(Double($0) - at) < 6 }.map { (i: $0, a: all[$0]) }, id: \.a.id) { i, a in
                ArtPicture(art: a, side: side).onTapGesture { tap(i) }.modifier(Lean(d: Double(i) - at, side: side, flat: flat))
            }
        }
    }
}

/// Whole, as a booklet's pages are wide.
private struct ArtPicture: View {
    let art: Art, side: CGFloat
    @State private var image: CGImage?
    @State private var failed = false

    var body: some View {
        Group {
            if let image { Image(image, scale: 1, label: Text(art.name)).resizable().scaledToFit() }
            else { Rectangle().fill(Color(white: 0.24)).overlay { if failed { Image(systemName: "photo").font(.largeTitle).foregroundStyle(.white.opacity(0.7)) } } }
        }
        .shadow(color: .black.opacity(0.4), radius: 8, y: 3).frame(width: side, height: side).contentShape(Rectangle())
        .task { let a = art; image = await onThread { a.image() }; failed = image == nil }
    }
}

/// The library's folders, to add, read again and remove: for the bar of a player with a SearchBubble, too. A wheel beside it says that the library is busy, the menu with what.
struct LibraryFolders: View {
    @ObservedObject var library: MusicLibrary
    var more: AnyView?   // the app's own part of the menu, below the folders; with it, this is the bar's More menu
    var removed: ((String) -> Void)?

    var body: some View {
        HStack(spacing: 6) {
            if library.doing != nil { ProgressView().controlSize(.small).padding(.leading, 6).help(library.doing ?? "") }
            menu
        }
    }

    private var menu: some View {
        Menu {
            if let d = library.doing { Section { Text(d) } }
            if !library.missing.isEmpty { Section("Can't Be Read Now") { ForEach(away, id: \.self) { Text($0) } } }
            Button("Add Folder…") { choose() }
            Button("Look for Changed Files") { library.scan(everyFile: true) }.disabled(library.folders.isEmpty)
            Button("Read Everything Again") { library.scan(again: true) }.disabled(library.folders.isEmpty)
            if !library.folders.isEmpty { Section("Remove from Library") { ForEach(library.folders, id: \.self) { f in Button(f) { library.remove(f); removed?(f) } } } }
            if let more { more }
        } label: { if more == nil { Label("Folders", systemImage: "folder") } else { Label("More", systemImage: "ellipsis") } }.labelStyle(.iconOnly)   // no warning when a NAS is off: its albums still show
            .help(library.missing.isEmpty ? more == nil ? "Music folders" : "Music folders and more" : "Some of this can't be read now: \(away.joined(separator: ", ")). You still see the music found there before.")
    }

    /// The first ones are enough: a folder copied with someone else's permissions has one for each artist.
    private var away: [String] { library.missing.count > 10 ? library.missing.prefix(9) + ["\(library.missing.count - 9) more"] : library.missing }

    func choose() {
        let o = NSOpenPanel()
        o.canChooseFiles = false; o.canChooseDirectories = true; o.allowsMultipleSelection = true; o.prompt = "Add"
        if o.runModal() == .OK { library.add(o.urls) }
    }
}

/// Takes the clicks beside and below an open album's songs, which the list would keep to itself.
struct Beside: NSViewRepresentable {
    let click: () -> Void
    func makeNSView(context: Context) -> Spot { Spot() }
    func updateNSView(_ v: Spot, context: Context) { v.click = click }

    final class Spot: NSView {
        var click: () -> Void = {}
        override func mouseDown(with e: NSEvent) { click() }

        override func hitTest(_ p: NSPoint) -> NSView? {
            guard let e = NSApp.currentEvent, e.type == .leftMouseDown, super.hitTest(p) != nil, let list = sequence(first: self, next: \.superview).lazy.compactMap(Self.list).first else { return nil }
            let q = list.convert(e.locationInWindow, from: nil), row = list.row(at: q)
            if row < 0 { return self }
            guard row == 0 || row == list.numberOfRows - 1, let cell = list.view(atColumn: 0, row: row, makeIfNecessary: false) else { return nil }   // a song
            return cell.bounds.contains(cell.convert(q, from: list)) ? nil : self   // the album and the last line see to their own
        }
        private static func list(in v: NSView) -> NSTableView? { v as? NSTableView ?? v.subviews.lazy.compactMap(list).first }
    }
}
