// The stream from a made-up station on this computer (station.py), and what the directory says. Nothing goes over the internet. SPDX-License-Identifier: MIT
import AudioToolbox
import Foundation

func check(_ ok: Bool, _ what: String) { print(ok ? "ok  " : "FAIL", what); if !ok { exit(1) } }

/// Everything that comes, and when it comes.
final class Heard: @unchecked Sendable {
    let lock = NSLock(); private var all: [RadioStream.News] = []
    var news: [RadioStream.News] { lock.withLock { all } }
    func add(_ n: RadioStream.News) { lock.withLock { all.append(n) } }
    func wait(_ s: Double, _ what: String, _ f: ([RadioStream.News]) -> Bool) { let end = Date() + s; while !f(news) { if Date() > end { print(news); check(false, what) }; usleep(20_000) }; check(true, what) }
}
/// Reads up to n bytes; fewer at its end.
func read(_ fd: Int32, _ n: Int) -> [UInt8] {
    var b = [UInt8](repeating: 0, count: n), at = 0
    while at < n { let k = b.withUnsafeMutableBytes { Darwin.read(fd, $0.baseAddress! + at, n - at) }; if k <= 0 { break }; at += k }
    return Array(b[..<at])
}
/// How loud the 24-bit samples are, 0 to 1.
func loud(_ b: ArraySlice<UInt8>, _ size: Int) -> Double {
    var most = 0.0
    for i in stride(from: b.startIndex, to: b.endIndex - size + 1, by: size) { most = max(most, abs(Double(Int8(bitPattern: b[i + size - 1])) / 128)) }
    return most
}

