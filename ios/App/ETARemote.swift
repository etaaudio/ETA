// ETA Remote: steers ETA Player on the Mac, and through it the Mac's Music app. It sends button presses, never music.
// SPDX-License-Identifier: MIT
import Network
import SwiftUI
#if os(iOS)
import ActivityKit
#endif

#if canImport(UIKit)
typealias Picture = UIImage
extension Image { init(_ p: Picture) { self.init(uiImage: p) } }
extension Picture { var pixels: CGImage? { cgImage } }
#else   // the tests run the same app on a Mac
typealias Picture = NSImage
extension Image { init(_ p: Picture) { self.init(nsImage: p) } }
extension Picture { var pixels: CGImage? { cgImage(forProposedRect: nil, context: nil, hints: nil) } }
#endif

// MARK: - The connection

@MainActor final class Mac: ObservableObject {
    static let shared = Mac()
    enum State { case unknown, looking, there }
    @Published var state = State.unknown
    @Published var now = Now()
    @Published var songs: [Song] = []
    @Published var pictures: [String: Picture] = [:]
    @Published var hues: [String: Double] = [:]   // of those pictures; none for one without colour
    @Published var refused = false      // iPhone doesn't let the app use the local network
    private(set) var heard = Date()     // when `now` came: the clock runs on from there
    private var key: Data?, wire: Wire<News>?

    init() {
        key = UserDefaults.standard.data(forKey: "key")
        state = key == nil ? .unknown : .looking
    }

    /// The code from the Mac's screen.
    func pair(_ u: URL) {
        guard let k = Link.key(u) else { return }
        key = k
        UserDefaults.standard.set(k, forKey: "key")
        drop(); connect()
    }

    /// iOS closes connections in the background: call this when the app is in front again.
    func connect() {
        guard let key else { state = .unknown; return }
        guard wire == nil else { return }
        state = .looking
        let c = NWConnection(to: .service(name: Link.name(key), type: Link.service, domain: "local.", interface: nil), using: Link.parameters(key))
        let w = Wire<News>(c, most: 1 << 25)
        wire = w
        w.got = { [weak self] n in MainActor.assumeIsolated { self?.take(n) } }
        w.state = { [weak self, weak w] s in
            MainActor.assumeIsolated {
                guard let self, self.wire === w else { return }
                switch s {
                case .ready: self.state = .there; self.refused = false
                case .waiting(let e):
                    if case .dns(let d) = e, d == -65570 { self.refused = true }   // kDNSServiceErr_PolicyDenied
                    self.again()
                case .failed, .cancelled: self.again()
                default: break
                }
            }
        }
        w.start()
    }
    func drop() { let w = wire; wire = nil; w?.c.cancel() }
    private func again() {
        drop(); state = .looking
        Task { try? await Task.sleep(for: .seconds(2)); if wire == nil, active { connect() } }
    }
    var active: Bool { front || steering > 0 }
    var front = false
    private var steering = 0

    /// A press on the Lock Screen: the app is woken for it, finds the Mac, presses, shows what came of it and goes back to sleep.
    func steer(_ key: String, _ source: String) async {
        steering += 1
        defer { steering -= 1; if !active { drop() } }
        if wire == nil { fresh = false }
        connect()
        guard await until(8, { self.fresh && self.state == .there }) else { return show(lost: true) }
        if let k = Press.Key(rawValue: key) {
            let s = Source(rawValue: source) ?? .files, was = playing(s)
            press(k, s)
            _ = await until(3) { let p = self.playing(s); return p.playing != was.playing || p.title != was.title || p.song != was.song || p.at < was.at }
        }
        show()
        _ = await until(2) { self.pictures[self.playing(self.shown).cover] != nil }   // its cover comes after it
        show()
    }
    private var fresh = false   // the Mac has said what plays, on this connection
    private func until(_ seconds: Double, _ ok: () -> Bool) async -> Bool {
        let end = Date.now + seconds
        while !ok() { if .now > end { return false }; try? await Task.sleep(for: .milliseconds(50)) }
        return true
    }
    private func playing(_ s: Source) -> Playing { s == .files ? now.files : now.music }

