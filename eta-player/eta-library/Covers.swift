// The covers in a row, their colours as glass, and the whole library as a glass bar. SPDX-License-Identifier: MIT
import SwiftUI

#if canImport(UIKit)
typealias Picture = UIImage
private typealias Face = UIFont
extension Image { init(_ p: Picture) { self.init(uiImage: p) } }
#else
typealias Picture = NSImage
private typealias Face = NSFont
extension Image { init(_ p: Picture) { self.init(nsImage: p) } }
#endif

/// The covers: the middle one faces you, the others lean against each other at its sides. Only those in view exist.
struct Covers: View, Animatable {
    var at: Double, floor: Color.Resolved, glow: Color.Resolved   // all glide: the reflections and the glow go with the window
    let albums: [Album], side: CGFloat, flat: Bool, lit: Album.ID?   // lit: the one that plays
    var sharp = 0   // how many in the middle are, once the row stands still; the others stay small pictures, which are softer as they are stretched: a blur that costs nothing
    let hover: (Album.ID, Bool) -> Void, tap: (Int) -> Void
    @Environment(\.colorScheme) private var scheme
    var animatableData: AnimatablePair<Double, AnimatablePair<Color.Resolved.AnimatableData, Color.Resolved.AnimatableData>> {
        get { .init(at, .init(floor.animatableData, glow.animatableData)) }
        set { at = newValue.first; floor.animatableData = newValue.second.first; glow.animatableData = newValue.second.second }
    }

    var body: some View {
        let floor = Color(floor), end = max(0, min(albums.count, Int(at) + 11)), near = min(max(0, Int(at) - 9), end)..<end   // still gliding, it can be past the end of a row that just got shorter
        let rests = abs(at - at.rounded()) < 0.01   // the end of a spring takes long and can't be seen
        ZStack {
            ForEach(near.map { (i: $0, a: albums[$0]) }, id: \.a.cover) { i, a in   // a changed cover starts anew
                let d = Double(i) - at, c = min(max(d, -1), 1), middle = abs(d) < 0.5, few = abs(d) < Double(sharp) / 2
                // Small while the row moves. Once it stands still, the middle one's large picture is read, for the open album too, then the others'.
                CoverArt(album: a, side: side, sharp: few, wait: rests && (middle || few) ? few ? 0.1 : 1 : nil, floor: floor)
                    .overlay { Color.black.opacity(a.id == lit ? 0 : 0.35 * abs(c)).padding(.bottom, side * 0.22 + 2) }   // the light is on the middle one, and on the one that plays
                    .background(alignment: .top) {   // each has a soft shadow, the one that plays a glow in its place
                        Rectangle().fill(.black).frame(width: side, height: side)
                            .shadow(color: a.id == lit ? Color(glow) : .black.opacity(scheme == .dark ? 0.6 : 0.45), radius: side * 0.1, y: a.id == lit ? 0 : side * 0.02)   // a blur of 0.05: SwiftUI counts it twice
                    }
                    .contentShape(Rectangle()).onTapGesture { tap(i) }.onHover { hover(a.id, $0) }
                    .modifier(Lean(d: d, side: side, flat: flat))
            }
        }
    }
}

/// Where a cover stands in a row, `d` places from the middle.
struct Lean: ViewModifier {
    let d: Double, side: CGFloat, flat: Bool
    func body(content: Content) -> some View {
        let c = min(max(d, -1), 1)
        content
            .rotation3DEffect(.degrees(flat ? 0 : -c * 62), axis: (0, 1, 0), perspective: 0.45)
            .scaleEffect(1 - 0.16 * abs(c))
            .offset(x: side * (c * 0.68 + (d - c) * 0.24))
            .zIndex(-abs(d))
    }
}

struct CoverArt: View {
    let album: Album, side: CGFloat, sharp: Bool
    var wait: Double?   // seconds until the large picture is read and saved, from a NAS perhaps; nil: not now, and the small one shows
    var floor: Color?   // in the row: with its reflection, and read only in its turn
    @State private var image: Picture?
    @State private var large: Picture?
    @Environment(\.accessibilityReduceMotion) private var still
    private static let kept: NSCache<NSString, Picture> = { let c = NSCache<NSString, Picture>(); c.countLimit = 12; return c }()

