// The search for a player's bar: a looking glass that grows into the field, and what it finds below. Suggests filters while you type, and adds what it finds to a playlist. SPDX-License-Identifier: MIT
import SwiftUI

/// The looking glass in the bar. Its glass grows into the field while you search, and stays as wide as the filter afterwards: the one place that shows the search.
struct SearchBar: View {
    @ObservedObject var library: MusicLibrary
    @Binding var open: Bool
    /// How wide it may be: what the bar has left.
    let room: CGFloat
    @State private var filter: CGFloat = 0   // how wide the filter is by itself, and its boxes alone
    @State private var boxed: CGFloat = 0
    @Environment(\.accessibilityReduceMotion) private var still

    private var fits: Bool { room >= 150 }   // else only the looking glass, marked
    private var wide: CGFloat { !fits ? 0 : open ? min(room, 380) : library.query.isEmpty ? 0 : min(room, 300, filter + 62) }   // 62: the looking glass and the ✕

    var body: some View {
        let (boxes, text) = Search.boxes(library.query), head = String(library.query.dropLast(text.count)), on = !library.query.isEmpty
        HStack(spacing: 8) {
            Button { open.toggle() } label: { Image(systemName: "magnifyingglass").foregroundStyle(on && !fits ? AnyShapeStyle(.tint) : AnyShapeStyle(.primary)).frame(width: 28, height: 28).contentShape(Rectangle()) }
                .keyboardShortcut("f").help("Search your music (⌘F)").accessibilityLabel(on ? "Search: \(Search.shown(library.query))" : "Search")
            if wide > 0 {
                if open {
                    if !boxes.isEmpty { ScrollView(.horizontal) { HStack(spacing: 8) { SearchBoxes(library: library) } }.defaultScrollAnchor(.trailing).frame(width: max(0, min(boxed, wide - 160))) }   // some room to type stays
                    TextField("Search", text: Binding { text } set: { library.query = head + $0 }, prompt: Text(boxes.isEmpty ? "Songs, artists, colors…" : "")).textFieldStyle(.plain)
                        .onKeyPress(characters: ["\u{7f}", "\u{8}"]) { _ in if !text.isEmpty || boxes.isEmpty { return .ignored }; library.query = boxes.dropLast().joined(); return .handled }
                        .onExitCommand { open = false }.background { Typed() }
                } else {
                    ScrollView(.horizontal) { HStack(spacing: 8) { said }.frame(height: 28) }
                }
                if on { Button { library.leave() } label: { Image(systemName: "xmark.circle.fill") }.foregroundStyle(library.leaving ? .primary : .secondary).help("Clear Search").accessibilityLabel("Clear Search").padding(.trailing, 8) }
            }
        }
        .scrollIndicators(.never).buttonStyle(.plain).frame(width: max(wide, 28), height: 28, alignment: .leading)
        .background { if #unavailable(macOS 26), wide > 0 { Capsule().fill(.primary.opacity(0.08)) } }   // the bar has no glass there
        .background { HStack(spacing: 8) { said }.fixedSize().onGeometryChange(for: CGFloat.self) { $0.size.width } action: { filter = $0 }.hidden() }
        .background { HStack(spacing: 8) { SearchBoxes(library: library) }.fixedSize().onGeometryChange(for: CGFloat.self) { $0.size.width } action: { boxed = $0 }.hidden() }
        .animation(still ? nil : .timingCurve(0.4, 0, 0.2, 1, duration: 0.28), value: wide)
    }

    /// The filters and the words, when nobody types.
    @ViewBuilder private var said: some View {
        let text = Search.boxes(library.query).text
        SearchBoxes(library: library)
        if !text.isEmpty { Button { open = true } label: { Text(text).lineLimit(1).frame(maxHeight: .infinity).contentShape(Rectangle()) }.help("Search your music (⌘F)").accessibilityHidden(true) }
    }
}

/// Gives the field it is behind the keyboard, once: in a window's bar, SwiftUI's own focus does nothing.
private struct Typed: NSViewRepresentable {
    func makeNSView(context: Context) -> NSView {
        let v = NSView()
        DispatchQueue.main.async {
            var up = v.superview, field: NSTextField?
            func find(_ v: NSView) -> NSTextField? { (v as? NSTextField).flatMap { $0.isEditable ? $0 : nil } ?? v.subviews.lazy.compactMap(find).first }
            while field == nil, let u = up { field = find(u); up = u.superview }
            if let field { v.window?.makeFirstResponder(field); field.currentEditor()?.selectedRange = NSRange(location: field.stringValue.utf16.count, length: 0) }
        }
        return v
    }
    func updateNSView(_ v: NSView, context: Context) {}
}

/// What the search finds, below its field in the bar.
struct SearchBubble: View {
    @ObservedObject var library: MusicLibrary
    /// Is this song on the playlist already?
    let has: (LibrarySong) -> Bool
    let add: ([URL]) -> Void
    /// Show this album in the library.
    let open: (Album) -> Void

