// The Mac's library on the phone: the same covers, orders, glass bar and search, and a wheel to turn. SPDX-License-Identifier: MIT
import SwiftUI

struct LibraryScreen: View {
    @ObservedObject var mac: Mac
    @ObservedObject var library: Library
    @AppStorage("libraryOrder") private var order = Order.tempo   // as OrderSlider has it
    @AppStorage("home") private var home = ""
    @State private var query = ""
    @State private var found: [Album] = []   // the whole row: what the search finds, in order
    @State private var strip = Strip([], .colour)   // its sections, always set with it
    @State private var widths: [Double] = []   // of the sections' names
    @State private var plays: Album?         // the one with the song that plays, or played last
    @State private var chosen: Set<Album.ID> = []
    @State private var at = 0.0              // where the row is: 2.5 is between the third and the fourth cover
    @State private var from: Double?         // where a drag began
    @State private var picked: Album.ID?     // stays in the middle when the order changes
    @State private var opened: Album.ID?
    @State private var pick: Double?         // in an open album: the song the wheel is at; none: the one that plays
    @State private var fast = false
    @State private var finding = false
    @State private var radio = false
    @State private var playing = false
    @State private var away = false          // a song was chosen, but the Mac isn't there
    @Environment(\.accessibilityReduceMotion) private var still
    @Environment(\.self) private var environment

    private var shown: [Album] { chosen.isEmpty ? found : found.filter { chosen.contains($0.id) } }
    private func middle(_ row: [Album]) -> Int { min(max(Int(at.rounded()), 0), max(row.count - 1, 0)) }

    var body: some View {
        let row = shown, i = middle(row), album = row.indices.contains(i) ? row[i] : nil
        GeometryReader { g in
            let wide = g.size.width > g.size.height   // on its side: no wheel, the covers have the whole width
            VStack(spacing: 0) {
                top(row, wide, g.size.width); stage(row, i, album, wide, tall: g.size.height > 700)
                if !wide {
                    if let album { controls(row, album).frame(height: 208).padding(.top, 10) }
                    if !told(album) || mac.now.trouble != nil { bar.padding(.horizontal, 12).padding(.top, 12) }
                }
            }.frame(maxWidth: wide ? .infinity : 520)
            .padding(.top, 6).padding(.bottom, 4).frame(width: g.size.width, height: g.size.height)
        }
        .background { floor(album).ignoresSafeArea().animation(still ? nil : .easeInOut(duration: 0.5), value: album?.id) }
        .sensoryFeedback(.selection, trigger: pick.map { Int($0.rounded()) } ?? i)
        .sensoryFeedback(.impact, trigger: album.map(order.shelf))
        .onAppear { sort() }
        .onChange(of: [now.title, now.artist, now.album, source.rawValue], initial: true) { find() }
        .onChange(of: library.albums) { old, new in pick = nil; stay(old, new); sort(); find() }.onChange(of: order) { sort() }.onChange(of: query) { sort() }
        .sheet(isPresented: $playing) { Player(mac: mac, show: show) }
        .alert(mac.lost?.title ?? "Looking for Your Mac", isPresented: $away) { Button("OK") {} } message: { Text(mac.lost?.advice ?? "This music is on your Mac. Open ETA Player there, on the same network.") }
        .sheet(isPresented: $finding) { Finder(library: library, query: $query, add: { mac.add($0, $1) }) { a in finding = false; show(a.id) } }
        .sheet(isPresented: $radio) { RadioScreen(mac: mac) }
    }

    /// Six orders of 46 points fit beside two buttons on an iPhone 414 wide; on a smaller one they are narrower. An empty row has nothing to sort.
    @ViewBuilder private func top(_ row: [Album], _ wide: Bool, _ width: CGFloat) -> some View {
        HStack(spacing: 8) { if wide || !row.isEmpty { OrderSlider(h: 36, w: wide ? 46 : min(46, (width - 138) / 6)).font(.caption).lineLimit(1).minimumScaleFactor(0.8); EditionsButton(on: $library.editions) }; if wide { bar } else { Spacer(minLength: 0) }; if wide || row.isEmpty { round("iphone", "Apple Music on This iPhone", toPhone) }; round("radio", "Radio") { radio = true; mac.press(.stations) }; round("magnifyingglass", "Search") { finding = true } }.padding(.horizontal, 16)
        if !query.isEmpty || !chosen.isEmpty { filter(row).padding(.top, 8) }
    }

