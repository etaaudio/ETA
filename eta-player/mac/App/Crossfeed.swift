// DSP: the bar's button, and the window below the bar with every effect and crossfeed's stage. The drawings are from BAE Sender (app/BAEPlayer.swift); the wells and the glass around them are the player's own.
// SPDX-License-Identifier: MPL-2.0
import SwiftUI

private extension Color {
    static let ink = Color.primary, soft = Color.primary.opacity(0.7), asked = Color.orange   // soft: .secondary is too pale on the glass
    static let glow = Color(red: 1.000, green: 0.420, blue: 0.341)   // BAE's --tube-glow, #ff6b57
}
private let ohms: [Int: String] = [-1: "0.1 Ω", 0: "1 Ω", 1: "10 Ω", 2: "100 Ω", 3: "1 kΩ", 4: "10 kΩ", 5: "100 kΩ", 6: "1 MΩ"]

/// The crossfeed of what plays the music, a receiver or an output of this Mac: for the button in the bar and the window over the player.
@MainActor final class Crossfeed: ObservableObject {
    static let shared = Crossfeed()
    @Published private var feed = Feed()
    @Published private var asked: Bool?   // of a receiver, until ETA's service says the same
    @Published private var askedModes: Bool?   // the button in the bar, as long
    @Published var open = false
    private var id = ""
    private var last: Task<Void, Never>?
    private var turn: Task<Void, Never>?   // each command to a receiver's service waits for the one before, else a slow On could arrive after Off
    private var words: [String: (is: String, until: Date)] = [:]   // dither and dsd as asked of a receiver's service: its status is up to a second old, and Off right after On would go by it

    /// ETA's service keeps whether a receiver's is on. An output's needs Convert When Needed: it is off without it, and turns it on.
    func of(_ p: Player) -> Binding<Feed> {
        let id = p.here?.id ?? "receiver"
        return Binding(get: {
            var f = id == self.id ? self.feed : Feed.of(id)
            f.on = p.here == nil ? self.asked ?? (p.status["crossfeed"] as? String ?? "off" != "off") : f.on && self.converts
            return f
        }, set: { f in
            self.askedModes = nil
            if f.on { self.wake(p) }
            self.id = id; self.feed = f; f.keep(id)
            self.last?.cancel(); self.asked = nil
            if p.here != nil {
                let converts = self.converts
                if f.on, !converts { UserDefaults.standard.set(true, forKey: "convert") }
                Task.detached { if f.on, !converts { Here.shared.convert(true) }; Here.shared.crossfeed() }
                return
            }
            self.asked = f.on
            self.last = Task {   // a slider moves often: one command after the other
                try? await Task.sleep(for: .milliseconds(50)); if Task.isCancelled { return }
                self.turn = p.sent(f.command, after: self.turn)
                try? await Task.sleep(for: .seconds(2)); if !Task.isCancelled { self.asked = nil }
            }
        })
    }

    /// A receiver's setting: as asked, for 2 s, else as its service says.
    private func word(_ p: Player, _ what: String) -> String? {
        guard let now = p.status[what] as? String else { return nil }
        return words[what].flatMap { $0.until > Date() ? $0.is : nil } ?? now
    }
    private func say(_ p: Player, _ what: String, _ to: String) {
        objectWillChange.send()
        words[what] = (to, Date().addingTimeInterval(2)); turn = p.sent("\(what) \(to)", after: turn)
    }
    /// One effect is turned on after Off: from here on songs get their dither again.
    private func wake(_ p: Player) {
        let id = p.here?.id ?? "receiver"
        guard Here.off(id) else { return }
        Here.off(id, false)
        if p.here != nil { Task.detached { Here.shared.dither() } } else if word(p, "dither") == "off", UserDefaults.standard.string(forKey: "modes dither") != "off" { say(p, "dither", "auto") }
    }

    private var converts: Bool { UserDefaults.standard.object(forKey: "convert") as? Bool ?? true }

    /// Whether the ETA Filter runs in what plays. Only on an output of this Mac, whose second process says so: it knows which songs are lossy (windows/lossy.h).
    func filtering(_ p: Player) -> Bool { p.here.map { converts && Here.filter($0.id) == true && !Here.off($0.id) } == true && p.player?["filter"] as? Bool == true }
    /// Whether what plays on an output of this Mac gets dither: whatever ETA changes there does, and always a lossy song, and DSD made into PCM.
    func dithering(_ p: Player) -> Bool {
        guard p.here != nil, converts, let pl = p.player else { return false }
        return pl["to_rate"] as? Int ?? 0 > 0 || (pl["dsd_rate"] as? Int ?? 0 > 0 && pl["dop"] as? Bool != true && pl["bit_perfect"] as? Bool == false)
    }
    /// Its switch, off until the user turns it on. Each output keeps its own. It needs Convert When Needed, as crossfeed does.
    func filter(_ p: Player) -> Binding<Bool> {
        Binding(get: { p.here.map { self.converts && Here.filter($0.id) == true } == true }, set: { on in
            guard let id = p.here?.id else { return }
            let converts = self.converts
            self.objectWillChange.send()
            if on { self.wake(p) }
            UserDefaults.standard.set(on, forKey: "filter \(id)")
            if on, !converts { UserDefaults.standard.set(true, forKey: "convert") }
            Task.detached { if on, !converts { Here.shared.convert(true) }; Here.shared.filter() }
        })
    }

