// The stations: the user's own, and the search in Radio Browser (radio-browser.info), a directory made by its users whose data is in the public domain.
// Its rules: say which app asks, take any of its servers and the next one if that fails, and say when a station is played. SPDX-License-Identifier: MIT
import Foundation

struct Station: Codable, Hashable, Identifiable {
    var id: String   // the directory's
    var name: String, url: URL, place = "", codec = "", kbits = 0
    var others: [Station]?   // the same programme in other formats; this one is the chosen

    /// Every stream of it, the best first.
    var streams: [Station] {
        var one = self; one.others = nil
        return ([one] + (others ?? [])).sorted { ($0.worth, $1.id) > ($1.worth, $0.id) }
    }
    // ponytail: AAC at a rate counts as MP3 at 1.4 times that; the directory's bitrates are what its users wrote
    private var worth: Double { codec == "FLAC" ? 1e6 : Double(kbits) * (codec.hasPrefix("AAC") ? 1.4 : 1) }
    /// The same station, whichever of its streams is chosen.
    func same(_ s: Station?) -> Bool { s.map { s in streams.contains { a in s.streams.contains { $0.id == a.id } } } ?? false }
    /// With another of its streams.
    func with(_ id: String) -> Station {
        let all = streams
        guard var s = all.first(where: { $0.id == id }) else { return self }
        s.name = name; s.place = place; s.others = all.count > 1 ? all.filter { $0.id != id } : nil
        return s
    }
    mutating func real(_ id: String, _ kbits: Int) {
        if self.id == id { self.kbits = kbits }
        for i in (others ?? []).indices where others![i].id == id { others![i].kbits = kbits }
    }

    var sound: String { [codec, kbits > 0 ? "\(kbits) kbit/s" : ""].filter { !$0.isEmpty }.joined(separator: " ") }
    /// "San Diego, California · MP3 128 kbit/s"
    var line: String { [place, sound].filter { !$0.isEmpty }.joined(separator: " · ") }

    static let jazz88 = Station(id: "f8c680d4-bda9-46f7-831c-615c7a144bfa", name: "Jazz 88.3 KSDS", url: URL(string: "https://ksds-ice.streamguys1.com/ksds.mp3")!, place: "San Diego, California", codec: "MP3", kbits: 128)
}

@MainActor final class Stations: ObservableObject {
    static let shared = Stations()
    @Published var mine: [Station] { didSet { UserDefaults.standard.set(try? JSONEncoder().encode(mine), forKey: "stations") } }
    @Published private(set) var found: [Station] = []
    @Published private(set) var says = ""   // why nothing was found
    @Published private(set) var looking = false
    @Published var words = "" { didSet { if words != oldValue { look() } } }
    private var job: Task<Void, Never>?

    init() { mine = UserDefaults.standard.data(forKey: "stations").flatMap { try? JSONDecoder().decode([Station].self, from: $0) } ?? [.jazz88] }

    func has(_ s: Station) -> Bool { mine.contains { $0.same(s) } }
    func star(_ s: Station) { if has(s) { mine.removeAll { $0.same(s) } } else { mine.append(s) } }
    /// Another stream of it, remembered also for a station that is only searched.
    func pick(_ s: Station, _ id: String) -> Station {
        let new = s.with(id), ids = s.streams.map(\.id)
        UserDefaults.standard.set((UserDefaults.standard.stringArray(forKey: "streams") ?? []).filter { !ids.contains($0) } + [id], forKey: "streams")
        mine = mine.map { $0.same(s) ? new : $0 }; found = found.map { $0.same(s) ? new : $0 }
        return new
    }
    /// The bitrate a station itself says when it is played: the directory often has none, or an old one.
    func real(_ id: String, _ kbits: Int) {
        for i in mine.indices { mine[i].real(id, kbits) }
        for i in found.indices { found[i].real(id, kbits) }
    }
    /// The one after or before it in the user's own, round and round.
    func beside(_ s: Station, _ by: Int) -> Station? {
        guard !mine.isEmpty else { return nil }
        guard let i = mine.firstIndex(where: { $0.same(s) }) else { return mine[0] }
        return mine[(i + by + mine.count) % mine.count]
    }

