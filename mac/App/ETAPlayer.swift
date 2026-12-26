// ETA Player: a drag-and-drop music player for the Mac, bit-perfect. SPDX-License-Identifier: MIT
//
// It plays through etad's own player (the `eta play` path), which feeds the network stream
// directly: macOS's mixer and volume are never in the way, the same result as hog mode on the
// "ETA" device. Each track is read into RAM before it plays, and the next one while it plays.
// The settings eta-tui offers (send cycle, receiver buffer and DAC, DSD, network path, pairing) sit
// in the panel beside the playlist (EtaPanel.swift, in eta-sender). The bar and the panel are macOS's own parts: Liquid Glass from macOS 26. Talks to etad over XPC (play: it hands over the files, opened here as the
// user) and its status socket (everything else, docs/status-socket.md).
import AudioToolbox
import AVFoundation
import SwiftUI
import UniformTypeIdentifiers
import XPC

// MARK: - etad

enum Etad {
    static let socketPath = "/var/run/eta/etad.sock"

    /// One command on the status socket: the JSON reply, or {"ok": false, "error": ...}.
    static func ask(_ cmd: String) -> [String: Any] {
        let fd = socket(AF_UNIX, SOCK_STREAM, 0)
        guard fd >= 0 else { return fail("no socket") }
        defer { close(fd) }
        var tv = timeval(tv_sec: 2, tv_usec: 0)
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
        var a = sockaddr_un()
        a.sun_family = sa_family_t(AF_UNIX)
        withUnsafeMutableBytes(of: &a.sun_path) { p in
            _ = socketPath.withCString { strlcpy(p.baseAddress!.assumingMemoryBound(to: CChar.self), $0, p.count) }
        }
        let ok = withUnsafePointer(to: &a) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
        }
        guard ok == 0 else { return fail("etad isn't running, or this account isn't an administrator") }
        _ = (cmd + "\n").withCString { write(fd, $0, strlen($0)) }
        var data = Data()
        var buf = [UInt8](repeating: 0, count: 65536)
        while true {
            let n = read(fd, &buf, buf.count)
            if n <= 0 { break }
            data.append(buf, count: n)
            if buf[n - 1] == 10 { break }
        }
        return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] ?? fail("no reply from etad")
    }

    static func fail(_ e: String) -> [String: Any] { ["ok": false, "error": e] }

    /// Starts etad's player on these files, from queue index `start`. Nil, or the error.
    static func play(_ urls: [URL], start: Int) -> String? {
        let m = xpc_dictionary_create(nil, nil, 0)
        xpc_dictionary_set_string(m, "type", "play_start")
        xpc_dictionary_set_string(m, "source", "file")
        xpc_dictionary_set_uint64(m, "start", UInt64(start))
        let files = xpc_array_create(nil, 0)
        for u in urls {
            let fd = open(u.path, O_RDONLY)   // etad runs as _eta and can't open the user's files by path
            let f = xpc_dictionary_create(nil, nil, 0)
            if fd >= 0 { xpc_dictionary_set_fd(f, "fd", fd); close(fd) }   // XPC keeps its own copy
            xpc_dictionary_set_string(f, "name", u.lastPathComponent)
            xpc_array_append_value(files, f)   // one entry per track even if it failed, so indexes match
        }
        xpc_dictionary_set_value(m, "files", files)
        let c = xpc_connection_create_mach_service("com.etaaudio.etad.cli", nil, 0)
        xpc_connection_set_event_handler(c) { _ in }
        xpc_connection_resume(c)
        defer { xpc_connection_cancel(c) }
        let r = xpc_connection_send_message_with_reply_sync(c, m)
        guard xpc_get_type(r) == XPC_TYPE_DICTIONARY else { return "etad isn't running" }
        if let e = xpc_dictionary_get_string(r, "error") { return String(cString: e) }
        return nil
    }
}

// MARK: - Tracks

struct Track: Identifiable, Hashable {
    let id = UUID()
    let url: URL
    var title = "", artist = "", album = "", format = ""
    var seconds = 0.0
    var playable = false

    static let extensions: Set<String> = ["flac", "m4a", "alac", "wav", "wave", "aif", "aiff", "aifc", "caf", "dsf", "dff"]

    /// Title, length and format from the file (macOS's AudioToolbox, as etad decodes it).
    init(_ url: URL) {
        self.url = url
        title = url.deletingPathExtension().lastPathComponent
        if let dsd = Track.dsdInfo(url) {   // DSF/DFF: etad reads these itself (decode.c), AudioToolbox can't
            (format, seconds, playable) = (dsd.format, dsd.seconds, dsd.playable)
            let tags = DSDTags.read(url)
            let named = DSDTags.fromName(url)
            title = tags.title.map(DSDTags.clean) ?? named.title ?? title
            artist = tags.artist ?? named.artist ?? ""
            album = tags.album ?? named.album ?? ""
            return
        }
        var af: AudioFileID?
        guard AudioFileOpenURL(url as CFURL, .readPermission, 0, &af) == noErr, let af else { format = "unreadable"; return }
        defer { AudioFileClose(af) }
        var d = AudioStreamBasicDescription()
        var sz = UInt32(MemoryLayout.size(ofValue: d))
        AudioFileGetProperty(af, kAudioFilePropertyDataFormat, &sz, &d)
        sz = UInt32(MemoryLayout<Double>.size)
        AudioFileGetProperty(af, kAudioFilePropertyEstimatedDuration, &sz, &seconds)
        var info: Unmanaged<CFDictionary>?
        sz = UInt32(MemoryLayout<Unmanaged<CFDictionary>?>.size)
        if AudioFileGetProperty(af, kAudioFilePropertyInfoDictionary, &sz, &info) == noErr,
           let i = info?.takeRetainedValue() as? [String: Any] {
            if let t = i[kAFInfoDictionary_Title] as? String, !t.isEmpty { title = t }
            artist = i[kAFInfoDictionary_Artist] as? String ?? ""
            album = i[kAFInfoDictionary_Album] as? String ?? ""
        }
        // The source bit depth, as etad's decoder sees it (decode.c source_bits); 0 = lossy or float.
        var bits: UInt32 = 0, name = url.pathExtension.uppercased()
        switch d.mFormatID {
        case kAudioFormatLinearPCM: bits = d.mFormatFlags & kAudioFormatFlagIsFloat != 0 ? 0 : d.mBitsPerChannel
        case kAudioFormatFLAC, kAudioFormatAppleLossless:
            name = d.mFormatID == kAudioFormatFLAC ? "FLAC" : "ALAC"
            switch d.mFormatFlags {
            case kAppleLosslessFormatFlag_16BitSourceData: bits = 16
            case kAppleLosslessFormatFlag_20BitSourceData, kAppleLosslessFormatFlag_24BitSourceData: bits = 24
            case kAppleLosslessFormatFlag_32BitSourceData: bits = 32
            default: bits = 0
            }
        default: name = "lossy"
        }
        let khz = d.mSampleRate.truncatingRemainder(dividingBy: 1000) == 0 ? "\(Int(d.mSampleRate / 1000))" : String(format: "%.1f", d.mSampleRate / 1000)
        playable = [16, 24, 32].contains(bits) && d.mChannelsPerFrame == 2
        format = bits == 0 ? "\(name): can't be bit-perfect" : d.mChannelsPerFrame != 2 ? "\(name) not stereo" : "\(name) \(bits)/\(khz)"
    }
}

