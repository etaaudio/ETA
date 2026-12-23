// ETA Player: a drag-and-drop music player for the Mac, bit-perfect. SPDX-License-Identifier: MIT
//
// It plays through etad's own player (the `eta play` path), which feeds the network stream
// directly: macOS's mixer and volume are never in the way, the same result as hog mode on the
// "ETA" device. Each track is read into RAM before it plays, and the next one while it plays.
// The settings eta-tui offers (send cycle, receiver buffer and DAC, DSD, network path, pairing) sit
// beside the playlist. Talks to etad over XPC (play: it hands over the files, opened here as the
// user) and its status socket (everything else, docs/status-socket.md).
import AudioToolbox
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

    func poll() {
        // Each status redraws the whole window, track table included: once a second (the clock shows
        // seconds), and not at all while no window of ours can be seen.
        guard NSApp.windows.contains(where: { $0.isVisible && $0.occlusionState.contains(.visible) }) else { return }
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
    func play(row: Int) {
        guard tracks.indices.contains(row) else { return }
        let lo = max(0, row - 50)
        let rows = Array(lo..<min(tracks.count, lo + 200)).filter { tracks[$0].playable || $0 == row }
        guard tracks[row].playable else { message = "\(tracks[row].title): \(tracks[row].format)"; return }
        let urls = rows.map { tracks[$0].url }, start = rows.firstIndex(of: row) ?? 0
        queueRows = rows
        Task.detached {
            let e = Etad.play(urls, start: start)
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

    var body: some Scene {
        WindowGroup("ETA Player") { ContentView(parts: parts) }.defaultSize(width: 1240, height: 760)
            .commands {
                CommandGroup(after: .appInfo) {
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

    var selectedRow: Int? { p.tracks.firstIndex { sel.contains($0.id) } }

    var body: some View {
        VStack(spacing: 0) {
            if parts.state != .ok { InstallBanner(parts: parts) }
            NowPlaying(p: p, selectedRow: selectedRow)
            Divider()
            HStack(spacing: 0) {
                playlist
                Divider()
                EtaPanel(p: p).frame(width: 330)
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in parts.refresh() }
        .alert("ETA", isPresented: Binding(get: { p.message != nil }, set: { if !$0 { p.message = nil } })) {
            Button("OK") { p.message = nil }
        } message: { Text(p.message ?? "") }
    }

    var playlist: some View {
        Table(p.tracks, selection: $sel) {
            TableColumn("") { t in
                let cur = p.currentRow.map { p.tracks.indices.contains($0) && p.tracks[$0].id == t.id } ?? false
                Image(systemName: p.paused ? "pause.fill" : "speaker.wave.2.fill").opacity(cur ? 1 : 0).foregroundStyle(.tint)
            }.width(18)
            TableColumn("Title") { t in Text(t.title).foregroundStyle(t.playable ? .primary : .secondary) }
            TableColumn("Artist") { t in Text(t.artist) }
            TableColumn("Album") { t in Text(t.album) }
            TableColumn("Time") { t in Text(mmss(t.seconds)).monospacedDigit() }.width(48)
            TableColumn("Format") { t in Text(t.format).foregroundStyle(t.playable ? .secondary : .tertiary) }.width(min: 80, ideal: 100)
        }
        .contextMenu(forSelectionType: Track.ID.self) { ids in
            Button("Play") { if let r = p.tracks.firstIndex(where: { ids.contains($0.id) }) { p.play(row: r) } }
            Button("Remove from Playlist") { p.remove(ids) }
        } primaryAction: { ids in   // double-click
            if let r = p.tracks.firstIndex(where: { ids.contains($0.id) }) { p.play(row: r) }
        }
        .onDeleteCommand { p.remove(sel) }
        .onDrop(of: [.fileURL], isTargeted: $dropping) { providers in
            for pr in providers {
                _ = pr.loadObject(ofClass: URL.self) { u, _ in
                    if let u { Task { @MainActor in p.add(urls: [u]) } }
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
        .toolbar {
            ToolbarItem { if p.loading > 0 { ProgressView().controlSize(.small) } }
            ToolbarItem {
                Button { addWithPanel() } label: { Label("Add Music", systemImage: "plus") }.help("Add files or folders")
            }
        }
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
            Image(systemName: "arrow.down.app").font(.title2).foregroundStyle(.tint)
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

struct NowPlaying: View {
    @ObservedObject var p: Player
    let selectedRow: Int?
    @State private var scrub: Double?

    var body: some View {
        let pl = p.player
        let pos = pl?["position_s"] as? Double ?? 0, dur = pl?["duration_s"] as? Double ?? 0
        let t = p.currentRow.flatMap { p.tracks.indices.contains($0) ? p.tracks[$0] : nil }
        HStack(spacing: 18) {
            HStack(spacing: 14) {
                Button { p.run("play prev") } label: { Image(systemName: "backward.fill") }
                Button { p.playPause(selected: selectedRow) } label: {
                    Image(systemName: pl != nil && !p.paused ? "pause.fill" : "play.fill").font(.title)
                }.keyboardShortcut(.space, modifiers: [])
                Button { p.run("play stop") } label: { Image(systemName: "stop.fill") }
                Button { p.run("play next") } label: { Image(systemName: "forward.fill") }
            }
            .buttonStyle(.borderless).font(.title2)
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text(t?.title ?? pl?["track"] as? String ?? "Not playing").font(.headline).lineLimit(1)
                    if pl != nil, let f = pl?["format"] as? String, let r = pl?["rate"] as? Int {
                        // A DSD track: its own rate and how it travels, not the DoP carrier's 24-bit PCM rate
                        let dsd = pl?["dsd_rate"] as? Int ?? 0, dop = pl?["dop"] as? Bool ?? false
                        Text(dsd > 0 ? "Bit-perfect · \(dsdName(dsd)) · \(dop ? "DoP" : "native DSD") · in RAM"
                                     : "Bit-perfect · \(f.prefix { $0.isNumber })-bit / \(String(format: "%g", Double(r) / 1000)) kHz · in RAM")
                            .font(.caption.weight(.medium)).padding(.horizontal, 8).padding(.vertical, 2)
                            .background(.green.opacity(0.2), in: Capsule()).foregroundStyle(.green)
                    }
                }
                Text([t?.artist, t?.album].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " — ")).font(.subheadline)
                    .foregroundStyle(.secondary).lineLimit(1)
                HStack {
                    Text(mmss(scrub ?? pos)).monospacedDigit().font(.caption)
                    Slider(value: Binding(get: { scrub ?? pos }, set: { scrub = $0 }), in: 0...max(dur, 1)) { editing in
                        if !editing, let s = scrub {
                            p.run("play seek \(s)")
                            DispatchQueue.main.asyncAfter(deadline: .now() + 1) { scrub = nil }   // until the new position arrives
                        }
                    }
                    .controlSize(.small).disabled(pl == nil)
                    Text(mmss(dur)).monospacedDigit().font(.caption)
                }
            }
        }
        .padding(.horizontal, 20).padding(.vertical, 12)
    }
}

/// eta-tui's sender view and settings.
struct EtaPanel: View {
    @ObservedObject var p: Player
    @State private var confirmUnpair = false
    @State private var otherDacs = false   // the receiver's unused DACs, folded away

    static let cycles: [(Int, String)] = [(125, "125 µs: for buffers under 1 ms"), (250, "250 µs: steadiest wired"), (500, "500 µs: default"), (1000, "1 ms"),
                                          (2000, "2 ms: lighter load"), (3000, "3 ms"), (4000, "4 ms: Wi-Fi")]
    /// us; those the receiver can't do are left out, and the line below the picture says so: under 10 ms they show only when the receiver offers them (eta-tui's BUFFERS)
    static let buffers: [(Int, String)] = [(350, "0.35 ms: may click"), (400, "0.4 ms: may click"), (500, "0.5 ms: may click"), (750, "0.75 ms: 32 samples, may click"), (1_000, "1 ms: may click"),
                                           (1_500, "1.5 ms: 64 samples, may click"), (2_000, "2 ms: may click"),
                                           (3_000, "3 ms: 128 samples, may click"), (6_000, "6 ms: 256 samples, may click"),
                                           (10_000, "10 ms: real-time kernel"), (12_000, "12 ms: 512 samples"), (20_000, "20 ms"),
                                           (24_000, "24 ms: 1,024 samples"), (30_000, "30 ms: quiet wired"), (48_000, "48 ms: 2,048 samples"),
                                           (50_000, "50 ms: default"), (96_000, "96 ms: 4,096 samples"), (100_000, "100 ms: busy network"), (150_000, "150 ms"),
                                           (200_000, "200 ms: Wi-Fi"), (300_000, "300 ms: weak Wi-Fi"), (500_000, "500 ms: most robust")]
    var bufferUs: Int { Int(((n("buffer_ms") ?? 50) * 1000).rounded()) }
    var bufferRows: [(Int, String)] {
        let min = Swift.max(Int(((n("buffer_min_ms") ?? 10) * 1000).rounded()), 2 * (p.status["cycle_setting_us"] as? Int ?? 500))
        let rows = Self.buffers.filter { $0.0 >= min || $0.0 == bufferUs }
        return rows.contains { $0.0 == bufferUs } ? rows : (rows + [(bufferUs, String(format: "%g ms", Double(bufferUs) / 1000))]).sorted { $0.0 < $1.0 }
    }
    /// Frames in that time at 44.1 and 48 kHz (eta-tui's `samples`).
    static func samples(_ us: Int) -> String { "\((us * 44_100 + 500_000) / 1_000_000) / \((us * 48_000 + 500_000) / 1_000_000)" }

    func s(_ k: String) -> String { p.status[k].map { "\($0)" } ?? "—" }
    func n(_ k: String) -> Double? { p.status[k] as? Double ?? (p.status[k] as? Int).map(Double.init) }
    var rx: [String: Any] { p.status["rx"] as? [String: Any] ?? [:] }

    var verdict: (String, Color) {
        if p.status["ok"] as? Bool == false { return (p.status["error"] as? String ?? "etad isn't answering", .red) }
        if p.status["sender_mode"] as? String == "standby" { return ("Standby: nothing is sent", .secondary) }
        let problems = ["gaps", "underruns"].compactMap { rx[$0] as? Int }.reduce(0, +)
        switch s("state") {
        case "STREAMING" where rx["output_running"] as? Bool == true:
            return problems == 0 ? ("Playing, no dropouts", .green) : ("Playing, \(problems) glitch(es) this stream", .orange)
        case "STREAMING": return ("Starting: the receiver is filling its buffer", .orange)
        case "READY": return ("Connected, nothing playing", .green)
        case "PROBING", "OPENING": return ("Opening a stream", .orange)
        case "CLOSING": return ("Stopping", .orange)
        case "DISCOVERING": return ("Looking for the receiver", .orange)
        case "FAULT": return ("Lost the receiver; retrying", .red)
        default: return (s("state"), .secondary)
        }
    }

    /// Revision 1.9: the group's members (status "group"), null for one receiver.
    var members: [[String: Any]] { p.status["group"] as? [[String: Any]] ?? [] }
    /// A selector for `group`: the DEVICE_ID, or the name for a receiver known only by MAC.
    static func sel(_ id: String, _ name: String) -> String { id.contains(":") ? name : id }
    /// The receivers playing together, in order (the first leads the clock): the group's, else the paired one.
    var chosen: [(key: String, sel: String)] {
        if !members.isEmpty {
            return members.map { m in let s = m["select"] as? String ?? ""; return (m["id"] as? String ?? s, s) }
        }
        guard let pd = p.peers["paired"] as? [String: Any], let id = pd["id"] as? String else { return [] }
        return [(id, Self.sel(id, pd["name"] as? String ?? ""))]
    }
    /// Receivers to choose from: the members, then every receiver heard (by DEVICE_ID, else MAC).
    var candidates: [(id: String, name: String)] {
        let seen = p.peers["seen"] as? [[String: Any]] ?? [], ingroup = p.peers["group"] as? [[String: Any]] ?? []
        // Typed steps: as one expression, Swift on the Intel CI runner gave up type-checking it.
        let heard: [[String: Any]] = ingroup + seen.filter { $0["status"] as? String != "discovered" }
        var all: [(id: String, name: String)] = members.map { d -> (id: String, name: String) in
            (d["id"] as? String ?? d["select"] as? String ?? "", d["name"] as? String ?? "")
        }
        all += heard.map { d -> (id: String, name: String) in (d["id"] as? String ?? "", d["name"] as? String ?? "") }
        var rows: [(id: String, name: String)] = []
        for r in all where !r.id.isEmpty && !rows.contains(where: { $0.id == r.id }) { rows.append(r) }
        return rows
    }

    typealias Rx = (id: String, name: String)

    /// The receivers to list: candidates, then ones only discovered (they get Pair).
    var receiverRows: [Rx] {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        var rows: [Rx] = candidates
        for d in seen {
            let id: String = d["id"] as? String ?? ""
            if id.isEmpty || rows.contains(where: { $0.id == id }) { continue }
            rows.append((id, d["name"] as? String ?? ""))
        }
        return rows
    }

    /// A receiver's status from peers: paired, available, refused, discovered ("paired" for group members).
    func receiverStatus(_ id: String) -> String {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        if let d = seen.first(where: { $0["id"] as? String == id }), let st = d["status"] as? String { return st }
        let ingroup: [[String: Any]] = p.peers["group"] as? [[String: Any]] ?? []
        if member(id) != nil || ingroup.contains(where: { $0["id"] as? String == id }) { return "paired" }
        return ""
    }

    func member(_ id: String) -> [String: Any]? {
        members.first { m in (m["id"] as? String ?? m["select"] as? String) == id }
    }

    /// Under the name: the DAC, the status unless paired, and while several play the role, sync and slips.
    func receiverCaption(_ id: String, _ st: String) -> String {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        let d: [String: Any]? = seen.first { $0["id"] as? String == id }
        let m: [String: Any] = member(id) ?? [:]
        var parts: [String] = []
        parts.append(d?["detail"] as? String ?? m["dac"] as? String ?? "")
        parts.append(st == "paired" ? "" : st == "refused" ? "paired to another sender" : st)
        if chosen.count > 1 {
            parts.append(m["role"] as? String ?? "")
            let err: Double? = m["sync_error_us"] as? Double ?? (m["sync_error_us"] as? Int).map { Double($0) }
            if let e = err { parts.append(String(format: "sync %+.0f µs", e)) }
            if let n = m["slips"] as? Int { parts.append("\(n) slips") }
        }
        parts.append(m["last_error"] as? String ?? "")
        return parts.filter { !$0.isEmpty }.joined(separator: " · ")
    }

    /// The toggle plays to this receiver too; off leaves it out (one stays on).
    func setReceiver(_ r: Rx, _ v: Bool) {
        let list: [String] = v ? chosen.map(\.sel) + [Self.sel(r.id, r.name)] : chosen.filter { $0.key != r.id }.map(\.sel)
        p.run(list.isEmpty ? "group" : "group " + list.joined(separator: ","))
    }

    @ViewBuilder func receiverRow(_ r: Rx, paired pairedId: String?) -> some View {
        let st: String = receiverStatus(r.id)
        let caption: String = receiverCaption(r.id, st)
        let on: Bool = chosen.contains { $0.key == r.id }
        let label = VStack(alignment: .leading) {
            Text(r.name.isEmpty ? r.id : r.name)
            if !caption.isEmpty { Text(caption).font(.caption).foregroundStyle(.secondary).monospacedDigit() }
        }
        Group {
            if st == "discovered" || st == "refused" {
                HStack { label; Spacer(); Button("Pair") { p.run("pair " + r.id) }.disabled(st == "refused") }
            } else {
                Toggle(isOn: Binding(get: { on }, set: { setReceiver(r, $0) })) { label }
                    .disabled(on && chosen.count == 1)   // keep one receiver playing
            }
        }
        .contextMenu { if r.id == pairedId { Button("Unpair…") { confirmUnpair = true } } }
    }

    /// One list of receivers (SPEC 11.4): the toggle beside each name plays to it; turn on more to play
    /// to them together (multi-receiver, beta), the first turned on leading the clock. Right-click the paired one to unpair.
    /// ponytail: split into small typed pieces; CI's older Swift timed out type-checking it as one body.
    @ViewBuilder var receiversSection: some View {
        let pairedId: String? = (p.peers["paired"] as? [String: Any])?["id"] as? String
        let shownName: String? = p.status["receiver"] as? String
        let rows: [Rx] = receiverRows
        Section("Receivers") {
            ForEach(rows, id: \.id) { r in
                receiverRow(r, paired: pairedId)
                if r.id == pairedId || r.name == shownName { outputs.padding(.leading, 16) }
            }
            if rows.isEmpty { Text("No receivers heard in the last minute").foregroundStyle(.secondary) }
            else if rows.count < 2 {
                Text("Turn on more receivers to play to them together (beta); others show here once heard")
                    .font(.caption).foregroundStyle(.secondary)
            }
        }
    }

    /// The paired receiver's outputs (revision 1.10), under its name: the ones playing, leader first,
    /// then the rest folded away. Turn on several to play them in sync; the first on leads the clock.
    @ViewBuilder var outputs: some View {
        let outs = p.status["rx_outputs"] as? [[String: Any]] ?? []
        let inUse = outs.filter { $0["leader"] as? Bool == true } + outs.filter { $0["current"] as? Bool == true && $0["leader"] as? Bool != true }
        let ids = inUse.compactMap { $0["id"] as? String }
        let unused = outs.filter { !ids.contains($0["id"] as? String ?? "") }
        ForEach(inUse.indices, id: \.self) { i in dacToggle(inUse[i], ids) }
        if !unused.isEmpty {
            DisclosureGroup("Other outputs (\(unused.count))", isExpanded: $otherDacs) {
                ForEach(unused.indices, id: \.self) { i in dacToggle(unused[i], ids) }
            }
        }
    }

    /// One receiver output: on plays it too, in sync; the first on leads the clock (revision 1.10).
    func dacToggle(_ o: [String: Any], _ ids: [String]) -> some View {
        let id = o["id"] as? String ?? "", on = ids.contains(id)
        return Toggle(isOn: Binding(get: { on }, set: { v in
            let next = v ? ids + [id] : ids.filter { $0 != id }
            if !next.isEmpty && next.count <= 4 { p.run("rx output " + next.joined(separator: " ")) }
        })) {
            Text((o["name"] as? String ?? "?") + (ids.count > 1 && ids.first == id ? " (leads)" : ""))
        }.disabled(on && ids.count == 1)   // keep one playing
    }

    var body: some View {
        let paired = p.status["paired"] as? Bool == true
        let target = n("buffer_ms") ?? 50
        Form {
            let waiting = p.status["rx_waiting"] as? [[String: Any]] ?? []
            if paired && !waiting.isEmpty {   // revision 1.8: other computers asking the receiver to pair
                Section("Waiting to pair with \(s("receiver"))") {
                    ForEach(waiting.indices, id: \.self) { i in
                        let w = waiting[i], id = w["id"] as? String ?? ""
                        HStack {
                            Text((w["name"] as? String).flatMap { $0.isEmpty ? nil : $0 } ?? id)
                            Spacer()
                            Button("Allow") { p.run("rx pair \(id)") }
                        }
                    }
                }
            }
            Section("Receiver") {
                Label(verdict.0, systemImage: "circle.fill").foregroundStyle(verdict.1)
                if let e = p.status["last_error"] as? String, !e.isEmpty { Text(e).foregroundStyle(.red).font(.caption) }
                LabeledContent("Receiver", value: paired ? s("receiver") : "not paired")
                LabeledContent("DAC", value: s("dac"))
                LabeledContent("Network", value: s("interface"))
                LabeledContent("Buffer") {
                    Text(n("level_ms").map { String(format: "%.1f / %g ms", $0, target) } ?? "—").monospacedDigit()
                }
                ProgressView(value: min(n("level_ms") ?? 0, target * 2), total: target * 2)
                LabeledContent("Clock") { Text(n("ppm").map { String(format: "%+.1f ppm vs the DAC", $0) } ?? "—").monospacedDigit() }
                LabeledContent("Glitches", value: "gaps \(rx["gaps"] ?? 0) · underruns \(rx["underruns"] ?? 0) · late \(p.status["late_cycles"] ?? 0)")
                Picker("Sender", selection: Binding(get: { p.status["sender_mode"] as? String ?? "normal" }, set: { p.run("sender \($0)") })) {
                    Text("Priority").tag("priority")
                    Text("Normal").tag("normal")
                    Text("Standby").tag("standby")
                }.pickerStyle(.segmented)
                Text("Priority: always ready, starts instantly, uses more CPU. Normal: idles when silent. Standby: sends nothing, frees the receiver.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            Section("Settings") {
                Picker("Send cycle", selection: Binding(get: { p.status["cycle_setting_us"] as? Int ?? 500 }, set: { p.run("cycle \($0)") })) {
                    ForEach(Self.cycles, id: \.0) { Text("\($0.1)  (\(Self.samples($0.0)))").tag($0.0) }
                }
                Picker("Receiver buffer", selection: Binding(get: { bufferUs }, set: { p.run(String(format: "rx buffer %g", Double($0) / 1000)) })) {
                    ForEach(bufferRows, id: \.0) { Text("\($0.1)  (\(Self.samples($0.0)))").tag($0.0) }
                }.disabled(!paired)
                BufferView(us: bufferUs, cycle: p.status["cycle_setting_us"] as? Int ?? 500,
                           min: Int(((n("buffer_min_ms") ?? 10) * 1000).rounded())).opacity(paired ? 1 : 0.4)
                if paired, (n("buffer_min_ms") ?? 10) >= 1 {
                    Text(String(format: "This receiver's smallest buffer is %g ms. Smaller ones, down to 0.35 ms, need a receiver in fast mode.", n("buffer_min_ms") ?? 10))
                        .font(.caption).foregroundStyle(.secondary)
                }
                Text("In brackets: samples at 44.1 / 48 kHz. Twice as many at 88.2 / 96, four times at 176.4 / 192.")
                    .font(.caption).foregroundStyle(.secondary)
                Picker("DSD", selection: Binding(get: { p.status["dsd"] as? String ?? "auto" }, set: { p.run("dsd \($0)") })) {
                    Text("Auto: native if the DAC takes it").tag("auto")
                    Text("Native DSD").tag("native")
                    Text("DoP (DSD over PCM)").tag("dop")
                }
                let ifs = p.interfaces["interfaces"] as? [[String: Any]] ?? []
                Picker("Network path", selection: Binding(get: { p.interfaces["mode"] as? String ?? "auto" }, set: { p.run("interface \($0)") })) {
                    Text("Automatic (cable first)").tag("auto")
                    ForEach(ifs.indices, id: \.self) { i in
                        let f = ifs[i], name = f["name"] as? String ?? "?"
                        Text("\(f["label"] as? String ?? name) (\(name))\(f["link"] as? Bool == true ? "" : ", no link")").tag(name)
                    }
                }
            }
            receiversSection
        }
        .formStyle(.grouped)
        .confirmationDialog("Unpair this Mac from the receiver?", isPresented: $confirmUnpair) {
            Button("Unpair", role: .destructive) { p.run("unpair") }
        } message: { Text("Pair again from the list here once the receiver shows as available.") }
    }
}

/// The receiver's buffer as a row of sends, with its samples below (eta-tui's `buffer_view`): green when the sends fit
/// evenly, the cut one in orange, red when it can't hold the two it needs.
struct BufferView: View {
    let us: Int, cycle: Int, min: Int

    static func ms(_ us: Int) -> String { String(format: "%g", Double(us) / 1000) }
    var even: Bool { us % cycle == 0 }
    var small: Bool { us < 2 * cycle }
    /// Sends per block: as few as make 40 blocks or less, and whole blocks when the sends fit evenly.
    var sends: Int { (1...max(1, us / cycle)).first { (us + cycle * $0 - 1) / (cycle * $0) <= 40 && (!even || us / cycle % $0 == 0) } ?? 1 }
    /// The next size that holds whole sends; whole ms from 10 up.
    func near(_ up: Bool) -> Int? {
        let ok = { (b: Int) in b % cycle == 0 && b >= min && b >= 2 * cycle && (b < 10_000 || b % 1000 == 0) }
        return up ? stride(from: us / 125 * 125 + 125, through: 500_000, by: 125).first(where: ok)
                  : stride(from: (us - 1) / 125 * 125, through: 125, by: -125).first(where: ok)
    }
    var verdict: (String, String, Color) {
        if small { return ("xmark.octagon.fill", "Too small: it must hold two sends, \(Self.ms(2 * cycle)) ms or more. Or pick a shorter send cycle.", .red) }
        if even { return ("checkmark.circle.fill", "Even: \(us / cycle) sends fit.", .green) }
        let fits = [near(false), near(true)].compactMap { $0 }.map(Self.ms).joined(separator: " or ")
        return ("exclamationmark.triangle.fill", String(format: "Uneven: %.1f sends, so the last one is cut. It still plays; ", Double(us) / Double(cycle)) + "\(fits) ms fits evenly.", .orange)
    }

    var body: some View {
        let block = cycle * sends, v = verdict
        VStack(alignment: .leading, spacing: 6) {
            Text("Each block is \(sends == 1 ? "one send" : "\(sends) sends"): \(EtaPanel.samples(block)) samples").font(.caption).foregroundStyle(.secondary)
            Canvas { g, size in
                let w = size.width * CGFloat(block) / CGFloat(us)
                for i in 0..<((us + block - 1) / block) {
                    let x = CGFloat(i) * w
                    let r = CGRect(x: x, y: 0, width: Swift.max(1, Swift.min(w, size.width - x) - 1.5), height: size.height)
                    g.fill(Path(roundedRect: r, cornerRadius: 2), with: .color(small ? .red : (i + 1) * block <= us ? .green.opacity(0.65) : .orange))
                }
            }.frame(height: 26)
            ForEach([44_100, 48_000], id: \.self) { rate in
                HStack(spacing: 0) {
                    Text(rate == 48_000 ? "48 family" : "44.1 family").frame(maxWidth: .infinity, alignment: .leading)
                    ForEach(1..<5) { q in Text("\((us * rate * q + 2_000_000) / 4_000_000)").frame(maxWidth: .infinity, alignment: .trailing) }
                }.font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
            }
            Label { Text(v.1) } icon: { Image(systemName: v.0).foregroundStyle(v.2) }.font(.caption)
        }
        .accessibilityElement(children: .combine)
    }
}