    private func look() {
        job?.cancel(); says = ""
        let w = words.trimmingCharacters(in: .whitespaces)
        if !w.isEmpty { Directory.greet() }
        guard w.count > 1 else { found = []; looking = false; return }
        found = found.filter { $0.name.localizedStandardContains(w) }   // at once: what is left of the last answer
        looking = true
        job = Task {
            guard (try? await Task.sleep(for: .seconds(0.3))) != nil else { return }   // once the typing rests
            let d = await Directory.ask("json/stations/search", ["name": w, "limit": "100", "order": "clickcount", "reverse": "true", "hidebroken": "true", "is_https": "true"]) { some in
                let s = Directory.read(some)
                if !s.isEmpty { self.show(s) }   // none yet, or cut in the middle of an entry
            }
            if Task.isCancelled { return }
            if d.map(Directory.read)?.isEmpty ?? true { found = [] }
            looking = false
            says = d == nil ? "The station directory didn't answer. Check your internet connection, then try again." : found.isEmpty ? "No station found" : ""
        }
    }
    /// As many as have come so far; not those of a search that another one has replaced.
    private func show(_ s: [Station]) {
        if Task.isCancelled { return }
        let chosen = UserDefaults.standard.stringArray(forKey: "streams") ?? []
        found = s.map { s in s.streams.first { chosen.contains($0.id) }.map { s.with($0.id) } ?? s }
    }
}

enum Directory {
    /// Who asks: the app and its version, nothing about the user.
    static let agent = "ETA-Player/" + (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "0")

    /// What ETA can play: MP3, AAC and FLAC in one piece over https. Not HLS, Ogg or Opus.
    static func read(_ d: Data) -> [Station] {
        struct Entry: Decodable { let stationuuid, name: String, homepage: String?, url_resolved: String?, url: String?, state: String?, countrycode: String?, codec: String?, bitrate: Int?, hls: Int? }
        var seen = Set<URL>()
        var all: [Station] = [], at: [String: Int] = [:]   // at: where a programme is in `all`
        for e in (try? JSONDecoder().decode([Entry].self, from: d)) ?? [] {
            guard e.hls != 1, let codec = e.codec?.uppercased(), ["MP3", "AAC", "AAC+", "FLAC"].contains(codec),
                  let u = [e.url_resolved, e.url].compactMap({ $0 }).first(where: { !$0.isEmpty }).flatMap(URL.init), u.scheme == "https", seen.insert(u).inserted else { continue }
            let name = e.name.split(whereSeparator: \.isWhitespace).joined(separator: " ")
            let land = e.countrycode.flatMap { $0.isEmpty ? nil : Locale(identifier: "en_US").localizedString(forRegionCode: $0) } ?? ""
            let s = Station(id: e.stationuuid, name: name.isEmpty ? u.host ?? "Station" : name, url: u, place: [e.state ?? "", land].filter { !$0.isEmpty }.joined(separator: ", "), codec: codec, kbits: e.bitrate ?? 0)
            guard let k = programme(name, e.homepage, e.countrycode) else { all.append(s); continue }
            guard let i = at[k] else { at[k] = all.count; all.append(s); continue }
            if all[i].streams.contains(where: { $0.sound == s.sound }) { continue }   // the same again from another server: the more popular one stays
            all[i].others = (all[i].others ?? []) + [s]
            if s.name.count < all[i].name.count { all[i].name = s.name }   // without "(AAC)"
        }
        return all.map { $0.with($0.streams[0].id) }
    }

