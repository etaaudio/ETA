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

/// Album covers, small: the one in the file (macOS reads it), else a picture in the album's folder. Kept for the session.
/// ponytail: a cover inside a DSD file's own tag isn't read; DSDTags.id3 would have to give its APIC frame.
enum Cover {
    private static let kept: NSCache<NSURL, NSImage> = { let c = NSCache<NSURL, NSImage>(); c.countLimit = 500; return c }()
    private static let none = NSImage()   // looked, and there is none

    static func of(_ url: URL) async -> NSImage? {
        if let i = kept.object(forKey: url as NSURL) { return i === none ? nil : i }
        let i = await Task.detached(priority: .utility) { await read(url) }.value
        kept.setObject(i ?? none, forKey: url as NSURL)
        return i
    }

    /// The hues of the cover's most vivid colours, at most four, no two alike: a black cover with a gold seal gives gold, not grey.
    static func hues(_ url: URL) async -> [Double] {
        guard let i = await of(url)?.cgImage(forProposedRect: nil, context: nil, hints: nil) else { return [] }
        let n = 24
        var px = [UInt8](repeating: 0, count: n * n * 4)
        let drawn = px.withUnsafeMutableBytes { b -> Bool in
            guard let c = CGContext(data: b.baseAddress, width: n, height: n, bitsPerComponent: 8, bytesPerRow: n * 4, space: CGColorSpaceCreateDeviceRGB(),
                                    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            c.draw(i, in: CGRect(x: 0, y: 0, width: n, height: n)); return true
        }
        guard drawn else { return [] }
        return vivid(px)
    }

    /// Twelve hues, each weighed by how much strong colour of it there is.
    static func vivid(_ px: [UInt8]) -> [Double] {
        var weight = [Double](repeating: 0, count: 12), hue = weight
        for k in stride(from: 0, to: px.count - 3, by: 4) {
            let c = NSColor(deviceRed: CGFloat(px[k]) / 255, green: CGFloat(px[k + 1]) / 255, blue: CGFloat(px[k + 2]) / 255, alpha: 1)
            let w = Double(c.saturationComponent * c.brightnessComponent)
            guard w > 0.12 else { continue }
            let h = Double(c.hueComponent), b = Int(h * 12) % 12
            weight[b] += w; hue[b] += h * w
        }
        let most = weight.max() ?? 0
        return apart(weight.indices.filter { weight[$0] > most * 0.04 }.sorted { weight[$0] > weight[$1] }.map { hue[$0] / weight[$0] })
    }

    /// The first four hues that aren't alike: two yellows make khaki.
    static func apart(_ all: [Double]) -> [Double] {
        all.reduce(into: []) { kept, h in
            if kept.count < 4, kept.allSatisfy({ let d = abs($0 - h); return min(d, 1 - d) > 0.11 }) { kept.append(h) }
        }
    }

    /// Several albums: the first gives two colours, the others fill up in turn. One album gives all four.
    static func blend(_ albums: [[Double]]) -> [Double] {
        guard let lead = albums.first else { return [] }
        let others = albums.dropFirst()
        let turns = (0..<4).flatMap { i in others.compactMap { i < $0.count ? $0[i] : nil } }
        return apart(others.isEmpty ? lead : lead.prefix(2) + turns + lead.dropFirst(2))
    }

    private static func read(_ url: URL) async -> NSImage? {   // AVFoundation: AudioToolbox finds none in a WAV
        let tags = (try? await AVURLAsset(url: url).load(.metadata)) ?? []
        if let art = AVMetadataItem.metadataItems(from: tags, filteredByIdentifier: .commonIdentifierArtwork).first, let d = try? await art.load(.dataValue),
           let i = small(CGImageSourceCreateWithData(d as CFData, nil)) { return i }
        let dir = url.deletingLastPathComponent()
        for n in ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg"] {
            if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil)) { return i }
        }
        return nil
    }

    private static func small(_ s: CGImageSource?) -> NSImage? {
        guard let s, let i = CGImageSourceCreateThumbnailAtIndex(s, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: 160,
                                                                        kCGImageSourceCreateThumbnailWithTransform: true] as CFDictionary) else { return nil }
        return NSImage(cgImage: i, size: .zero)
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
    @AppStorage("receiverPanel") private var panel = true
    @AppStorage("albumArt") private var art = true

    var selectedRow: Int? { p.tracks.firstIndex { sel.contains($0.id) } }

    var body: some View {
        VStack(spacing: 0) {
            if parts.state != .ok { InstallBanner(parts: parts) }
            beside
        }
        .frame(minWidth: 960, minHeight: 520)   // narrower, the bar's last buttons go into a menu
        .toolbar { bar }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in parts.refresh() }
        .alert("ETA", isPresented: Binding(get: { p.message != nil }, set: { if !$0 { p.message = nil } })) {
            Button("OK") { p.message = nil }
        } message: { Text(p.message ?? "") }
        .sheet(isPresented: $updating) { UpdateReceiver(p: p, file: $updateFile) }
    }

    /// The list and the receiver's panel are glass, over the album's colours. Before macOS 26: macOS's own side panel.
    @ViewBuilder var beside: some View {
        let receiver = EtaPanel(p: p, pairedRow: { AnyView(CheckUpdate(p: p, name: $0, caption: $1, toggle: $2)) }).scrollContentBackground(.hidden)
        if #available(macOS 26, *) {
            HStack(spacing: 12) {   // two sheets of glass on the album's colours
                playlist.padding(.vertical, 10).padding(.trailing, 6).modifier(Sheet())
                if panel { receiver.frame(width: 372).modifier(Sheet(frosted: true)) }
            }
            .padding([.horizontal, .bottom], 12).padding(.top, 4)
            .background { Wash(urls: art ? albums : []) }
            .toolbarBackgroundVisibility(.hidden, for: .windowToolbar)   // nothing scrolls under it
        } else {
            playlist.background(.regularMaterial).background { Wash(urls: art ? albums : []) }
                .inspector(isPresented: $panel) { receiver.background(Color(nsColor: .windowBackgroundColor)).inspectorColumnWidth(min: 340, ideal: 372, max: 460) }
        }
    }

    /// One song of each album whose colours show: the playing one's first, then the next albums in the list. At most three.
    var albums: [URL] {
        guard let row = p.currentRow, let now = current else { return [] }
        var names = [now.album], urls = [now.url]
        for t in p.tracks[row...] + p.tracks[..<row] where !names.contains(t.album) {
            names.append(t.album); urls.append(t.url)
            if urls.count == 3 { break }
        }
        return urls
    }

    var current: Track? { p.currentRow.flatMap { p.tracks.indices.contains($0) ? p.tracks[$0] : nil } }

    @ToolbarContentBuilder var bar: some ToolbarContent {
        ToolbarItemGroup(placement: .navigation) {
            Button { p.run("play prev") } label: { Label("Previous", systemImage: "backward.fill") }.help("Previous")
            Button { p.playPause(selected: selectedRow) } label: {
                p.player != nil && !p.paused ? Label("Pause", systemImage: "pause.fill") : Label("Play", systemImage: "play.fill")
            }.keyboardShortcut(.space, modifiers: []).help("Play or pause")
            Button { p.run("play stop") } label: { Label("Stop", systemImage: "stop.fill") }.help("Stop")
            Button { p.run("play next") } label: { Label("Next", systemImage: "forward.fill") }.help("Next")
        }
        ToolbarItem(placement: .principal) { NowPlaying(p: p, track: current) }
        ToolbarItemGroup(placement: .primaryAction) {
            if p.loading > 0 { ProgressView().controlSize(.small) }
            Menu {
                Button("Add Music…") { addWithPanel() }
                Button("Update Receiver from a File…") { updateFile = nil; updating = true }
            } label: { Label("Add Music", systemImage: "plus") } primaryAction: { addWithPanel() }.help("Add files or folders")
            Button { panel.toggle() } label: { Label("Receiver", systemImage: "sidebar.trailing") }.help("Show or hide the receiver")
        }
    }

    var playlist: some View {
        Table(p.tracks, selection: $sel) {
            TableColumn("Title") { t in
                HStack(spacing: 12) {
                    if art { CoverView(url: t.url, side: 40) }
                    VStack(alignment: .leading, spacing: 1) {
                        Text(t.title).fontWeight(t.id == current?.id ? .semibold : .regular).foregroundStyle(t.playable ? .primary : .secondary).lineLimit(1)
                        if !t.artist.isEmpty { Text(t.artist).font(.callout).foregroundStyle(.secondary).lineLimit(1) }
                    }
                    Spacer(minLength: 0)
                    if t.id == current?.id { Image(systemName: p.paused ? "pause.fill" : "speaker.wave.2.fill").foregroundStyle(.tint).accessibilityLabel(p.paused ? "Paused" : "Playing") }
                }.padding(.vertical, 4)
            }.width(min: 200)
            TableColumn("Album") { t in Text(t.album).foregroundStyle(.secondary) }.width(min: 80, ideal: 150)
            TableColumn("Format") { t in Text(t.format).foregroundStyle(t.playable ? .secondary : .tertiary) }.width(min: 80, ideal: 100)
            TableColumn("Time") { t in Text(mmss(t.seconds)).monospacedDigit().foregroundStyle(.secondary) }.width(48)
        }
        .alternatingRowBackgrounds(.disabled)
        .scrollContentBackground(.hidden)
        .tableColumnHeaders(.hidden)
        .scrollIndicators(.never, axes: .horizontal)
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
        .task(id: url) { if let url { image = await Cover.of(url) } else { image = nil } }
    }
}

