import Foundation
var r = SystemRandomNumberGenerator()
func pick(_ a: [String]) -> String { a.randomElement()! }
func num() -> String { pick(["0","1","2","3","9","10","11","01","002","99","100","20261231","4294967296","999999999999999999"]) }
func ver() -> String {
  var s = (0..<Int.random(in: 1...4)).map { _ in num() }.joined(separator: ".")
  if Int.random(in: 0..<2) == 0 { s += "-" + (0..<Int.random(in: 1...3)).map { _ in pick(["beta","alpha","rc","Beta","b","beta1",".","x",num(),num()]) }.joined(separator: pick([".",""])) }
  if Int.random(in: 0..<8) == 0 { s.insert(contentsOf: pick(["-","."," ","x","é","v","\t"]), at: s.index(s.startIndex, offsetBy: Int.random(in: 0...s.count))) }
  return s
}
var bases = (0..<80).map { _ in ver() } + ["1.2.0","1.2.0-beta.3","1.2.0-beta.10","1.10.0","","-","-x"]
for _ in 0..<3000 { let a = pick(bases), b = Int.random(in: 0..<3)==0 ? ver() : pick(bases); print("\(a)|\(b)|\(Versions.ok(a) ? 1:0)|\(Versions.older(a,b) ? 1:0)|\(Versions.older(b,a) ? 1:0)") }
