// Which of two versions is the older one: for "Check for Updates…" and the add-ons. SPDX-License-Identifier: MIT
import Foundation

enum Versions {
    static func ok(_ v: String) -> Bool { v.range(of: "^[0-9]+(\\.[0-9]+)*(-[0-9A-Za-z.]+)?$", options: .regularExpression) != nil }

    /// 1.2.0-beta.3 < 1.2.0-beta.10 < 1.2.0 < 1.10.0
    static func older(_ a: String, _ b: String) -> Bool {
        let x = a.split(separator: "-", maxSplits: 1).map(String.init), y = b.split(separator: "-", maxSplits: 1).map(String.init)
        guard let m = x.first, let n = y.first else { return false }
        let r = m.compare(n, options: .numeric)
        if r != .orderedSame { return r == .orderedAscending }
        if x.count != y.count { return x.count > y.count }   // a test version comes before its release
        return x.count > 1 && x[1].compare(y[1], options: .numeric) == .orderedAscending
    }
}