    var body: some View {
        VStack(spacing: 2) {
            ZStack {
                picture
                if sharp, wait != nil, let large { Image(large).resizable().scaledToFill().transition(.asymmetric(insertion: .opacity, removal: .identity)) }
            }.frame(width: side, height: side).clipped()
            if let floor {   // the shiny floor
                picture.frame(width: side, height: side).clipped().scaleEffect(y: -1).opacity(0.28)
                    .frame(height: side * 0.22, alignment: .top).clipped()
                    .overlay { LinearGradient(colors: [floor.opacity(0.2), floor], startPoint: .top, endPoint: .bottom) }.background(floor)
            }
        }
        .task(id: album.cover) { image = await small() }
        .task(id: image != nil ? wait : nil) {   // the small one first
            guard let wait, image != nil else { large = nil; return }
            let k = album.cover.absoluteString as NSString
            guard (try? await Task.sleep(for: .seconds(wait))) != nil else { return }   // not for covers that rush by
            var i = Self.kept.object(forKey: k)
            if i == nil { i = await big(); if let i { Self.kept.setObject(i, forKey: k) } }
            if let i, !Task.isCancelled { withAnimation(floor == nil || still ? nil : .easeOut(duration: 0.15)) { large = i } }
        }
    }

    private var picture: some View {
        ZStack {
            if let image { Image(image).resizable().scaledToFill() } else {
                Rectangle().fill(Color(white: 0.24))
                if side < 80 { Image(systemName: "music.note").foregroundStyle(.white.opacity(0.7)) } else { VStack(spacing: 6) { Text(album.title).font(.system(size: side * 0.08, weight: .semibold)); Text(album.artist).font(.system(size: side * 0.055)).opacity(0.7) }
                    .multilineTextAlignment(.center).foregroundStyle(.white).padding(side * 0.08) }
            }
        }
    }

    #if canImport(UIKit)   // the iPhone asks the Mac
    private func small() async -> Picture? { await Cover.of(album.cover) }
    private func big() async -> Picture? { await Cover.large(album.pictured) }
    #else
    private func small() async -> Picture? { await Cover.of(album.cover, turn: floor == nil ? nil : .row) }
    /// An open album's as it is now; the row's as the library knows it, which asks nothing of the NAS once it is on this Mac.
    private func big() async -> Picture? { floor == nil ? await Cover.large(album.pictured) : await Cover.large(album.cover, turn: .row) }
    #endif
}

/// The covers' colours as glass: Apple's system colours, as they are in dark or in light mode, blended round the wheel.
struct CoverGlass {
    private let wheel: [(at: Double, rgb: SIMD3<Double>)]   // where Look.name has them

    init(_ e: EnvironmentValues) {
        let all: [(Double, Color)] = [(0, .red), (30, .orange), (55, .yellow), (120, .green), (160, .mint), (180, .teal), (195, .cyan), (215, .blue), (245, .indigo), (275, .purple), (325, .pink), (360, .red)]
        wheel = all.map { d, c in let r = c.resolve(in: e); return (d / 360, SIMD3(Double(r.red), Double(r.green), Double(r.blue))) }
    }

    func ink(_ look: Look?) -> Color {
        guard let hue = look?.hue else { return Color(white: 0.08 + 0.92 * (look?.light ?? 0.5)) }
        let i = max(wheel.firstIndex { $0.at >= hue } ?? wheel.count - 1, 1), a = wheel[i - 1], b = wheel[i], v = a.rgb + (b.rgb - a.rgb) * min(max((hue - a.at) / (b.at - a.at), 0), 1)
        return Color(red: v.x, green: v.y, blue: v.z)
    }

    /// The colour of its sample rate.
    static func rate(_ a: Album) -> Color? { SoundFormat.tint(a.section).map { Color(red: $0.x, green: $0.y, blue: $0.z) } }

    /// The colour of its key.
    static func key(_ a: Album) -> Color? { a.key.map(Camelot.tint).map { Color(red: $0.x, green: $0.y, blue: $0.z) } }

