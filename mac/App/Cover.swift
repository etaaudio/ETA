// The covers of the songs, and the colours they give the window. SPDX-License-Identifier: MIT
import AVFoundation
import AppKit

/// Album covers, small: the one in the file (macOS reads it), else a picture in the album's folder. Kept for the session.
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

    /// The colour the cover gives the window (CoverHue.swift).
    static func hue(_ url: URL) async -> Double? { await of(url)?.cgImage(forProposedRect: nil, context: nil, hints: nil).flatMap(CoverHue.of) }

    private static func read(_ url: URL, _ most: Int = 160) async -> NSImage? {   // AVFoundation: AudioToolbox finds none in a WAV
        let tags = (try? await AVURLAsset(url: url).load(.metadata)) ?? []
        if let art = AVMetadataItem.metadataItems(from: tags, filteredByIdentifier: .commonIdentifierArtwork).first, let d = try? await art.load(.dataValue),
           let i = small(CGImageSourceCreateWithData(d as CFData, nil), most) { return i }
        if ["dsf", "dff"].contains(url.pathExtension.lowercased()), let d = DSDTags.read(url).picture, let i = small(CGImageSourceCreateWithData(d as CFData, nil), most) { return i }
        let dir = url.deletingLastPathComponent()
        for n in ["cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg"] {
            if let i = small(CGImageSourceCreateWithURL(dir.appendingPathComponent(n) as CFURL, nil), most) { return i }
        }
        return nil
    }

    private static func small(_ s: CGImageSource?, _ most: Int) -> NSImage? {
        // Shrinking opens the whole picture: a small file with huge dimensions can need gigabytes
        guard let s, let p = CGImageSourceCopyPropertiesAtIndex(s, 0, nil) as? [CFString: Any],
              let w = p[kCGImagePropertyPixelWidth] as? Double, let h = p[kCGImagePropertyPixelHeight] as? Double, w * h <= 50e6,
              let i = CGImageSourceCreateThumbnailAtIndex(s, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceThumbnailMaxPixelSize: most,
                                                                 kCGImageSourceCreateThumbnailWithTransform: true] as CFDictionary) else { return nil }
        return NSImage(cgImage: i, size: .zero)
    }
}