    /// The button in the bar: whether anything is on that changes the sound, chosen or by itself. Turned off with it, ETA changes only what the device can't play, and the volume.
    func modes(_ p: Player) -> Bool {
        if let askedModes { return askedModes }
        if of(p).wrappedValue.on { return true }
        if let id = p.here?.id { return converts && !Here.off(id) && (Here.filter(id) == true || Here.chosen(id) > 0 || dithering(p)) }
        return word(p, "dither") == "on" || !["auto", ""].contains(word(p, "dsd") ?? "")
    }

    /// Off, what was chosen is kept for the next time. All of it is asked for each time, whatever the status says. Off when all is off already forgets nothing.
    func setModes(_ p: Player, _ on: Bool) {
        let d = UserDefaults.standard, feed = of(p), was = modes(p)
        Here.off(p.here?.id ?? "receiver", !on)
        feed.wrappedValue.on = on
        if let id = p.here?.id {
            if on {
                if d.bool(forKey: "modes filter \(id)") { d.set(true, forKey: "filter \(id)") }
                if case let r = d.integer(forKey: "modes dsd \(id)"), r > 0 { Here.choose(r, id) }
            } else {
                if was { d.set(Here.chosen(id), forKey: "modes dsd \(id)"); d.set(Here.filter(id) == true, forKey: "modes filter \(id)") }
                Here.choose(nil, id)
                if Here.filter(id) == true { d.removeObject(forKey: "filter \(id)") }   // one effect turned on later brings back only itself
            }
            Task.detached { Here.shared.dither(); Here.shared.filter(); Here.shared.rate() }   // each says what is set by the time it is its turn
        } else {
            for (what, first, off) in [("dither", "on", "off"), ("dsd", "auto", "auto")] {   // dither auto would still be there for lossy songs
                guard let now = word(p, what) else { continue }
                if !on, was { d.set(now, forKey: "modes \(what)") }
                say(p, what, on ? d.string(forKey: "modes \(what)") ?? first : off)
            }
        }
        askedModes = on
        Task { try? await Task.sleep(for: .seconds(2)); if askedModes == on { askedModes = nil } }
    }
}

/// A sine wave in steps, as a DAC holds each sample: the DSP button's icon.
struct SteppedSine: Shape {
    var steps = 8
    func path(in r: CGRect) -> Path {
        Path { p in
            for i in 0..<steps {
                let w = r.width / CGFloat(steps), y = r.midY - r.height / 2 * sin(2 * .pi * (CGFloat(i) + 0.5) / CGFloat(steps))   // each step holds the wave's middle
                if i == 0 { p.move(to: CGPoint(x: r.minX, y: y)) } else { p.addLine(to: CGPoint(x: r.minX + w * CGFloat(i), y: y)) }
                p.addLine(to: CGPoint(x: r.minX + w * CGFloat(i + 1), y: y))
            }
        }
    }
}

/// One period of a smooth sine wave: the DSP button's icon while anything is on.
struct SmoothSine: Shape {
    func path(in r: CGRect) -> Path {
        Path { p in
            for i in 0...32 {
                let t = CGFloat(i) / 32, at = CGPoint(x: r.minX + r.width * t, y: r.midY - r.height / 2 * sin(2 * .pi * t))
                if i == 0 { p.move(to: at) } else { p.addLine(to: at) }
            }
        }
    }
}

/// DSP in the bar. A click opens its window, and a double-click turns all of it on or off. While anything is on, its wave is smooth and glows in the colour of BAE's effects.
struct DSPButton: View {
    @ObservedObject var p: Player
    @ObservedObject private var c = Crossfeed.shared
    @AppStorage("convert") private var convert = true   // drawn again when it changes
    @State private var first: Task<Void, Never>?   // a click that may become a double-click
    @State private var was = false   // whether the window was open before it

    var body: some View {
        let on = c.modes(p), can = p.here != nil || p.status["crossfeed"] is String
        Button { click(NSApp.currentEvent.map { [.leftMouseDown, .leftMouseUp].contains($0.type) ? $0.clickCount : 1 } ?? 1, on) } label: {
            (on ? AnyShape(SmoothSine()) : AnyShape(SteppedSine())).stroke(on ? AnyShapeStyle(Color.glow) : AnyShapeStyle(.primary), style: StrokeStyle(lineWidth: on ? 2 : 1.6, lineCap: .round, lineJoin: .round))
                .frame(width: 22, height: 15).shadow(color: on ? Color.glow.opacity(0.8) : .clear, radius: 5)
                .frame(width: 36, height: 36).contentShape(Rectangle())
        }
        .buttonStyle(.plain).disabled(!can).opacity(can ? 1 : 0.4)
        .help("Click for DSP: crossfeed, dither and more. Double-click to turn \(on ? "every effect off" : "crossfeed and what you chose before on")")
        .accessibilityLabel("DSP").accessibilityValue(on ? "On" : "Off").accessibilityAction(named: on ? "Turn Off" : "Turn On") { c.setModes(p, !on) }
    }