    @State private var found = Search.Found()
    @State private var hints: [Search.Hint] = []
    @State private var tint: Look?   // the leading colour, on the bubble's glass
    @State private var tall: CGFloat = 0
    @State private var hue: Search.Hint?   // the colour the drop on the wheel is at; in the search once it is kept
    @Environment(\.accessibilityReduceMotion) private var still
    /// How tall the results are: a lazy list only knows it for what it has shown.
    private var lines: CGFloat { let s = [found.covers, found.albums, found.songs].filter { !$0.isEmpty }; return CGFloat(s.map(\.count).reduce(0, +) * 50 + s.count * 30) }
    private var picking: Bool { hue == nil && hints.contains { $0.note.isEmpty } }   // a value of a filter
    /// "color:" with nothing after it: the wheel, not a list.
    private var wheel: Bool { let (b, t) = Search.boxes(library.query); return t.isEmpty && ["color:", "colour:"].contains(b.last?.lowercased()) && !hints.isEmpty }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            if wheel { ColourWheel(colours: hints, at: $hue, keep: keep) } else if !hints.isEmpty {
                ScrollView { VStack(spacing: 0) { ForEach(hints, id: \.query) { hint($0) } }.onGeometryChange(for: CGFloat.self) { $0.size.height } action: { tall = $0 } }.frame(height: min(tall, 380))
            }
            if picking { EmptyView() } else if !found.isEmpty {
                ScrollView {
                    LazyVStack(alignment: .leading, spacing: 2) {
                        section(found.colour ?? "", found.covers)
                        section("Albums", found.albums)
                        section("Songs", found.songs)
                    }
                }.frame(height: min(lines, hints.isEmpty ? 380 : 240))
                footer
            } else if library.folders.isEmpty { Text("First, add your music folder in the Library.").foregroundStyle(.secondary) } else if hints.isEmpty, !library.query.isEmpty {
                Text("Nothing found").foregroundStyle(.secondary).padding(.horizontal, 14)
            }
        }
        .buttonStyle(.plain).padding(16).frame(width: 380)
        .background { (tint?.ink ?? .clear).opacity(0.35).ignoresSafeArea().animation(still ? nil : .easeInOut(duration: 0.3), value: tint) }   // its arrow too
        .onAppear { look() }
        .onChange(of: library.query) { hue = nil; look() }
        .onChange(of: hue) { look() }
        .onChange(of: library.albums) { look() }
    }

    private func look() {
        found = Search(hue?.query ?? library.query).found(in: library.albums, words: library.words)
        hints = Search.hints(library.query, library.albums, words: library.words); tint = hue?.look ?? Search.tint(library.query, hints)
        if let h = hue { hue = hints.first { $0.label == h.label } }   // its number, while the library grows
    }
    private func keep() { if let hue { library.query = hue.query } }

    /// How much was found, and all of it for the playlist.
    private var footer: some View {
        let songs = (found.covers + found.albums + found.songs).flatMap(\.songs).filter { !has($0) }, n = found.covers.count + found.albums.count, m = found.songs.count
        return VStack(spacing: 10) {
            Divider()
            HStack {
                Text([n == 0 ? "" : n == 1 ? "1 album" : "\(n.formatted()) albums", m == 0 ? "" : m == 1 ? "1 song" : "\(m.formatted()) songs"].filter { !$0.isEmpty }.joined(separator: ", ")).foregroundStyle(.secondary)
                Spacer()
                Button(songs.isEmpty ? "All Added" : "Add All") { add(songs.map(\.url)) }.fontWeight(.semibold).disabled(songs.isEmpty)
            }.padding(.horizontal, 10)
        }
    }

    /// A filter with what it does, or one of its values with the number of albums.
    private func hint(_ h: Search.Hint) -> some View {
        Button { library.query = h.query } label: {
            HStack(spacing: 14) {
                Group {
                    if let l = h.look { Circle().fill(l.ink).overlay { Circle().strokeBorder(.primary.opacity(0.25)) }.frame(width: 16, height: 16) }
                    else if h.icon == "waveform", let c = SoundFormat.tint(h.label) { Circle().fill(Color(red: c.x, green: c.y, blue: c.z)).frame(width: 16, height: 16) }   // a sample rate
                    else { Image(systemName: h.icon).font(.title3).foregroundStyle(.secondary) }
                }.frame(width: 26)
                VStack(alignment: .leading, spacing: 1) { Text(h.label).fontWeight(h.note.isEmpty ? .regular : .semibold); if !h.note.isEmpty { Text(h.note).font(.callout).foregroundStyle(.secondary) } }
                Spacer(minLength: 0)
                if h.count > 0 { Text(h.count == 1 ? "1 album" : "\(h.count.formatted()) albums").monospacedDigit().foregroundStyle(.secondary) }
            }.lineLimit(1).padding(.horizontal, 10).padding(.vertical, 7).contentShape(Rectangle())
        }
    }

    @ViewBuilder private func section(_ name: String, _ hits: [Search.Hit]) -> some View {
        if !hits.isEmpty { Text(name).font(.callout.weight(.semibold)).foregroundStyle(.secondary).padding(.top, 8).padding(.bottom, 2) }
        ForEach(hits) { h in
            let n = h.songs.count, all = h.album.songs.count
            if n == 1, all > 1 { row(h.album, h.songs[0].title, [h.songs[0].artist, h.album.title], h.songs) }
            else { row(h.album, h.album.title, [h.album.artist, n < all ? "\(n) of \(all) songs" : all == 1 ? "1 song" : "\(all) songs"], h.songs) }
        }
    }

    private func row(_ a: Album, _ name: String, _ more: [String], _ songs: [LibrarySong]) -> some View {
        let there = songs.allSatisfy(has)
        return HStack(spacing: 12) {
            Button { open(a) } label: {
                HStack(spacing: 12) {
                    CoverArt(album: a, side: 40, sharp: false)
                    VStack(alignment: .leading, spacing: 1) {
                        Text(name)
                        Text(more.filter { !$0.isEmpty }.joined(separator: " · ")).font(.callout).foregroundStyle(.secondary)
                    }.lineLimit(1).frame(maxWidth: .infinity, alignment: .leading)
                }.contentShape(Rectangle())
            }.help("Show in the Library")
            Button { add(songs.map(\.url)) } label: { Image(systemName: there ? "checkmark" : "plus").font(.body.weight(.semibold)).frame(width: 30, height: 30).background(.primary.opacity(there ? 0 : 0.1), in: Circle()).contentShape(Circle()) }
                .disabled(there).help(there ? "On the playlist" : "Add to the playlist").accessibilityLabel(there ? "\(name) is on the playlist" : "Add \(name) to the playlist")
        }.padding(.vertical, 4)
    }
}