    @ViewBuilder private func stage(_ row: [Album], _ i: Int, _ album: Album?, _ wide: Bool, tall: Bool) -> some View {
        if let album {
            if opened == album.id { page(album, wide).transition(.opacity) } else { covers(row, i, album, heading: tall).zIndex(1) }   // above the wheel: the name under the bar
        } else if query.isEmpty { ContentUnavailableView("No Albums Yet", systemImage: "square.stack", description: Text("Add your music folder to the library in ETA Player on your Mac.")) } else { ContentUnavailableView.search(text: query) }
    }

    @ViewBuilder private func controls(_ row: [Album], _ album: Album) -> some View {
        if opened == album.id { deck(album) } else {
            Wheel(count: row.count, icon: "music.note.list", label: "Open \(album.title)",
                  deck: Deck(part: nil, previous: { mac.press(.previous, source) }, next: { mac.press(.next, source) }, back: toPhone, icon: "iphone", name: "Apple Music on This iPhone"), ends: (middle(row) == 0, middle(row) == row.count - 1), ink: ink(album)) { by, quick in
                go(at + by, row, animated: false)
                if quick != fast { withAnimation(.easeOut(duration: 0.15)) { fast = quick } }
            } rest: {
                go(at.rounded(), row)
                withAnimation(.easeOut(duration: 0.3)) { fast = false }
            } press: { open(album, row) }
        }
    }

    /// The wheel's glass has the colour that the bar has here: of the key, the sample rate or the cover.
    private func ink(_ a: Album) -> Color { (order.keyed ? CoverGlass.key(a) : order.rated ? CoverGlass.rate(a) : nil) ?? CoverGlass(environment).ink(a.look) }

    /// Flat, or the covers' reflections would end in a line.
    private func floor(_ a: Album?) -> Color { tone(a?.look?.hue, a?.look?.hue == nil ? 0.16 : 0.26) }

    // MARK: The covers

    /// The light around the cover that plays, as on the Mac: nothing while the last song only shows.
    private func glow(_ a: Album) -> Color.Resolved {
        let back = floor(a).resolve(in: environment); var c: [Float] = [0, 0, 0]
        eta_glow_colour(plays?.look?.hue ?? -1, nil, [back.red, back.green, back.blue], true, &c)
        return Color.Resolved(red: c[0], green: c[1], blue: c[2], opacity: lit == nil ? 0 : 0.6)
    }
    private var lit: Album.ID? { source == .files && mac.now.stop == false ? nil : plays?.id }