extension Track {
    /// "DSD64" etc., length and stereo-ness from a DSF or DFF header (the fields decode.c checks); nil if not DSD.
    static func dsdInfo(_ url: URL) -> (format: String, seconds: Double, playable: Bool)? {
        guard ["dsf", "dff"].contains(url.pathExtension.lowercased()),
              let h = try? FileHandle(forReadingFrom: url), let b = try? h.read(upToCount: 4096), b.count >= 92 else { return nil }
        let u = [UInt8](b)
        func le(_ i: Int, _ n: Int) -> UInt64 { (0..<n).reduce(0) { $0 | UInt64(u[i + $1]) << (8 * $1) } }
        func be(_ i: Int, _ n: Int) -> UInt64 { (0..<n).reduce(0) { $0 << 8 | UInt64(u[i + $1]) } }
        var fs: UInt64 = 0, ch: UInt64 = 0, seconds = 0.0
        if u.starts(with: Array("DSD ".utf8)) {   // DSF: fmt chunk at 28
            ch = le(52, 4); fs = le(56, 4)
            if fs > 0 { seconds = Double(le(64, 8)) / Double(fs) }
        } else if u.starts(with: Array("FRM8".utf8)) {   // DFF: look for FS and CHNL in the first 4 KB
            var i = 16
            while i + 16 <= u.count {
                let id = String(bytes: u[i..<i + 4], encoding: .ascii) ?? ""
                if id == "FS  " { fs = be(i + 12, 4) }
                if id == "CHNL" { ch = be(i + 12, 2) }
                if id == "PROP" { i += 16; continue }   // step into PROP: "SND " then its sub-chunks
                if id == "DSD ", fs > 0 { seconds = Double(be(i + 4, 8)) / 2 / (Double(fs) / 8) }
                let len = Int(min(be(i + 4, 8), UInt64(u.count)))
                i += 12 + len + (len & 1)
            }
        } else { return nil }
        let name = fs > 0 ? dsdName(Int(fs)) : "DSD"
        return (ch == 2 ? "\(name) (beta)" : "\(name) not stereo", seconds, ch == 2 && fs > 0)
    }
}

/// Title, artist and album for DSD files: the ID3v2 tag (DSF keeps one at its metadata pointer, DFF may have an
/// "ID3 " chunk), then DFF's own DIIN titles, then the file and folder names, which is often all a DSD file has.
enum DSDTags {
    struct Tags { var title: String?, artist: String?, album: String? }

    static func read(_ url: URL) -> Tags {
        guard let h = try? FileHandle(forReadingFrom: url) else { return Tags() }
        defer { try? h.close() }
        func bytes(_ at: UInt64, _ n: Int) -> [UInt8] {
            guard (try? h.seek(toOffset: at)) != nil, let d = try? h.read(upToCount: n) else { return [] }
            return [UInt8](d)
        }
        func le(_ b: [UInt8], _ i: Int, _ n: Int) -> UInt64 { (0..<n).reduce(0) { $0 | UInt64(b[i + $1]) << (8 * $1) } }
        func be(_ b: [UInt8], _ i: Int, _ n: Int) -> UInt64 { (0..<n).reduce(0) { $0 << 8 | UInt64(b[i + $1]) } }
        let head = bytes(0, 28)
        guard head.count == 28 else { return Tags() }
        if head.starts(with: Array("DSD ".utf8)) {   // DSF: metadata pointer at 20, 0 when there is none
            let at = le(head, 20, 8)
            return at > 0 ? id3(at, bytes) : Tags()
        }
        guard head.starts(with: Array("FRM8".utf8)) else { return Tags() }
        var t = Tags(), at: UInt64 = 16
        let end = 12 + be(head, 4, 8)
        while at + 12 <= end {   // top-level chunks; the sound data is skipped by seeking past it
            let c = bytes(at, 12)
            guard c.count == 12 else { break }
            let id = String(bytes: c[0..<4], encoding: .ascii) ?? "", len = be(c, 4, 8)
            if id == "ID3 " { let i = id3(at + 12, bytes); t = Tags(title: i.title ?? t.title, artist: i.artist ?? t.artist, album: i.album ?? t.album) }
            if id == "DIIN", len < 1 << 20 {   // DITI title, DIAR artist: 4-byte count, then text
                let b = bytes(at + 12, Int(len))
                var i = 0
                while i + 16 <= b.count {
                    let sid = String(bytes: b[i..<i + 4], encoding: .ascii) ?? "", sl = Int(be(b, i + 4, 8))
                    if (sid == "DITI" || sid == "DIAR"), i + 12 + sl <= b.count, sl >= 4 {
                        let n = min(Int(be(b, i + 12, 4)), sl - 4)
                        let v = String(bytes: b[(i + 16)..<(i + 16 + n)], encoding: .isoLatin1)?.trimmingCharacters(in: .whitespaces)
                        if sid == "DITI", t.title == nil, let v, !v.isEmpty { t.title = v }
                        if sid == "DIAR", t.artist == nil, let v, !v.isEmpty { t.artist = v }
                    }
                    i += 12 + sl + (sl & 1)
                }
            }
            at += 12 + len + (len & 1)
        }
        return t
    }