/// The filters of the search in boxes; a click takes one away.
private struct SearchBoxes: View {
    @ObservedObject var library: MusicLibrary

    var body: some View {
        let (boxes, text) = Search.boxes(library.query)
        ForEach(Array(boxes.enumerated()), id: \.offset) { i, b in
            Button { library.query = boxes.enumerated().filter { $0.offset != i }.map(\.element).joined() + text } label: {
                HStack(spacing: 6) {
                    if let c = Look.names.firstIndex(where: { ["color:\($0)", "colour:\($0)"].contains(Search.shown(b).lowercased()) }) { Circle().fill(Look.samples[c].ink).frame(width: 12, height: 12); Text(Look.samples[c].name) } else { Text(Search.shown(b)) }
                }.lineLimit(1).padding(.horizontal, 8).frame(height: 26).background(.primary.opacity(0.14), in: RoundedRectangle(cornerRadius: 7))
            }.help("Remove").accessibilityLabel("Remove \(b)")
        }
    }
}

/// Drag the drop over the wheel, and what is below follows; let go, and it rests on the nearest colour the library has. White, grey and black stand below.
private struct ColourWheel: View {
    let colours: [Search.Hint]   // those there are
    @Binding var at: Search.Hint?
    let keep: () -> Void
    @State private var spot = (angle: 0.0, far: 0.0)   // from the top, clockwise; far: 0 in the middle, 1 at the edge
    @Environment(\.accessibilityReduceMotion) private var still
    private static let side = 236.0
    private static let spots: [String: Double] = ["Green": 20, "Cyan": 52, "Blue": 88, "Purple": 132, "Pink": 166, "Red": 205, "Orange": 262, "Yellow": 312]
    private static let glass = Gradient(stops: [(0xb9e27c, 0), (0x45cd9c, 20), (0x43c0c4, 50), (0x2f8cff, 82), (0x5a66ee, 112), (0x7d4fc4, 138), (0xff2f9c, 168), (0xff3030, 204), (0xff7a2a, 248), (0xffb02e, 280), (0xffe92e, 314), (0xb9e27c, 360)]
        .map { (c: Int, a: Double) in .init(color: Color(red: Double(c >> 16) / 255, green: Double(c >> 8 & 255) / 255, blue: Double(c & 255) / 255), location: a / 360) })
    private static let light = Gradient(stops: [(1, 0), (0.82, 0.09), (0.42, 0.34), (0.08, 0.64), (0, 0.82), (0.28, 1)].map { .init(color: .white.opacity($0.0), location: $0.1) })