@main struct Test {
    @MainActor static func main() {
        let base = "http://127.0.0.1:\(CommandLine.arguments[1])/"
        func tune(_ name: String, _ asks: UInt32 = RadioStream.last) -> (RadioStream, Heard) { let h = Heard(), s = RadioStream(URL(string: base + name)!, agent: "ETA-Player/test", asks: asks) { h.add($0) }; s.start(); return (s, h) }
        func pipe(_ s: RadioStream) -> Int32 { var e: [Int32] = [0, 0]; Darwin.pipe(&e); let to = e[1]; s.write { to }; return e[0] }

        let (s, h) = tune("mp3")
        h.wait(5, "MP3 starts with its title") { $0.contains(.ready("MP3 44.1")) && $0.prefix(2) == [.kbits(128), .title("Song 1")] }
        let fd = pipe(s), head = read(fd, 16)
        check(head == Array("ETALIVE1".utf8) + [0x44, 0xac, 0, 0, 24, 0, 0, 0], "says what follows: 44.1 kHz, 24 bits, not the station's own")
        let one = read(fd, 44100 * 6 * 5)
        check(one.count == 44100 * 6 * 5 && loud(one[(44100 * 6)...], 3) > 0.2, "five seconds of sound")
        h.wait(4, "a lost station is asked again") { $0.contains(.lost) && $0.contains(.back) && $0.contains(.title("Song 2")) }
        let two = read(fd, 44100 * 6 * 5)
        check(two.count == 44100 * 6 * 5 && loud(two[(44100 * 6 * 3)...], 3) > 0.2, "and goes on in the same pipe")
        close(fd)
        h.wait(3, "it ends when the player closes the pipe") { $0.last == .over(nil) }

        let (a, ha) = tune("aac")
        ha.wait(5, "AAC starts") { $0.contains(.ready("AAC 48")) && $0.first == .kbits(48) }
        let fa = pipe(a), ga = read(fa, 16 + 48000 * 6 * 2)
        check(ga.count == 16 + 48000 * 6 * 2 && ga[8..<12].elementsEqual([0x80, 0xbb, 0, 0]) && loud(ga[(16 + 48000 * 6)...], 3) > 0.2, "two seconds of it")
        a.stop()
        ha.wait(3, "Stop ends it") { $0.last == .over(nil) }
        while read(fa, 65536).count == 65536 {}
        check(true, "and closes the pipe"); close(fa)

        let (f, hf) = tune("flac")
        hf.wait(5, "FLAC starts") { $0.contains(.ready("FLAC 16/44.1")) }
        let ff = pipe(f), gf = read(ff, 16 + 44100 * 4 * 2), wav = [UInt8](try! Data(contentsOf: URL(fileURLWithPath: CommandLine.arguments[2])))
        check(gf[12] == 16 && gf[13] == 1, "FLAC is the station's own bits")
        check(gf[16...].elementsEqual(wav.suffix(44100 * 4 * 20).prefix(44100 * 4 * 2)), "every sample of it")
        f.stop(); close(ff)

        let (b, hb) = tune("mp3-404-html-mp3")
        hb.wait(20, "a station that played drops, then answers 404 and a page") { $0.contains(.back) || $0.contains { if case .over = $0 { return true }; return false } }
        check(Array(hb.news.prefix(3)) == [.ready("MP3 44.1"), .lost, .back], "it is asked on until it plays again: \(hb.news)")
        b.stop()
        let ends = [("mp3-503-404", "This station isn't there any more."), ("mp3-404-html", "ETA Player can't play this station's format. It plays MP3, AAC and FLAC."), ("mp3-404-503", "The station doesn't answer. Try again later, or choose another one.")].map { ($0.0, $0.1, tune($0.0, 2).1) }
        for (n, why, hw) in ends {
            hw.wait(10, "\(n): after the last try, what the last answer means") { $0 == [.ready("MP3 44.1"), .lost, .over(why)] }
        }
        let (w, hs) = tune("mp3-404")
        hs.wait(5, "a lost station waits") { $0.last == .lost }
        usleep(1_500_000); w.stop()   // after the 404, while it waits for the next try
        hs.wait(0.5, "Stop ends the wait at once") { $0.last == .over(nil) }
        usleep(2_500_000)
        check(hs.news == [.ready("MP3 44.1"), .lost, .over(nil)], "and nothing comes after it")

        let (_, h1) = tune("gone"); h1.wait(3, "a station that is gone") { $0 == [.over("This station isn't there any more.")] }
        for n in ["ogg", "list"] { let (_, h2) = tune(n); h2.wait(3, "\(n): not a format ETA plays") { if case .over(let w?) = $0.last { return w.contains("format") }; return false } }

        let answer = """
        [{"stationuuid":"1","name":" Jazz \\n 88 ","url":"http://a.example/x","url_resolved":"https://a.example/x","state":"California","countrycode":"US","codec":"MP3","bitrate":128,"hls":0},
         {"stationuuid":"2","name":"again","url":"","url_resolved":"https://a.example/x","codec":"MP3","hls":0},
         {"stationuuid":"3","name":"insecure","url":"http://b.example/x","url_resolved":"http://b.example/x","codec":"MP3","hls":0},
         {"stationuuid":"4","name":"HLS","url_resolved":"https://c.example/x","codec":"AAC","hls":1},
         {"stationuuid":"5","name":"Ogg","url_resolved":"https://d.example/x","codec":"OGG","hls":0},
         {"stationuuid":"6","name":"","url":"https://e.example/x","url_resolved":null,"codec":"AAC+","bitrate":0,"hls":0}]
        """
        let got = Directory.read(Data(answer.utf8))
        check(got.map(\.id) == ["1", "6"], "of the directory's stations, those ETA can play, each once")
        check(got[0].name == "Jazz 88" && got[0].line == "California, United States · MP3 128 kbit/s" && got[1].name == "e.example" && got[1].line == "AAC+", "and what they say")
        // One station, however many streams it has
        func entry(_ id: String, _ name: String, _ home: String, _ codec: String, _ k: Int, _ land: String = "US") -> String { "{\"stationuuid\":\"\(id)\",\"name\":\"\(name)\",\"homepage\":\"\(home)\",\"url_resolved\":\"https://s.example/\(id)\",\"countrycode\":\"\(land)\",\"codec\":\"\(codec)\",\"bitrate\":\(k),\"hls\":0}" }
        let e24 = Directory.read(Data(("[" + [entry("m", "KCRW ECLECTIC 24", "https://www.kcrw.com/", "MP3", 192), entry("a", "KCRW Eclectic 24 (AAC)", "https://kcrw.com/music", "AAC", 256), entry("m2", "KCRW Eclectic 24", "http://kcrw.com", "MP3", 192),
            entry("n", "KCRW News 24", "https://www.kcrw.com/", "MP3", 192), entry("u", "KCRW Eclectic 24", "", "MP3", 64), entry("de", "KCRW Eclectic 24", "https://www.kcrw.com/", "MP3", 64, "DE"), entry("h", "KCRW Eclectic 24 HD2", "https://www.kcrw.com/", "MP3", 64),
            entry("z", "KCRW Eclectic 24 [128k MP3]", "https://www.kcrw.com/", "MP3", 0), entry("f", "KCRW Eclectic 24 FLAC", "https://www.kcrw.com/", "FLAC", 900)].joined(separator: ",") + "]").utf8))
        check(e24.map(\.id) == ["f", "n", "u", "de", "h"], "a station's streams are one row; another programme, country or no website is a row of its own: \(e24.map(\.id))")
        check(e24[0].streams.map(\.id) == ["f", "a", "m", "z"] && e24[0].name == "KCRW ECLECTIC 24" && e24[1].others == nil, "the best first, and none twice: \(e24[0].streams.map(\.sound))")
        let mp3 = e24[0].with("m")
        check(mp3.id == "m" && mp3.name == "KCRW ECLECTIC 24" && mp3.streams == e24[0].streams && mp3.same(e24[0]) && !mp3.same(e24[1]) && !mp3.same(nil), "another stream of it is the same station")
        // As the answer comes in
        final class Seen: @unchecked Sendable { var n: [Int] = [], end: Data? }
        let seen = Seen(), done = DispatchSemaphore(value: 0), slow = URLRequest(url: URL(string: base + "directory")!)
        Task.detached { seen.end = await Directory.take(slow) { seen.n.append(Directory.read($0).count) }; done.signal() }
        done.wait()
        check(seen.n.count > 4 && seen.n[0] < 4 && seen.n == seen.n.sorted() && seen.n.last == 10 && seen.end != nil, "stations show while the rest are on their way: \(seen.n)")
        check(Directory.read(Data("<html>".utf8)).isEmpty, "an answer that isn't one")

        UserDefaults.standard.removeObject(forKey: "stations")
        let m = Stations()
        check(m.mine == [.jazz88] && m.beside(.jazz88, 1) == .jazz88, "Jazz 88.3 is there from the start")
        for s in got { m.star(s) }
        check(m.beside(.jazz88, -1) == got[1] && m.beside(got[1], 1) == .jazz88 && m.beside(got[0], 1) == got[1], "next and previous go round")
        m.star(.jazz88)
        check(Stations().mine == got, "the user's own are remembered, without Jazz 88.3 once it was removed")
        m.mine = [.jazz88, e24[0]]
        check(m.has(mp3) && m.pick(e24[0], "a").id == "a" && Stations().mine.last?.id == "a" && Stations().mine.last?.streams.count == 4 && UserDefaults.standard.stringArray(forKey: "streams") == ["a"], "the chosen stream is remembered")
        m.real("a", 128); m.real("m", 320)
        check(m.mine[1].kbits == 128 && m.mine[1].streams.map(\.id) == ["f", "m", "a", "z"], "the bitrate the station says itself counts")
        check(m.beside(mp3, 1) == .jazz88, "next goes on from there, whichever stream plays")
        m.star(mp3); check(m.mine == [.jazz88], "and the star is off for all of them")
        let old = Data(#"[{"id":"1","name":"A","url":"https:\/\/a.example","place":"","codec":"MP3","kbits":128}]"#.utf8)
        UserDefaults.standard.set(old, forKey: "stations"); check(Stations().mine.first?.id == "1", "stations saved before are still there")
        for k in ["stations", "streams"] { UserDefaults.standard.removeObject(forKey: k) }
    }
}
