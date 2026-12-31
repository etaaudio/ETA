// How 2.8.1 sorts names, and its words for dates, numbers and times.
import Foundation
func pick(_ a: [String]) -> String { a.randomElement()! }
let bits = ["Harbor", "harbor", "Vol. ", "vol", "2", "10", "02", "007", "Élan", "elan", "Elan", "é", "e", "Ä", "a", "Z", "ø", "o", "ß", "ss", "-", " ", " ", "(", "[", "'", ".", "&", "_", "!", "ñ", "n", "演", "歌", "Ж", "ж", "е", "#", "+", "1"]
func name() -> String { (0..<Int.random(in: 0...4)).map { _ in pick(bits) }.joined() }
func line(_ o: [String]) { print(String(decoding: try! JSONEncoder().encode(o), as: UTF8.self)) }
for _ in 0..<1500 { let a = name(), b = Bool.random() ? name() : a.replacingOccurrences(of: pick(bits), with: pick(bits)); line(["order", a, b, "\(a.localizedStandardCompare(b).rawValue)"]) }
for d in ["1977-02-04", "1977-02", "1977", "1977-00-00", "1977-13-01", "1977-12-31", "x", "", "1977-02-4", "1977--04", "-1977"] { line(["words", d, ReleaseDates.words(d)]) }
for s in [0, 29, 30, 60, 89, 90, 600, 5369, 5370, 5400, 6000, 7200, 9000, 36000, 360000] as [Double] { line(["time", "\(Int(s))", ReleaseDates.time(s)]) }
for n in [0, 1, 2, 999, 1000, 12345, 1234567] { line(["albums", "\(n)", ReleaseDates.albums(n)]) }