    /// Round the wheel.
    private var live: [Search.Hint] { colours.filter { Self.spots[$0.label] != nil }.sorted { Self.spots[$0.label]! < Self.spots[$1.label]! } }
    private var plain: [Search.Hint] { ["White", "Grey", "Black"].compactMap { n in colours.first { $0.label == n } } }
    private var says: String { at.map { "\($0.label), \($0.count == 1 ? "1 cover" : "\($0.count.formatted()) covers")" } ?? "Any color" }

    private func rest(_ h: Search.Hint) { at = h; withAnimation(still ? nil : .spring(duration: 0.3)) { spot = Self.spots[h.label].map { ($0, 0.78) } ?? (0, 0) } }

    var body: some View { VStack(spacing: 12) { disc; foot } }

    private var disc: some View {   // in parts: an older Swift can't tell the types of all of it at once
        let r = Self.side / 2, a = spot.angle * .pi / 180
        let x: Double = sin(a) * r * spot.far, y: Double = -cos(a) * r * spot.far
        return Circle().fill(AngularGradient(gradient: Self.glass, center: .center, angle: .degrees(-90)).shadow(.drop(color: .black.opacity(0.28), radius: 13, y: 8)))
            .overlay { Circle().fill(RadialGradient(gradient: Self.light, center: .center, startRadius: 0, endRadius: r)) }
            .overlay { drop.offset(x: x, y: y) }
            .frame(width: Self.side, height: Self.side).contentShape(Circle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { drag(to: $0.location) }.onEnded { _ in if let at { rest(at) } })
            .accessibilityElement().accessibilityLabel("Cover color").accessibilityValue(says)
            .accessibilityAdjustableAction { turn($0 == .increment) }
    }

    private func drag(to p: CGPoint) {
        let r = Self.side / 2, x = p.x - r, y = p.y - r
        let angle: Double = (atan2(x, -y) * 180 / .pi + 360).truncatingRemainder(dividingBy: 360)
        func off(_ h: Search.Hint) -> Double { let d = abs(Self.spots[h.label]! - angle); return min(d, 360 - d) }
        guard let near = live.min(by: { off($0) < off($1) }) else { return }
        spot = (angle, min(hypot(x, y) / r, 0.9))
        if at != near { at = near }
    }

    private func turn(_ on: Bool) {
        let l = live, i = at.flatMap { l.firstIndex(of: $0) }
        if l.isEmpty { return }
        rest(on ? l[((i ?? -1) + 1) % l.count] : l[((i ?? 0) + l.count - 1) % l.count])
    }

    /// The colours that aren't on the wheel, and the name of the one it is at.
    private var foot: some View {
        HStack {
            if !plain.isEmpty { HStack(spacing: 16) { ForEach(plain, id: \.label) { pick($0) } }.padding(.horizontal, 14).frame(height: 40).background(.primary.opacity(0.08), in: Capsule()) }
            Spacer()
            Button(action: keep) { HStack(spacing: 9) { if let at { bead(at, 14) }; Text(says).fontWeight(.semibold).monospacedDigit() }.padding(.horizontal, 16).frame(height: 40).background(.primary.opacity(0.08), in: Capsule()).contentShape(Capsule()) }
                .keyboardShortcut(.defaultAction).disabled(at == nil).help("Keep this color and add another search word")
        }
    }

    private func pick(_ h: Search.Hint) -> some View {
        Button { rest(h) } label: { bead(h, 24).overlay { if at == h { Circle().strokeBorder(.primary, lineWidth: 2).padding(-4) } }.contentShape(Circle()) }
            .help(h.label).accessibilityLabel("\(h.label), \(h.count) albums").accessibilityAddTraits(at == h ? .isSelected : [])
    }

    private func bead(_ h: Search.Hint, _ side: CGFloat) -> some View {
        Circle().fill(h.look?.ink ?? .gray).overlay { Circle().fill(LinearGradient(colors: [.white.opacity(0.38), .clear], startPoint: .top, endPoint: .center)) }.overlay { Circle().strokeBorder(.gray.opacity(0.6)) }.frame(width: side, height: side)
    }

    private var drop: some View {
        Circle().fill(RadialGradient(stops: [.init(color: .white.opacity(0.65), location: 0), .init(color: .white.opacity(0.08), location: 0.46), .init(color: .white.opacity(0.22), location: 1)], center: UnitPoint(x: 0.32, y: 0.26), startRadius: 0, endRadius: 28))
            .overlay { Circle().strokeBorder(.white.opacity(0.85), lineWidth: 1.5).shadow(color: .black.opacity(0.35), radius: 3, y: 1.5) }.frame(width: 34, height: 34)   // the shadow of its rim: of all of it, it would show through
    }
}

extension Look { var ink: Color { hue.map { Color(hue: $0, saturation: 0.7, brightness: 0.85) } ?? Color(white: light) } }