    /// The window waits a moment for the second click, so that a double-click doesn't make it flash. After a slow one it is again as before.
    private func click(_ count: Int, _ on: Bool) {
        if count == 2 { first?.cancel(); c.open = was; c.setModes(p, !on) }
        else if count < 2 { was = c.open; first = Task { try? await Task.sleep(for: .milliseconds(220)); if !Task.isCancelled { c.open = !was } } }
    }
}

/// The window, below the bar as what the search finds. A click beside it or Esc closes it.
struct DSPOver: View {
    @ObservedObject var p: Player
    let wide: CGFloat, end: CGFloat   // from its right end to the window's
    let tint: Color, floor: Color   // the album's
    @ObservedObject private var c = Crossfeed.shared

    var body: some View {
        ZStack(alignment: .topTrailing) {
            Color.clear
            if c.open {
                Color.clear.contentShape(Rectangle()).onTapGesture { c.open = false }.accessibilityHidden(true)
                let window = DSPWindow(p: p, calm: tint, wide: wide, close: { c.open = false })
                ViewThatFits(in: .vertical) { window; ScrollView { window }.scrollIndicators(.never).frame(width: wide) }   // it scrolls in a very low window
                    .modifier(OnFloor(floor: floor, round: 28))
                    .contentShape(Rectangle()).onTapGesture {}
                    .padding(.trailing, end).padding(.vertical, 6).transition(.opacity)
            }
        }.animation(.easeOut(duration: 0.15), value: c.open)
    }
}

// MARK: the effects

/// One row of the DSP window. A new effect is one more entry in Crossfeed.effects.
struct Effect: Identifiable {
    enum Control { case none, crossfeed, toggle(Binding<Bool>, String), choice(Binding<String>, [(String, String)]) }
    let id: String, name: String, about: String
    var value: String   // what it does now: Off, a mode, a number
    var on = false   // whether it changes the sound now
    var control = Control.none
    var ready = true
}

extension Crossfeed {
    /// Every effect there is for what plays the music, in the window's order.
    func effects(_ p: Player) -> [Effect] {
        let feed = of(p).wrappedValue
        var all = [Effect(id: "crossfeed", name: "Crossfeed", about: "Brings the two sides of headphones together, as speakers do.", value: feed.on ? feed.shown.capitalized : "Off", on: feed.on, control: .crossfeed)]
        if let id = p.here?.id {
            let d = UserDefaults.standard, volume = d.object(forKey: "volume") == nil ? 100 : Int(d.double(forKey: "volume").rounded()), rate = Here.rate(id)
            all += [
                Effect(id: "dither", name: "Dither", about: "Added by itself to lossy songs, and while ETA changes the sound: volume, crossfeed or a conversion.", value: !converts ? "Off" : Here.off(id) ? "When Needed" : "Automatic", on: converts && (volume < 100 || feed.on) || dithering(p)),
                Effect(id: "volume", name: "Volume", about: "Below 100 %, the music is turned down here. Set it under Play To.", value: converts ? "\(volume) %" : "Off", on: converts && volume < 100),
                Effect(id: "rate", name: "Sample Rate", about: "One rate, or DSD, for every song. Set it under Play To.", value: rate == 0 ? "Automatic" : rate < 1000 ? "DSD\(rate)" : "\(String(format: "%g", Double(rate) / 1000)) kHz", on: converts && rate > 0),
            ]
        } else {
            if let dither = word(p, "dither") {
                let words = [("auto", "Automatic"), ("on", "On"), ("off", "Off")]
                all.append(Effect(id: "dither", name: "Dither", about: "Automatic: only while ETA changes the sound. On: also for other apps' sound.", value: words.first { $0.0 == dither }?.1 ?? dither, on: dither == "on",
                                  control: .choice(Binding(get: { dither }, set: { Here.off("receiver", false); self.say(p, "dither", $0) }), words)))
            }
            if let dsd = word(p, "dsd") {
                let words = [("auto", "Automatic"), ("native", "Native"), ("dop", "DoP"), ("pcm", "PCM")]
                all.append(Effect(id: "dsd", name: "DSD", about: "Automatic: native DSD if the DAC takes it, else PCM.", value: words.first { $0.0 == dsd }?.1 ?? dsd, on: dsd != "auto",
                                  control: .choice(Binding(get: { dsd }, set: { if $0 != "auto" { self.wake(p) }; self.say(p, "dsd", $0) }), words)))
            }
        }
        let filter = self.filter(p)
        let installed = p.here != nil && out_filter_there((p.player?["filter_installed"] as? Bool).map { $0 ? 1 : 0 } ?? -1)   // not on receivers: eta-sender makes their sound
        all.append(!installed ? Effect(id: "eta filter", name: "ETA Filter", about: "A filter of ETA's own.", value: "Coming soon", ready: false)
            : Effect(id: "eta filter", name: "ETA Filter", about: "A little more sub-bass.", value: filter.wrappedValue ? "On" : "Off", on: filtering(p),
                     control: .toggle(filter, "It is off until you switch it on. The music is a little quieter with it, so that nothing clips.")))
        return all
    }
}