    /// TIT2, TPE1 (else TPE2), TALB from an ID3v2.3/2.4 tag. ponytail: unsynchronised tags (rare) are skipped.
    private static func id3(_ at: UInt64, _ bytes: (UInt64, Int) -> [UInt8]) -> Tags {
        let h = bytes(at, 10)
        guard h.count == 10, h.starts(with: Array("ID3".utf8)), h[3] == 3 || h[3] == 4, h[5] & 0x80 == 0 else { return Tags() }
        let size = Int(h[6]) << 21 | Int(h[7]) << 14 | Int(h[8]) << 7 | Int(h[9])
        let b = bytes(at + 10, min(size, 4 << 20))
        var f: [String: String] = [:], i = 0
        while i + 10 <= b.count, b[i] != 0 {
            let id = String(bytes: b[i..<i + 4], encoding: .ascii) ?? ""
            let n = h[3] == 4 ? Int(b[i + 4]) << 21 | Int(b[i + 5]) << 14 | Int(b[i + 6]) << 7 | Int(b[i + 7])
                              : Int(b[i + 4]) << 24 | Int(b[i + 5]) << 16 | Int(b[i + 6]) << 8 | Int(b[i + 7])
            guard n > 0, i + 10 + n <= b.count else { break }
            if id.hasPrefix("T") {
                let v = Array(b[(i + 11)..<(i + 10 + n)])
                let enc: String.Encoding = [.isoLatin1, .utf16, .utf16BigEndian, .utf8][min(Int(b[i + 10]), 3)]
                if let s = String(bytes: v, encoding: enc)?.trimmingCharacters(in: CharacterSet(charactersIn: "\u{0}").union(.whitespaces)), !s.isEmpty { f[id] = s }
            }
            i += 10 + n
        }
        return Tags(title: f["TIT2"], artist: f["TPE1"] ?? f["TPE2"], album: f["TALB"])
    }

