// The widget of ETA Player: what plays, its buttons, and the way from the Mac to the DAC. SPDX-License-Identifier: MIT
//
// It asks etad itself, so it also works while ETA Player is closed. Titles and covers come from ETA Player (Moment.swift).
import AppIntents
import SwiftUI
import WidgetKit

struct Press: AppIntent {
    static let title: LocalizedStringResource = "Press a button of ETA Player"
    static let isDiscoverable = false
    @Parameter(title: "Button") var key: String
    init() {}
    init(_ key: String) { self.key = key }

    func perform() async throws -> some IntentResult {
        guard ["toggle", "next", "prev"].contains(key) else { return .result() }
        func now() -> (String, String, Double) {
            let p = Etad.ask("status")["player"] as? [String: Any]
            return (p?["state"] as? String ?? "", p?["track"] as? String ?? "", p?["position_s"] as? Double ?? 0)
        }
        let old = now()
        _ = Etad.ask("play \(key)")
        for _ in 0..<8 {   // the widget looks again as soon as this returns
            try await Task.sleep(nanoseconds: 250_000_000)
            let new = now()
            if new.0 != old.0 || new.1 != old.1 || new.2 < old.2 { break }
        }
        return .result()
    }
}

extension Moment: TimelineEntry {}

struct Provider: TimelineProvider {
    func placeholder(in c: Context) -> Moment { Moment(date: .now, tell: Tell(kind: .ready, title: "Ready", text: "")) }
    func getSnapshot(in c: Context, completion: @escaping (Moment) -> Void) { completion(Moment.all(Etad.ask("status"), Coming.read())[0]) }
    func getTimeline(in c: Context, completion: @escaping (Timeline<Moment>) -> Void) {
        let all = Moment.all(Etad.ask("status"), Coming.read()), last = all[all.count - 1]
        let end = last.playing && (last.song?.seconds ?? 0) > 0 ? last.start.addingTimeInterval(last.song!.seconds + 3) : Date.now.addingTimeInterval(1800)
        completion(Timeline(entries: all, policy: .after(max(end, .now + 60))))
    }
}

@main struct PlayerWidget: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: "player", provider: Provider()) { WidgetView(m: $0) }
            .configurationDisplayName("ETA Player").description("What plays, and where to.")
            .supportedFamilies([.systemSmall, .systemMedium]).contentMarginsDisabled()
    }
}

struct WidgetView: View {
    let m: Moment
    @Environment(\.widgetFamily) private var family

    var body: some View {
        Group { if family == .systemSmall { small } else { medium } }
            .padding(14).foregroundStyle(.white).environment(\.colorScheme, .dark)
            .containerBackground(for: .widget) {
                let hue = m.cover == nil ? CoverHue.eta : m.cover?.hue
                Color(hue: hue ?? 0, saturation: hue == nil ? 0 : 0.75, brightness: 0.31)   // as the window (Wash)
            }
    }

    var small: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .top) { cover(80); Spacer(); path(up: true).frame(width: 18, height: 80) }
            Spacer(minLength: 0)
            HStack(spacing: 4) { names(13, album: false); Spacer(minLength: 0); if m.song != nil { key("toggle", 17).frame(width: 26, height: 32) } }
            Spacer(minLength: 0)
            line.opacity(m.song == nil ? 0 : 1)
        }
    }

    var medium: some View {
        HStack(spacing: 16) {
            GeometryReader { g in cover(g.size.height) }.aspectRatio(1, contentMode: .fit)
            VStack(alignment: .leading, spacing: 0) {
                path(up: false).frame(height: 16)
                Spacer(minLength: 0)
                names(14, album: true)
                Spacer(minLength: 0)
                if m.song != nil {
                    line
                    HStack { time; Spacer(); Text(mmss(m.song?.seconds ?? 0)) }.font(.system(size: 11)).monospacedDigit().opacity(0.78).padding(.top, 4)
                    HStack(spacing: 8) { key("prev", 17); key("toggle", 24); key("next", 17) }.frame(maxWidth: .infinity).frame(height: 38).padding(.bottom, -6)
                }
            }.frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    func cover(_ side: CGFloat) -> some View {
        ZStack {
            if let d = m.cover?.picture, let i = NSImage(data: d) { Image(nsImage: i).resizable().scaledToFill() } else {
                Rectangle().fill(.white.opacity(0.1))
                Image(systemName: "music.note").font(.system(size: side * 0.42))
            }
        }.frame(width: side, height: side).clipShape(RoundedRectangle(cornerRadius: 4)).accessibilityHidden(true)
    }

    func names(_ size: CGFloat, album: Bool) -> some View {
        let s = m.song, lost = m.tell.lost
        let by = [s?.artist, album ? s?.album : nil].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " — ")
        return VStack(alignment: .leading, spacing: 1) {
            Text(s?.title ?? (lost ? (m.receiver.isEmpty || m.tell.kind == .ready ? "No receiver" : m.receiver) : m.tell.kind == .good ? "Playing" : "Ready")).font(.system(size: size, weight: .semibold))
            Text(s != nil ? by : lost ? (m.tell.kind == .ready ? "Pair one" : "Is it on?") : m.receiver).font(.system(size: size - 1.5)).opacity(0.78)
        }.lineLimit(1).minimumScaleFactor(0.85)
    }

    /// While it plays macOS moves it, without the widget.
    @ViewBuilder var line: some View {
        let of = m.song?.seconds ?? 0
        Group {
            if m.playing, of > 0 { ProgressView(timerInterval: m.start...m.start.addingTimeInterval(of), countsDown: false) { EmptyView() } currentValueLabel: { EmptyView() } }
            else { ProgressView(value: of > 0 ? min(m.at / of, 1) : 0) }
        }.tint(.white).scaleEffect(y: 0.6).frame(height: 4).accessibilityLabel("Position")
    }
    @ViewBuilder var time: some View {
        if m.playing, let of = m.song?.seconds, of > 0 { Text(timerInterval: m.start...m.start.addingTimeInterval(of), countsDown: false) } else { Text(mmss(m.at)) }
    }

    func key(_ k: String, _ size: CGFloat) -> some View {
        let (name, icon) = k == "prev" ? ("Previous", "backward.fill") : k == "next" ? ("Next", "forward.fill") : m.playing ? ("Pause", "pause.fill") : ("Play", "play.fill")
        return Button(intent: Press(k)) { Label(name, systemImage: icon).labelStyle(.iconOnly).font(.system(size: size)).frame(width: size + 20, height: 38).contentShape(Rectangle()) }.buttonStyle(.plain)
    }

    /// Mac, receiver, DAC; the lines in the colour of what is going on.
    func path(up: Bool) -> some View {
        let lost = m.tell.lost, dash = { (c: Color) in Capsule().fill(c).frame(width: up ? 2.5 : 12, height: up ? 9 : 2.5) }
        let all = (up ? AnyLayout(VStackLayout(spacing: 4)) : AnyLayout(HStackLayout(spacing: 4)))
        return all {
            Image(systemName: "laptopcomputer")
            dash(m.tell.tone)
            Image(systemName: "cpu").opacity(lost ? 0.45 : 1)
            dash(lost ? .white.opacity(0.25) : m.tell.tone)
            Image(systemName: "speaker.wave.2.fill").opacity(lost ? 0.45 : 1)
        }.font(.system(size: 12)).accessibilityElement(children: .ignore).accessibilityLabel("Receiver").accessibilityValue(m.tell.title)
    }
}