    /// What the Live Activity shows: what plays, or else what played last.
    private var shown = Source.files
    private var last: Shown?, art: (name: String, data: Data?) = ("", nil)
    func show(lost: Bool = false) {
        #if os(iOS)
        if fresh { if now.music.playing { shown = .music } else if now.files.playing { shown = .files } }
        let p = playing(shown), running = Activity<RemoteActivity>.activities.first
        var s: Shown
        if fresh {
            if art.name != p.cover || art.data == nil { art = (p.cover, pictures[p.cover].flatMap(Self.small)) }
            s = Shown(source: shown.rawValue, playing: p.playing, title: p.title.isEmpty ? "Not Playing" : String(p.title.prefix(60)), artist: String(p.artist.prefix(60)), start: heard - p.at, of: p.of, at: p.at,
                      picture: art.data, hue: pictures[p.cover] == nil ? CoverHue.eta : hues[p.cover])
        } else if let r = running { s = r.content.state } else { return }
        s.lost = lost
        guard running == nil || last.map({ !$0.same(s) }) ?? true else { return }
        let c = ActivityContent(state: s, staleDate: s.playing && s.of > 0 ? s.start + s.of + 2 : nil)
        if let r = running { last = s; Task { await r.update(c) } }
        else if front, s.playing, ActivityAuthorizationInfo().areActivitiesEnabled, (try? Activity.request(attributes: RemoteActivity(), content: c)) != nil { last = s }
        #endif
    }
    #if os(iOS)
    // ponytail: the picture travels inside the state, 2.4 KB at most; a shared App Group folder would allow a sharp one
    private static func small(_ p: Picture) -> Data? {
        let side = min(p.size.width, p.size.height)
        guard side > 0 else { return nil }
        for (n, q) in [(112.0, 0.5), (96, 0.45), (80, 0.4), (64, 0.3), (48, 0.3)] {
            let f = UIGraphicsImageRendererFormat(); f.scale = 1
            let w = p.size.width * n / side, h = p.size.height * n / side
            let d = UIGraphicsImageRenderer(size: .init(width: n, height: n), format: f).image { _ in p.draw(in: .init(x: (n - w) / 2, y: (n - h) / 2, width: w, height: h)) }.jpegData(compressionQuality: q)
            if let d, d.count <= 2400 { return d }
        }
        return nil
    }
    #endif

    private func take(_ n: News) {
        if let s = n.songs { songs = s }
        if let x = n.now { heard = .now; now = x; fresh = true }
        if let name = n.cover {
            pictures = pictures.filter { $0.key == now.files.cover || $0.key == now.music.cover }   // only what is on screen
            pictures[name] = n.picture.flatMap(Picture.init(data:))
            hues = hues.filter { pictures[$0.key] != nil }
            hues[name] = pictures[name]?.pixels.flatMap(CoverHue.of)
        }
        if steering == 0 { show() }
    }

    func press(_ k: Press.Key, _ s: Source = .files, at: Double? = nil, id: String? = nil) { wire?.send(Press(key: k, source: s, at: at, id: id)) }
}

// MARK: - The screen

@main struct ETARemote: App {
    @StateObject private var mac = Mac.shared
    @Environment(\.scenePhase) private var phase

    init() { PressIntent.steer = { await Mac.shared.steer($0, $1) } }

    var body: some Scene {
        WindowGroup {
            Group { if mac.state == .unknown { Welcome() } else { Player(mac: mac) } }
                .preferredColorScheme(.dark).tint(.white)
                .onOpenURL { mac.pair($0) }
                .onChange(of: phase) { _, p in
                    mac.front = p != .background
                    if mac.active { mac.connect() } else { mac.drop() }
                }
                .onAppear { mac.front = phase != .background; if mac.front { mac.connect() } }
        }
    }
}