    /// "05 - Artist - Title (DSD256).dsf" in "Artist - Album [DSD64]/": track numbers, rate tags and underscores go,
    /// "A - B" is artist and title, "A - B - C" artist, album and title; the folder gives the album otherwise.
    /// Without rate labels ("(DSD256)", "[DSD64]", "_DSD128"), underscores and doubled spaces.
    static func clean(_ s: String) -> String {
        var s = s.replacingOccurrences(of: "_", with: " ")
        s = s.replacingOccurrences(of: #"\s*[\(\[][^\)\]]*(DSD|DSF|DFF|SACD|DoP)[^\)\]]*[\)\]]"#, with: "", options: [.regularExpression, .caseInsensitive])
        s = s.replacingOccurrences(of: #"\s*\b(DSD|DSF|DFF)\s?\d{2,4}\b"#, with: "", options: [.regularExpression, .caseInsensitive])
        s = s.replacingOccurrences(of: #"\s{2,}"#, with: " ", options: .regularExpression)
        return s.trimmingCharacters(in: CharacterSet.whitespaces.union(CharacterSet(charactersIn: "-_")))
    }

    static func fromName(_ url: URL) -> Tags {
        var name = clean(url.deletingPathExtension().lastPathComponent)
        name = name.replacingOccurrences(of: #"^(\d{1,2}[-.]?)?\d{1,3}\s*[-.)_]?\s+"#, with: "", options: .regularExpression)   // "05 - ", "1-05 ", "05. "
        let parts = name.components(separatedBy: " - ").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
        var folder = clean(url.deletingLastPathComponent().lastPathComponent)
        if ["downloads", "desktop", "documents", "music", "dsd", "sacd"].contains(folder.lowercased()) { folder = "" }   // not an album
        let fparts = folder.components(separatedBy: " - ")
        var t = Tags()
        switch parts.count {
        case 0: break
        case 1: t.title = parts[0]
        case 2: t.artist = parts[0]; t.title = parts[1]
        default: t.artist = parts[0]; t.album = parts[1]; t.title = parts[2...].joined(separator: " - ")
        }
        if t.album == nil, !folder.isEmpty { t.album = fparts.count >= 2 ? fparts[1...].joined(separator: " - ") : folder }
        if t.artist == nil, fparts.count >= 2 { t.artist = fparts[0] }
        return t
    }
}

/// "DSD256" for multiples of 2.8224 MHz, else the rate in MHz ("DSD 3.072 MHz").
func dsdName(_ fs: Int) -> String { fs % 2822400 == 0 ? "DSD\(fs / 44100)" : "DSD \(String(format: "%.3f", Double(fs) / 1e6)) MHz" }

/// Files and folders (recursively, in name order) to the audio files among them.
func audioFiles(_ urls: [URL]) -> [URL] {
    urls.flatMap { u -> [URL] in
        var dir: ObjCBool = false
        guard FileManager.default.fileExists(atPath: u.path, isDirectory: &dir) else { return [] }
        if !dir.boolValue { return Track.extensions.contains(u.pathExtension.lowercased()) ? [u] : [] }
        let all = FileManager.default.enumerator(at: u, includingPropertiesForKeys: nil)?.compactMap { $0 as? URL } ?? []
        return all.filter { Track.extensions.contains($0.pathExtension.lowercased()) }
            .sorted { $0.path.localizedStandardCompare($1.path) == .orderedAscending }
    }
}

func mmss(_ s: Double) -> String { s.isFinite && s > 0 ? String(format: "%d:%02d", Int(s) / 60, Int(s) % 60) : "0:00" }

// MARK: - Model

@MainActor final class Player: ObservableObject {
    @Published var tracks: [Track] = []
    @Published var status: [String: Any] = [:]
    @Published var peers: [String: Any] = [:]
    @Published var interfaces: [String: Any] = [:]
    @Published var message: String?
    @Published var loading = 0
    private var queueRows: [Int] = []   // etad's queue index -> row in tracks
    private var timer: Timer?
    private var ticks = 0
    var watched = false   // by a phone (Remote.swift)

    init() {
        add(urls: (UserDefaults.standard.stringArray(forKey: "playlist") ?? []).map { URL(fileURLWithPath: $0) }, save: false)
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.poll() }
        }
    }

    var player: [String: Any]? { status["player"] as? [String: Any] }
    var paused: Bool { player?["state"] as? String == "paused" }
    var currentRow: Int? {
        guard let i = player?["index"] as? Int, i >= 1, i <= queueRows.count else { return nil }
        return queueRows[i - 1]
    }

    /// "Bit-perfect · 16-bit / 44.1 kHz". A DSD track: its own rate and how it travels, not the DoP carrier's 24-bit PCM rate.
    var quality: String? {
        guard let pl = player, let f = pl["format"] as? String, let r = pl["rate"] as? Int else { return nil }
        let dsd = pl["dsd_rate"] as? Int ?? 0, dop = pl["dop"] as? Bool ?? false
        return dsd > 0 ? "Bit-perfect · \(dsdName(dsd)) · \(dop ? "DoP" : "native DSD")"
                       : "Bit-perfect · \(f.prefix { $0.isNumber })-bit / \(String(format: "%g", Double(r) / 1000)) kHz"
    }

    func poll() {
        // Each status redraws the whole window, track table included: once a second (the clock shows
        // seconds), and not at all while no window of ours can be seen.
        guard watched || NSApp.windows.contains(where: { $0.isVisible && $0.occlusionState.contains(.visible) }) else { return }
        ticks += 1
        let slow = ticks % 2 == 1   // pairing and network lists: every 2 s
        Task.detached {
            let s = Etad.ask("status")
            let p = slow ? Etad.ask("peers") : nil, i = slow ? Etad.ask("interfaces") : nil
            await MainActor.run {
                // redraw only on a change: an idle status is the same poll after poll
                if !(s as NSDictionary).isEqual(to: self.status) { self.status = s }
                if let p, !(p as NSDictionary).isEqual(to: self.peers) { self.peers = p }
                if let i, !(i as NSDictionary).isEqual(to: self.interfaces) { self.interfaces = i }
            }
        }
    }

    /// A socket command; shows the error if it fails.
    func run(_ cmd: String) {
        Task.detached {
            let r = Etad.ask(cmd)
            await MainActor.run {
                if r["ok"] as? Bool != true { self.message = "\(cmd): \(r["error"] as? String ?? "failed")" }
                self.ticks = 0
                self.poll()
            }
        }
    }

    func add(urls: [URL], save: Bool = true) {
        loading += 1
        Task.detached {
            let new = audioFiles(urls).map(Track.init)
            await MainActor.run {
                self.tracks += new
                self.loading -= 1
                if save { self.save() }
            }
        }
    }

    func remove(_ ids: Set<Track.ID>) {
        tracks.removeAll { ids.contains($0.id) }
        queueRows = []   // the playing queue no longer maps to rows
        save()
    }

    func save() { UserDefaults.standard.set(tracks.map(\.url.path), forKey: "playlist") }

    /// Play from this row. etad takes up to 200 tracks: a window around it.
    func play(row: Int, at: Double = 0) {
        guard tracks.indices.contains(row) else { return }
        let lo = max(0, row - 50)
        let rows = Array(lo..<min(tracks.count, lo + 200)).filter { tracks[$0].playable || $0 == row }
        guard tracks[row].playable else { message = "\(tracks[row].title): \(tracks[row].format)"; return }
        let urls = rows.map { tracks[$0].url }, start = rows.firstIndex(of: row) ?? 0
        queueRows = rows
        Task.detached {
            let e = Etad.play(urls, start: start)
            if e == nil, at > 0 { _ = Etad.ask("play seek \(at)") }
            await MainActor.run { if let e { self.message = e }; self.poll() }
        }
    }

    func playPause(selected: Int?) {
        if player != nil { run("play toggle") } else { play(row: selected ?? tracks.firstIndex { $0.playable } ?? 0) }
    }
}

// MARK: - Views

@main struct ETAPlayerApp: App {
    @StateObject private var parts = SystemParts()   // Install.swift: the driver and etad this app carries

    @StateObject private var update = PlayerUpdate()   // CheckUpdate.swift
    @AppStorage("albumArt") private var art = true

    var body: some Scene {
        WindowGroup("ETA Player") { ContentView(parts: parts) }.defaultSize(width: 1240, height: 760)
            .windowToolbarStyle(.unified(showsTitle: false))
            .commands {
                CommandGroup(before: .toolbar) { Toggle("Show Album Art", isOn: $art) }   // the View menu
                CommandGroup(after: .appInfo) {
                    Button("Check for Updates…") { update.check() }.disabled(update.busy || parts.busy)
                    Button("Uninstall ETA…") { parts.uninstall() }.disabled(parts.busy)
                }
            }
    }
}

struct ContentView: View {
    @ObservedObject var parts: SystemParts
    @StateObject private var p = Player()
    @State private var sel = Set<Track.ID>()
    @State private var dropping = false
    @State private var updating = false     // the receiver's update window (UpdateReceiver.swift)
    @State private var updateFile: URL?
    @State private var phone = false        // the iPhone remote (Remote.swift)
    @Environment(\.colorScheme) private var scheme
    @AppStorage("receiverPanel") private var kept = true     // open the next time too
    @State private var panel = ContentView.opens
    static var opens: Bool { UserDefaults.standard.object(forKey: "receiverPanel") == nil || UserDefaults.standard.bool(forKey: "receiverPanel") }
    @State private var folded = !ContentView.opens   // its icons are in the bar
    @Environment(\.accessibilityReduceMotion) private var still
    @State private var over = false   // the mouse, over the icons in the bar
    @AppStorage("albumArt") private var art = true

    var selectedRow: Int? { p.tracks.firstIndex { sel.contains($0.id) } }

    var body: some View {
        Group {
            beside
        }
        .frame(minWidth: 960, minHeight: 560)
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in parts.refresh() }
        .alert("ETA", isPresented: Binding(get: { p.message != nil }, set: { if !$0 { p.message = nil } })) {
            Button("OK") { p.message = nil }
        } message: { Text(p.message ?? "") }
        .onAppear { Remote.shared.p = p }
        .sheet(isPresented: $updating) { UpdateReceiver(p: p, file: $updateFile) }
    }

    /// The playing album and the songs on its colour, the player and the receiver floating over them.
    var beside: some View {
        VStack(spacing: 0) {
            if parts.state != .ok { InstallBanner(parts: parts) }
            playlist.overlay(alignment: .topTrailing) { if !folded { receiver } }
        }
        .overlay(alignment: .topTrailing) {   // what they stand for, below the bar
            if over, !panel { EtaPanel(p: p, tag: true).padding(.top, 6).padding(.trailing, 8).allowsHitTesting(false).transition(.opacity) }
        }
        .animation(.easeOut(duration: 0.15), value: over)
        .navigationTitle("")
        .background { Wash(url: art ? current?.url : nil) }
        .toolbar { bar }
        .toolbarBackground(.hidden, for: .windowToolbar)
    }

    /// The receiver: glass over the songs' right end, as tall as what it shows, so that nothing behind it moves. It ends above the player.
    var receiver: some View {
        let shape = RoundedRectangle(cornerRadius: 20, style: .continuous)
        return Grow(open: panel, still: still, done: { folded = !panel }) {
            EtaPanel(p: p, pairedRow: { AnyView(CheckUpdate(p: p, name: $0, caption: $1, toggle: $2)) }, sidebar: true).scrollContentBackground(.hidden)
                .background { Wash(url: art ? current?.url : nil).opacity(0.7) }   // the album's colour, and the text on it stays readable
                .background(.regularMaterial).clipShape(shape)
                .overlay { shape.strokeBorder(.white.opacity(0.18)).allowsHitTesting(false) }
                .shadow(color: .black.opacity(0.3), radius: 14, y: 4)
        }
        .frame(width: 350 + 40).padding(.top, parts.state == .ok ? -44 : 8).padding(.bottom, 92)   // 20 on each side for the shadow; up to the window's top
    }

    func show(_ on: Bool) { kept = on; panel = on; if on { folded = false } }

    var current: Track? { p.currentRow.flatMap { p.tracks.indices.contains($0) ? p.tracks[$0] : nil } }

    @ToolbarContentBuilder var bar: some ToolbarContent {
        ToolbarItem(placement: .principal) { Spacer() }   // the buttons to the right
        ToolbarItemGroup(placement: .primaryAction) {
            if p.loading > 0 { ProgressView().controlSize(.small) }
            Button { addWithPanel() } label: { Label("Add Music", systemImage: "plus") }.help("Add files or folders")
            Menu {
                Button("iPhone Remote…") { phone = true }
                Button("Update Receiver from a File…") { updateFile = nil; updating = true }
                Button("Stop") { p.run("play stop") }.disabled(p.player == nil)
                Toggle("Show Album Art", isOn: $art)
            } label: { Label("More", systemImage: "ellipsis") }.menuIndicator(.hidden).popover(isPresented: $phone) { RemoteView(r: .shared) }
        }
        if #available(macOS 26, *) {
            ToolbarSpacer(.fixed, placement: .primaryAction)
            ToolbarItem(placement: .primaryAction) { way }.sharedBackgroundVisibility(folded ? .automatic : .hidden)
        } else { ToolbarItem(placement: .primaryAction) { way } }
    }

