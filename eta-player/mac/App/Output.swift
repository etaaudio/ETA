// This Mac's own outputs, in place of a receiver: the window's side. A second ETA Player plays (Output.c): it gets a line with a command and answers with one,
// as etad does on its socket. SPDX-License-Identifier: MIT
import CoreAudio
import Foundation

/// Crossfeed, as in BAE. Each output has its own.
struct Feed: Codable, Equatable {
    var on = false, mode = "medium", db = 6.0, hz = 700.0, us = 280.0, res = 1.0, src = 1.0   // res, src: powers of ten, in ohms; at first 10 and 10, −6 dB as Medium
    var own: [Double]?   // Custom's dB, Hz and µs while another mode is chosen; optional, as earlier versions kept none
    static let modes = ["low", "medium", "strong", "custom", "resistor"], presets = ["low": 9.5, "medium": 6, "strong": 4.5]

    static func of(_ id: String) -> Feed {
        var f = UserDefaults.standard.data(forKey: "crossfeed \(id)").flatMap { try? JSONDecoder().decode(Feed.self, from: $0) } ?? Feed()
        if f.mode == "light" { f.mode = "low" }   // its name in earlier versions
        if !modes.contains(f.mode) { f.mode = presets.first { $0.value == f.db }?.key ?? "custom" }   // Mono, of an earlier version: what the sliders were at
        if let d = presets[f.mode], (f.db, f.hz, f.us) != (d, 700, 280) { f.mode = "custom" }   // earlier versions kept a preset's name with values of one's own
        return f
    }
    func keep(_ id: String) { UserDefaults.standard.set(try? JSONEncoder().encode(self), forKey: "crossfeed \(id)") }

    mutating func pick(_ m: String) {
        if mode == "custom" { own = [db, hz, us] }
        mode = m
        if m == "custom", let o = own, o.count == 3 { (db, hz, us) = (o[0], o[1], o[2]) }
        if let d = Self.presets[m] { (db, hz, us) = (d, 700, 280) }
    }
    /// What is chosen, with Off as one of them.
    var shown: String { on ? mode : "off" }
    /// How far below the direct sound the other side is.
    var below: Double { mode == "resistor" ? 20 * log10(1 + pow(10, res - src)) : db }
    var command: String {
        let plain = mode == "resistor"
        return on ? String(format: "play feed %.3f %.0f %.0f", locale: Locale(identifier: "en_US_POSIX"), below, plain ? 0 : hz, plain ? 0 : us) : "play feed off"
    }
}

final class Here: @unchecked Sendable {
    static let shared = Here()
    struct Device: Equatable, Identifiable, Sendable { let id: String, name: String; var screen = false }   // screen: on HDMI or DisplayPort

    private let one = NSLock()   // one command at a time; every call may wait, so none on the main thread
    private var out: Device?, child: Process?, to: Int32 = -1, from: Int32 = -1, lost = "", lostAt = 0
    var program = Bundle.main.executableURL   // the test has its own

    init() {
        let d = UserDefaults.standard
        if let id = d.string(forKey: "output") { out = Device(id: id, name: d.string(forKey: "outputName") ?? id) }
    }

    /// Nil: a receiver plays.
    var device: Device? { one.withLock { out } }

    /// The music stops: the next output may be much louder.
    func choose(_ d: Device?) {
        one.withLock {
            drop(); lost = ""; out = d
            UserDefaults.standard.set(d?.id, forKey: "output"); UserDefaults.standard.set(d?.name, forKey: "outputName")
        }
    }

