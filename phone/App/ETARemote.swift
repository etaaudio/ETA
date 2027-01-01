// ETA Remote: steers ETA Player on the Mac, and through it the Mac's Music app: it sends button presses, never music. Without a Mac it is Apple Music on this iPhone.
// SPDX-License-Identifier: MIT
import Network
import SwiftUI
#if os(iOS)
import ActivityKit
#endif

#if canImport(UIKit)
extension Picture { var pixels: CGImage? { cgImage } }
#else   // the tests run the same app on a Mac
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
    @Published var lists: [MusicList]?   // the Mac's Music app; nil: not said yet
    @Published var tracks: [String: [Song]] = [:]   // by playlist, as asked for
    @Published var stations: [Station] = []   // starred, or what Radio Browser found through the session owner
    @Published var said: String?              // Siri, or why a press was refused
    @Published private(set) var lost: Lost?   // looked for too long: why. It goes on trying, so that it comes back by itself
    private var refused = false         // iPhone doesn't let the app use the local network
    private var browser: NWBrowser?, patience: Task<Void, Never>?
    private(set) var heard = Date()     // when `now` came: the clock runs on from there
    private var key: Data?, wire: Wire<News>?

    init() {
        key = UserDefaults.standard.data(forKey: "key")
        state = key == nil ? .unknown : .looking
        #if os(iOS)
        bell.rang = { [weak self] in MainActor.assumeIsolated { self?.refresh() } }
        bell.gone = { [weak self] in MainActor.assumeIsolated { self?.refresh(orEnd: true) } }
        listen()   // also when iOS starts the app again for the bell
        #endif
    }

    /// The code from the Mac's screen.
    func pair(_ u: URL) {
        guard let k = Link.key(u) else { return }
        if k != key { Library.shared.forget() }
        key = k
        UserDefaults.standard.set(k, forKey: "key")
        calm(); drop(); connect()
    }

    /// iOS closes connections in the background: call this when the app is in front again.
    func connect() {
        guard let key else { state = .unknown; return }
        if front, state != .there { watch(key) }   // also when the code came before the app was in front, and is being tried already
        guard wire == nil else { return }
        state = .looking
        if front { watch(key) }
        var to = NWEndpoint.service(name: Link.name(key), type: Link.service, domain: "local.", interface: nil)
        #if !os(iOS)   // the tests' Mac
        if let port = ProcessInfo.processInfo.environment["REMOTE_TEST_PORT"].flatMap(NWEndpoint.Port.init) { to = .hostPort(host: "127.0.0.1", port: port) }
        #endif
        let c = NWConnection(to: to, using: Link.parameters(key))
        let w = Wire<News>(c, most: 1 << 25)
        wire = w
        w.got = { [weak self] n in MainActor.assumeIsolated { self?.take(n) } }
        w.state = { [weak self, weak w] s in
            MainActor.assumeIsolated {
                guard let self, self.wire === w else { return }
                switch s {
                case .ready:
                    self.state = .there; self.calm()
                    if self.front { self.browse() }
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
    func drop() { let w = wire; wire = nil; w?.c.cancel(); Library.shared.send = nil }
    /// Not for a press on the Lock Screen: that needs no library.
    private func browse() {
        guard let w = wire else { return }
        w.send(Press(key: .library, id: Library.shared.version))
        Library.shared.send = { [weak w] in w?.send($0) }
    }
    /// Looks which Macs there are, and says what is wrong if this iPhone's own isn't reached in 6 seconds.
    private func watch(_ key: Data) {
        guard browser == nil else { return }
        let b = NWBrowser(for: .bonjour(type: Link.service, domain: "local."), using: .tcp)
        browser = b
        b.browseResultsChangedHandler = { [weak self] _, _ in MainActor.assumeIsolated { if self?.lost != nil { self?.explain(key) } } }
        b.start(queue: .main)
        patience = Task { try? await Task.sleep(for: .seconds(6)); if !Task.isCancelled { explain(key) } }
    }
    private func explain(_ key: Data) {
        guard let browser else { return }
        let seen = browser.browseResults.compactMap { r in if case .service(let name, _, _, _) = r.endpoint { name } else { nil } }
        lost = Lost(refused: refused, seen: Set(seen), mine: Link.name(key))
    }
    private func calm() { patience?.cancel(); browser?.cancel(); browser = nil; lost = nil; refused = false }
    private func again() {
        drop(); state = .looking
        Task { try? await Task.sleep(for: .seconds(2)); if wire == nil, active { connect() } }
    }
    var active: Bool { front || steering > 0 }
    var front = false { didSet { if !front { calm() } } }
    private var steering = 0

    /// A press on the Lock Screen: the app is woken for it, finds the Mac, presses, shows what came of it and goes back to sleep.
    @discardableResult func steer(_ key: String, _ source: String) async -> Bool {
        steering += 1
        defer { steering -= 1; if !active { drop() } }
        if wire == nil { fresh = false }
        connect()
        guard await until(8, { self.fresh && self.state == .there }) else { show(lost: true); return false }
        if key == "what" {
            said = nil
            press(.what)
            _ = await until(3) { self.said != nil }
        } else if let k = Press.Key(rawValue: key) {
            let s = Source(rawValue: source) ?? .files, was = playing(s)
            press(k, s)
            _ = await until(3) { let p = self.playing(s); return p.playing != was.playing || p.title != was.title || p.song != was.song || p.at < was.at }
        }
        show()
        _ = await until(2) { self.pictures[self.playing(self.shown).cover] != nil }   // its cover comes after it
        show()
        return true
    }
    #if os(iOS)
    // The Mac's bell. While the app is in front, its connection says it all.
    private let bell = Bell()
    private var asking = false, more = false
    private func listen() { bell.follow(Activity<RemoteActivity>.activities.isEmpty ? nil : key.map(Link.service)) }
    private func refresh(orEnd: Bool = false) {
        guard !front else { return }
        guard !asking else { more = true; return }
        asking = true
        let time = UIApplication.shared.beginBackgroundTask()
        Task {
            var there = false
            repeat { more = false; there = await steer("refresh", "") } while more
            if orEnd, !there { await end() }   // no Mac: old news is worse than none
            asking = false
            UIApplication.shared.endBackgroundTask(time)
        }
    }
    private func end() async {
        last = nil
        for a in Activity<RemoteActivity>.activities { await a.end(nil, dismissalPolicy: .immediate) }
        listen()
    }
    #endif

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
        let stopped = shown == .files && now.stop == false   // the last song still shows in the app
        let p = playing(shown), running = Activity<RemoteActivity>.activities.first
        defer { listen() }
        if fresh, !p.playing, stopped || p.title.isEmpty || p.of == 0 { if running != nil { Task { await end() } }; return }   // stopped, or Music is closed: nothing to show
        var s: Shown
        if fresh {
            if art.name != p.cover || art.data == nil { art = (p.cover, pictures[p.cover].flatMap(Self.small)) }
            s = Shown(source: shown.rawValue, playing: p.playing, title: String(p.title.prefix(60)), artist: String(p.artist.prefix(60)), start: heard - p.at, of: p.of, at: p.at,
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
        if let l = n.lists { lists = l }
        if let l = n.list { tracks[l] = n.tracks ?? [] }
        if let s = n.stations { stations = s }
        if let s = n.said { said = s }
        if let x = n.now { heard = .now; now = x; fresh = true }
        if let d = n.library, let v = n.version { Task { await Library.shared.take(d, v) } }
        if let a = n.album { Library.shared.got(a, n.large ?? false, n.picture) }
        if let name = n.cover {
            pictures = pictures.filter { $0.key == now.files.cover || $0.key == now.music.cover }   // only what is on screen
            pictures[name] = n.picture.flatMap(Picture.init(data:))
            hues = hues.filter { pictures[$0.key] != nil }
            hues[name] = pictures[name]?.pixels.flatMap(CoverHue.of)
        }
        if steering == 0 { show() }
    }

    /// An album from this song on. The Mac adds the other folders of an album put together, if its ETA Player knows them.
    func play(_ a: Album, _ i: Int) { for p in Library.shared.places(a, [i]) { wire?.send(Press(key: .album, at: Double(p.songs[0]), id: p.album)) } }
    func add(_ a: Album, _ songs: [Int]) { for p in Library.shared.places(a, songs) { wire?.send(Press(key: .add, id: p.album, songs: p.songs)) } }
    func press(_ k: Press.Key, _ s: Source = .files, at: Double? = nil, id: String? = nil, song: String? = nil) { wire?.send(Press(key: k, source: s, at: at, id: id, song: song)) }
    func dsp(_ what: String, _ value: String) { press(.dsp, id: what, song: value) }
    func radioSearch(_ words: String) { press(.radiosearch, id: words) }
    func playStation(_ id: String) { press(.station, id: id) }
    /// Output rows of the right-side menu. An older session still lists receivers.
    var outputRows: [Output] { now.outputs ?? [] }
    var outputName: String { outputRows.first(where: \.on)?.name ?? now.receiver }
    func pick(_ list: String, _ song: String, at: Int) { wire?.send(Press(key: .pick, source: .music, at: Double(at), id: list, song: song)) }
    func open(_ song: String, _ country: String) { wire?.send(Press(key: .open, source: .music, id: country, song: song)) }
}

// MARK: - The screen

@main struct ETARemote: App {
    @StateObject private var mac = Mac.shared
    @StateObject private var library = Library.shared
    @Environment(\.scenePhase) private var phase
    @AppStorage("home") private var home = ""   // "phone" or "mac"; before a choice: the Mac, if there is one

    init() {
        _ = Mac.shared   // listens for the bell, also when iOS starts the app in the background
        PressIntent.steer = { await Mac.shared.steer($0, $1) }
    }

    var body: some Scene {
        WindowGroup {
            Group {
                #if os(iOS)
                if home == "phone" || home.isEmpty && mac.state == .unknown { PhoneScreen { home = "mac" } } else { steering }
                #else
                steering
                #endif
            }
                .preferredColorScheme(.dark).tint(.white)
                .onOpenURL { mac.pair($0); if mac.state != .unknown { home = "mac" } }
                .onChange(of: phase) { _, p in
                    mac.front = p != .background
                    if mac.active { mac.connect() } else { mac.drop() }
                }
                .onAppear { mac.front = phase != .background; if mac.front { mac.connect() } }
        }
    }
    private var steering: some View {
        Group { if mac.state == .unknown { Welcome() } else if library.known { LibraryScreen(mac: mac, library: library) } else { Player(mac: mac) } }
    }
}

/// From the Mac's screens to Apple Music on this iPhone.
struct ToPhone: View {
    @AppStorage("home") private var home = ""
    var body: some View { Button { home = "phone" } label: { Label("Apple Music on This iPhone", systemImage: "iphone").font(.callout.weight(.semibold)).padding(.horizontal, 16).frame(minHeight: 44).background(.white.opacity(0.16), in: Capsule()) }.buttonStyle(.plain) }
}

struct Welcome: View {
    var body: some View {
        VStack(spacing: 18) {
            Image(systemName: "qrcode.viewfinder").font(.system(size: 76, weight: .light)).foregroundStyle(Color(red: 0.91, green: 0.78, blue: 0.45))
            Text("Connect to Your Mac").font(.title.bold())
            Text("In ETA Player on your Mac, choose iPhone Remote in the ⋯ menu at the top and switch it on. Then scan the code with this iPhone's Camera app.")
                .multilineTextAlignment(.center).foregroundStyle(.secondary)
            ToPhone()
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
    var show: ((Album.ID) -> Void)?   // opens that album in the library
    @AppStorage("source") private var source = Source.files
    @AppStorage("home") private var home = ""
    @State private var scrub: Double?
    @State private var list = false
    @State private var radio = false
    @State private var its: Album.ID?   // the song's album in the library
    @State private var volume: Double?   // while the slider is held
    @State private var settling: Task<Void, Never>?
    @Environment(\.accessibilityReduceMotion) private var still
    @Environment(\.dismiss) private var dismiss
    @Environment(\.isPresented) private var presented

    var play: Playing { source == .files ? mac.now.files : mac.now.music }
    var hue: Double? { mac.pictures[play.cover] == nil ? CoverHue.eta : mac.hues[play.cover] }
    var empty: Bool { source == .files && play.title.isEmpty }

    var body: some View {
        GeometryReader { g in
            let wide = g.size.width > g.size.height   // on its side: the cover beside the rest
            Group {
                if wide {
                    HStack(spacing: 28) { cover; VStack(spacing: 0) { from; Spacer(minLength: 4); names(1); position; buttons; Spacer(minLength: 0); bottom }.frame(maxWidth: 520) }
                } else {
                    VStack(spacing: 0) { from; Spacer(minLength: 12); cover; Spacer(minLength: 16); names(2); position; buttons.padding(.vertical, 10); Spacer(minLength: 8); bottom }.frame(maxWidth: 520)
                }
            }.padding(.horizontal, 24).padding(.vertical, wide ? 6 : 12).frame(width: g.size.width, height: g.size.height)
        }
        .disabled(mac.state != .there).opacity(mac.state == .there ? 1 : 0.35)
        .overlay { if mac.state == .looking { looking } }
        .overlay(alignment: .topLeading) {   // on its side it fills the screen, and can't be pulled down
            if presented { Button { dismiss() } label: { Image(systemName: "chevron.down").font(.body.weight(.semibold)).frame(width: 34, height: 34).background(.black.opacity(0.4), in: Circle()).frame(width: 44, height: 44).contentShape(Rectangle()) }.buttonStyle(.plain).padding(.leading, 4).accessibilityLabel("Close") }
        }
        .background(Ground(hue: hue).animation(still ? nil : .easeInOut(duration: 1), value: hue))
        .sheet(isPresented: $list) { if source == .files { Songs(mac: mac) } else { MusicLists(mac: mac) } }
        .sheet(isPresented: $radio) { RadioScreen(mac: mac) }
        .onAppear { if mac.now.music.playing { source = .music } }
        .onChange(of: [play.title, play.artist, play.album, source.rawValue], initial: true) { its = show == nil ? nil : Library.shared.album(of: play, source)?.id }
    }

    var from: some View {
        HStack(spacing: 12) {
            if !presented { Button { home = "phone" } label: { Image(systemName: "iphone").font(.body.weight(.semibold)).frame(width: 44, height: 44).contentShape(Rectangle()) }.buttonStyle(.plain).accessibilityLabel("Apple Music on This iPhone") }
            sources
        }
    }
    private var sources: some View {
        Picker("Music from", selection: $source) { Text("My Files").tag(Source.files); Text("Apple Music").tag(Source.music) }.pickerStyle(.segmented).labelsHidden().padding(.leading, presented ? 28 : 0)
    }

    /// The song's name opens its album.
    @ViewBuilder func names(_ lines: Int) -> some View {
        if let show, let its { Button { dismiss(); show(its) } label: { words(lines).contentShape(Rectangle()) }.buttonStyle(.plain).accessibilityHint("Shows its album") } else { words(lines) }
    }
    private func words(_ lines: Int) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            Text(empty ? "Not Playing" : play.title).font(.title2.bold()).lineLimit(1)
            Text([play.artist, play.album].filter { !$0.isEmpty }.joined(separator: " — ")).foregroundStyle(.secondary).lineLimit(1)
            Text(play.note).font(.footnote).foregroundStyle(.secondary).lineLimit(lines, reservesSpace: true)
        }.frame(maxWidth: .infinity, alignment: .leading)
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
                }.disabled(play.live == true || play.of <= 0 || source == .files && mac.now.stop == false).accessibilityLabel("Position").accessibilityValue(play.live == true ? "Live" : mmss(at))
                HStack { Text(play.live == true ? "Live" : mmss(at)); Spacer(); Text(play.live == true ? (mac.now.radio?.state ?? "Live") : mmss(play.of)) }.font(.caption).monospacedDigit().foregroundStyle(.secondary)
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
            if source == .music, play.toETA == true { Button { mac.press(.eta, .music) } label: { Label("Play on ETA", systemImage: "arrow.right.circle.fill").font(.callout.weight(.semibold)).frame(maxWidth: .infinity, minHeight: 40).background(.white.opacity(0.16), in: Capsule()) }.buttonStyle(.plain) }
            if source == .files, let v = mac.now.volume { loudness(v) }
            HStack {
                if !mac.outputRows.isEmpty {
                    Menu {
                        ForEach(mac.outputRows) { r in Button { mac.press(.output, id: r.id) } label: { if r.on { Label(r.name, systemImage: "checkmark") } else { Text(r.name) } } }
                    } label: { Label(mac.outputName.isEmpty ? "ETA output" : mac.outputName, systemImage: "hifispeaker.fill") }
                } else if mac.now.receivers.isEmpty {
                    Label(mac.now.receiver.isEmpty ? "No receiver" : mac.now.receiver, systemImage: "hifispeaker.fill")
                } else {
                    Menu {
                        ForEach(mac.now.receivers) { r in Button { mac.press(.receiver, id: r.id) } label: { if r.on { Label(r.name, systemImage: "checkmark") } else { Text(r.name) } } }
                    } label: { Label(mac.now.receivers.filter(\.on).map(\.name).joined(separator: " + "), systemImage: "hifispeaker.fill") }
                }
                Spacer()
                if source == .files, mac.now.stop == true { Button { mac.press(.stop) } label: { Label("Stop", systemImage: "stop.fill") }.padding(.trailing, 12).accessibilityHint("Frees the output for other apps") }   // nil: an older ETA Player, which can't
                if source == .files { Button { radio = true } label: { Label("Radio", systemImage: "radio") } }
                if source == .files { Button { list = true } label: { Label("Songs", systemImage: "list.bullet") } }
                else { Button { list = true } label: { Label("Choose", systemImage: "music.note.list") } }
            }.font(.callout.weight(.medium)).lineLimit(1).frame(minHeight: 44).buttonStyle(.plain)
            if source == .files, let d = mac.now.dsp { dspBar(d) }
            Picker("Play mode", selection: Binding(get: { mac.now.mode ?? "" }, set: { mac.press(.mode, id: $0) })) {
                ForEach(["Quick", "Everyday", "Smooth", "Stored"], id: \.self) { Text($0).tag($0) }
            }.pickerStyle(.segmented).labelsHidden()
        }
    }

    /// All, crossfeed mode, dither, and DSD mode. Crossfeed detail stays on the larger player.
    private func dspBar(_ d: Dsp) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            Toggle("All", isOn: Binding(get: { d.all }, set: { mac.dsp("all", $0 ? "on" : "off") }))
            Picker("Crossfeed", selection: Binding(get: { d.crossfeed }, set: { mac.dsp("crossfeed", $0) })) {
                ForEach(["off", "low", "medium", "strong"], id: \.self) { Text($0.capitalized).tag($0) }
            }.pickerStyle(.segmented)
            Picker("Dither", selection: Binding(get: { d.dither }, set: { mac.dsp("dither", $0) })) {
                ForEach(["auto", "on", "off"], id: \.self) { Text($0.capitalized).tag($0) }
            }.pickerStyle(.segmented)
            Picker("DSD", selection: Binding(get: { d.dsd }, set: { mac.dsp("dsd", $0) })) {
                ForEach(["auto", "native", "dop", "pcm"], id: \.self) { Text($0.uppercased()).tag($0) }
            }.pickerStyle(.segmented)
        }.font(.footnote)
    }

    /// Of the Mac's own output. A finger moves often: the Mac hears of whole steps only.
    private func loudness(_ v: Now.Volume) -> some View {
        let at = volume ?? v.at
        return HStack(spacing: 10) {
            Image(systemName: at < 0.5 ? "speaker.slash.fill" : "speaker.wave.2.fill").frame(width: 24)
            Slider(value: Binding(get: { at }, set: { let was = volume ?? v.at; volume = $0.rounded(); if volume != was { mac.press(.volume, at: volume) } }), in: 0...100) { moving in
                settling?.cancel()
                if !moving { settling = Task { if (try? await Task.sleep(for: .seconds(1.2))) != nil { volume = nil } } }   // until the Mac says the same
            }.accessibilityLabel("Volume").accessibilityValue("\(Int(at)) percent")
            Text("\(Int(at)) %").font(.footnote).monospacedDigit().frame(width: 46, alignment: .trailing)
        }.foregroundStyle(.secondary).disabled(v.fixed).opacity(v.fixed ? 0.5 : 1).accessibilityHint(v.fixed ? "DSD can't be turned down" : "")
    }

    var looking: some View {
        VStack(spacing: 14) {
            if let l = mac.lost { Image(systemName: l.icon).font(.system(size: 44, weight: .light)) } else { ProgressView().controlSize(.large) }
            Text(mac.lost?.title ?? "Looking for Your Mac").font(.title3.bold())
            Text(mac.lost?.advice ?? "This takes a few seconds.")
                .font(.callout).multilineTextAlignment(.center).foregroundStyle(.secondary)
            if !presented { ToPhone() }
        }.padding(24).background(.black.opacity(0.75), in: RoundedRectangle(cornerRadius: 20, style: .continuous)).padding(20)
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
                    .swipeActions { if mac.now.removes == true { Button(role: .destructive) { mac.press(.remove, id: s.id) } label: { Label("Remove", systemImage: "minus.circle") } } }
                    .contextMenu { if mac.now.removes == true { Button(role: .destructive) { mac.press(.remove, id: s.id) } label: { Label("Remove from the Playlist", systemImage: "minus.circle") } } }
            }
            .searchable(text: $find).navigationTitle("My Files")
            .overlay { if mac.songs.isEmpty { ContentUnavailableView("No Songs Yet", systemImage: "music.note.list", description: Text("Add music to ETA Player on your Mac.")) } }
            .toolbar { Button("Done") { dismiss() } }
        }
    }
}