    /// The way to the DAC: its icons are here or in the receiver, never in both. Open, it is as wide as the receiver, so that the other buttons move to its left.
    @ViewBuilder var way: some View {
        if folded { EtaPanel(p: p, pill: { show(true) }, over: $over).accessibilityHint("Shows the receiver") }
        else {
            Button { show(false) } label: { Image(systemName: "xmark").font(.system(size: 12, weight: .semibold)).frame(width: 28, height: 28).contentShape(Circle()) }
                .buttonStyle(.plain).modifier(Round()).help("Hide the receiver").accessibilityLabel("Hide Receiver").padding(.trailing, 20).frame(width: 364, alignment: .trailing)
        }
    }

    /// The album at the top: the one that plays, else the first in the list.
    var top: Track? { current ?? p.tracks.first }

    /// The top album, large: its cover, name and artist, what it is made of, and the button to play it.
    func header(_ t: Track) -> some View {
        let artists = Set(p.tracks.filter { $0.album == t.album }.map(\.artist))
        let playing = p.player != nil && !p.paused
        return HStack(spacing: 32) {
            if art { CoverView(url: t.url, side: 230).shadow(color: .black.opacity(0.35), radius: 14, y: 8) }
            VStack(alignment: .leading, spacing: 4) {
                Text(t.album.isEmpty ? t.title : t.album).font(.system(size: 28, weight: .bold)).lineLimit(3)
                Text(artists.count == 1 ? t.artist : "Various Artists").font(.system(size: 24)).lineLimit(1)
                Text(t.format).font(.callout.weight(.semibold)).foregroundStyle(.secondary)
                HStack(spacing: 12) {
                    Button { p.playPause(selected: selectedRow) } label: {
                        Label(playing ? "Pause" : "Play", systemImage: playing ? "pause.fill" : "play.fill").font(.title3.weight(.semibold))
                            .foregroundStyle(scheme == .dark ? .black : .white).frame(width: 130, height: 36).background(.primary, in: Capsule())
                    }
                    Button { addWithPanel() } label: {
                        Image(systemName: "plus").font(.title3.weight(.semibold)).frame(width: 36, height: 36).background(.primary.opacity(0.12), in: Circle())
                    }.help("Add files or folders").accessibilityLabel("Add Music")
                }.buttonStyle(.plain).padding(.top, 24)
            }
            Spacer(minLength: 0)
        }.padding(.vertical, 16)
    }

