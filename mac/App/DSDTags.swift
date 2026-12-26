// The tags of DSD files, which macOS doesn't read. SPDX-License-Identifier: MIT
import Foundation

/// Title, artist and album for DSD files: the ID3v2 tag (DSF keeps one at its metadata pointer, DFF may have an
/// "ID3 " chunk), then DFF's own DIIN titles, then the file and folder names, which is often all a DSD file has.
enum DSDTags {
    struct Tags { var title: String?, artist: String?, album: String?, picture: Data? }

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
            if id == "ID3 " { let i = id3(at + 12, bytes); t = Tags(title: i.title ?? t.title, artist: i.artist ?? t.artist, album: i.album ?? t.album, picture: i.picture ?? t.picture) }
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

    /// TIT2, TPE1 (else TPE2), TALB and the picture (APIC, the front cover first) from an ID3v2.3/2.4 tag. ponytail: unsynchronised tags (rare) are skipped.
    private static func id3(_ at: UInt64, _ bytes: (UInt64, Int) -> [UInt8]) -> Tags {
        let h = bytes(at, 10)
        guard h.count == 10, h.starts(with: Array("ID3".utf8)), h[3] == 3 || h[3] == 4, h[5] & 0x80 == 0 else { return Tags() }
        let size = Int(h[6]) << 21 | Int(h[7]) << 14 | Int(h[8]) << 7 | Int(h[9])
        let b = bytes(at + 10, min(size, 16 << 20))
        var f: [String: String] = [:], front: Data?, other: Data?, i = 0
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
            if id == "APIC", front == nil, let p = picture(b[(i + 10)..<(i + 10 + n)]) { if p.front { front = p.data } else { other = other ?? p.data } }
            i += 10 + n
        }
        return Tags(title: f["TIT2"], artist: f["TPE1"] ?? f["TPE2"], album: f["TALB"], picture: front ?? other)
    }

    /// An APIC frame: how its text is written, the picture's type up to a 0, what it shows (3: the front), a description up to a 0 (two in UTF-16), the picture.
    private static func picture(_ b: ArraySlice<UInt8>) -> (front: Bool, data: Data)? {
        guard let enc = b.first, let mime = b.dropFirst().firstIndex(of: 0), mime + 2 < b.endIndex else { return nil }
        let wide = enc == 1 || enc == 2
        var i = mime + 2
        while i < b.endIndex, b[i] != 0 || (wide && (i + 1 >= b.endIndex || b[i + 1] != 0)) { i += wide ? 2 : 1 }
        i += wide ? 2 : 1
        return i < b.endIndex ? (b[mime + 1] == 3, Data(b[i...])) : nil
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
