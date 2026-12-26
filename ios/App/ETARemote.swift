// ETA Remote: steers ETA Player on the Mac, and through it the Mac's Music app. It sends button presses, never music.
// SPDX-License-Identifier: MIT
import Network
import SwiftUI

#if canImport(UIKit)
typealias Picture = UIImage
extension Image { init(_ p: Picture) { self.init(uiImage: p) } }
#else   // the tests run the same app on a Mac
typealias Picture = NSImage
extension Image { init(_ p: Picture) { self.init(nsImage: p) } }
#endif

// MARK: - The connection

@MainActor final class Mac: ObservableObject {
    enum State { case unknown, looking, there }
    @Published var state = State.unknown
    @Published var now = Now()
    @Published var songs: [Song] = []
    @Published var pictures: [String: Picture] = [:]
    @Published var refused = false      // iPhone doesn't let the app use the local network
    private(set) var heard = Date()     // when `now` came: the clock runs on from there
    private var key: Data?, wire: Wire<News>?

    init() {
        key = UserDefaults.standard.data(forKey: "key")
        connect()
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
    var active = true

    private func take(_ n: News) {
        if let s = n.songs { songs = s }
        if let x = n.now { heard = .now; now = x }
        if let name = n.cover {
            pictures = pictures.filter { $0.key == now.files.cover || $0.key == now.music.cover }   // only what is on screen
            pictures[name] = n.picture.flatMap(Picture.init(data:))
        }
    }

    func press(_ k: Press.Key, _ s: Source = .files, at: Double? = nil, id: String? = nil) { wire?.send(Press(key: k, source: s, at: at, id: id)) }
}

// MARK: - The screen

@main struct ETARemote: App {
    @StateObject private var mac = Mac()
    @Environment(\.scenePhase) private var phase

    var body: some Scene {
        WindowGroup {
            Group { if mac.state == .unknown { Welcome() } else { Player(mac: mac) } }
                .preferredColorScheme(.dark).tint(.white)
                .onOpenURL { mac.pair($0) }
                .onChange(of: phase) { _, p in
                    mac.active = p != .background
                    if p == .background { mac.drop() } else { mac.connect() }
                }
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
        }.padding(32).frame(maxWidth: .infinity, maxHeight: .infinity).background(Ground(source: .files))
    }
}

struct Ground: View {
    let source: Source
    var body: some View {
        LinearGradient(colors: source == .files ? [Color(red: 0.36, green: 0.29, blue: 0.64), Color(red: 0.14, green: 0.11, blue: 0.32)]
                                                : [Color(red: 0.15, green: 0.43, blue: 0.50), Color(red: 0.05, green: 0.18, blue: 0.23)], startPoint: .top, endPoint: .bottom).ignoresSafeArea()
    }
}

struct Player: View {
    @ObservedObject var mac: Mac
    @AppStorage("source") private var source = Source.files
    @State private var scrub: Double?
    @State private var list = false

    var play: Playing { source == .files ? mac.now.files : mac.now.music }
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
        .background(Ground(source: source).animation(.easeInOut, value: source))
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