/// A sheet of glass, a little lighter than the colours around it, so that its edge shows and its text reads well.
@available(macOS 26, *) struct Sheet: ViewModifier {
    var frosted = false   // hardly any colour comes through: the receiver's choices and blocks have colours of their own
    @Environment(\.colorScheme) private var scheme
    func body(content: Content) -> some View {
        // The frost is a layer of its own: glass lets most of a tint's strength go.
        content.background(frosted ? Color(nsColor: .windowBackgroundColor).opacity(0.9) : scheme == .dark ? .black.opacity(0.25) : .white.opacity(0.4))
            .clipShape(.rect(cornerRadius: 24)).glassEffect(.regular, in: .rect(cornerRadius: 24))
            .shadow(color: .black.opacity(scheme == .dark ? 0.35 : 0.12), radius: 14, y: 5)
    }
}

/// The albums' colours behind everything, for the glass to show, the playing one leading; ETA's own while there is no cover.
struct Wash: View {
    let urls: [URL]   // the playing album's song first
    static let eta = [Tone.purple, Tone.blue, Tone.green]
    @State private var colors = Wash.eta
    @Environment(\.accessibilityReduceTransparency) private var plain
    @Environment(\.accessibilityReduceMotion) private var still
    @Environment(\.colorScheme) private var scheme
    private static let spots: [UnitPoint] = [UnitPoint(x: 0.05, y: 0), UnitPoint(x: 0.95, y: 0.15), UnitPoint(x: 0.75, y: 1), UnitPoint(x: 0.1, y: 0.95)]

