// Mix: the page with ETA's list, what plays and what comes next, the moods, and the listener's own numbers (MixCards.swift). And the rings, there and in the bar. SPDX-License-Identifier: MIT
import SwiftUI

struct MixPage: View {
    @ObservedObject var p: Player
    @ObservedObject var c: Chooser
    @ObservedObject private var log = ListeningLog.shared
    let empty: Bool, reads: String?   // the library has no folders; what it is busy with
    let told: String?                 // what became of a drop
    let songs: Int                    // in the library, for the cards
    let find: Int                     // one more: the song that plays is to be in view
    let drop: ([URL]) -> Void, add: () -> Void, covers: () -> Void, artist: (String) -> Void
    @State private var dropping = false
    @State private var tall: CGFloat = 0
    @AppStorage("albumArt") private var art = true
    @Environment(\.colorScheme) private var scheme

    private let side = EdgeInsets(top: 0, leading: 28, bottom: 0, trailing: 28)
    /// The song that plays, on its way or last, then what comes.
    private var rows: ArraySlice<ETAList.Row> { p.list.rows[(p.list.at ?? 0)...] }
    private var top: Track? { p.shown.flatMap { $0.station == nil ? $0 : nil } ?? rows.first?.track }

    var body: some View {
        ScrollViewReader { to in
            songList.onChange(of: find, initial: true) { if find > 0, let now = p.list.now { Task { withAnimation { to.scrollTo(now, anchor: .center) } } } }
        }
    }

    private var songList: some View {
        List {
            if !nothing {
                VStack(alignment: .leading, spacing: 16) {
                    if let top { header(top) }
                    MoodRow(p: p, c: c)
                    says
                    MixCards(log: log, library: c.library, songs: songs, room: tall >= 640)
                }.padding(.horizontal, 28).padding(.vertical, 16).frame(maxWidth: .infinity, alignment: .leading)
                    .contentShape(Rectangle()).onTapGesture(perform: covers).listRowSeparator(.hidden).listRowInsets(EdgeInsets())
                ForEach(rows) { r in row(r).listRowInsets(side) }
            }
        }
        .listStyle(.inset).scrollContentBackground(.hidden)
        .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { tall = $0 }
        .overlay { if nothing { none } }
        .dropDestination(for: URL.self) { u, _ in drop(u); return true } isTargeted: { dropping = $0 }
        .overlay { if dropping { over } }
    }

    // MARK: with no songs

    private var nothing: Bool { rows.isEmpty && top == nil }
    @ViewBuilder private var none: some View {
        if empty {
            ContentUnavailableView {
                Label("Add your music", systemImage: "music.note.list")
            } description: {
                Text("Mix picks songs from your library that go together. It is still empty: add your music folder, or drop it here.\nETA Player plays FLAC, ALAC, WAV, AIFF, CAF, MP3, AAC and WMA. DSF and DFF are in beta.")
            } actions: { Button("Add Music…", action: add).buttonStyle(.borderedProminent) }
        } else if p.list.question != nil || reads != nil { ProgressView(reads ?? "Picking songs…") } else {
            ContentUnavailableView {
                Label("No songs to choose from", systemImage: "music.note.list")
            } description: { Text(c.note ?? "Mix found no songs in your library.") } actions: { Button("Add Music…", action: add) }
        }
    }

    private var over: some View {
        Text("Songs play right away. Folders join your library. Your Mix stays as it is.").font(.headline).padding(.horizontal, 20).padding(.vertical, 12).background(.regularMaterial, in: Capsule())
            .frame(maxWidth: .infinity, maxHeight: .infinity).overlay { RoundedRectangle(cornerRadius: 8).stroke(.tint, lineWidth: 3).padding(4) }.allowsHitTesting(false)
    }

    // MARK: the top

    /// The album of the song that plays, large.
    private func header(_ t: Track) -> some View {
        let playing = p.plays
        return HStack(spacing: 24) {
            if art { CoverView(url: t.url, side: 132).shadow(color: .black.opacity(0.35), radius: 10, y: 5).onTapGesture {} }
            VStack(alignment: .leading, spacing: 4) {
                Group {   // a click beside these leads to the library, one on them doesn't
                    Text(t.title).font(.system(size: 26, weight: .bold)).lineLimit(1)
                    if !t.artist.isEmpty { Button(t.artist) { artist(t.artist) }.buttonStyle(.plain).help("Show only this artist in the library").font(.title2).lineLimit(1) }
                    if !t.album.isEmpty { Text(t.album).foregroundStyle(.secondary).lineLimit(1) }
                }.onTapGesture {}
                HStack(spacing: 12) {
                    Button { p.playPause() } label: {
                        Label(playing ? "Pause" : "Play", systemImage: playing ? "pause.fill" : "play.fill").font(.title3.weight(.semibold))
                            .foregroundStyle(scheme == .dark ? .black : .white).frame(width: 130, height: 36).background(.primary, in: Capsule())
                    }
                    Button(action: add) {
                        Image(systemName: "plus").font(.title3.weight(.semibold)).frame(width: 36, height: 36).background(.primary.opacity(0.12), in: Circle())
                    }.help("Play songs, or add folders to your library").accessibilityLabel("Add Music")
                }.buttonStyle(.plain).padding(.top, 10)
            }
            Spacer(minLength: 0)
        }
    }