func mmss(_ s: Double) -> String { s.isFinite && s > 0 ? String(format: "%d:%02d", Int(s) / 60, Int(s) % 60) : "0:00" }

/// Radio on the phone: starred stations, Radio Browser search through the session owner, and the picture of what is on.
struct RadioScreen: View {
    @ObservedObject var mac: Mac
    @Environment(\.dismiss) private var dismiss
    @State private var words = ""

    var body: some View {
        NavigationStack {
            List {
                if let r = mac.now.radio, !r.name.isEmpty {
                    Section("On now") {
                        VStack(alignment: .leading, spacing: 2) {
                            Text(r.title.isEmpty ? r.name : r.title).fontWeight(.semibold)
                            Text([r.artist, r.note, r.state].filter { !$0.isEmpty }.joined(separator: " · ")).font(.footnote).foregroundStyle(.secondary)
                            if r.live { Text("Live").font(.caption).foregroundStyle(.secondary) }
                        }
                    }
                }
                Section("Stations") {
                    ForEach(mac.stations) { s in
                        Button { mac.playStation(s.id); dismiss() } label: {
                            VStack(alignment: .leading) {
                                Text(s.name)
                                Text([s.place, s.codec, s.kbits > 0 ? "\(s.kbits) kbit/s" : ""].filter { !$0.isEmpty }.joined(separator: " · ")).font(.footnote).foregroundStyle(.secondary)
                            }
                        }
                    }
                }
            }
            .searchable(text: $words, prompt: "Search Radio Browser")
            .onSubmit(of: .search) { mac.radioSearch(words) }
            .onChange(of: words) { _, w in if w.count >= 2 { mac.radioSearch(w) } }
            .navigationTitle("Radio")
            .toolbar { Button("Done") { dismiss() } }
            .safeAreaInset(edge: .bottom) {
                Text("Search goes through the session owner. Radio Browser receives the words typed and which station is played.")
                    .font(.footnote).foregroundStyle(.secondary).padding()
            }
            .onAppear { mac.press(.stations) }
        }
    }
}