    /// `heading`: there is room for the section's name above the covers. Below the bar it shows on every iPhone.
    private func covers(_ row: [Album], _ i: Int, _ album: Album, heading: Bool) -> some View {
        let place = found.firstIndex { $0.id == album.id } ?? 0, section = order.named ? strip.names.first { $0.albums.contains(place) }?.text : nil
        return VStack(spacing: 0) {
            if heading, let section { Text(section).font(.title2.weight(.semibold)).lineLimit(1).padding(.horizontal, 20).padding(.bottom, 4).accessibilityAddTraits(.isHeader) }
            GeometryReader { g in
                let side = min(g.size.height / 1.3, g.size.width * 0.62)
                Covers(at: at, floor: floor(album).resolve(in: environment), glow: glow(album), albums: row, side: side, flat: still, lit: lit, sharp: 5, hover: { _, _ in }) { n in if n == i { open(album, row) } else { go(Double(n), row) } }
                    .frame(width: g.size.width, height: g.size.height).contentShape(Rectangle()).mask { Rectangle().padding(.top, -side * 0.15) }   // the shadows reach above the row
                    .gesture(DragGesture(minimumDistance: 6).onChanged {
                        let start = from ?? at
                        from = start
                        go(start - $0.translation.width / (side * 0.3), row, animated: false)
                    }.onEnded { go(((from ?? at) - $0.predictedEndTranslation.width / (side * 0.3)).rounded(), row); from = nil })
                    .overlay { if fast, !heading || section == nil { Text(order.shelf(album)).font(.title.bold()).lineLimit(1).padding(.horizontal, 22).padding(.vertical, 12).background(.regularMaterial, in: Capsule()).transition(.opacity) } }
                    .overlay { if from == nil, !fast, at == at.rounded() { playButton(album).offset(x: side / 2 - 28, y: side * 0.39 - 29).transition(.opacity) } }   // in the cover's corner: its reflection is below it
                    .accessibilityElement().accessibilityLabel("Albums").accessibilityValue("\(album.title), \(album.artist), \(order.shelf(album)), \(i + 1) of \(row.count)")
                    .accessibilityAdjustableAction { go((at + ($0 == .increment ? 1 : -1)).rounded(), row) }.accessibilityAction { open(album, row) }.accessibilityAction(named: on(album) ? "Pause" : "Play") { toggle(album) }
            }.frame(minHeight: 130)
            VStack(spacing: 2) { HStack(spacing: 6) { if lit == album.id { Image(systemName: now.playing ? "speaker.wave.2.fill" : "pause.fill").font(.footnote).accessibilityLabel(now.playing ? "Playing" : "Paused") }; Text(album.title).font(.title3.bold()) }; Text(album.artist); facts(album) }.lineLimit(1).padding(.horizontal, 20)
            Shelves(albums: found, order: order, strip: strip, chosen: chosen, shelf: order.shelfID(album), middle: place, roll: nil) { n in reach(n, row) } follow: { x in if chosen.isEmpty { go(x, row, animated: false) } else { reach(Int(x.rounded()), row) } } drag: { stretch in
                picked = album.id
                chosen = chosen.isEmpty ? Set(found[stretch].map(\.id)) : []
                keep(place)
            }.frame(height: 34).padding(.horizontal, 16).padding(.top, 10)
            if order.named { ShelfNames(strip: strip, widths: widths, middle: place) { reach($0, row) }.padding(.horizontal, 16) }
        }.padding(.top, 8)
    }

    private func on(_ a: Album) -> Bool { now.playing && current(a) != nil }
    /// Plays the album in the middle without opening it, or pauses it. A song picked in one that was open doesn't count.
    private func toggle(_ a: Album) { pick = nil; start(a) }
    private func playButton(_ a: Album) -> some View {
        Button { toggle(a) } label: { Image(systemName: on(a) ? "pause.fill" : "play.fill").font(.body.weight(.semibold)).frame(width: 40, height: 40).background(.regularMaterial, in: Circle()).frame(width: 48, height: 48).contentShape(Circle()) }.buttonStyle(.plain)
    }

    private func facts(_ a: Album) -> some View {
        HStack(spacing: 6) {
            if order.keyed, let k = a.key { CoverGlass.drop(nil, 11, own: CoverGlass.key(a)); Text("≈ " + Camelot.name(k)); Text("·") }
            if let c = CoverGlass.rate(a) { CoverGlass.drop(nil, 11, own: c); Text(a.section); Text("·") }
            if a.look?.hue != nil { CoverGlass.drop(a.look, 11) }
            Text([a.genre.isEmpty ? order == .genre || order == .both ? "No genre" : nil : a.genre, a.bpm.map { "\(a.heard ? "≈ " : "")\(Int($0.rounded())) BPM" }, a.songs.compactMap(\.year).min().map(String.init)].compactMap { $0 }.joined(separator: " · "))
        }.font(.subheadline).foregroundStyle(.secondary).monospacedDigit()
    }

    // MARK: An open album

    /// What plays, and from where: Apple Music only while it does.
    private var source: Source { mac.now.music.playing ? .music : .files }
    private var now: Playing { source == .files ? mac.now.files : mac.now.music }

    /// Which of the album's songs plays, or is paused.
    private func current(_ a: Album) -> Int? { a.current(now, source) }