/// Glass like that of the bar around its buttons, for icons that aren't there yet.
struct Pill: ViewModifier {
    func body(content: Content) -> some View { if #available(macOS 26, *) { content.frame(height: 36).glassEffect(.regular, in: .capsule) } else { content } }
}

/// What opens out of the bar looks like the player at the bottom: the same glass on the window's colour, so that no cover shines through it.
struct OnFloor: ViewModifier {
    let floor: Color
    var round: CGFloat = 20
    func body(content: Content) -> some View {
        let shape = RoundedRectangle(cornerRadius: round, style: .continuous)
        if #available(macOS 26, *) { content.clipShape(shape).glassEffect(.regular, in: shape).background(floor, in: shape) } else {
            content.background(.primary.opacity(0.12)).background(floor).clipShape(shape).overlay { shape.strokeBorder(.white.opacity(0.18)).allowsHitTesting(false) }.shadow(color: .black.opacity(0.3), radius: 14, y: 4)
        }
    }
}

// MARK: the layers
// From the back to the front: the window (OnFloor), lights in the album's colour, frosted panes that hold what is drawn or set, and clear glass on them: a lens over the chosen kind, lenses with icons, and all the drawings are made of. Clear glass never lies over other clear glass.

/// Soft lights behind the frosted panes, which would have nothing to blur without them: the album's colour, and its neighbours on both sides.
private struct Lights: View {
    let calm: Color
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        GeometryReader { geo in
            let w = geo.size.width, h = geo.size.height
            ForEach([(0.12, 0.3, 0.0), (0.95, 0.42, 28), (0.3, 0.98, -24)], id: \.0) { x, y, turn in
                Circle().fill(calm).hueRotation(.degrees(turn)).frame(width: w * 0.62, height: w * 0.62).position(x: w * x, y: h * y)
            }
        }.blur(radius: 60).opacity(scheme == .dark ? 0.32 : 0.34).allowsHitTesting(false).accessibilityHidden(true)
    }
}