    /// A drop of it: light from the top left, a glow inside the bottom, and its own light below.
    static func drop(_ look: Look?, _ d: CGFloat, own: Color? = nil) -> some View {
        Canvas { c, size in
            let r = CGRect(x: 4, y: 4, width: d, height: d), shape = Path(ellipseIn: r), ink = own ?? CoverGlass(c.environment).ink(look)
            c.drawLayer { l in l.addFilter(.blur(radius: 1.5)); l.fill(Path(ellipseIn: r.offsetBy(dx: 0, dy: 1.5)), with: .color(ink.opacity(0.55))) }
            c.fill(shape, with: .color(ink.opacity(0.92)))
            c.fill(shape, with: .linearGradient(Gradient(colors: [.white.opacity(0.3), .clear, .white.opacity(0.35)]), startPoint: r.origin, endPoint: CGPoint(x: r.midX, y: r.maxY)))
            c.stroke(Path(ellipseIn: r.insetBy(dx: 0.4, dy: 0.4)), with: .linearGradient(Gradient(colors: [.white.opacity(0.9), .white.opacity(0.1)]), startPoint: r.origin, endPoint: CGPoint(x: r.maxX, y: r.maxY)), lineWidth: 0.8)
        }.frame(width: d + 8, height: d + 8).padding(-4)
    }
}

/// The whole library as one slab of coloured glass: each album has the same share, and nothing is clear; by format, also within genres, in the colour of its sample rate, by tempo and by key in that of its key. The bubble is where you are, its dot in the last other hue you were on: drag it, and the covers follow. Click to go there; drag elsewhere to show only a stretch, and the bubble covers that; drag beside it again for all.
/// Lit: what is dragged over or chosen, else the genre, format, key or 10 BPM you are in.
struct Shelves: View {
    let albums: [Album], order: Order, strip: Strip, chosen: Set<Album.ID>, shelf: String?, middle: Int, roll: Double?, go: (Int) -> Void, follow: (Double) -> Void, drag: (ClosedRange<Int>) -> Void
    @GestureState private var marked: ClosedRange<Int>?   // while dragging beside the bubble
    @GestureState private var held: CGFloat?   // while dragging the bubble: it stays under the pointer
    @State private var grip: (from: CGPoint, bubble: Bool)?   // what this drag took hold of
    @State private var trail = Trail()
    @Environment(\.accessibilityReduceMotion) private var still
    private let end: CGFloat = 12   // the bubble stays inside