    /// The open album has the song that plays: its row and the wheel say and do all that the bar would. A tap on that row opens the player.
    private func told(_ a: Album?) -> Bool { a.map { opened == $0.id && mac.state == .there && current($0) != nil } ?? false }

    /// The wheel while an album is open: a turn picks a song, the middle plays it, or pauses the one that plays; at its sides are the player's buttons.
    private func deck(_ a: Album) -> some View {
        let p = now, on = current(a), n = pick.map { Int($0.rounded()) } ?? on ?? 0, its = n == on
        return TimelineView(.periodic(from: .now, by: 0.5)) { t in
            let at = min(p.at + (p.playing ? max(0, t.date.timeIntervalSince(mac.heard)) : 0), max(p.of, p.at))
            Wheel(count: 1, icon: its && p.playing ? "pause.fill" : "play.fill", label: its && p.playing ? "Pause" : "Play \(a.songs[n].title)",
                  deck: Deck(part: p.of > 0 ? at / p.of : 0, previous: { pick = nil; mac.press(.previous, source) }, next: { pick = nil; mac.press(.next, source) }, back: close), ends: (n == 0, n == a.songs.count - 1), ink: ink(a)) { by, _ in
                pick = min(max((pick ?? Double(n)) + by * 0.75, 0), Double(a.songs.count - 1))   // 24 degrees a song
            } rest: { pick = pick?.rounded() } press: { start(a) }
        }
    }