/// Light along the edge of glass: bright where it comes in, and again where it goes out.
private struct Edge<S: InsettableShape>: View {
    let shape: S
    var bright = 1.0
    var body: some View { shape.strokeBorder(LinearGradient(colors: [.white.opacity(0.85 * bright), .white.opacity(0.08 * bright), .white.opacity(0.45 * bright)], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 1).allowsHitTesting(false) }
}

/// A round lens with an icon in it: clear in the middle, thick at the rim, with the light gathered below.
private struct Lens: ViewModifier {
    let side: CGFloat
    @Environment(\.colorScheme) private var scheme
    func body(content: Content) -> some View {
        let dark = scheme == .dark
        content.frame(width: side, height: side)
            .background {
                ZStack {
                    if #available(macOS 26, *) { Color.clear.glassEffect(.clear, in: Circle()) }
                    Circle().fill(RadialGradient(colors: [.white.opacity(dark ? 0.02 : 0.25), .white.opacity(dark ? 0.05 : 0.35), .white.opacity(dark ? 0.26 : 0.8)], center: .center, startRadius: 0, endRadius: side / 2))
                    Ellipse().fill(.white.opacity(dark ? 0.3 : 0.9)).frame(width: side * 0.5, height: side * 0.16).blur(radius: 2.5).offset(y: side * 0.33)
                    Edge(shape: Circle(), bright: dark ? 0.8 : 1)
                }.shadow(color: .black.opacity(dark ? 0.3 : 0.14), radius: 4, y: 2)
            }
    }
}

/// A frosted pane that holds what is drawn or set.
private struct Well: ViewModifier {
    @Environment(\.colorScheme) private var scheme
    func body(content: Content) -> some View {
        let dark = scheme == .dark, shape = RoundedRectangle(cornerRadius: 14, style: .continuous)   // the window's 28 less the 14 between them
        content.padding(12).frame(maxWidth: .infinity)
            .background {
                ZStack {
                    if #available(macOS 26, *) { Color.clear.glassEffect(.regular, in: shape) } else { shape.fill(.thinMaterial) }
                    shape.fill(LinearGradient(colors: [.white.opacity(dark ? 0.1 : 0.45), .white.opacity(dark ? 0.02 : 0.15)], startPoint: .top, endPoint: .bottom))
                    Edge(shape: shape, bright: dark ? 0.45 : 1)
                }.shadow(color: .black.opacity(dark ? 0.25 : 0.08), radius: 8, y: 3)
            }
    }
}

/// Arrows from both sides, and the sound where they meet: the more crossfeed, the more of it. A crossed circle for Off, sliders for Custom and a resistor, and the same hand for the sliders' icons.
private struct Glyph: View {
    let kind: String, color: Color
    static let level: [String: [Double]] = ["amount": [6, 11, 16, 22], "cutoff": [22, 22, 14, 6]]
    static let bars: [String: Int] = ["low": 1, "medium": 3, "strong": 5]
    var body: some View {
        Canvas { ctx, size in
            let k = size.width / 44, thick = max(2, 1.4 / k)   // small, its lines stay as thick as those of macOS's symbols
            ctx.scaleBy(x: k, y: k)
            func line(_ points: [(Double, Double)]) {
                var p = Path(); p.addLines(points.map { CGPoint(x: $0.0, y: $0.1) })
                ctx.stroke(p, with: .color(color), style: StrokeStyle(lineWidth: thick, lineCap: .round, lineJoin: .round))
            }
            func bar(_ x: Double, _ y: Double, _ w: Double, _ h: Double) { ctx.fill(Path(roundedRect: CGRect(x: x, y: y, width: w, height: h), cornerRadius: min(w, h) / 2), with: .color(color)) }
            if let n = Self.bars[kind] {
                let half = Double(n - 1) / 2
                for i in 0..<n {
                    let off = Double(i) - half, tall = 10 + 6 * half - 5 * abs(off)
                    bar(20.5 + off * 5, 14 - tall / 2, 3, tall)
                }
                for side in [-1.0, 1] {
                    let tip = 22 + side * (half * 5 + 6), back = tip + side * 3.6
                    line([(22 + side * 20, 14), (tip, 14)]); line([(back, 10.4), (tip, 14), (back, 17.6)])
                }
            } else if kind == "off" {
                ctx.stroke(Path(ellipseIn: CGRect(x: 12.5, y: 4.5, width: 19, height: 19)), with: .color(color), lineWidth: thick); line([(15.3, 7.3), (28.7, 20.7)])
            } else if kind == "custom" {
                for (y, x) in [(5.0, 28.0), (14, 15), (23, 24)] { line([(8, y), (x - 5, y)]); line([(x + 5, y), (36, y)]); bar(x - 2, y - 4, 4, 8) }
            } else if let tall = Self.level[kind] {
                for (i, h) in tall.enumerated() { bar(9 + Double(i) * 7.5, 25 - h, 4, h) }
            } else if kind == "delay" {   // here at once, there later
                bar(6, 3, 4, 22); bar(34, 3, 4, 22); for x in [16.0, 22, 28] { bar(x - 1.7, 12.3, 3.4, 3.4) }
            } else if kind == "source" {
                bar(5, 3, 4, 22); bar(12, 8, 4, 12); line([(22, 14), (39, 14)]); line([(33, 8), (39, 14), (33, 20)])
            } else {   // the resistor
                line([(4, 14), (9, 14), (12, 8.5), (17, 19.5), (22, 8.5), (27, 19.5), (32, 8.5), (35, 14), (40, 14)])
            }
        }.aspectRatio(44.0 / 28, contentMode: .fit).accessibilityHidden(true)
    }
}

/// The kinds on glass like the search's in the bar, and over the chosen one the glass of the library's filters (OrderSlider): click one, or drag it. It is a lens: what is below it is larger, and in the album's colour while crossfeed is on.
struct CrossfeedKinds: View {
    @Binding var feed: Feed
    let calm: Color, wide: CGFloat
    private static let all = ["off"] + Feed.modes
    @GestureState private var moved: CGFloat?
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var still
    private let h: CGFloat = 30   // 36 with its edge, as the search