    var body: some View {
        GeometryReader { g in
            let room = max(g.size.width - 2 * end, 1), here = end + (strip.at.indices.contains(middle) ? strip.at[middle] : 0) * room
            let at = { (x: CGFloat) in Double((x - end) / room) }, picked = picked, held = held ?? roll.map { end + $0 * room }
            let from: CGFloat = picked.map { min(end + strip.at[$0.lowerBound] * room, here) } ?? here, to: CGFloat = picked.map { max(end + strip.at[$0.upperBound] * room, here) } ?? here   // the bubble's middle, or its two ends
            // By genre, format or tempo the bubble is as long as the one it is in. In the hand it reaches into the next one before the dot is there, whichever way it goes, and then draws its other end after it.
            let ends = { (x: CGFloat, loose: Bool) -> (CGFloat, CGFloat)? in
                let n = strip.shelves.count, reach: CGFloat = 0.35
                guard n > 1, let i = strip.shelves.firstIndex(where: { $0.contains(strip.album(at(x))) }) else { return nil }
                func edge(_ k: Int) -> CGFloat { k <= 0 ? 0 : k >= n ? g.size.width : end + CGFloat(strip.shelves[k].lowerBound) / CGFloat(albums.count) * room }
                var a = edge(i), b = edge(i + 1)
                let part = min(max((x - a) / (b - a), 0), 1)
                if loose { (a, b) = (a - (a - edge(i - 1)) * max(1 - part / reach, 0), b + (edge(i + 2) - b) * max(1 - (1 - part) / reach, 0)) }
                return (min(a + 14, x), max(b - 14, x))   // a small one is as round as by colour
            }
            let bubble = { (v: DragGesture.Value) -> Bool in
                if let grip, grip.from == v.startLocation { return grip.bubble }
                let (a, b): (CGFloat, CGFloat) = chosen.isEmpty ? ends(here, false) ?? (here, here) : (from, to)
                return a - 16...b + 16 ~= v.startLocation.x
            }
            let moved = { (v: DragGesture.Value) in abs(v.translation.width) >= (bubble(v) ? 1 : 4) }
            Canvas { c, size in slab(c, CGRect(x: 0, y: 5, width: size.width, height: 22), strip) }
                .overlay(alignment: .topLeading) {
                    let drop = held.map { min(max($0, chosen.isEmpty ? end : from), chosen.isEmpty ? end + room : to) } ?? here, (a, b) = picked != nil ? (from, to) : ends(drop, held != nil) ?? (drop, drop)
                    ZStack(alignment: .topLeading) {
                        knob(b - a + 28).scaleEffect(held != nil && a == b ? 1.12 : 1).position(x: (a + b) / 2, y: 16)
                        CoverGlass.drop(Look(hue: trail.last(on: under), light: 1), 14).scaleEffect(held == nil ? 1 : 1.12).position(x: drop, y: 16)
                        if held != nil || marked != nil, shelf != nil, !order.named, albums.indices.contains(middle) {   // the name of the section you are over
                            Text(order.shelf(albums[middle])).font(.callout.weight(.semibold)).fixedSize().padding(.horizontal, 10).padding(.vertical, 3).background(.regularMaterial, in: Capsule()).position(x: min(max(drop, 50), g.size.width - 50), y: 46)
                        }
                    }
                    .animation(still || held != nil || marked != nil ? nil : .spring(duration: 0.3, bounce: 0.2), value: [here, a, b]).animation(still ? nil : .spring(duration: 0.2), value: held == nil)
                }
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0).updating($marked) { v, m, _ in
                    m = chosen.isEmpty && !bubble(v) && moved(v) ? strip.stretch(at(v.startLocation.x), at(v.location.x)) : nil
                }.updating($held) { v, x, _ in x = bubble(v) && moved(v) ? v.location.x : nil }.onChanged { v in
                    if grip?.from != v.startLocation { grip = (v.startLocation, bubble(v)) }
                    if moved(v) { follow(strip.place(at(v.location.x))) }
                }.onEnded { v in
                    let x = at(v.location.x), on = bubble(v); grip = nil
                    if !moved(v) { if abs(v.location.x - here) > 16 { go(strip.album(x)) } } else if on { go(strip.album(x)) } else { follow(strip.place(x)); drag(strip.stretch(at(v.startLocation.x), x)) }
                })
        }.accessibilityHidden(true)   // the covers go to every album too
            .onChange(of: under, initial: true) { trail.went(under) }
    }

    private var keyed: Bool { order.keyed && albums.contains { $0.key != nil } }
    /// The slab's hue where you are.
    private var under: Double? {
        guard albums.indices.contains(middle) else { return nil }
        let a = albums[middle]
        return keyed ? a.key.flatMap { Trail.hue(Camelot.tint($0)) } : order.rated ? SoundFormat.tint(a.section).flatMap(Trail.hue) : a.look?.hue
    }

    /// What is dragged over or chosen, from the first to the last.
    private var picked: ClosedRange<Int>? {
        if let marked { return marked }
        guard !chosen.isEmpty, let a = albums.firstIndex(where: { chosen.contains($0.id) }), let b = albums.lastIndex(where: { chosen.contains($0.id) }) else { return nil }
        return a...b
    }

    /// Clear glass, the clearer the wider: the colours under it are what is chosen.
    private func knob(_ width: CGFloat) -> some View {
        let tint = width > 40 ? 0.04 : 0.18
        return Color.clear.frame(width: width, height: 28)
            .background {
                if #available(macOS 26, iOS 26, *) { Color.white.opacity(tint).clipShape(Capsule()).glassEffect(.clear, in: Capsule()) } else if width > 40 { Capsule().fill(.white.opacity(0.12)) } else { Capsule().fill(.regularMaterial) }
            }
            .overlay { if #unavailable(macOS 26, iOS 26) { Capsule().strokeBorder(LinearGradient(colors: [.white.opacity(0.95), .white.opacity(0.45)], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 1.5) } }   // Apple's glass has its own light
            .shadow(color: .black.opacity(0.3), radius: 3, y: 1.5)
    }

    private func slab(_ c: GraphicsContext, _ r: CGRect, _ strip: Strip) {
        let n = 160, own = !order.rated && !keyed   // own: the covers' colours; also by tempo until the first key is heard
        let glass = CoverGlass(c.environment), shape = Path(roundedRect: r, cornerRadius: 8, style: .continuous)
        var lit = picked.map { strip.at[$0.lowerBound] - 0.5 / Double(n)...strip.at[$0.upperBound] + 0.5 / Double(n) }
        if lit == nil, let s = strip.shelves.first(where: { $0.contains(middle) }) { lit = Double(s.lowerBound) / Double(albums.count)...Double(s.upperBound) / Double(albums.count) }
        func ink(_ a: Album) -> Color { own ? glass.ink(a.look) : (keyed ? CoverGlass.key(a) : CoverGlass.rate(a)) ?? Color(white: 0.45) }
        let spots: [(x: Double, ink: Color)] = own && albums.count <= n ? zip(strip.at, albums).map { ($0, ink($1)) } : albums.isEmpty ? [] : (0..<n).map { i in
            let x = (Double(i) + 0.5) / Double(n)
            return (x, ink(albums[strip.album(x)]))
        }
        func colours(_ most: Double) -> GraphicsContext.Shading {
            .linearGradient(Gradient(stops: spots.map { s in
                .init(color: s.ink.opacity(most * (lit.map { $0.contains(s.x) ? 1 : strip.shelves.isEmpty ? 0.3 : 0.6 } ?? 1)), location: s.x)
            }), startPoint: CGPoint(x: r.minX + end, y: 0), endPoint: CGPoint(x: r.maxX - end, y: 0))
        }
        func down(_ stops: [Gradient.Stop]) -> GraphicsContext.Shading { .linearGradient(Gradient(stops: stops), startPoint: CGPoint(x: 0, y: r.minY), endPoint: CGPoint(x: 0, y: r.maxY)) }
        c.drawLayer { l in l.addFilter(.blur(radius: 3)); l.fill(Path(roundedRect: r.insetBy(dx: 3, dy: 2).offsetBy(dx: 0, dy: 4), cornerRadius: 8), with: colours(0.6)) }   // its light on the ground
        c.fill(shape, with: .color(.white.opacity(0.08)))   // clear glass
        c.fill(shape, with: colours(0.96))
        c.fill(shape, with: down([.init(color: .white.opacity(0.3), location: 0), .init(color: .white.opacity(0.07), location: 0.45), .init(color: .clear, location: 0.6), .init(color: .white.opacity(0.2), location: 1)]))
        c.stroke(Path(roundedRect: r.insetBy(dx: 0.4, dy: 0.4), cornerRadius: 8, style: .continuous), with: down([.init(color: .white.opacity(0.8), location: 0), .init(color: .white.opacity(0.15), location: 0.6), .init(color: .white.opacity(0.35), location: 1)]), lineWidth: 0.8)
    }
}