    /// One song. An album alone has numbers, a mixed list the covers and the albums.
    func row(_ i: Int, _ t: Track, mixed: Bool) -> some View {
        let now = t.id == current?.id
        return HStack(spacing: 14) {
            Group {
                if now { Image(systemName: p.paused ? "pause.fill" : "speaker.wave.2.fill").accessibilityLabel(p.paused ? "Paused" : "Playing") } else { Text("\(i + 1)").monospacedDigit().foregroundStyle(.secondary) }
            }.frame(width: 26)
            if mixed && art { CoverView(url: t.url, side: 40) }
            VStack(alignment: .leading, spacing: 1) {
                Text(t.title).fontWeight(now ? .semibold : .regular).foregroundStyle(t.playable ? .primary : .secondary)
                if mixed && !t.artist.isEmpty { Text(t.artist).font(.callout).foregroundStyle(.secondary) }
            }.frame(minWidth: 150, maxWidth: .infinity, alignment: .leading)
            if mixed { Text(t.album).foregroundStyle(.secondary).frame(maxWidth: 190, alignment: .leading) }
            Text(t.format).foregroundStyle(t.playable ? .secondary : .tertiary).frame(width: 92, alignment: .leading)
            Text(mmss(t.seconds)).monospacedDigit().foregroundStyle(.secondary).frame(width: 44, alignment: .trailing)
            Menu { actions([t.id]) } label: { Image(systemName: "ellipsis") }.menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize().accessibilityLabel("More")
        }.lineLimit(1).frame(minHeight: mixed ? 52 : 42)
    }

    @ViewBuilder func actions(_ ids: Set<Track.ID>) -> some View {
        Button("Play") { play(ids) }
        Button("Remove from Playlist") { p.remove(ids) }
    }

    func play(_ ids: Set<Track.ID>) { if let r = p.tracks.firstIndex(where: { ids.contains($0.id) }) { p.play(row: r) } }

    private let side = EdgeInsets(top: 0, leading: 28, bottom: 0, trailing: 28)

    var playlist: some View {
        let mixed = Set(p.tracks.map(\.album)).count > 1
        return List(selection: $sel) {
            if let top { header(top).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side) }
            ForEach(Array(p.tracks.enumerated()), id: \.element.id) { row($0.offset, $0.element, mixed: mixed).listRowInsets(side) }
            if !p.tracks.isEmpty {
                Text("\(p.tracks.count) song\(p.tracks.count == 1 ? "" : "s"), \(Int(p.tracks.map(\.seconds).reduce(0, +) / 60)) minutes")
                    .foregroundStyle(.secondary).padding(.vertical, 16).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side)
            }
        }
        .listStyle(.inset).scrollContentBackground(.hidden)
        .safeAreaInset(edge: .bottom) { NowPlaying(p: p, track: current, selected: selectedRow).padding(.horizontal, 28).padding(.bottom, 16) }
        .contextMenu(forSelectionType: Track.ID.self) { actions($0) } primaryAction: { play($0) }   // double-click
        .onDeleteCommand { p.remove(sel) }
        .onDrop(of: [.fileURL], isTargeted: $dropping) { providers in
            for pr in providers {
                _ = pr.loadObject(ofClass: URL.self) { u, _ in
                    guard let u else { return }
                    Task { @MainActor in
                        if u.pathExtension.lowercased() == "update" { updateFile = u; updating = true } else { p.add(urls: [u]) }
                    }
                }
            }
            return true
        }
        .overlay {
            if p.tracks.isEmpty && p.loading == 0 {
                ContentUnavailableView("Drop music here", systemImage: "music.note.list",
                                       description: Text("FLAC, ALAC, WAV, AIFF or CAF (DSF and DFF in beta): files or whole folders.\nEach track plays bit-perfect from RAM."))
            }
        }
        .overlay { if dropping { RoundedRectangle(cornerRadius: 8).stroke(.tint, lineWidth: 3).padding(4) } }
    }

    func addWithPanel() {
        let o = NSOpenPanel()
        o.allowsMultipleSelection = true
        o.canChooseDirectories = true
        if o.runModal() == .OK { p.add(urls: o.urls) }
    }
}

/// ETA's driver and service: install them (first launch), update them (a newer ETA Player), or move
/// the app to Applications first (opened from the DMG).
struct InstallBanner: View {
    @ObservedObject var parts: SystemParts