    var body: some View {
        let all = Self.all, w = (wide - 6) / CGFloat(all.count), start = CGFloat(all.firstIndex(of: feed.shown) ?? 0) * w, place = { (by: CGFloat) in min(max(start + by, 0), CGFloat(all.count - 1) * w) }
        let x = place(moved ?? 0), big = moved == nil ? 1 : 1.06, lens = { Capsule().frame(width: w, height: h).scaleEffect(big).offset(x: x) }
        ZStack(alignment: .leading) {
            icons(w, .ink).mask { ZStack(alignment: .leading) { Rectangle(); lens().blendMode(.destinationOut) }.compositingGroup() }
            glass.frame(width: w, height: h).scaleEffect(big).offset(x: x)
            icons(w, feed.on ? calm : .ink).brightness(feed.on && scheme == .dark ? 0.2 : 0).scaleEffect(1.2, anchor: UnitPoint(x: (x + w / 2) / (wide - 6), y: 0.5)).mask(alignment: .leading) { lens() }
        }.frame(width: wide - 6, height: h).padding(3).background { if #available(macOS 26, *) { Color.primary.opacity(scheme == .dark ? 0 : 0.09).clipShape(Capsule()).glassEffect(.regular, in: Capsule()) } else { Capsule().fill(.primary.opacity(0.09)) } }
        .accessibilityHidden(true)
        .overlay {
            HStack(spacing: 0) {
                ForEach(all, id: \.self) { m in
                    Button { choose(m) } label: { Color.clear.contentShape(Rectangle()) }.buttonStyle(.plain).frame(width: w).help(m.capitalized).accessibilityLabel(m.capitalized).accessibilityAddTraits(feed.shown == m ? .isSelected : [])
                }
            }
        }
        .contentShape(Rectangle())
        .highPriorityGesture(DragGesture(minimumDistance: 3).updating($moved) { v, m, _ in m = v.translation.width }
            .onEnded { v in let m = all[Int((place(v.translation.width) / w).rounded())]; if m != feed.shown { choose(m) } })
        .animation(still ? nil : .spring(duration: 0.2, bounce: 0.15), value: feed.shown).animation(still ? nil : .spring(duration: 0.2), value: moved == nil)
        .accessibilityElement(children: .contain).accessibilityLabel("Crossfeed")
    }

    /// Off keeps the mode for the next time; any other turns crossfeed on.
    private func choose(_ m: String) { var f = feed; f.on = m != "off"; if f.on { f.pick(m) }; feed = f }

    private func icons(_ w: CGFloat, _ color: Color) -> some View {
        HStack(spacing: 0) { ForEach(Self.all, id: \.self) { Glyph(kind: $0, color: color).frame(maxWidth: 36).padding(.horizontal, 6).frame(width: w) } }.frame(height: h)
    }

    @ViewBuilder private var glass: some View {
        if #available(macOS 26, *) { Color.white.opacity(scheme == .dark ? 0.14 : 0).clipShape(Capsule()).glassEffect(.regular, in: Capsule()) } else {
            Capsule().fill(scheme == .dark ? Color(white: 0.4) : .white)
                .overlay { Capsule().strokeBorder(LinearGradient(colors: [.white.opacity(0.7), .white.opacity(0.1)], startPoint: .top, endPoint: .bottom), lineWidth: 1) }
                .shadow(color: .black.opacity(0.22), radius: 5, y: 2)
        }
    }
}

/// All effects, one row each, and below them crossfeed's own: its kinds, its stage and what can be set.
struct DSPWindow: View {
    @ObservedObject var p: Player
    var calm = Color.accentColor, wide: CGFloat = 440
    var close: () -> Void = {}
    @ObservedObject private var c = Crossfeed.shared
    @AppStorage("convert") private var convert = true   // drawn again when these change
    @AppStorage("volume") private var volume = 100.0
    @State private var feeds = true   // crossfeed's own shows

