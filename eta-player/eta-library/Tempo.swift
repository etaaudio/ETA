// Hears how fast a song is, where no tag says so, and its key: gets the sound, and SongSound.c works it out. SPDX-License-Identifier: MIT
import Accelerate
import AVFoundation
import MetalPerformanceShadersGraph

struct Heard: Sendable { var bpm: Double?, key: Int? }   // the key as in LibrarySong; nil: none found

enum Tempo {
    static let rate = 22050.0, hop = 256, size = 1024

    /// Beats per minute and key from a minute of the song, each nil if it isn't clear. Nil: a file macOS can't decode (DSD, WMA).
    /// Like all such guesses it can be half or double what a listener would tap.
    static func hear(_ url: URL, seconds: Double) async -> Heard? {
        if !["dsf", "dff", "wma"].contains(url.pathExtension.lowercased()) { await onThread { fetch(url, seconds: seconds) } }
        let asset = AVURLAsset(url: url)
        guard let track = try? await asset.loadTracks(withMediaType: .audio).first else { return nil }
        return await onThread { samples(asset, track, seconds: seconds).map { Heard(bpm: of($0), key: key($0)) } }
    }

    private static let disk = NSLock()

    /// Reads the part of the file with that minute, only so that macOS has it in memory: one file after the other, in one go, so that a hard disk or a NAS need not jump between the songs that are heard side by side.
    private static func fetch(_ url: URL, seconds: Double) {
        let mine = disk.lock(before: Date() + 5)   // one that hangs doesn't hold up the others
        defer { if mine { disk.unlock() } }
        guard seconds > 0, let h = try? FileHandle(forReadingFrom: url), let size = try? h.seekToEnd() else { return }
        let a = max(0, min(seconds * 0.25, seconds - 60)) / seconds, part = min(Double(size) * min(1, 62 / seconds), 1e8), piece = 1 << 20
        try? h.seek(toOffset: UInt64(Double(size) * a))
        var left = Int(part)
        while left > 0, let n = autoreleasepool(invoking: { try? h.read(upToCount: min(piece, left))?.count }), n > 0 { left -= n }
    }

    private static func samples(_ asset: AVAsset, _ track: AVAssetTrack, seconds: Double) -> [Float]? {
        guard let r = try? AVAssetReader(asset: asset) else { return nil }
        let out = AVAssetReaderTrackOutput(track: track, outputSettings: [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: rate, AVNumberOfChannelsKey: 1,
                                           AVLinearPCMBitDepthKey: 32, AVLinearPCMIsFloatKey: true, AVLinearPCMIsBigEndianKey: false, AVLinearPCMIsNonInterleaved: false])
        guard r.canAdd(out) else { return nil }
        r.add(out)
        r.timeRange = CMTimeRange(start: CMTime(seconds: max(0, min(seconds * 0.25, seconds - 60)), preferredTimescale: 1000), duration: CMTime(seconds: 60, preferredTimescale: 1000))
        guard r.startReading() else { return nil }
        var x: [Float] = []
        while let b = out.copyNextSampleBuffer() {
            guard let d = CMSampleBufferGetDataBuffer(b) else { continue }
            let n = CMBlockBufferGetDataLength(d) / 4, at = x.count
            x += [Float](repeating: 0, count: n)
            _ = x.withUnsafeMutableBytes { CMBlockBufferCopyDataBytes(d, atOffset: 0, dataLength: n * 4, destination: $0.baseAddress! + at * 4) }
        }
        return x
    }

    // SongSound.c hears both, for ETA Player on Windows too.

    /// The beat is the distance at which the starts of the notes repeat best.
    static func of(_ x: [Float]) -> Double? {
        guard let s = Spectra.chip?.starts(x) ?? starts(x) else { return nil }
        let bpm = eta_tempo(s, Int32(s.count))
        return bpm > 0 ? bpm : nil
    }