struct Welcome: View {
    var body: some View {
        VStack(spacing: 18) {
            Image(systemName: "qrcode.viewfinder").font(.system(size: 76, weight: .light)).foregroundStyle(Color(red: 0.91, green: 0.78, blue: 0.45))
            Text("Connect to Your Mac").font(.title.bold())
            Text("In ETA Player on your Mac, choose iPhone Remote in the ⋯ menu at the top and switch it on. Then scan the code with this iPhone's Camera app.")
                .multilineTextAlignment(.center).foregroundStyle(.secondary)
        }.padding(32).frame(maxWidth: .infinity, maxHeight: .infinity).background(Ground())
    }
}

/// One colour behind everything: the album's, as in ETA Player. ETA's purple while there is no cover, grey for a cover without colour.
struct Ground: View {
    var hue: Double? = CoverHue.eta
    var body: some View {
        LinearGradient(colors: [tone(hue, 0.42), tone(hue, 0.2)], startPoint: .top, endPoint: .bottom).ignoresSafeArea()
    }
}

struct Player: View {
    @ObservedObject var mac: Mac
    @AppStorage("source") private var source = Source.files
    @State private var scrub: Double?
    @State private var list = false
    @Environment(\.accessibilityReduceMotion) private var still

    var play: Playing { source == .files ? mac.now.files : mac.now.music }
    var hue: Double? { mac.pictures[play.cover] == nil ? CoverHue.eta : mac.hues[play.cover] }
    var empty: Bool { source == .files && play.title.isEmpty }

    var body: some View {
        VStack(spacing: 0) {
            Picker("Music from", selection: $source) { Text("My Files").tag(Source.files); Text("Apple Music").tag(Source.music) }.pickerStyle(.segmented).labelsHidden()
            Spacer(minLength: 12)
            cover
            Spacer(minLength: 16)
            VStack(alignment: .leading, spacing: 3) {
                Text(empty ? "Not Playing" : play.title).font(.title2.bold()).lineLimit(1)
                Text([play.artist, play.album].filter { !$0.isEmpty }.joined(separator: " — ")).foregroundStyle(.secondary).lineLimit(1)
                Text(play.note).font(.footnote).foregroundStyle(.secondary).lineLimit(2, reservesSpace: true)
            }.frame(maxWidth: .infinity, alignment: .leading)
            position
            buttons.padding(.vertical, 10)
            Spacer(minLength: 8)
            bottom
        }
        .padding(.horizontal, 24).padding(.vertical, 12).frame(maxWidth: 520).frame(maxWidth: .infinity, maxHeight: .infinity)
        .disabled(mac.state != .there).opacity(mac.state == .there ? 1 : 0.35)
        .overlay { if mac.state == .looking { looking } }
        .background(Ground(hue: hue).animation(still ? nil : .easeInOut(duration: 1), value: hue))
        .sheet(isPresented: $list) { Songs(mac: mac) }
        .onAppear { if mac.now.music.playing { source = .music } }
    }

    var cover: some View {
        ZStack {
            Rectangle().fill(.white.opacity(0.12))
            if let p = mac.pictures[play.cover] { Image(p).resizable().scaledToFill() } else { Image(systemName: "music.note").font(.system(size: 80)).foregroundStyle(.secondary) }
        }.aspectRatio(1, contentMode: .fit).clipped().shadow(color: .black.opacity(0.35), radius: 16, y: 8).frame(maxWidth: 340).accessibilityHidden(true)
    }

    var position: some View {
        TimelineView(.periodic(from: .now, by: 0.5)) { t in
            let at = scrub ?? min(play.at + (play.playing ? max(0, t.date.timeIntervalSince(mac.heard)) : 0), max(play.of, play.at))
            VStack(spacing: 0) {
                Slider(value: Binding(get: { at }, set: { scrub = $0 }), in: 0...max(play.of, 1)) { moving in
                    guard !moving, let s = scrub else { return }
                    mac.press(.seek, source, at: s)
                    Task { try? await Task.sleep(for: .seconds(1.2)); scrub = nil }   // until the Mac is there
                }.disabled(play.of <= 0).accessibilityLabel("Position").accessibilityValue(mmss(at))
                HStack { Text(mmss(at)); Spacer(); Text(mmss(play.of)) }.font(.caption).monospacedDigit().foregroundStyle(.secondary)
            }
        }
    }