    @ViewBuilder private var says: some View {
        if let s = told ?? c.note { Text(s).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true) }
    }

    // MARK: the songs

    private func row(_ r: ETAList.Row) -> some View {
        let t = r.track, now = t.id == (p.starting ?? p.playing)?.id
        return Button { if let i = p.list.rows.firstIndex(where: { $0.id == r.id }) { p.play(row: i) } } label: {
            HStack(spacing: 14) {
                Group {
                    if now { Image(systemName: p.paused ? "pause.fill" : "speaker.wave.2.fill").accessibilityLabel(p.paused ? "Paused" : "Playing") }
                    else if r.mood != nil { Rings().stroke(.secondary, style: StrokeStyle(lineWidth: 1.2, lineCap: .round)).frame(width: 14, height: 14).help("Mix picked this song").accessibilityLabel("Picked by Mix") }
                }.frame(width: 26)
                if art { CoverView(url: t.url, side: 40) }
                VStack(alignment: .leading, spacing: 1) {
                    Text(t.title).fontWeight(now ? .semibold : .regular).foregroundStyle(t.playable ? .primary : .secondary)
                    let more = [t.artist, r.why.map(\.said).joined(separator: ", ")].filter { !$0.isEmpty }.joined(separator: " · ")
                    if !more.isEmpty { Text(more).font(.callout).foregroundStyle(.secondary) }
                }.frame(minWidth: 150, maxWidth: .infinity, alignment: .leading)
                Text(t.album).foregroundStyle(.secondary).frame(maxWidth: 190, alignment: .leading)
                played(t).font(.callout).foregroundStyle(.secondary).frame(width: 150, alignment: .leading)
                Text(t.format).foregroundStyle(t.playable ? .secondary : .tertiary).frame(width: 92, alignment: .leading)
                Text(mmss(t.seconds)).monospacedDigit().foregroundStyle(.secondary).frame(width: 44, alignment: .trailing)
            }.lineLimit(1).frame(minHeight: 52).contentShape(Rectangle())
        }.buttonStyle(.plain).help(now ? "" : "Play this song. The list goes on from here")
    }

    /// Nothing while there is no log to go by.
    @ViewBuilder private func played(_ t: Track) -> some View {
        if let n = log.played(t) { Text("\(n.plays) play\(n.plays == 1 ? "" : "s"), \(Self.day(n.last))").monospacedDigit() }
        else if log.speaks { Text("No plays yet").foregroundStyle(.tertiary) }
    }
    static func day(_ d: Date, _ now: Date = .now) -> String {
        let c = Calendar.current
        if c.isDate(d, inSameDayAs: now) { return "last today" }
        if let y = c.date(byAdding: .day, value: -1, to: now), c.isDate(d, inSameDayAs: y) { return "last yesterday" }
        return "last \(d.formatted(c.isDate(d, equalTo: now, toGranularity: .year) ? .dateTime.month(.abbreviated).day() : .dateTime.month(.abbreviated).day().year()))"
    }
}

// MARK: - The rings

struct Rings: Shape {
    var outer = true, inner = true
    func path(in r: CGRect) -> Path {
        var p = Path()
        let c = CGPoint(x: r.midX, y: r.midY), most = min(r.width, r.height) / 2
        for (radius, from, there) in [(most - 1, -20.0, outer), (most / 2 - 0.5, 160, inner)] where there {
            p.addPath(Path { $0.addArc(center: c, radius: radius, startAngle: .degrees(from), endAngle: .degrees(from + 290), clockwise: false) })
        }
        return p
    }
}