    /// How much louder each moment is than the one before, over all pitches: where notes start. On the processor, for Macs and lengths Spectra doesn't take. Nil: silence.
    static func starts(_ x: [Float]) -> [Float]? {
        var s = [Float](repeating: 0, count: Int(eta_frames(Int32(x.count))))
        return eta_starts(x, Int32(x.count), &s) ? s : nil
    }

    /// 0 to 23 as in LibrarySong, or nil: too short, silence, or nothing with a pitch. On the processor: measured on an M1, 4 ms a song, and the graphics chip took 5 and still 2 of the processor's.
    static func key(_ x: [Float]) -> Int? { let k = eta_key(x, Int32(x.count)); return k < 0 ? nil : Int(k) }
}

/// The same starts from the graphics chip, a minute at once: measured on an M1, 1.5 ms of the processor's time instead of 21.
final class Spectra: @unchecked Sendable {   // the lock: songs are heard side by side
    static let chip = MTLCreateSystemDefaultDevice().flatMap { $0.hasUnifiedMemory ? Spectra($0) : nil }
    private static let frames = 5200, hops = Tempo.size / Tempo.hop   // a little over the minute that is read; shorter songs end in silence
    private let graph = MPSGraph(), queue: MTLCommandQueue, sound: MPSGraphTensor, out: MPSGraphTensor, lock = NSLock()

    private init?(_ d: MTLDevice) {
        guard let q = d.makeCommandQueue() else { return nil }
        let g = graph, n = Self.frames, x = g.placeholder(shape: [n + Self.hops - 1, Tempo.hop] as [NSNumber], dataType: .float32, name: nil)
        let windows = g.concatTensors((0..<Self.hops).map { g.sliceTensor(x, dimension: 0, start: $0, length: n, name: nil) }, dimension: 1, name: nil)
        let shape = g.constant(vDSP.window(ofType: Float.self, usingSequence: .hanningDenormalized, count: Tempo.size, isHalfWindow: false).withUnsafeBytes { Data($0) }, shape: [1, Tempo.size] as [NSNumber], dataType: .float32)
        let s = g.sliceTensor(g.realToHermiteanFFT(g.multiplication(windows, shape, name: nil), axes: [1], descriptor: MPSGraphFFTDescriptor(), name: nil), dimension: 1, start: 0, length: Tempo.size / 2, name: nil)
        let power = g.addition(g.square(with: g.realPartOfTensor(tensor: s, name: nil), name: nil), g.square(with: g.imaginaryPartOfTensor(tensor: s, name: nil), name: nil), name: nil)
        let loud = g.logarithm(with: g.addition(g.squareRoot(with: power, name: nil), g.constant(1, dataType: .float32), name: nil), name: nil)
        let louder = g.subtraction(g.sliceTensor(loud, dimension: 0, start: 1, length: n - 1, name: nil), g.sliceTensor(loud, dimension: 0, start: 0, length: n - 1, name: nil), name: nil)
        out = g.reductionSum(with: g.reLU(with: louder, name: nil), axis: 1, name: nil); sound = x; queue = q
    }

    func starts(_ x: [Float]) -> [Float]? {
        let n = (Self.frames + Self.hops - 1) * Tempo.hop, frames = Int(eta_frames(Int32(x.count))), peak = vDSP.maximumMagnitude(x)
        guard frames > 1, frames <= Self.frames, peak > 1e-4, let b = queue.device.makeBuffer(length: n * 4, options: .storageModeShared) else { return nil }   // new: all zero
        vDSP.multiply(1 / peak, x).withUnsafeBytes { b.contents().copyMemory(from: $0.baseAddress!, byteCount: min($0.count, n * 4)) }
        var s = [Float](repeating: 0, count: Self.frames - 1)
        lock.withLock { graph.run(with: queue, feeds: [sound: MPSGraphTensorData(b, shape: sound.shape!, dataType: .float32)], targetTensors: [out], targetOperations: nil)[out]!.mpsndarray().readBytes(&s, strideBytes: nil) }
        return [0] + s.prefix(frames - 1)
    }
}