    var buttons: some View {
        HStack(spacing: 40) {
            Button { mac.press(.previous, source) } label: { Image(systemName: "backward.fill").font(.system(size: 30)).frame(width: 56, height: 56) }.accessibilityLabel("Previous")
            Button { mac.press(play.playing ? .pause : .play, source) } label: { Image(systemName: play.playing ? "pause.fill" : "play.fill").font(.system(size: 48)).frame(width: 68, height: 68) }
                .accessibilityLabel(play.playing ? "Pause" : "Play")
            Button { mac.press(.next, source) } label: { Image(systemName: "forward.fill").font(.system(size: 30)).frame(width: 56, height: 56) }.accessibilityLabel("Next")
        }.buttonStyle(.plain)
    }

    var bottom: some View {
        VStack(spacing: 12) {
            if let t = mac.now.trouble { Label(t, systemImage: "exclamationmark.triangle.fill").font(.footnote).foregroundStyle(.orange).frame(maxWidth: .infinity, alignment: .leading) }
            HStack {
                if mac.now.receivers.isEmpty {
                    Label(mac.now.receiver.isEmpty ? "No receiver" : mac.now.receiver, systemImage: "hifispeaker.fill")
                } else {
                    Menu {
                        ForEach(mac.now.receivers) { r in Button { mac.press(.receiver, id: r.id) } label: { if r.on { Label(r.name, systemImage: "checkmark") } else { Text(r.name) } } }
                    } label: { Label(mac.now.receivers.filter(\.on).map(\.name).joined(separator: " + "), systemImage: "hifispeaker.fill") }
                }
                Spacer()
                if source == .files { Button { list = true } label: { Label("Songs", systemImage: "list.bullet") } }
            }.font(.callout.weight(.medium)).lineLimit(1).frame(minHeight: 44).buttonStyle(.plain)
            Picker("Play mode", selection: Binding(get: { mac.now.mode ?? "" }, set: { mac.press(.mode, id: $0) })) {
                ForEach(["Quick", "Everyday", "Smooth"], id: \.self) { Text($0).tag($0) }
            }.pickerStyle(.segmented).labelsHidden()
        }
    }

    var looking: some View {
        VStack(spacing: 14) {
            ProgressView().controlSize(.large)
            Text("Looking for Your Mac").font(.title3.bold())
            Text(mac.refused ? "Allow ETA Remote to use your network: Settings > Privacy & Security > Local Network."
                             : "Is it awake, with ETA Player open and the remote switched on? If the code changed, scan it again with the Camera app.")
                .font(.callout).multilineTextAlignment(.center).foregroundStyle(.secondary)
        }.padding(28)
    }
}

/// ETA Player's list.
struct Songs: View {
    @ObservedObject var mac: Mac
    @Environment(\.dismiss) private var dismiss
    @State private var find = ""

    var body: some View {
        NavigationStack {
            List(mac.songs.filter { find.isEmpty || ($0.title + " " + $0.artist).localizedCaseInsensitiveContains(find) }) { s in
                Button { mac.press(.song, id: s.id); dismiss() } label: {
                    HStack {
                        VStack(alignment: .leading) {
                            Text(s.title).fontWeight(s.id == mac.now.files.song ? .bold : .regular)
                            Text([s.artist, s.format].filter { !$0.isEmpty }.joined(separator: " · ")).font(.footnote).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Text(mmss(s.seconds)).font(.footnote).monospacedDigit().foregroundStyle(.secondary)
                    }.lineLimit(1).contentShape(Rectangle())
                }.buttonStyle(.plain).disabled(!s.playable)
            }
            .searchable(text: $find).navigationTitle("My Files")
            .overlay { if mac.songs.isEmpty { ContentUnavailableView("No Songs Yet", systemImage: "music.note.list", description: Text("Add music to ETA Player on your Mac.")) } }
            .toolbar { Button("Done") { dismiss() } }
        }
    }
}

func mmss(_ s: Double) -> String { s.isFinite && s > 0 ? String(format: "%d:%02d", Int(s) / 60, Int(s) % 60) : "0:00" }
