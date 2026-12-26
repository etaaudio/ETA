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
}
struct Song: Codable, Equatable, Identifiable { var id: String, title: String, artist: String, format: String, seconds: Double, playable: Bool }
struct Receiver: Codable, Equatable, Identifiable { var id: String, name: String, on: Bool }

struct Now: Codable, Equatable {
    var files = Playing(), music = Playing()
    var receiver = "", receivers: [Receiver] = []   // empty: nothing else to choose
    var mode: String?                               // nil: the user's own values
    var trouble: String?

    /// Whether a sleeping phone must hear of it: another song, play or pause, or a jump. The clock running on is no news.
    func news(since o: Now, after s: Double) -> Bool {
        func other(_ n: Playing, _ o: Playing) -> Bool {
            if n.playing != o.playing || n.title != o.title || n.cover != o.cover || n.of != o.of { return true }
            let expected: Double = o.playing ? o.at + s : o.at
            return abs(n.at - expected) > 3
        }
        return other(files, o.files) || other(music, o.music)
    }
}

/// Mac to phone. Each line carries what changed.
struct News: Codable {
    var now: Now?, songs: [Song]?
    var cover: String?, picture: Data?   // a JPEG; no picture: that song has none
    var album: String?, large: Bool?     // the picture is this album's in the library, as it was asked for
    var library: Data?, version: String? // see Shelved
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

/// Phone to Mac. This list is all a phone can do: no pairing, updates, settings or files.
struct Press: Codable {
    enum Key: String, Codable { case play, pause, next, previous, seek, song, receiver, mode, library, cover, album, add }
    var key: Key, source = Source.files
    var at: Double?, id: String?
    var songs: [Int]?   // of the album `id`, to add to the playlist; none: all of them
}

/// A connection that carries lines of JSON. Everything on the main queue.
final class Wire<In: Decodable> {
    let c: NWConnection
    var got: (In) -> Void = { _ in }, state: (NWConnection.State) -> Void = { _ in }
    private var rest = Data(), most: Int

    /// `most`: the longest line taken; a longer one ends the connection.
    init(_ c: NWConnection, most: Int) { self.c = c; self.most = most }

    func start() {
        c.stateUpdateHandler = { [weak self] in self?.state($0) }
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
            guard let self else { return }
            var from = rest.count   // nothing before it ends a line: a library is long
            rest.append(d ?? Data())
            while let i = rest[from...].firstIndex(of: 10) {
                let line = rest[..<i]
                rest = Data(rest[(i + 1)...]); from = 0
                if let v = try? JSONDecoder().decode(In.self, from: line) { got(v) }   // what we don't know is left alone: a newer app
            }
            if done || e != nil || rest.count > most { return c.cancel() }
            read()
        }
    }
}