    var body: some View {
        let (title, text): (String, String) = switch parts.state {
        case .notInApplications: ("Move ETA Player to Applications",
                                  "Drag it from the disk image to the Applications folder, then open it from there to finish installing.")
        case .newerInstalled: ("A newer ETA is installed",
                               "This copy of ETA Player is older than the ETA output and service on this Mac. Open the newer ETA Player, or download the latest, and delete this one.")
        case .outdated: ("Update ETA's driver and service",
                         "This ETA Player is newer than the ETA output on this Mac. Updating asks for your password; sound stops for a moment. Pairing and settings stay.")
        default: ("Install ETA's driver and service",
                  "ETA Player adds the ETA output to Sound settings, starts ETA's background service and installs the eta and eta-tui commands. It asks for your password once; sound stops for a moment.")
        }
        HStack(alignment: .top, spacing: 12) {
            Tile(icon: "arrow.down")
            VStack(alignment: .leading, spacing: 4) {
                Text(title).font(.headline)
                Text(text).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                if let e = parts.error { Text(e).font(.caption).foregroundStyle(.red) }
            }
            Spacer()
            if parts.state == .missing || parts.state == .outdated {
                if parts.busy { ProgressView().controlSize(.small) }
                Button(parts.state == .outdated ? "Update" : "Install") { parts.install() }
                    .buttonStyle(.borderedProminent).disabled(parts.busy)
            }
        }
        .padding(14)
        .background(Color.accentColor.opacity(0.10))
    }
}

/// A track's cover, or a note where it has none.
struct CoverView: View {
    let url: URL?, side: CGFloat
    @State private var image: NSImage?

    var body: some View {
        ZStack {
            if let image { Image(nsImage: image).resizable().scaledToFill() } else {
                Rectangle().fill(.quaternary)
                Image(systemName: "music.note").font(.system(size: side * 0.42)).foregroundStyle(.secondary)
            }
        }
        .frame(width: side, height: side).clipped()   // square corners: album art is square
        .accessibilityHidden(true)
        .task(id: url) { if let url { image = side > 80 ? await Cover.large(url) : await Cover.of(url) } else { image = nil } }
    }
}

/// The player's glass: clear, with light on its edge. Solid where there is no glass.
struct Floating: ViewModifier {
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceTransparency) private var plain

    func body(content: Content) -> some View {
        let dark = scheme == .dark
        Group {
            if #available(macOS 26, *), !plain {
                content.background(.white.opacity(dark ? 0.04 : 0.18), in: Capsule()).glassEffect(.regular.interactive(), in: .capsule)
            } else {
                content.background(dark ? Color(white: 0.2) : .white, in: Capsule())
            }
        }
        .overlay { Capsule().strokeBorder(LinearGradient(colors: [.white.opacity(dark ? 0.3 : 0.9), .white.opacity(dark ? 0.08 : 0.4)], startPoint: .top, endPoint: .bottom), lineWidth: 1).allowsHitTesting(false) }
        .shadow(color: .black.opacity(dark ? 0.4 : 0.2), radius: 16, y: 6)
    }
}

/// Glass like that of the bar's other buttons.
struct Round: ViewModifier {
    func body(content: Content) -> some View { if #available(macOS 26, *) { content.glassEffect(.regular.interactive(), in: .circle) } else { content } }
}

/// The receiver growing out of its three icons in the bar, and back. Its layer is moved, scaled and cut by macOS: nothing is laid out or drawn again on the way.
struct Grow<Content: View>: NSViewRepresentable {
    let open: Bool, still: Bool, done: () -> Void
    @ViewBuilder let content: Content

    func makeNSView(context: Context) -> Host { let v = Host(rootView: AnyView(EmptyView())); v.safeAreaRegions = []; v.sizingOptions = []; v.wantsLayer = true; return v }
    func updateNSView(_ v: Host, context: Context) {
        v.rootView = AnyView(VStack(spacing: 0) {
            content.padding(.horizontal, 20).onGeometryChange(for: CGFloat.self) { $0.size.height } action: { [weak v] in v?.tall = $0 }
            Spacer(minLength: 0)
        })
        v.done = done
        v.show(open, still: still)
    }

    final class Host: NSHostingView<AnyView> {
        var tall: CGFloat = 0, done: () -> Void = {}
        private var open: Bool?, growing = false

        /// Below the receiver the songs get the mouse.
        override func hitTest(_ p: NSPoint) -> NSView? {
            let q = convert(p, from: superview), y = isFlipped ? q.y : bounds.height - q.y
            return open == true && y <= tall && q.x >= 20 && q.x <= bounds.width - 20 ? super.hitTest(p) : nil
        }

        func show(_ on: Bool, still: Bool) {
            if on == open { return }
            let start = open == nil && window == nil && NSApp.windows.allSatisfy { !$0.isVisible }   // open when the program starts: just there
            open = on
            if still || start { if !on { DispatchQueue.main.async { self.done() } }; return }
            if on { growing = true; alphaValue = 0; needsLayout = true } else { run(false) }
        }
        override func layout() {
            super.layout()
            if growing, bounds.height > 0, window != nil { growing = false; DispatchQueue.main.async { self.alphaValue = 1; self.run(true) } }
        }

