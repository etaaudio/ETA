// What a music file holds, from its first bytes: its type, sample rate and bit depth. SPDX-License-Identifier: MIT
import AudioToolbox
import Foundation

/// Nothing in it: the file can't be understood.
struct SoundFormat: Codable, Hashable {
    var kind = ""   // "FLAC", "ALAC", "WAV", "AIFF", "CAF", "DSF", "DFF", "AAC", "MP3", "WMA"
    var rate = 0    // samples a second: 96000, and 11289600 for DSD256
    var bits = 0    // of a sample as it was made. 1: DSD. 0: MP3 and the like, which have none

    // What these say is in SongSound.c, for ETA Player on Windows too.

    private var c: eta_sound {
        var f = eta_sound(); f.rate = Int32(clamping: rate); f.bits = Int32(clamping: bits)
        withUnsafeMutableBytes(of: &f.kind) { $0.copyBytes(from: kind.utf8.prefix(7)) }
        return f
    }
    private func text(_ of: (eta_sound, UnsafeMutablePointer<CChar>, Int) -> Void) -> String { withUnsafeTemporaryAllocation(of: CChar.self, capacity: 40) { of(c, $0.baseAddress!, 40); return String(cString: $0.baseAddress!) } }

    /// "DSD256", "96 kHz / 24-bit" or "AAC 44.1 kHz".
    var label: String { text(eta_sound_label) }

    /// Where it stands in the library, by its sample rate: "DSD256", "96 kHz", and "MP3" or "AAC" for those; empty: not known.
    var section: String { text(eta_sound_section) }

    /// What `format:` calls it: "DSD256" and the like, "Hi-Res" for lossless above 48 kHz or 16 bits, "CD", "Other"; empty: not known.
    var quality: String { text(eta_sound_quality) }

    /// "44.1 kHz", also of MP3 and the like; empty for DSD, and when it isn't known.
    var khz: String { text(eta_sound_rate) }

    /// The colour of a section's sample rate, red, green and blue, as on some DACs. Nil for MP3 and the like, and for other rates.
    static func tint(_ section: String) -> SIMD3<Double>? { eta_sound_tint(section).map { [Double($0[0]), Double($0[1]), Double($0[2])] } }

    /// Higher comes first: DSD above everything, then lossless, then MP3 and the like. In each by sample rate, then by type, and by bits last.
    var worth: Double { eta_sound_worth(c) }

    /// Does `format:` with this find it? The start of its quality or its type, or exactly its rate: "dsd", "hires", "flac", "44.1".
    func fits(_ v: String) -> Bool { eta_sound_fits(c, v) }

    /// What `format:` lists, high to low: DSD by its rate, Hi-Res, CD, the sample rates, the types.
    static func rank(_ name: String) -> Double { eta_sound_rank(name) }

    /// As macOS sees the file.
    init(_ d: AudioStreamBasicDescription, _ url: URL) {
        rate = d.mSampleRate.isFinite ? Int(min(max(d.mSampleRate, 0), 1e9)) : 0
        switch d.mFormatID {
        case kAudioFormatLinearPCM:
            let e = url.pathExtension.lowercased()
            kind = e.hasPrefix("wav") ? "WAV" : e.hasPrefix("aif") ? "AIFF" : e.uppercased(); bits = Int(d.mBitsPerChannel)
        case kAudioFormatFLAC, kAudioFormatAppleLossless:
            kind = d.mFormatID == kAudioFormatFLAC ? "FLAC" : "ALAC"
            bits = [kAppleLosslessFormatFlag_16BitSourceData: 16, kAppleLosslessFormatFlag_20BitSourceData: 24, kAppleLosslessFormatFlag_24BitSourceData: 24, kAppleLosslessFormatFlag_32BitSourceData: 32][d.mFormatFlags] ?? 0
        case kAudioFormatMPEG4AAC, kAudioFormatMPEG4AAC_HE, kAudioFormatMPEG4AAC_HE_V2, kAudioFormatMPEG4AAC_LD: kind = "AAC"
        case kAudioFormatMPEGLayer3: kind = "MP3"
        default: kind = url.pathExtension.uppercased()
        }
    }
    init(kind: String = "", rate: Int = 0, bits: Int = 0) { self.kind = kind; self.rate = rate; self.bits = bits }

    /// Nil if the file can't be read now.
    static func read(_ url: URL) -> SoundFormat? {
        guard let h = try? FileHandle(forReadingFrom: url), (try? h.read(upToCount: 1)) != nil else { return nil }
        if let t = SongTags(url) { return t.format }
        var f: AudioFileID?
        guard AudioFileOpenURL(url as CFURL, .readPermission, 0, &f) == noErr, let f else { return SoundFormat() }
        defer { AudioFileClose(f) }
        return of(f, url)
    }

    static func of(_ f: AudioFileID, _ url: URL) -> SoundFormat {
        var d = AudioStreamBasicDescription(), n = UInt32(MemoryLayout<AudioStreamBasicDescription>.size)
        return AudioFileGetProperty(f, kAudioFilePropertyDataFormat, &n, &d) == noErr ? SoundFormat(d, url) : SoundFormat()
    }
}

/// "DSD256" for multiples of 2.8224 MHz, else the rate in MHz ("DSD 3.072 MHz").
func dsdName(_ fs: Int) -> String { SoundFormat(kind: "DSF", rate: fs, bits: 1).label }
