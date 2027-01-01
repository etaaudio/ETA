// The colour an album cover gives the window, on the Mac and in the iPhone remote alike. SPDX-License-Identifier: MIT
import CoreGraphics

enum CoverHue {
    /// ETA's purple: while there is no cover.
    static let eta = 0.72

    /// The hue of the cover's strongest colour: a black cover with a gold seal gives gold. None for a cover without colour.
    static func of(_ i: CGImage) -> Double? {
        let n = 24
        var px = [UInt8](repeating: 0, count: n * n * 4)
        let drawn = px.withUnsafeMutableBytes { b -> Bool in
            guard let c = CGContext(data: b.baseAddress, width: n, height: n, bitsPerComponent: 8, bytesPerRow: n * 4, space: CGColorSpaceCreateDeviceRGB(),
                                    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            c.draw(i, in: CGRect(x: 0, y: 0, width: n, height: n)); return true
        }
        return drawn ? strongest(px) : nil
    }

    /// Twelve hues, each weighed by how much strong colour of it there is. They start half a step early, so that red isn't split at zero.
    static func strongest(_ px: [UInt8]) -> Double? {
        var weight = [Double](repeating: 0, count: 12), hue = weight
        for k in stride(from: 0, to: px.count - 3, by: 4) {
            let r = Double(px[k]) / 255, g = Double(px[k + 1]) / 255, b = Double(px[k + 2]) / 255
            let top = max(r, g, b), span = top - min(r, g, b)
            guard span > 0.12 else { continue }   // saturation times brightness
            var h = top == r ? (g - b) / span : top == g ? 2 + (b - r) / span : 4 + (r - g) / span
            h = (h / 6 + 1 + 1.0 / 24).truncatingRemainder(dividingBy: 1)
            let i = Int(h * 12) % 12, v = span * span / top   // the vivid parts decide: a red car, not its brown seats
            weight[i] += v; hue[i] += h * v
        }
        guard let i = weight.indices.max(by: { weight[$0] < weight[$1] }), weight[i] > 0 else { return nil }
        return (hue[i] / weight[i] - 1.0 / 24 + 1).truncatingRemainder(dividingBy: 1)
    }
}