/// The names of the sections below the bar, each from where its section starts; the one you are in stands out. A click goes to its first album.
struct ShelfNames: View {
    let strip: Strip, widths: [Double], middle: Int, go: (Int) -> Void
    @Environment(\.accessibilityReduceMotion) private var still
    private static let size: CGFloat = 14, end: CGFloat = 12   // as in Shelves

    /// How wide each name is, in the heavier type, so that nothing moves when one stands out. For each order and library once.
    static func widths(_ strip: Strip) -> [Double] { strip.names.map { ceil(($0.text as NSString).size(withAttributes: [.font: Face.systemFont(ofSize: size, weight: .semibold)]).width) + 2 } }

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .topLeading) {
                ForEach(strip.labels(widths, along: max(g.size.width - 2 * Self.end, 1), here: middle), id: \.i) { l in
                    let n = strip.names[l.i], on = n.albums.contains(middle), count = "\(n.albums.count.formatted()) album\(n.albums.count == 1 ? "" : "s")"
                    Button { go(n.albums.lowerBound) } label: {
                        Text(n.text).font(.system(size: Self.size, weight: on ? .semibold : .regular)).lineLimit(1).opacity(on ? 1 : 0.8).frame(width: l.width, height: 22, alignment: .leading).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain).help("\(n.text), \(count)").accessibilityLabel(n.text).accessibilityValue(count).accessibilityAddTraits(on ? .isSelected : [])
                    .offset(x: Self.end + l.x).transition(.opacity)
                }
            }.animation(still ? nil : .easeOut(duration: 0.2), value: strip.shelves.firstIndex { $0.contains(middle) })
        }.frame(height: 22)
    }
}

private extension Order { var half: Bool { self == .genre || self == .format } }   // of the order by both

/// The library's orders on a glass slider, for the bar of a player, too: click one, or drag the glass. Another click on Tempo changes between tempo and key. A double-click on Genre or Format sorts by both, with the glass over the two.
struct OrderSlider: View {
    /// The covers don't show: a click leads to them, and Tempo doesn't change to key.
    var away = false
    var then: () -> Void = {}   // after each click, also on the order that is chosen already
    @AppStorage("libraryOrder") private var order = Order.tempo
    @AppStorage("libraryByKey") private var byKey = false   // which half of Tempo was used last
    @GestureState private var moved: CGFloat?
    @Environment(\.accessibilityReduceMotion) private var still
    var h: CGFloat = 28
    @State private var last = Date.distantPast
    var w: CGFloat = 60
    private let all: [Order] = [.colour, .tempo, .genre, .format, .artist, .date]