/// Their colour says whether Mix picked the song that plays. They turn against each other while a new list is made, at least once around. The same in both places.
struct RingsMark: View {
    @ObservedObject var p: Player
    var side: CGFloat = 20
    @State private var turns = 0.0
    @State private var turning: Task<Void, Never>?
    @Environment(\.accessibilityReduceMotion) private var still
    static func on(_ p: Player) -> Bool { (p.starting ?? p.playing).map { t in p.list.rows.contains { $0.id == t.id && $0.mood != nil } } ?? false }
    var body: some View {
        ZStack {
            Rings(inner: false).stroke(style: StrokeStyle(lineWidth: side / 12.5, lineCap: .round)).rotationEffect(.degrees(-360 * turns))
            Rings(outer: false).stroke(style: StrokeStyle(lineWidth: side / 12.5, lineCap: .round)).rotationEffect(.degrees(360 * turns))
        }.foregroundStyle(Self.on(p) ? AnyShapeStyle(.tint) : AnyShapeStyle(.primary)).frame(width: side, height: side)
            .opacity(still && p.list.renews ? 0.4 : 1)   // without motion they only turn pale
            .onChange(of: p.list.renews) { if $1, !still { turn() } }
    }
    private func turn() {
        guard turning == nil else { return }
        turning = Task {
            repeat { withAnimation(.linear(duration: 0.7)) { turns += 1 }; try? await Task.sleep(for: .seconds(0.7)) } while p.list.renews && !still
            turning = nil
        }
    }
}

/// On the page: the rings, of which a double-click makes a new list, and the moods beside them.
struct MoodRow: View {
    @ObservedObject var p: Player
    @ObservedObject var c: Chooser

    var body: some View {
        HStack(spacing: 8) {
            Button { if NSApp.currentEvent.map({ [.leftMouseDown, .leftMouseUp].contains($0.type) }) != true || secondClick { c.refresh() } } label: { RingsMark(p: p, side: 28).frame(width: 40, height: 40).contentShape(Rectangle()) }   // from the keyboard and VoiceOver one press is enough
                .help("Double-click for a new Mix. The song that plays goes on").accessibilityLabel("Refresh Mix").accessibilityValue(p.list.renews ? "Picking songs" : "")
            ForEach(Mood.allCases, id: \.self) { m in
                let on = m == c.mood
                Button { c.choose(m) } label: {
                    Text(m.title).fontWeight(on ? .semibold : .regular).padding(.horizontal, 14).frame(height: 30).background(.primary.opacity(on ? 0.2 : 0.07), in: Capsule()).contentShape(Capsule())
                }.accessibilityAddTraits(on ? .isSelected : []).help(m.help)
            }
            if p.list.question != nil { ProgressView().controlSize(.small).accessibilityLabel("Picking songs") }
        }.buttonStyle(.plain).accessibilityElement(children: .contain).accessibilityLabel("Mood")
    }
}

private extension Mood { var help: String { self == .shuffle ? "Any song of your library, at random" : "Songs that go together, not at random. The one that plays goes on" } }

/// In the bar: the rings, and a click shows the moods.
struct RingsButton: View {
    @ObservedObject var p: Player
    @ObservedObject var c: Chooser
    @State private var open = false

    var body: some View {
        Button { open.toggle() } label: { RingsMark(p: p).frame(width: 36, height: 36).contentShape(Rectangle()) }
            .buttonStyle(.plain).help("Mix: \(c.mood.title). Click to choose what comes next").accessibilityLabel("Mix").accessibilityValue(p.list.renews ? "\(c.mood.title), picking songs" : c.mood.title)
            .popover(isPresented: $open, arrowEdge: .bottom) { RingsMenu(p: p, c: c) }
    }
}

struct RingsMenu: View {
    @ObservedObject var p: Player
    @ObservedObject var c: Chooser

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("Mix").font(.headline)
                Spacer(minLength: 8)
                if p.list.question != nil { ProgressView().controlSize(.small).accessibilityLabel("Picking songs") }
            }.frame(height: 24).padding(.horizontal, 8)
            ForEach(Mood.allCases, id: \.self) { m in
                if m == .shuffle { Divider().padding(.horizontal, 8).padding(.vertical, 4) }
                RingsRow(title: m.title, chosen: m == c.mood) { c.choose(m) }.help(m.help)
            }
            if let note = c.note { Text(note).font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true).padding(.horizontal, 8).padding(.top, 6) }
        }.padding(8).frame(width: 230)
    }
}

struct RingsRow: View {
    let title: String, chosen: Bool, act: () -> Void
    @State private var over = false

    var body: some View {
        Button(action: act) {
            HStack {
                Text(title)
                Spacer(minLength: 8)
                if chosen { Image(systemName: "checkmark").font(.caption.weight(.semibold)).accessibilityHidden(true) }
            }.padding(.horizontal, 8).frame(height: 26).contentShape(Rectangle())
                .background(Color.primary.opacity(over ? 0.1 : 0), in: RoundedRectangle(cornerRadius: 6))
        }.buttonStyle(.plain).onHover { over = $0 }.accessibilityAddTraits(chosen ? .isSelected : [])
    }
}