        private func run(_ on: Bool) {
            guard let layer else { return done() }
            let up = !layer.contentsAreFlipped(), H = bounds.height, h = max(tall, 100)
            func rect(_ r: CGRect) -> CGRect { up ? CGRect(x: r.minX, y: H - r.maxY, width: r.width, height: r.height) : r }
            let s: CGFloat = 0.48, from = CGPoint(x: 195, y: H - 43), to = CGPoint(x: 314, y: H - 18)   // the middle icon, here and in the bar, from the bottom up
            var small = CATransform3DMakeTranslation(to.x - s * from.x, to.y - s * from.y, 0); small = CATransform3DScale(small, s, s, 1)
            let mask = CAShapeLayer()
            let row = CGPath(roundedRect: rect(CGRect(x: 20, y: 14, width: 350, height: 58)), cornerWidth: 29, cornerHeight: 29, transform: nil)
            let all = CGPath(roundedRect: rect(CGRect(x: 0, y: -20, width: 390, height: h + 40)), cornerWidth: 20, cornerHeight: 20, transform: nil)
            CATransaction.begin()
            CATransaction.setAnimationDuration(0.3); CATransaction.setAnimationTimingFunction(CAMediaTimingFunction(controlPoints: 0.3, 0.7, 0.2, 1))
            CATransaction.setCompletionBlock { [weak self] in
                guard let self else { return }
                if self.open == on { layer.mask = nil; if !on { self.done() } }   // else it already goes the other way
            }
            func go(_ l: CALayer, _ key: String, _ a: Any, _ b: Any) {
                let m = CABasicAnimation(keyPath: key); (m.fromValue, m.toValue) = on ? (a, b) : (b, a); m.fillMode = .both; m.isRemovedOnCompletion = on; l.add(m, forKey: "grow." + key)
            }
            mask.path = on ? all : row; layer.mask = mask
            go(mask, "path", row, all); go(layer, "transform", NSValue(caTransform3D: small), NSValue(caTransform3D: CATransform3DIdentity))
            CATransaction.commit()
        }
    }
}

/// One colour behind everything: the playing album's, deep in dark mode and pale in light mode, whatever its cover, so that text always reads the same.
/// It fades over when another album plays. ETA's purple while there is no cover, grey for a cover without colour.
struct Wash: View {
    let url: URL?
    private static let eta = 0.72
    private static var last: Double? = eta   // a new one starts with the colour that shows
    @State private var hue: Double? = Wash.last
    @Environment(\.accessibilityReduceTransparency) private var plain
    @Environment(\.accessibilityReduceMotion) private var still
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        let dark = scheme == .dark
        Group {
            if plain { Color(white: dark ? 0.09 : 0.9) } else { Color(hue: hue ?? 0, saturation: hue == nil ? 0 : dark ? 0.75 : 0.34, brightness: dark ? 0.31 : 0.92) }
        }
        .ignoresSafeArea().accessibilityHidden(true)
        .task(id: url) {
            var found: Double? = Self.eta
            if let url, await Cover.of(url) != nil { found = await Cover.hue(url) }
            Self.last = found
            if found != hue { withAnimation(still ? nil : .easeInOut(duration: 1)) { hue = found } }
        }
    }
}

/// The player, floating over the songs: its buttons, what plays, and where it is.
struct NowPlaying: View {
    @ObservedObject var p: Player
    let track: Track?, selected: Int?
    @State private var scrub: Double?
    @AppStorage("albumArt") private var art = true

    var body: some View {
        let pl = p.player
        let pos = pl?["position_s"] as? Double ?? 0, dur = pl?["duration_s"] as? Double ?? 0
        HStack(spacing: 18) {
            HStack(spacing: 18) {
                Button { p.run("play prev") } label: { Label("Previous", systemImage: "backward.fill") }.help("Previous")
                Button { p.playPause(selected: selected) } label: {
                    (pl != nil && !p.paused ? Label("Pause", systemImage: "pause.fill") : Label("Play", systemImage: "play.fill")).font(.system(size: 24)).frame(width: 26)
                }.keyboardShortcut(.space, modifiers: []).help("Play or pause")
                Button { p.run("play next") } label: { Label("Next", systemImage: "forward.fill") }.help("Next")
            }.font(.system(size: 18)).labelStyle(.iconOnly).buttonStyle(.plain)
            if art { CoverView(url: track?.url, side: 40) }
            VStack(spacing: 1) {
                HStack(spacing: 12) {
                    VStack(alignment: .leading, spacing: 0) {
                        Text(track?.title ?? pl?["track"] as? String ?? "Not Playing").fontWeight(.semibold)
                        Text([track?.artist, track?.album].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " — ")).font(.callout)
                    }
                    Spacer(minLength: 0)
                    VStack(alignment: .trailing, spacing: 0) {
                        Text("\(mmss(scrub ?? pos)) / \(mmss(dur))").monospacedDigit()
                        if let q = p.quality { Text(q) }
                    }.font(.caption).foregroundStyle(.secondary)
                }.lineLimit(1)
                Line(at: scrub ?? pos, of: dur) { s, done in
                    scrub = s
                    if done {
                        p.run("play seek \(s)")
                        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { scrub = nil }   // until the new position arrives
                    }
                }.disabled(pl == nil || dur <= 0)
            }
        }
        .padding(.leading, 26).padding(.trailing, 30).frame(height: 66).frame(maxWidth: 860).modifier(Floating())
    }
}

/// Where the song is: a thin line, thicker under the pointer. Click or drag to move in the song.
struct Line: View {
    let at: Double, of: Double, move: (Double, Bool) -> Void
    @State private var over = false

    init(at: Double, of: Double, move: @escaping (Double, Bool) -> Void) { (self.at, self.of, self.move) = (at, of, move) }

    var body: some View {
        GeometryReader { g in
            let to = { (x: CGFloat) in min(max(x / max(g.size.width, 1), 0), 1) * of }
            ZStack(alignment: .leading) {
                Capsule().fill(.primary.opacity(0.2))
                Capsule().fill(.primary.opacity(0.75)).frame(width: of > 0 ? g.size.width * min(max(at / of, 0), 1) : 0)
            }
            .frame(height: over ? 6 : 3).frame(maxHeight: .infinity).contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { move(to($0.location.x), false) }.onEnded { move(to($0.location.x), true) })
        }
        .frame(height: 14).onHover { over = $0 }
        .accessibilityElement().accessibilityLabel("Position").accessibilityValue("\(mmss(at)) of \(mmss(of))")
        .accessibilityAdjustableAction { move(min(max(at + ($0 == .increment ? 10 : -10), 0), of), true) }
    }
}