    var body: some View {
        ZStack {
            Color(nsColor: .windowBackgroundColor)
            if !plain {
                GeometryReader { g in
                    ForEach(0..<4, id: \.self) { i in
                        let c = colors[i % colors.count]
                        RadialGradient(colors: [c, c.opacity(0)], center: Self.spots[i], startRadius: 0, endRadius: max(g.size.width, g.size.height) * 0.62)
                    }
                }.opacity(scheme == .dark ? 0.55 : 0.6)
            }
        }
        .ignoresSafeArea().accessibilityHidden(true)
        .task(id: urls) {
            var hues: [[Double]] = []
            for u in urls { hues.append(await Cover.hues(u)) }
            let found = Cover.blend(hues.filter { !$0.isEmpty }).map { Color(hue: $0, saturation: 0.7, brightness: 1) }
            withAnimation(still ? nil : .easeInOut(duration: 1)) { colors = found.isEmpty ? Self.eta : found }
        }
    }
}

/// In the bar: what plays, and where it is.
struct NowPlaying: View {
    @ObservedObject var p: Player
    let track: Track?
    @State private var scrub: Double?
    @AppStorage("albumArt") private var art = true

    /// "Bit-perfect · 16-bit / 44.1 kHz". A DSD track: its own rate and how it travels, not the DoP carrier's 24-bit PCM rate.
    var quality: String? {
        guard let pl = p.player, let f = pl["format"] as? String, let r = pl["rate"] as? Int else { return nil }
        let dsd = pl["dsd_rate"] as? Int ?? 0, dop = pl["dop"] as? Bool ?? false
        return dsd > 0 ? "Bit-perfect · \(dsdName(dsd)) · \(dop ? "DoP" : "native DSD")"
                       : "Bit-perfect · \(f.prefix { $0.isNumber })-bit / \(String(format: "%g", Double(r) / 1000)) kHz"
    }

    var body: some View {
        let pl = p.player
        let pos = pl?["position_s"] as? Double ?? 0, dur = pl?["duration_s"] as? Double ?? 0
        HStack(spacing: 10) {
            if art { CoverView(url: track?.url, side: 30) }
            VStack(alignment: .leading, spacing: 0) {
                Text(track?.title ?? pl?["track"] as? String ?? "Not Playing").font(.callout.weight(.semibold))
                if let quality { Text(quality).font(.caption).foregroundStyle(.secondary) }
            }.lineLimit(1).frame(width: 180, alignment: .leading).help([track?.title, track?.artist, track?.album].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: "\n"))
            Text(mmss(scrub ?? pos)).monospacedDigit().font(.caption)
            Slider(value: Binding(get: { scrub ?? pos }, set: { scrub = $0 }), in: 0...max(dur, 1)) { editing in
                if !editing, let s = scrub {
                    p.run("play seek \(s)")
                    DispatchQueue.main.asyncAfter(deadline: .now() + 1) { scrub = nil }   // until the new position arrives
                }
            }
            .controlSize(.small).disabled(pl == nil).frame(minWidth: 60, idealWidth: 160, maxWidth: 300).accessibilityLabel("Position")
            Text(mmss(dur)).monospacedDigit().font(.caption)
        }
        .padding(.horizontal, 8)
    }
}