    /// The directory doesn't say which entries are one station. They are if the website, the country and the name are the same, but for words such as "(AAC)" and "128k". Nil: can't be told.
    static func programme(_ name: String, _ home: String?, _ land: String?) -> String? {
        guard let host = home.flatMap({ URL(string: $0.trimmingCharacters(in: .whitespaces))?.host })?.lowercased() else { return nil }
        let n = name.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: nil).lowercased()
            .replacingOccurrences(of: #"(?<![a-z0-9])(mp3|aac\+?|aacp|he-?aac(v2|\+)?|flac|\d{2,4} ?(k|kb|kbps|kbit/s|kb/s|kbit))(?![a-z0-9])"#, with: " ", options: .regularExpression)
            .filter { $0.isLetter || $0.isNumber }
        return n.isEmpty ? nil : [host.hasPrefix("www.") ? String(host.dropFirst(4)) : host, land ?? "", n].joined(separator: "|")
    }

    /// The directory counts who listens to what, by station and day.
    static func played(_ s: Station) { Task.detached { _ = await ask("json/url/\(s.id)", [:]) } }

    /// Connects at the first letter typed: that takes longer than the answer itself.
    @MainActor static func greet() {
        if let g = greeted, g.timeIntervalSinceNow > -50 { return }
        greeted = Date()
        Task.detached { _ = await ask("json/stats", [:]) }
    }
    @MainActor private static var greeted: Date?

    /// Nil: none of its servers answered. `part` gets a list as far as it has come, a few times a second, and then all of it.
    static func ask(_ path: String, _ q: [String: String], part: ((Data) async -> Void)? = nil) async -> Data? {
        for host in await servers().prefix(4) {
            var c = URLComponents(string: "https://\(host)/\(path)")!
            if !q.isEmpty { c.queryItems = q.map { URLQueryItem(name: $0, value: $1) } }
            var r = URLRequest(url: c.url!, timeoutInterval: 11)
            r.setValue(agent, forHTTPHeaderField: "User-Agent")
            if let d = await take(r, part: part) { return d }
            if Task.isCancelled { return nil }
        }
        return nil
    }

    static func take(_ r: URLRequest, part: ((Data) async -> Void)?) async -> Data? {
        guard let (bytes, a) = try? await URLSession.shared.bytes(for: r), (a as? HTTPURLResponse)?.statusCode == 200 else { return nil }
        var d = Data(), told = Date.distantPast
        do {
            for try await b in bytes {
                d.append(b)
                if let part, b == UInt8(ascii: "}"), told.timeIntervalSinceNow < -0.1 { told = Date(); await part(d + Data("]".utf8)) }
            }
        } catch { return nil }
        await part?(d)
        return d
    }

    private static let kept = Kept()
    private actor Kept {
        var all: [String] = []
        func get() async -> [String] {
            if all.isEmpty { all = await Task.detached { Directory.names("all.api.radio-browser.info") }.value.shuffled() }
            return all.isEmpty ? ["all.api.radio-browser.info"] : all
        }
    }
    private static func servers() async -> [String] { await kept.get() }

    /// Its servers' names: the addresses of one name, and what each of them is called.
    private static func names(_ of: String) -> [String] {
        var hints = addrinfo(), list: UnsafeMutablePointer<addrinfo>?
        hints.ai_socktype = SOCK_STREAM
        guard getaddrinfo(of, "443", &hints, &list) == 0 else { return [] }
        defer { freeaddrinfo(list) }
        var out = Set<String>()
        for a in sequence(first: list, next: { $0?.pointee.ai_next }).compactMap({ $0 }) {
            var name = [CChar](repeating: 0, count: Int(NI_MAXHOST))
            if getnameinfo(a.pointee.ai_addr, a.pointee.ai_addrlen, &name, socklen_t(name.count), nil, 0, NI_NAMEREQD) == 0 { out.insert(String(cString: name)) }
        }
        return out.filter { $0.hasSuffix(".radio-browser.info") }
    }
}