    var body: some View {
        let start = CGFloat(all.firstIndex(of: order == .key ? .tempo : order == .both ? .genre : order) ?? 0) * w, place = { (by: CGFloat) in min(max(start + by, 0), CGFloat(all.count - 1) * w) }
        ZStack(alignment: .leading) {
            ChosenGlass().frame(width: order == .both && moved == nil ? 2 * w : w, height: h).scaleEffect(moved == nil ? 1 : 1.06).offset(x: place(moved ?? 0))
            HStack(spacing: 0) {
                ForEach(all) { o in
                    Button { if o == .tempo && order.keyed && !away { byKey.toggle() }; pick(o.half && twice ? .both : o); last = .now } label: { Text(o == .tempo && byKey ? Order.key.label : o.label).fontWeight(on(o) ? .semibold : .regular).frame(width: w, height: h).contentShape(Rectangle()) }
                        .buttonStyle(.plain).accessibilityAddTraits(on(o) ? .isSelected : []).help(o.half ? "Double-click to sort by genre and format" : o == .tempo && order.keyed && !away ? "Click for \(byKey ? "tempo" : "key")" : "")
                }
            }
        }
        .contentShape(Rectangle())
        .highPriorityGesture(DragGesture(minimumDistance: 3).updating($moved) { v, m, _ in m = v.translation.width }
            .onEnded { v in pick(all[Int((place(v.translation.width) / w).rounded())]) })
        .animation(still ? nil : .spring(duration: 0.35, bounce: 0.25), value: order).animation(still ? nil : .spring(duration: 0.3), value: moved == nil)
        .padding(3).background(.primary.opacity(0.09), in: Capsule()).fixedSize()
        .accessibilityElement(children: .contain).accessibilityLabel("Sort by").accessibilityAction(named: "Genre and Format") { order = .both; then() }
    }

    private func pick(_ o: Order) { order = o == .tempo && byKey ? .key : o; then() }
    private func on(_ o: Order) -> Bool { o == order || o == .tempo && order == .key || order == .both && o.half }
    #if os(macOS)
    private var twice: Bool { NSApp.currentEvent.map { [.leftMouseDown, .leftMouseUp].contains($0.type) && $0.clickCount == 2 } ?? false }
    #else
    private var twice: Bool { last.timeIntervalSinceNow > -0.4 }   // the finger's click before this one
    #endif
}

/// The glass over what is chosen.
private struct ChosenGlass: View {
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        if #available(macOS 26, iOS 26, *) { Color.clear.glassEffect(.regular, in: Capsule()).allowsHitTesting(false) } else {
            Capsule().fill(scheme == .dark ? Color(white: 0.4) : .white)
                .overlay { Capsule().strokeBorder(LinearGradient(colors: [.white.opacity(0.7), .white.opacity(0.1)], startPoint: .top, endPoint: .bottom), lineWidth: 1) }
                .shadow(color: .black.opacity(0.22), radius: 5, y: 2).allowsHitTesting(false)
        }
    }
}

/// One round button beside OrderSlider, as high: lit when all editions of an album are one, dim when each has its own cover. For MusicLibrary.editions.
struct EditionsButton: View {
    @Binding var on: Bool
    @Environment(\.accessibilityReduceMotion) private var still
    static let wide: CGFloat = 34   // as high as OrderSlider

    var body: some View {
        Button { on.toggle() } label: {
            Image(systemName: "square.stack").fontWeight(on ? .semibold : .regular).foregroundStyle(on ? .primary : .secondary).frame(width: Self.wide - 6, height: Self.wide - 6)
                .background { if on { ChosenGlass() } }
                .padding(3).background(.primary.opacity(0.09), in: Circle()).contentShape(Circle())
        }
        .buttonStyle(.plain).fixedSize().animation(still ? nil : .easeOut(duration: 0.2), value: on)
        .help(on ? "All editions of an album are one. Click to show each by itself" : "Each edition is an album by itself. Click to show them as one")
        .accessibilityLabel("Editions as One Album").accessibilityValue(on ? "On" : "Off").accessibilityAddTraits(on ? .isSelected : [])
    }
}
