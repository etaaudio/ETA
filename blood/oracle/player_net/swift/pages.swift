// What 2.8.1's own code finds in made-up pages of GitHub. One line of JSON for each: what it was given, and what it says.
import Foundation
func pick<T>(_ a: [T]) -> T { a.randomElement()! }
let sum = String(repeating: "0a", count: 32), vs = ["1.2.0", "1.2.0-beta.3", "1.10.0", "2.8.1", "1.2", "next", "", "1.3.0-rc.1", "../9"]
func feed() -> String {
    (0..<Int.random(in: 0...4)).map { _ in
        pick(["<id>", "<id>", "<id>", "<ID>", "<id> "]) + pick(["tag:github.com,2008:Repository/", "tag:github.com,2008:Repository/", "tag:github.com,2008:Repository/", "tag:githubXcom,2008:Repository/"]) + pick(["15", "15", "1", "", "x", "1x"]) + pick(["/v", "/v", "/v", "/", "v"]) + pick(vs) + pick(["</id>", "</id>", "</id>", "", "<", "\n</id>", "é</id>"])
    }.joined(separator: pick(["\n", "", "<id>", "x"]))
}
func name() -> String { pick(["ETA-1.2.0-macOS.pkg", "ETA-1.2.0-macOS-x86_64.pkg", "a.update", "beta-os-1.2.0.update", "../a.update", "a b.update", ".update", "é.update", "x.zip", "a_B-9.update"]) }
func digest() -> String { pick([sum, sum, sum, sum.uppercased(), String(sum.dropLast()), String(sum.dropLast()) + "g", sum + "00", ""]) }
func sums() -> String { (0..<Int.random(in: 0...4)).map { _ in pick(["", "", " "]) + digest() + pick(["  ", "  ", " *", " ", "\t"]) + name() + pick(["", "", " ", " x"]) }.joined(separator: pick(["\n", "\n", "\r\n", "\n\n"])) + pick(["", "\n"]) }
func described() -> String {
    let a = (0..<Int.random(in: 0...3)).map { _ -> String in
        "{" + [pick(["\"name\":\"\(name())\"", "\"name\":\"\(name())\"", "\"size\":5"]), pick(["\"digest\":\"sha256:\(digest())\"", "\"digest\":\"sha256:\(digest())\"", "\"digest\":null", "\"digest\":\"md5:1\"", "\"state\":\"x\""])].joined(separator: ",") + "}"
    }.joined(separator: ",")
    return pick(["{\"assets\":[\(a)]}", "{\"id\":7,\"assets\":[\(a)],\"body\":null}", "{\"assets\":[\(a)]}", "[\(a)]", "{\"assets\":[\(a)]", "{}", "null"])
}
func line(_ o: [String]) { print(String(decoding: try! JSONEncoder().encode(o), as: UTF8.self)) }
func shown(_ f: Releases.File?) -> [String] { f.map { [$0.url.absoluteString, $0.sha256] } ?? ["", ""] }
for _ in 0..<250 {
    let f = feed(); line(["feed", f, Releases.versions(f).joined(separator: "|")])
    let run = pick(vs + ["1.1.0", "1.9.0", "1.2.0-beta.2"]), latest = pick([nil] + vs.map(Optional.some)), all = (0..<Int.random(in: 0...6)).map { _ in pick(vs + ["1.1.0", "1.3.0", "1.2.0-beta.10"]) }
    line(["offers", run, latest ?? "none", all.joined(separator: "|"), Releases.offers(latest: latest, feed: all, running: run).map { $0.version + ($0.test ? " test" : "") }.joined(separator: "|")])
    let s = sums(), d = described()
    for (kind, wanted) in [("update", Releases.update), ("installer", Releases.installer)] {
        line([kind, s] + shown(Releases.listed(s, repo: "etaaudio/x", version: "1.2.0", file: wanted)))
        line(["api-" + kind, d] + shown(Releases.described(Data(d.utf8), repo: "etaaudio/x", version: "1.2.0", file: wanted)))
    }
}