    private func page(_ a: Album, _ wide: Bool) -> some View {
        let fit = Set(Search(query).matches(in: [a]).first?.songs.map(\.id) ?? []), playing = current(a), n = pick.map { Int($0.rounded()) } ?? playing ?? 0
        return VStack(spacing: 0) {
            HStack(spacing: 16) {
                if wide { Image(systemName: "chevron.left").font(.title3.weight(.semibold)) }   // no wheel with its button there
                CoverArt(album: a, side: wide ? 64 : 112, sharp: true, wait: 0).shadow(color: .black.opacity(0.35), radius: 10, y: 5)
                VStack(alignment: .leading, spacing: 3) { Text(a.title).font(.title3.bold()).lineLimit(2); Text(a.artist).lineLimit(1); facts(a).lineLimit(1).minimumScaleFactor(0.7) }
                Spacer(minLength: 0)
            }.padding(.horizontal, 20).padding(.vertical, wide ? 8 : 14).contentShape(Rectangle()).onTapGesture { close() }
                .accessibilityElement(children: .combine).accessibilityHint("Goes back to the albums").accessibilityAddTraits(.isButton)
            ScrollViewReader { r in
                ScrollView {
                    LazyVStack(spacing: 0) {
                        ForEach(Array(a.songs.enumerated()), id: \.element.id) { i, s in
                            let on = i == playing
                            if a.versions.count > 1, a.versions.contains(i) {   // the same songs in several formats
                                Text(a.heading(i)).font(.footnote.weight(.semibold)).foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, 12).padding(.top, i == 0 ? 0 : 14).padding(.bottom, 2)
                            }
                            Button { if on, told(a) { pick = nil; self.playing = true } else { play(a, i) } } label: {
                                HStack(spacing: 12) {
                                    Group { if on { Image(systemName: now.playing ? "speaker.wave.2.fill" : "pause.fill").font(.caption) } else { Text("\(s.track ?? i + 1)") } }.foregroundStyle(.secondary).frame(width: 26, alignment: .trailing)
                                    VStack(alignment: .leading) { Text(s.title).fontWeight(on ? .bold : .regular); if s.artist != a.artist { Text(s.artist).font(.footnote).foregroundStyle(.secondary) } }.frame(maxWidth: .infinity, alignment: .leading)
                                    Text(mmss(s.seconds)).font(.footnote).foregroundStyle(.secondary)
                                }.lineLimit(1).monospacedDigit().opacity(fit.contains(s.id) ? 1 : 0.4).padding(.horizontal, 12).frame(minHeight: 44)
                                    .background(.white.opacity(i == n ? 0.16 : 0), in: RoundedRectangle(cornerRadius: 10)).contentShape(Rectangle())
                            }.buttonStyle(.plain).id(i)
                                .contextMenu { Button("Add to the Playlist", systemImage: "text.badge.plus") { mac.add(a, [i]) } }
                        }
                    }.padding(.horizontal, 12)
                }.onChange(of: n) { withAnimation(still ? nil : .easeOut(duration: 0.15)) { r.scrollTo(n) } }.onChange(of: playing) { pick = nil }
            }.frame(maxHeight: .infinity)
        }
    }

    // MARK: Parts

    private func round(_ icon: String, _ label: String, _ go: @escaping () -> Void) -> some View {
        Button(action: go) { Image(systemName: icon).font(.body.weight(.semibold)).frame(width: 42, height: 42).background(.primary.opacity(0.09), in: Circle()).contentShape(Circle()) }.buttonStyle(.plain).accessibilityLabel(label)
    }

    /// What the row is narrowed to, and a way back to all of it.
    private func filter(_ row: [Album]) -> some View {
        Button { picked = row.indices.contains(middle(row)) ? row[middle(row)].id : picked; query = ""; chosen = []; sort() } label: {
            HStack(spacing: 6) { if !query.isEmpty { Text(query) }; Text(row.count == 1 ? "1 album" : "\(row.count.formatted()) albums").foregroundStyle(.secondary).monospacedDigit(); Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }
                .font(.subheadline).lineLimit(1).padding(.horizontal, 12).frame(minHeight: 32).background(.primary.opacity(0.09), in: Capsule()).contentShape(Capsule())
        }.buttonStyle(.plain).accessibilityHint("Shows all albums")
    }

    /// What plays. A tap opens the player.
    private var bar: some View {
        let p = now, there = mac.state == .there
        return HStack(spacing: 12) {
            Button { playing = true } label: {
                HStack(spacing: 12) {
                    ZStack { Rectangle().fill(.white.opacity(0.12)); if let i = mac.pictures[p.cover] { Image(i).resizable().scaledToFill() } else { Image(systemName: "music.note").foregroundStyle(.secondary) } }.frame(width: 42, height: 42).clipShape(RoundedRectangle(cornerRadius: 4))
                    VStack(alignment: .leading, spacing: 1) {
                        Text(there ? p.title.isEmpty ? "Not Playing" : p.title : mac.lost?.title ?? "Looking for Your Mac").fontWeight(.semibold)
                        if there, let t = mac.now.trouble { Text(t).font(.footnote).foregroundStyle(.orange).lineLimit(2) } else if there, p.note.hasSuffix("…") { Text(p.note).font(.footnote).foregroundStyle(.secondary) }   // it loads, or is about to pause
                        else if there, !p.artist.isEmpty { Text(p.artist).font(.footnote).foregroundStyle(.secondary) }
                    }.lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                }.contentShape(Rectangle())
            }.accessibilityHint("Opens the player")
            Button { if !p.playing, let a = shown.first(where: { $0.id == opened }) { start(a) } else { mac.press(p.playing ? .pause : .play, source) } } label: { Image(systemName: p.playing ? "pause.fill" : "play.fill").font(.title2).frame(width: 44, height: 44).contentShape(Rectangle()) }.disabled(!there).accessibilityLabel(p.playing ? "Pause" : "Play")
            Button { mac.press(.next, source) } label: { Image(systemName: "forward.fill").font(.title3).frame(width: 40, height: 44).contentShape(Rectangle()) }.disabled(!there).accessibilityLabel("Next")
        }.buttonStyle(.plain).padding(8).background { RoundedRectangle(cornerRadius: 16, style: .continuous).fill(.primary.opacity(0.1)) }
    }

    // MARK: Moves

    private func go(_ to: Double, _ row: [Album], animated: Bool = true) {
        let to = min(max(to, 0), Double(max(row.count - 1, 0)))
        withAnimation(animated && !still ? .spring(duration: 0.45, bounce: 0.1) : nil) { at = to }
        let i = Int(to.rounded())
        if row.indices.contains(i) { picked = row[i].id }
    }

    /// To the album nearest to number `n` of the whole row.
    private func reach(_ n: Int, _ row: [Album]) {
        let near = found.indices.filter { chosen.isEmpty || chosen.contains(found[$0].id) }.min { abs($0 - n) < abs($1 - n) }
        if let near, let i = row.firstIndex(where: { $0.id == found[near].id }) { go(Double(i), row, animated: false) }
    }
    private func keep(_ n: Int) { let row = shown; if let i = row.firstIndex(where: { $0.id == picked }) { at = Double(i) } else { reach(n, row) } }

    private func open(_ a: Album, _ row: [Album]) { go(at.rounded(), row); pick = nil; withAnimation(still ? nil : .easeOut(duration: 0.2)) { opened = a.id } }
    private func toPhone() { home = "phone" }
    private func close() { withAnimation(still ? nil : .easeOut(duration: 0.2)) { opened = nil } }
    /// Play in an open album: the song the wheel is at, else the album's own that plays or is paused, else its first.
    private func start(_ a: Album) {
        let on = current(a), n = pick.map { Int($0.rounded()) } ?? on ?? 0
        if n == on, mac.state == .there { mac.press(now.playing ? .pause : .play, source) } else { play(a, n) }
    }
    private func play(_ a: Album, _ i: Int) { if mac.state == .there { mac.play(a, i) } else { away = true } }

    /// To an album from elsewhere: the player, or the search.
    private func show(_ id: Album.ID) { query = ""; chosen = []; picked = id; pick = nil; opened = id; sort() }

    /// The covers open at the album that plays or played last, until they are moved.
    private func find() {
        plays = library.album(of: now, source)
        if picked == nil, let plays { picked = plays.id; sort() }
    }

    /// The library changed, or how its editions show: the album in the middle may be part of another one now.
    private func stay(_ old: [Album], _ new: [Album]) {
        guard let was = picked, !new.contains(where: { $0.id == was }), let path = old.first(where: { $0.id == was })?.songs.first?.path, let a = new.first(where: { $0.songs.contains { $0.path == path } }) else { return }
        picked = a.id
        if opened == was { opened = a.id }
    }

    private func sort() {
        found = Search(query).albums(in: library.albums, words: library.words, by: order)
        strip = Strip(found, order); widths = ShelfNames.widths(strip)
        if !chosen.isEmpty, !found.isEmpty, !found.contains(where: { chosen.contains($0.id) }) { chosen = [] }
        let i = shown.firstIndex { $0.id == picked }
        at = Double(i ?? 0)
        if i == nil { opened = nil }
    }
}