    var body: some View {
        let feed = c.of(p), on = c.modes(p)
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("DSP").font(.headline).foregroundStyle(Color.ink)
                Spacer()
                Toggle("All", isOn: Binding(get: { on }, set: { c.setModes(p, $0) })).toggleStyle(.switch).controlSize(.small)
                    .help("Turns \(on ? "every effect off" : "crossfeed and what you chose before on"), as a double-click on the button in the bar does")
            }.padding(.horizontal, 4)
            VStack(spacing: 10) {
                let all = c.effects(p)
                ForEach(all) { e in
                    row(e)
                    if e.id != all.last?.id { Divider() }
                }
            }.modifier(Well())
            if feeds { crossfeed(feed) }
        }.padding(14).frame(width: wide).background { Lights(calm: calm) }
        .background { Button("Close", action: close).keyboardShortcut(.cancelAction).opacity(0).accessibilityHidden(true) }.tint(calm).accessibilityAction(.escape, close)
    }

    /// Its name and what it does, and on the right what it does now, or a menu.
    private func row(_ e: Effect) -> some View {
        HStack(spacing: 10) {
            Circle().fill(e.on ? calm : Color.primary.opacity(0.18)).frame(width: 7, height: 7).accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(e.name).foregroundStyle(Color.ink)
                Text(e.about).font(.caption).foregroundStyle(Color.soft).fixedSize(horizontal: false, vertical: true)
            }.frame(maxWidth: .infinity, alignment: .leading)
            switch e.control {
            case .none: Text(e.value).foregroundStyle(e.ready ? Color.ink : Color.soft).fontWeight(e.on ? .semibold : .regular)
            case .crossfeed:
                Button { feeds.toggle() } label: {
                    HStack(spacing: 4) { Text(e.value).fontWeight(e.on ? .semibold : .regular); Image(systemName: "chevron.down").font(.caption2.weight(.semibold)).rotationEffect(.degrees(feeds ? 0 : -90)) }.contentShape(Rectangle())
                }.buttonStyle(.plain).foregroundStyle(Color.ink).accessibilityLabel(feeds ? "Hide Crossfeed's Settings" : "Show Crossfeed's Settings")
            case .toggle(let on, let help): Toggle(e.name, isOn: on).labelsHidden().toggleStyle(.switch).controlSize(.small).help(help)
            case .choice(let now, let words):
                Picker(e.name, selection: now) { ForEach(words, id: \.0) { Text($0.1).tag($0.0) } }.labelsHidden().fixedSize()
            }
        }
        .opacity(e.ready ? 1 : 0.55).accessibilityElement(children: .contain).accessibilityLabel(e.name)
    }

    @ViewBuilder private func crossfeed(_ b: Binding<Feed>) -> some View {
        let feed = b.wrappedValue
        CrossfeedKinds(feed: b, calm: calm, wide: wide - 28)
        VStack(spacing: 8) {
            if feed.mode == "resistor" { ResistorDrawing(below: feed.below, on: feed.on, calm: calm) } else { Stage(db: feed.db, us: feed.us, hz: feed.hz, on: feed.on, calm: calm) }
            Text(feed.shown.capitalized).font(.headline).foregroundStyle(Color.ink)
        }.modifier(Well())
        if feed.on, feed.mode == "resistor" {   // off, there is nothing to set
            knobs {
                knob("Resistor", "resistor", b.res, 0...6, 1) { ohms[Int($0)] ?? "" }
                knob("Source", "source", b.src, -1...3, 1) { ohms[Int($0)] ?? "" }
            }
        } else if feed.on {
            knobs {
                knob("Amount", "amount", Binding { -b.wrappedValue.db } set: { own(b, \.db, -$0) }, -15 ... -1, 0.5) { "\u{2212}\((-$0).formatted()) dB" }   // more to the right
                knob("Cutoff", "cutoff", Binding { b.wrappedValue.hz } set: { own(b, \.hz, $0) }, 300...2000, 10) { "\(Int($0)) Hz" }
                knob("Delay", "delay", Binding { b.wrappedValue.us } set: { own(b, \.us, $0) }, 100...700, 10) { "\(Int($0)) µs" }
            }
        }
    }

    /// Moving a preset's slider makes it Custom.
    private func own(_ feed: Binding<Feed>, _ what: WritableKeyPath<Feed, Double>, _ v: Double) { var f = feed.wrappedValue; f.mode = "custom"; f[keyPath: what] = v; feed.wrappedValue = f }
    private func knobs(@ViewBuilder _ rows: () -> some View) -> some View { let r = rows(); return VStack(spacing: 10) { r }.modifier(Well()) }
    private func knob(_ name: String, _ icon: String, _ v: Binding<Double>, _ range: ClosedRange<Double>, _ step: Double, _ text: (Double) -> String) -> some View {
        HStack(spacing: 10) {
            Glyph(kind: icon, color: .ink).frame(width: 21).modifier(Lens(side: 34))
            VStack(spacing: 2) {
                HStack { Text(name); Spacer(); Text(text(v.wrappedValue)).fontWeight(.semibold).monospacedDigit() }.accessibilityHidden(true)   // the slider says both
                Slider(value: Binding(get: { v.wrappedValue }, set: { let n = ($0 / step).rounded() * step; if n != v.wrappedValue { v.wrappedValue = n } }), in: range)
                    .tint(name == "Delay" && v.wrappedValue > 630 ? .orange : calm).accessibilityLabel(name).accessibilityValue(text(v.wrappedValue))
            }
        }
    }
}

/// Where the drawing of a kind is: as large for each.
private struct Shown: ViewModifier {
    let name: String, value: String   // for VoiceOver
    func body(content: Content) -> some View {
        content.aspectRatio(2, contentMode: .fit).accessibilityElement(children: .ignore).accessibilityLabel(name).accessibilityValue(value)
    }
}

/// A piece of a drawing, in one 300 wide.
private struct Piece: Shape {
    let path: Path, color: Color
    init(_ path: Path, _ color: Color) { self.path = path; self.color = color }
    init(_ x: Double, _ y: Double, _ w: Double, _ h: Double, _ color: Color) { self.init(Path(roundedRect: CGRect(x: x - w / 2, y: y - h / 2, width: w, height: h), cornerRadius: min(w, h) / 2), color) }   // around x and y
    init(line: Path, _ w: Double, _ color: Color) { self.init(line.strokedPath(StrokeStyle(lineWidth: w, lineCap: .round, lineJoin: .round)), color) }
    /// Where the light falls on it, from above and the left, or with from: -1 where it comes out again.
    func light(_ from: Double) -> Piece { Piece(path.subtracting(path.offsetBy(dx: from * 0.7, dy: from * 1.5)), color) }
    func path(in rect: CGRect) -> Path { path.applying(CGAffineTransform(scaleX: rect.width / 300, y: rect.width / 300)) }
}

/// Pieces of coloured glass: a glow around them, the glass, their colour in it, and the light on it. The colour isn't the glass's tint, which macOS takes out while another app is in front.
private struct Liquid: View {
    let pieces: [Piece]
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        let dark = scheme == .dark
        ZStack {
            each { $0.fill($0.color) }.blur(radius: dark ? 9 : 3).opacity(dark ? 0.55 : 0.3).offset(y: dark ? 0 : 3)   // in the light it is the shadow of coloured glass
            if #available(macOS 26, *) { GlassEffectContainer(spacing: 0) { each { Color.clear.glassEffect(.clear, in: $0) } } }
            each { $0.fill($0.color.opacity(dark ? 0.8 : 0.7)) }
            each { $0.light(1).fill(.white.opacity(0.6)) }
            each { $0.light(-1).fill(.white.opacity(0.18)) }
        }
    }
    private func each(@ViewBuilder _ one: @escaping (Piece) -> some View) -> some View { ZStack { ForEach(pieces.indices, id: \.self) { one(pieces[$0]) } } }
}