    /// The devices that can play, without ETA's own: that one leads to a receiver.
    static func all() -> [Device] {
        func at(_ s: AudioObjectPropertySelector, _ scope: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal) -> AudioObjectPropertyAddress { .init(mSelector: s, mScope: scope, mElement: kAudioObjectPropertyElementMain) }
        func text(_ o: AudioObjectID, _ s: AudioObjectPropertySelector) -> String? {
            var a = at(s), size = UInt32(MemoryLayout<CFString?>.size), v: Unmanaged<CFString>?
            return AudioObjectGetPropertyData(o, &a, 0, nil, &size, &v) == noErr ? v?.takeRetainedValue() as String? : nil
        }
        var a = at(kAudioHardwarePropertyDevices), size: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size) == noErr, size > 0 else { return [] }
        var ids = [AudioObjectID](repeating: 0, count: Int(size) / MemoryLayout<AudioObjectID>.size)
        guard AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size, &ids) == noErr else { return [] }
        return ids.prefix(Int(size) / MemoryLayout<AudioObjectID>.size).compactMap { o in
            var s = at(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput), n: UInt32 = 0
            guard AudioObjectGetPropertyDataSize(o, &s, 0, nil, &n) == noErr, n > 0, let id = text(o, kAudioDevicePropertyDeviceUID), id != "com.etaaudio.device" else { return nil }
            var t = at(kAudioDevicePropertyTransportType), how: UInt32 = 0, four: UInt32 = 4
            _ = AudioObjectGetPropertyData(o, &t, 0, nil, &four, &how)
            return Device(id: id, name: text(o, kAudioObjectPropertyName) ?? id, screen: how == kAudioDeviceTransportTypeHDMI || how == kAudioDeviceTransportTypeDisplayPort)
        }.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
    }

    /// One `play …` command: the answer, as etad gives it.
    func ask(_ cmd: String) -> [String: Any] { one.withLock { talk(cmd) ?? (lost.isEmpty ? ["ok": false, "error": "nothing is playing"] : ["ok": true]) } }   // lost: status says what happened

    /// Plays these files, from this one. Nil, or the error.
    func play(_ urls: [URL], start: Int) -> String? {
        one.withLock {
            let fresh = child == nil
            if fresh, !launch() { return "ETA Player couldn't start playing. Quit ETA Player, then open it again." }
            let clean = { (u: URL) in String(u.path.map { $0.isNewline || $0 == "\t" ? "?" : $0 }) }   // ponytail: a name with a tab or a new line in it isn't found, and is skipped
            if fresh, loud < 100 { _ = talk("play volume \(loud)", 10_000) }
            if fresh, let out, case let r = Self.rate(out.id), r > 0 { _ = talk("play only \(r)", 10_000) }
            if fresh, let out, case let f = Feed.of(out.id), f.on { _ = talk(f.command, 10_000) }
            if fresh, let out, Self.off(out.id) { _ = talk("play dither off", 10_000) }
            if fresh, let out, let f = Self.filter(out.id) { _ = talk("play filter \(f ? "on" : "off")", 10_000) }
            if fresh, let out, Self.dop(out.id) { _ = talk("play dsd dop", 10_000) }
            if fresh, !(UserDefaults.standard.object(forKey: "album queue") as? Bool ?? true) { _ = talk("play album-queue off", 10_000) }
            if fresh, Self.precise { _ = talk("play modulator 7", 10_000) }
            if UserDefaults.standard.object(forKey: "convert") as? Bool ?? true, fresh { _ = talk("play convert on", 10_000) }
            let r = talk("play files \(start)\t" + urls.map(clean).joined(separator: "\t"), 10_000)
            return r == nil ? lost : r?["ok"] as? Bool == true ? nil : r?["error"] as? String ?? "failed"
        }
    }

    /// Songs the output can't take as they are: converted, or skipped. A second process that starts later reads the setting.
    func convert(_ on: Bool) { one.withLock { UserDefaults.standard.set(on, forKey: "convert"); _ = talk("play convert \(on ? "on" : "off")") } }

    /// Long DSD songs that don't fit in memory load while they play.
    func queue(_ on: Bool) { one.withLock { UserDefaults.standard.set(on, forKey: "album queue"); _ = talk("play album-queue \(on ? "on" : "off")") } }

    /// The sample rates an output says it has, of those the converter knows.
    static func rates(_ id: String) -> [Int] {
        func list<T: BitwiseCopyable>(_ o: AudioObjectID, _ s: AudioObjectPropertySelector, _ scope: AudioObjectPropertyScope, _ none: T) -> [T] {
            var a = AudioObjectPropertyAddress(mSelector: s, mScope: scope, mElement: kAudioObjectPropertyElementMain), size: UInt32 = 0
            guard AudioObjectGetPropertyDataSize(o, &a, 0, nil, &size) == noErr, size > 0 else { return [] }
            var v = [T](repeating: none, count: Int(size) / MemoryLayout<T>.stride)
            return AudioObjectGetPropertyData(o, &a, 0, nil, &size, &v) == noErr ? v : []
        }
        var a = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyTranslateUIDToDevice, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var uid = id as CFString, o = AudioObjectID(kAudioObjectUnknown), size = UInt32(MemoryLayout<AudioObjectID>.size)
        let e = withUnsafeMutablePointer(to: &uid) { AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, UInt32(MemoryLayout<CFString>.size), $0, &size, &o) }
        guard e == noErr, o != kAudioObjectUnknown else { return [] }
        let all = list(o, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, AudioObjectID(0)).flatMap { list($0, kAudioStreamPropertyAvailablePhysicalFormats, kAudioObjectPropertyScopeGlobal, AudioStreamRangedDescription()) }
            .filter { $0.mFormat.mFormatID == kAudioFormatLinearPCM && $0.mFormat.mChannelsPerFrame >= 2 }
        return [32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000].filter { r in   // convert.h's
            all.contains { f in f.mFormat.mSampleRate > 0 ? f.mFormat.mSampleRate == Double(r) : f.mSampleRateRange.mMinimum <= Double(r) && Double(r) <= f.mSampleRateRange.mMaximum }
        }
    }
    /// The one the user wants from this output, whatever the song has. 0: the song's own. A screen may say that it takes 44.1 kHz too, and then is silent. Nothing tells, so a screen starts with 48 kHz.
    static func rate(_ id: String) -> Int {
        let r = UserDefaults.standard.dictionary(forKey: "rates")?[id] as? Int ?? (all().first { $0.id == id }?.screen == true ? 48000 : 0), has = rates(id)
        return has.isEmpty || has.contains(r) || dsd(has).contains(r) ? r : 0
    }
    /// The DSD that fits through these rates as DoP. Whether the device knows DoP nobody says.
    static func dsd(_ rates: [Int]) -> [Int] { [64, 128, 256].filter { rates.contains($0 * 44100 / 16) || rates.contains($0 * 48000 / 16) } }
    /// DSD files go to this output as DoP, because the user says that it knows DoP; else they are converted to PCM.
    static func dop(_ id: String) -> Bool { (UserDefaults.standard.dictionary(forKey: "dop")?[id] as? Bool) == true }
    func dop(_ on: Bool) {
        one.withLock {
            guard let out else { return }
            var all = UserDefaults.standard.dictionary(forKey: "dop") ?? [:]
            all[out.id] = on; UserDefaults.standard.set(all, forKey: "dop")
            _ = talk("play dsd \(on ? "dop" : "auto")")
        }
    }
    /// DSD made by BAE's 7th-order modulator, not the 5th-order one.
    static var precise: Bool { UserDefaults.standard.bool(forKey: "precise") }
    func precise(_ on: Bool) { one.withLock { UserDefaults.standard.set(on, forKey: "precise"); _ = talk("play modulator \(on ? 7 : 5)") } }

    /// What is set by the time it is this call's turn counts, as with the volume.
    func crossfeed() { one.withLock { if let out { _ = talk(Feed.of(out.id).command) } } }
    /// An output's ETA Filter as the user switched it. Nil: never, so it is off (windows/eta_filter_load.h).
    static func filter(_ id: String) -> Bool? { UserDefaults.standard.object(forKey: "filter \(id)") as? Bool }
    func filter() { one.withLock { if let out { _ = talk("play filter \(Self.filter(out.id).map { $0 ? "on" : "off" } ?? "auto")") } } }
    /// The DSP switch is off, for this output or for "receiver": until something is turned on again, a lossy song plays as it is.
    static func off(_ id: String) -> Bool { UserDefaults.standard.bool(forKey: "dsp off \(id)") }
    static func off(_ id: String, _ off: Bool) { UserDefaults.standard.set(off, forKey: "dsp off \(id)") }
    func dither() { one.withLock { if let out { _ = talk("play dither \(Self.off(out.id) ? "off" : "auto")") } } }
    /// The rate the user chose for an output, without what a screen starts with.
    static func chosen(_ id: String) -> Int { UserDefaults.standard.dictionary(forKey: "rates")?[id] as? Int ?? 0 }
    /// Nil: none, as when the output was new.
    @MainActor static func choose(_ r: Int?, _ id: String) {
        var all = UserDefaults.standard.dictionary(forKey: "rates") ?? [:]
        all[id] = r; UserDefaults.standard.set(all, forKey: "rates")
    }
    func rate() { one.withLock { if let out { _ = talk("play only \(Self.rate(out.id))") } } }

    /// With Convert When Needed on: 0 to 100. What is set by the time it is this call's turn counts, so that the last one wins.
    func setVolume() { one.withLock { _ = talk("play volume \(loud)") } }
    private var loud: Int { UserDefaults.standard.object(forKey: "volume") == nil ? 100 : Int(UserDefaults.standard.double(forKey: "volume").rounded()) }

    struct State { var player: [String: Any]?, trouble = "", at = 0, volume = -1.0 }
    func state() -> State {
        one.withLock {
            guard let s = talk("status") else { return State(trouble: lost, at: lostAt) }
            if s["stuck"] as? Bool == true { lose("the device isn't responding. Unplug it and plug it in again. Then press play."); return State(trouble: lost, at: lostAt) }
            return State(player: (s["player"] as? [String: Any]).map { Self.asEtad($0, exact: s["exact"] as? Bool != false) }, trouble: s["trouble"] as? String ?? "", at: s["trouble_at"] as? Int ?? 0, volume: s["volume"] as? Double ?? -1)
        }
    }

    /// eta-send's `player` in etad's words: it counts from 0, and names formats otherwise.
    static func asEtad(_ p: [String: Any], exact: Bool) -> [String: Any] {
        var p = p
        p["index"] = (p["index"] as? Int ?? 0) + 1
        p["bit_perfect"] = exact
        p["format"] = ["S16": "16-bit", "S24_3": "24-bit packed", "S24_4": "24-bit", "S32": "32-bit", "DSD": "DSD"][p["format"] as? String ?? ""]   // "?" while it loads
        return p
    }

    // MARK: the second process; `one` is held

    private func launch() -> Bool {
        let p = Process(), i = Pipe(), o = Pipe()
        guard let out, let program else { return false }
        p.executableURL = program; p.arguments = ["--play-here", out.id]; p.standardInput = i; p.standardOutput = o
        guard (try? p.run()) != nil else { return false }
        (child, to, from, lost) = (p, dup(i.fileHandleForWriting.fileDescriptor), dup(o.fileHandleForReading.fileDescriptor), "")   // Pipe closes its own
        for f in [to, from] { _ = fcntl(f, F_SETFD, FD_CLOEXEC) }
        _ = fcntl(to, F_SETNOSIGPIPE, 1)
        return true
    }
    /// Its input ends, so it gives the device back and ends itself.
    private func drop() {
        guard let p = child else { return }
        close(to); close(from); child = nil
        for _ in 0..<200 where p.isRunning { usleep(10_000) }
        if p.isRunning { kill(p.processIdentifier, SIGKILL) }
    }
    private func lose(_ what: String) {
        if let p = child { kill(p.processIdentifier, SIGKILL) }
        drop()
        lost = "\(out?.name ?? "The output"): \(what)"; lostAt = Int(ProcessInfo.processInfo.systemUptime * 1000) + 1
    }
    /// Nil: it isn't there, or no longer. The driver isn't called on the thread that answers, so an answer that doesn't come means that the process is gone.
    private func talk(_ cmd: String, _ ms: Int32 = 2000) -> [String: Any]? {
        guard child != nil else { return nil }
        let bytes = Array((cmd + "\n").utf8)
        var sent = 0, got = Data(), buf = [UInt8](repeating: 0, count: 16384)
        while sent < bytes.count {
            let k = bytes[sent...].withUnsafeBytes { write(to, $0.baseAddress, $0.count) }
            if k <= 0 { lose("The music stopped because of a problem. Press play to try again."); return nil }
            sent += k
        }
        while got.last != 10 {
            var f = pollfd(fd: from, events: Int16(POLLIN), revents: 0)
            let k = poll(&f, 1, ms) > 0 ? read(from, &buf, buf.count) : 0
            if k <= 0 { lose("the device's driver stopped working. Press play to try again."); return nil }
            got.append(buf, count: k)
        }
        return (try? JSONSerialization.jsonObject(with: got)) as? [String: Any] ?? Etad.fail("no answer")
    }
}