/// The search: suggests filters while you type, shows what it finds, and adds it to the Mac's playlist.
struct Finder: View {
    @ObservedObject var library: Library
    @Binding var query: String
    let add: (Album, [Int]) -> Void
    let open: (Album) -> Void
    @State private var found = Search.Found()
    @State private var hints: [Search.Hint] = []
    @State private var added: Set<String> = []
    @FocusState private var typing: Bool
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(spacing: 8) {
            HStack(spacing: 12) { field; Button("Done") { dismiss() } }.padding(.horizontal, 16).padding(.top, 16)
            ScrollView {
                LazyVStack(alignment: .leading, spacing: 0) {
                    ForEach(hints, id: \.query) { hint($0) }
                    if !hints.contains(where: { $0.note.isEmpty }) {   // choosing a value: only those
                        section(found.colour ?? "", found.covers); section("Albums", found.albums); section("Songs", found.songs)
                        if found.isEmpty, hints.isEmpty, !query.isEmpty { Text("Nothing found").foregroundStyle(.secondary).padding(.vertical, 12) }
                    }
                }.padding(.horizontal, 16)
            }.scrollDismissesKeyboard(.interactively)
        }
        .buttonStyle(.plain).frame(maxWidth: .infinity, maxHeight: .infinity).background(tone(CoverHue.eta, 0.16).ignoresSafeArea())
        .onAppear { look(); typing = true }.onChange(of: query) { look() }.onChange(of: library.albums) { look() }
    }

    private func look() { found = Search(query).found(in: library.albums, words: library.words); hints = Search.hints(query, library.albums, words: library.words) }

    private var field: some View {
        let (boxes, text) = Search.boxes(query), head = String(query.dropLast(text.count))
        return HStack(spacing: 8) {
            Image(systemName: "magnifyingglass").fontWeight(.semibold)
            ForEach(Array(boxes.enumerated()), id: \.offset) { i, b in
                Button { query = boxes.enumerated().filter { $0.offset != i }.map(\.element).joined() + text } label: {
                    Text(b.trimmingCharacters(in: .whitespaces)).lineLimit(1).padding(.horizontal, 8).frame(height: 28).background(.primary.opacity(0.16), in: RoundedRectangle(cornerRadius: 7))
                }.accessibilityLabel("Remove \(b)")
            }
            TextField("Search", text: Binding { text } set: { query = head + $0 }, prompt: Text(boxes.isEmpty ? "Songs, artists, colors…" : "")).textFieldStyle(.plain).autocorrectionDisabled().focused($typing).submitLabel(.search).onSubmit { dismiss() }
                #if os(iOS)
                .textInputAutocapitalization(.never)
                #endif
            if !query.isEmpty { Button { query = "" } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }.accessibilityLabel("Clear Search") }
        }.padding(.horizontal, 14).frame(height: 44).background(.primary.opacity(0.1), in: Capsule())
    }

    private func hint(_ h: Search.Hint) -> some View {
        Button { query = h.query } label: {
            HStack(spacing: 14) {
                Group { if let l = h.look { CoverGlass.drop(l, 18) } else { Image(systemName: h.icon).font(.title3).foregroundStyle(.secondary) } }.frame(width: 28)
                VStack(alignment: .leading, spacing: 1) { Text(h.label).fontWeight(h.note.isEmpty ? .regular : .semibold); if !h.note.isEmpty { Text(h.note).font(.footnote).foregroundStyle(.secondary) } }
                Spacer(minLength: 0)
                if h.count > 0 { Text(h.count == 1 ? "1 album" : "\(h.count.formatted()) albums").font(.subheadline).monospacedDigit().foregroundStyle(.secondary) }
            }.lineLimit(1).frame(minHeight: h.note.isEmpty ? 44 : 54).contentShape(Rectangle())
        }
    }

    @ViewBuilder private func section(_ name: String, _ hits: [Search.Hit]) -> some View {
        if !hits.isEmpty { Text(name).font(.subheadline.weight(.semibold)).foregroundStyle(.secondary).padding(.top, 12).padding(.bottom, 2) }
        ForEach(hits, id: \.album.id) { h in
            let n = h.songs.count, all = h.album.songs.count
            if n == 1, all > 1 { row(h, h.songs[0].title, [h.songs[0].artist, h.album.title]) } else { row(h, h.album.title, [h.album.artist, n < all ? "\(n) of \(all) songs" : all == 1 ? "1 song" : "\(all) songs"]) }
        }
    }

    private func row(_ h: Search.Hit, _ name: String, _ more: [String]) -> some View {
        let key = h.album.id + h.songs.map(\.id).joined(), there = added.contains(key)
        return HStack(spacing: 12) {
            Button { open(h.album) } label: {
                HStack(spacing: 12) {
                    CoverArt(album: h.album, side: 44, sharp: false)
                    VStack(alignment: .leading, spacing: 1) { Text(name); Text(more.filter { !$0.isEmpty }.joined(separator: " · ")).font(.footnote).foregroundStyle(.secondary) }.lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                }.contentShape(Rectangle())
            }.accessibilityHint("Shows it in the library")
            Button { add(h.album, h.album.songs.indices.filter { i in h.songs.contains { $0.id == h.album.songs[i].id } }); added.insert(key) } label: {
                Image(systemName: there ? "checkmark" : "plus").font(.body.weight(.semibold)).frame(width: 44, height: 44).contentShape(Rectangle())
            }.disabled(there).accessibilityLabel(there ? "\(name) was added" : "Add \(name) to the playlist")
        }.frame(minHeight: 56)
    }
}