/// How tall the bars of sound are, side by side.
private let sound: [Double] = [0.5, 0.8, 0.6, 1, 0.7, 0.9, 0.6]

/// Where the sound sits: you at the front, the speakers, and the sound in layers behind them. Delay sets the width (through a 630 µs head), amount and cutoff how many layers: two for low, four for medium, six for strong.
private struct Stage: View {
    let db: Double, us: Double, hz: Double, on: Bool, calm: Color
    private var e: Double { pow(min(1, pow(10, -db / 20) / 0.6), 0.7) }
    private var angle: Double { asin(min(1, us / 630)) * 180 / .pi }
    private var far: Bool { us > 630 }

    var body: some View {
        let stage = e < 0.7 ? "opening up" : e < 0.95 ? "in front of you" : "wide and deep"
        Liquid(pieces: pieces).modifier(Shown(name: "Where the sound sits", value: !on ? "Off" : "\(Int(angle.rounded()))° to each side, \(stage)"))
    }

    private var pieces: [Piece] {
        let tone: Color = on ? calm : .soft
        let sinA: Double = sin(max(angle, 6) * .pi / 180), half: Double = 132 * sinA
        let rows: Double = max(1, 6 * pow(e, 2.7) * (0.6 + 0.4 * min(1, 700 / hz)))   // the last one fades in
        let bow: Double = 20 * pow(sinA, 1.3), step = 15.0
        let front: Double = 122 - max(0, 122 - 18 - step * (rows - 1) - bow - 9) / 2   // a shallow stage is in the middle of its room; 9: the top of the deepest
        var all = [Piece(150, front + 19, 13, 13, .soft)]   // you
        for side in [-1.0, 1] { all.append(Piece(150 + side * half, front, 20, 10, far && on ? .asked : .ink.opacity(on ? 0.85 : 0.5))) }
        for r in 0..<6 {
            let t: Double = Double(r) / 5, seen: Double = min(1, (rows - Double(r) - 0.3) / 0.7), wide: Double = min(144, half * (1 + 0.15 * t)), y: Double = front - 18 - step * Double(r)
            if seen <= 0 { break }
            var p = Path(); p.move(to: CGPoint(x: 150 - wide, y: y)); p.addQuadCurve(to: CGPoint(x: 150 + wide, y: y), control: CGPoint(x: 150, y: y - 2 * bow))
            all.append(Piece(line: p, 8, tone.opacity((1 - 0.65 * t) * seen)))
        }
        return all
    }
}

/// The sound of one side, the resistor it has to go through, and what is left of it on the other side.
private struct ResistorDrawing: View {
    let below: Double, on: Bool, calm: Color
    var body: some View {
        let y = 65.0, level = below < 0.05 ? "0 dB" : "\u{2212}\(Int(below.rounded())) dB"
        Liquid(pieces: pieces(y)).overlay {
            Canvas { ctx, size in
                let k = size.width / 300
                for (t, x) in [("One side", 48.0), ("Resistor", 148), ("Other side \(level)", 246)] { ctx.draw(Text(t).font(.system(size: 10.5 * k)).foregroundColor(.soft), at: CGPoint(x: x * k, y: (y + 50) * k), anchor: .center) }
            }
        }.modifier(Shown(name: "What reaches the other side", value: on ? level : "Off"))
    }

    private func pieces(_ y: Double) -> [Piece] {
        let tone: Color = on ? calm : .soft, left: Double = pow(10, -below / 40)   // half as tall at -12 dB; nothing but dots: silence
        var all: [Piece] = []
        for (i, tall) in sound.enumerated() {
            all.append(Piece(12 + Double(i) * 12, y, 7, 70 * tall, tone))
            all.append(Piece(216 + Double(i) * 12, y, 7, max(7, 70 * tall * left), tone.opacity(0.35 + 0.65 * left)))
        }
        var p = Path(); p.move(to: CGPoint(x: 98, y: y)); p.addLine(to: CGPoint(x: 112, y: y))
        for i in 0..<6 { p.addLine(to: CGPoint(x: 118 + Double(i) * 11, y: y + (i % 2 == 0 ? -14 : 14))) }
        p.addLine(to: CGPoint(x: 179, y: y)); p.addLine(to: CGPoint(x: 200, y: y))
        p.move(to: CGPoint(x: 192, y: y - 8)); p.addLine(to: CGPoint(x: 200, y: y)); p.addLine(to: CGPoint(x: 192, y: y + 8))
        all.append(Piece(line: p, 5, .ink.opacity(on ? 0.85 : 0.5)))
        return all
    }
}
