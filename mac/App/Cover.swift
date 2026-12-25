// The covers of the songs, and the colours they give the window. SPDX-License-Identifier: MIT
import AVFoundation
import AppKit

/// Album covers, small: the one in the file (macOS reads it), else a picture in the album's folder. Kept for the session.
/// ponytail: a cover inside a DSD file's own tag isn't read; DSDTags.id3 would have to give its APIC frame.
enum Cover {
    private static let kept: NSCache<NSURL, NSImage> = { let c = NSCache<NSURL, NSImage>(); c.countLimit = 500; return c }()
    private static let none = NSImage()   // looked, and there is none

    static func of(_ url: URL) async -> NSImage? {
        if let i = kept.object(forKey: url as NSURL) { return i === none ? nil : i }
        let i = await Task.detached(priority: .utility) { await read(url) }.value
        kept.setObject(i ?? none, forKey: url as NSURL)
        return i
    }

    /// For the top of the window: sharp, and not kept.
    static func large(_ url: URL) async -> NSImage? { await Task.detached(priority: .userInitiated) { await read(url, 700) }.value }

    /// The hue of the cover's strongest colour: a black cover with a gold seal gives gold. None for a cover without colour.
    static func hue(_ url: URL) async -> Double? {
        guard let i = await of(url)?.cgImage(forProposedRect: nil, context: nil, hints: nil) else { return nil }
        let n = 24
        var px = [UInt8](repeating: 0, count: n * n * 4)
        let drawn = px.withUnsafeMutableBytes { b -> Bool in
            guard let c = CGContext(data: b.baseAddress, width: n, height: n, bitsPerComponent: 8, bytesPerRow: n * 4, space: CGColorSpaceCreateDeviceRGB(),
                                    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            c.draw(i, in: CGRect(x: 0, y: 0, width: n, height: n)); return true
        }
        guard drawn else { return nil }
        return strongest(px)
    }

    /// Twelve hues, each weighed by how much strong colour of it there is. They start half a step early, so that red isn't split at zero.
    static func strongest(_ px: [UInt8]) -> Double? {
        var weight = [Double](repeating: 0, count: 12), hue = weight
        for k in stride(from: 0, to: px.count - 3, by: 4) {
            let c = NSColor(deviceRed: CGFloat(px[k]) / 255, green: CGFloat(px[k + 1]) / 255, blue: CGFloat(px[k + 2]) / 255, alpha: 1)
            let w = Double(c.saturationComponent * c.brightnessComponent)
            guard w > 0.12 else { continue }
            let h = (Double(c.hueComponent) + 1.0 / 24).truncatingRemainder(dividingBy: 1), b = Int(h * 12) % 12
            let v = w * Double(c.saturationComponent)   // the vivid parts decide: a red car, not its brown seats
            weight[b] += v; hue[b] += h * v
        }
        guard let b = weight.indices.max(by: { weight[$0] < weight[$1] }), weight[b] > 0 else { return nil }
        return (hue[b] / weight[b] - 1.0 / 24 + 1).truncatingRemainder(dividingBy: 1)
    }

    private static func read(_ url: URL, _ most: Int = 160) async -> NSImage? {   // AVFoundation: AudioToolbox finds none in a WAV
        let tags = (try? await AVURLAsset(url: url).load(.metadata)) ?? []
        if let art = AVMetadataItem.metadataItems(from: tags, filteredByIdentifier: .commonIdentifierArtwork).first, let d = try? await art.load(.dataValue),
           let i = small(CGImageSourceCreateWithData(d as CFData, nil), most) { return i }
        let dir = url.deletingLastPathComponent()
        for n in ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg"] {
            if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil), most) { return i }
        }
        return nil
    }

    private static func small(_ s: CGImageSource?, _ most: Int) -> NSImage? {
        guard let s, let i = CGImageSourceCreateThumbnailAtIndex(s, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: most,
                                                                        kCGImageSourceCreateThumbnailWithTransform: true] as CFDictionary) else { return nil }
        return NSImage(cgImage: i, size: .zero)
    }
}
