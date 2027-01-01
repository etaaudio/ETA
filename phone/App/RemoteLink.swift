// What ETA Player on the Mac and the iPhone remote say to each other. Compiled into both. SPDX-License-Identifier: MIT
//
// One JSON object per line over TLS on the home network. The key in the code on the Mac's screen is the TLS key itself
// (a pre-shared key), so a phone that never scanned it gets no connection at all. The phone sends button presses, never music.
import CryptoKit
import Foundation
import Network
import Security

enum Link {
    static let service = "_eta-remote._tcp"

    static func newKey() -> Data { SymmetricKey(size: .bits256).withUnsafeBytes { Data($0) } }

    /// The Bonjour name of the Mac with this key: tells Macs apart and gives away neither its name nor the key.
    static func name(_ key: Data) -> String { "ETA " + SHA256.hash(data: Data("name".utf8) + key).prefix(6).map { String(format: "%02x", $0) }.joined() }

    /// The Mac's Bluetooth service, named after the key as well, and the bell in it (RemoteBell.swift).
    static func service(_ key: Data) -> UUID { SHA256.hash(data: Data("bell".utf8) + key).withUnsafeBytes { NSUUID(uuidBytes: $0.bindMemory(to: UInt8.self).baseAddress!) as UUID } }
    static let bell = UUID(uuidString: "6E1D6B0A-52C4-4B0E-9E53-0E7A3C1F2B60")!

    static func parameters(_ key: Data) -> NWParameters {
        let tls = NWProtocolTLS.Options(), sec = tls.securityProtocolOptions
        let secret = key.withUnsafeBytes { DispatchData(bytes: $0) }, id = Data("eta-remote".utf8).withUnsafeBytes { DispatchData(bytes: $0) }
        sec_protocol_options_add_pre_shared_key(sec, secret as __DispatchData, id as __DispatchData)
        sec_protocol_options_append_tls_ciphersuite(sec, tls_ciphersuite_t(rawValue: UInt16(TLS_PSK_WITH_AES_128_GCM_SHA256))!)
        sec_protocol_options_set_max_tls_protocol_version(sec, .TLSv12)   // the pre-shared-key suites are TLS 1.2's
        // Each connection shows the key anew. A saved session doesn't: on macOS 15 a phone with another key got in with one.
        sec_protocol_options_set_tls_resumption_enabled(sec, false)
        sec_protocol_options_set_tls_tickets_enabled(sec, false)
        let tcp = NWProtocolTCP.Options()
        tcp.noDelay = true
        tcp.enableKeepalive = true
        tcp.keepaliveIdle = 5; tcp.keepaliveInterval = 2; tcp.keepaliveCount = 3   // a phone that left the house
        return NWParameters(tls: tls, tcp: tcp)
    }

    /// The code to scan: etaremote://pair?key=<64 hex digits>
    static func url(_ key: Data) -> URL { URL(string: "etaremote://pair?key=" + key.map { String(format: "%02x", $0) }.joined())! }
    static func key(_ url: URL) -> Data? {
        guard url.scheme == "etaremote", url.host == "pair",
              let s = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems?.first(where: { $0.name == "key" })?.value.map(Array.init), s.count == 64 else { return nil }
        let bytes = stride(from: 0, to: 64, by: 2).compactMap { i in s[i].isHexDigit && s[i + 1].isHexDigit ? UInt8(String(s[i...i + 1]), radix: 16) : nil }
        return bytes.count == 32 ? Data(bytes) : nil
    }
}

/// The two kinds of music: ETA Player's own list, and the Mac's Music app.
enum Source: String, Codable { case files, music }

struct Playing: Codable, Equatable {
    var playing = false, title = "", artist = "", album = "", note = "", at = 0.0, of = 0.0
    var cover = ""        // names the picture; it comes by itself, once
    var song: String?     // which of `songs`
    var toETA: Bool?      // Music's sound goes elsewhere, and could go to ETA
    var live: Bool?       // a station is on; it has no seek
}
/// One row of the right-side output menu.
struct Output: Codable, Equatable, Identifiable { var id: String, name: String, on: Bool }
/// Mix as the phone shows it.
struct MixNow: Codable, Equatable { var mood: String, songs: [Song] }
/// The radio picture of the session.
struct RadioNow: Codable, Equatable {
    var id = "", name = "", title = "", artist = "", note = "", state = ""
    var live = false
}
/// All, crossfeed mode, dither, and DSD mode. Crossfeed detail stays on the larger player.
struct Dsp: Codable, Equatable {
    var all = true, crossfeed = "off", dither = "auto", dsd = "auto"
}
/// A station the session owner listed, or Radio Browser found.
struct Station: Codable, Equatable, Identifiable {
    var id: String, name: String, url: String
    var place = "", codec = ""
    var kbits: Int = 0
    var favicon: String? = nil
    var source: String? = nil
}
/// A playlist of the Music app; `all`: the whole library.
struct MusicList: Codable, Equatable, Identifiable { var id: String, name: String, all: Bool }
struct Song: Codable, Equatable, Identifiable { var id: String, title: String, artist: String, format: String, seconds: Double, playable: Bool }
struct Receiver: Codable, Equatable, Identifiable { var id: String, name: String, on: Bool }

struct Now: Codable, Equatable {
    var files = Playing(), music = Playing()
    var receiver = "", receivers: [Receiver] = []   // empty: nothing else to choose
    var mode: String?                               // nil: the user's own values
    var trouble: String?
    var stop: Bool?                                 // there is something to stop; nil: an older ETA Player, which doesn't know Stop
    var volume: Volume?                             // of the Mac's own output; nil: a receiver, which has none, or an older ETA Player
    var removes: Bool?                              // songs can be taken off the list; nil: an older ETA Player. False since ETA makes the list
    var outputs: [Output]?                          // the right-side menu; nil: an older session
    var mix: MixNow?
    var radio: RadioNow?
    var dsp: Dsp?

    struct Volume: Codable, Equatable { var at: Double, fixed: Bool }   // 0 to 100; fixed: DSD plays, which can't be turned down

    /// Whether a sleeping phone must hear of it: another song, play or pause, a jump, or Stop. The clock running on is no news.
    func news(since o: Now, after s: Double) -> Bool {
        func other(_ n: Playing, _ o: Playing) -> Bool {
            if n.playing != o.playing || n.title != o.title || n.cover != o.cover || n.of != o.of { return true }
            let expected: Double = o.playing ? o.at + s : o.at
            return abs(n.at - expected) > 3
        }
        return other(files, o.files) || other(music, o.music) || o.stop == true && stop == false   // a paused song that is stopped still shows
    }
}

/// Mac to phone. Each line carries what changed.
struct News: Codable {
    var now: Now?, songs: [Song]?
    var cover: String?, picture: Data?   // a JPEG; no picture: that song has none
    var album: String?, large: Bool?     // the picture is this album's in the library, as it was asked for
    var library: Data?, version: String? // see Shelved
    var lists: [MusicList]?              // the Music app's; empty: it is closed, or doesn't let us
    var list: String?, tracks: [Song]?   // the songs of one of them
    var stations: [Station]?             // starred stations, or what Radio Browser found
    var pictures: [String]?
    var said: String?                    // what Siri is told, or why a press was refused
}

/// The library as it travels: its songs and what their covers look like, packed. The phone keeps it, and says at the next connection which one it has.
enum Shelved {
    static func pack(_ v: some Encodable) -> (data: Data, version: String)? {
        let e = JSONEncoder()
        e.outputFormatting = .sortedKeys   // the same library is always the same version
        guard let d = try? e.encode(v), let z = try? (d as NSData).compressed(using: .lzfse) as Data else { return nil }
        return (z, SHA256.hash(data: d).prefix(8).map { String(format: "%02x", $0) }.joined())
    }
    static func open<T: Decodable>(_ d: Data) -> T? { (try? (d as NSData).decompressed(using: .lzfse) as Data).flatMap { try? JSONDecoder().decode(T.self, from: $0) } }
}

/// What travels: the songs of every album, and the looks of their covers by folder.
struct Shelf: Codable { var songs: [LibrarySong], looks: [String: Look] }

extension Shelf {
    /// Of the library's folders. The small covers, which tell what is one album, stay here: the folders of an album all get its look instead, and so are one on the phone too.
    /// Each edition by itself here: the phone can show them either way, and finds the editions of an album by their tags, not by the look.
    /// A loose song that is in Singles or stands behind an album keeps its own: with the other look the phone would put it into an album.
    init(parts: [Album]) {
        let a = parts.sorted { $0.id < $1.id }, (one, home) = Album.together(a, editions: false), albums = one.filter { !$0.isSingles }
        let shared = Dictionary(albums.map { ($0.id, $0.look) }) { a, _ in a }, inside = Set(albums.flatMap { $0.songs.map(\.path) })
        songs = a.flatMap(\.songs)
        looks = [:]
        for p in a {
            guard var look = p.look else { continue }   // without a picture: its cover would be asked for
            if !eta_loose(p.songs[0].path) || p.songs.contains(where: { inside.contains($0.path) }), let id = home[p.id], let its = shared[id] ?? nil { look = its }
            look.small = nil
            looks[p.id] = look
        }
    }
}

/// Phone to Mac. This list is all a phone can do: no pairing, updates, settings or files.
struct Press: Codable {
    enum Key: String, Codable { case play, pause, stop, volume, remove, next, previous, seek, song, receiver, mode, library, cover, album, add, lists, list, pick, open, eta, output, mix, refresh, search, addall, station, stations, radiosearch, dsp, pictures, named, what }
    var key: Key, source = Source.files
    var at: Double?, id: String?
    var songs: [Int]?   // of the album `id`, for `add`, which plays them since ETA makes the list; none: all of them
    var song: String?   // with `pick`: this one of the Music app's list `id`, at place `at`
}

/// A connection that carries lines of JSON.
@MainActor final class Wire<In: Decodable> {
    let c: NWConnection
    var got: @MainActor (In) -> Void = { _ in }, state: @MainActor (NWConnection.State) -> Void = { _ in }
    private var rest = Data(), most: Int

    /// `most`: the longest line taken; a longer one ends the connection.
    init(_ c: NWConnection, most: Int) { self.c = c; self.most = most }

    func start() {
        c.stateUpdateHandler = { [weak self] s in MainActor.assumeIsolated { self?.state(s) } }   // the main queue, below
        c.start(queue: .main)
        read()
    }
    func send(_ v: some Encodable) {
        guard var d = try? JSONEncoder().encode(v) else { return }
        d.append(10)
        c.send(content: d, completion: .idempotent)
    }
    private func read() {
        c.receive(minimumIncompleteLength: 1, maximumLength: 1 << 16) { [weak self] d, _, done, e in
            MainActor.assumeIsolated { self?.take(d ?? Data(), last: done || e != nil) }
        }
    }
    private func take(_ d: Data, last: Bool) {
        var from = rest.count   // nothing before it ends a line: a library is long
        rest.append(d)
        while let i = rest[from...].firstIndex(of: 10) {
            let line = rest[..<i]
            rest = Data(rest[(i + 1)...]); from = 0
            if let v = try? JSONDecoder().decode(In.self, from: line) { got(v) }   // what we don't know is left alone: a newer app
        }
        if last || rest.count > most { return c.cancel() }
        read()
    }
}
