// Steers the Mac's Music app for the iPhone remote, with Apple's own scripting commands. SPDX-License-Identifier: MIT
//
// macOS asks once whether ETA Player may control Music. Music's sound goes to the Mac's sound output, not through ETA Player.
import AppKit
import CoreAudio
import ScriptingBridge

/// Music's own commands, as its scripting dictionary has them (`sdef /System/Applications/Music.app`).
@objc private protocol MusicCommands {
    func playpause()
    func pause()
    func nextTrack()
    func backTrack()
    func playOnce(_ once: Bool)
}

/// Call it from one queue only, not the main one: an answer can take a while.
final class MusicApp: @unchecked Sendable {
    static let id = "com.apple.Music"
    private lazy var app = SBApplication(bundleIdentifier: Self.id)

    var running: Bool { !NSRunningApplication.runningApplications(withBundleIdentifier: Self.id).isEmpty }   // asking Music itself would open it

    /// What it plays; nil while it is closed.
    func read() -> Playing? {
        guard running, let app else { return nil }
        guard let state = (app.value(forKey: "playerState") as? NSNumber)?.uint32Value, state != 0 else {
            return Playing(title: "Music doesn't answer", note: "On your Mac: System Settings > Privacy & Security > Automation, allow ETA Player to control Music")
        }
        var p = Playing(playing: state == 0x6b50_5350)   // 'kPSP'
        guard let t = app.value(forKey: "currentTrack") as? SBObject, let title = t.value(forKey: "name") as? String, !title.isEmpty else {
            p.title = p.playing ? "Apple Music" : "Nothing chosen"
            p.note = p.playing ? "Music doesn't say which song" : "Choose something in Music on your Mac"
            return p
        }
        p.title = title
        p.artist = t.value(forKey: "artist") as? String ?? ""
        p.album = t.value(forKey: "album") as? String ?? ""
        p.of = (t.value(forKey: "duration") as? NSNumber)?.doubleValue ?? 0
        p.at = (app.value(forKey: "playerPosition") as? NSNumber)?.doubleValue ?? 0
        p.cover = "m" + (t.value(forKey: "persistentID") as? String ?? "") + title
        let out = Self.output()
        p.note = out.eta ? "" : "Plays on \(out.name), not on ETA"
        p.toETA = !out.eta && Self.eta != nil
        return p
    }

    func cover() -> Data? {
        guard running, let t = app?.value(forKey: "currentTrack") as? SBObject,
              let a = (t.value(forKey: "artworks") as? SBElementArray)?.firstObject as? SBObject else { return nil }
        for key in ["rawData", "data"] {
            // For a streamed song Music gives no raw data, and the file itself inside a descriptor where its dictionary promises a picture.
            let v = a.value(forKey: key), d = v as? Data ?? (v as? NSAppleEventDescriptor)?.data ?? (v as? NSImage)?.tiffRepresentation
            if let d, !d.isEmpty { return d }
        }
        return nil
    }

    func press(_ k: Press.Key, at: Double?) {
        guard let app, running || k == .play else { return }
        let playing = read()?.playing ?? false
        switch k {
        case .play: if !playing { app.perform(#selector(MusicCommands.playpause)) }   // Music has no plain "resume"; it opens by itself
        case .pause: if playing { app.perform(#selector(MusicCommands.pause)) }
        case .next: app.perform(#selector(MusicCommands.nextTrack))
        case .previous: app.perform(#selector(MusicCommands.backTrack))   // the start of the song first, as everywhere
        case .seek: if let at, at.isFinite, at >= 0 { app.setValue(at, forKey: "playerPosition") }
        default: break
        }
    }

    // MARK: its playlists

    private var playlists: SBElementArray? { running ? app?.value(forKey: "playlists") as? SBElementArray : nil }
    /// One property of all of them with one question: one by one, a large library takes minutes.
    private func each<T>(_ a: SBElementArray, _ key: String) -> [T?] { ((a.value(forKey: key) as? NSArray) ?? []).map { $0 as? T } }
    private func tracks(_ list: String) -> SBElementArray? {
        guard let all = playlists, let i = (each(all, "persistentID") as [String?]).firstIndex(of: list) else { return nil }
        return (all.object(at: i) as? SBObject)?.value(forKey: "tracks") as? SBElementArray
    }

    /// The whole library first, then the playlists as Music has them, without its folders.
    func lists() -> [MusicList] {
        guard let a = playlists else { return [] }
        let ids: [String?] = each(a, "persistentID"), names: [String?] = each(a, "name"), kinds: [NSNumber?] = each(a, "specialKind")
        guard ids.count == names.count, ids.count == kinds.count else { return [] }
        let folder: UInt32 = 0x6b53_7046, library: UInt32 = 0x6b53_704c, music: UInt32 = 0x6b53_705a   // 'kSpF', 'kSpL', 'kSpZ'
        let hasLibrary = kinds.contains { $0?.uint32Value == library }
        let l = ids.indices.compactMap { i -> MusicList? in
            guard let id = ids[i], let name = names[i], let k = kinds[i]?.uint32Value, k != folder, k != music || !hasLibrary else { return nil }
            return MusicList(id: id, name: name, all: k == library || k == music)
        }
        return l.filter(\.all) + l.filter { !$0.all }
    }
    func songs(_ list: String) -> [Song] {
        guard let t = tracks(list) else { return [] }
        let ids: [String?] = each(t, "persistentID"), names: [String?] = each(t, "name"), artists: [String?] = each(t, "artist"), albums: [String?] = each(t, "album"), long: [NSNumber?] = each(t, "duration")
        guard names.count == ids.count, artists.count == ids.count, albums.count == ids.count, long.count == ids.count else { return [] }
        return ids.indices.map { Song(id: ids[$0] ?? "", title: names[$0] ?? "", artist: artists[$0] ?? "", format: albums[$0] ?? "", seconds: long[$0]?.doubleValue ?? 0, playable: ids[$0] != nil) }
    }
    /// This song of the list; Music goes on with the ones after it. `at`: its place, for a song that is in the list twice.
    func play(_ list: String, _ song: String, at: Int) {
        guard let t = tracks(list) else { return }
        let ids: [String?] = each(t, "persistentID")
        guard let i = ids.indices.contains(at) && ids[at] == song ? at : ids.firstIndex(of: song) else { return }
        _ = (t.object(at: i) as? SBObject)?.perform(#selector(MusicCommands.playOnce(_:)), with: nil)   // nil: no, not once
    }

    /// A song of Apple Music's shop by its number: Music shows its page. It has no command to play what isn't in the library.
    static func page(_ number: String, _ country: String) -> URL? {
        guard number.count < 20, let n = UInt64(number), country.count == 2, country.allSatisfy({ $0.isASCII && $0.isLetter }) else { return nil }
        return URL(string: "music://music.apple.com/\(country.lowercased())/song/\(n)")
    }

    /// ETA's own output, if it is installed.
    static var eta: AudioObjectID? {
        var a = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyTranslateUIDToDevice, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var uid = "com.etaaudio.device" as CFString, d = AudioObjectID(0), n = UInt32(MemoryLayout<AudioObjectID>.size)
        let e = withUnsafeMutablePointer(to: &uid) { AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, UInt32(MemoryLayout<CFString>.size), $0, &n, &d) }
        return e == noErr && d != 0 ? d : nil
    }
    /// The Mac's sound goes to ETA from now on.
    static func toETA() {
        guard var d = eta else { return }
        var a = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultOutputDevice, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        AudioObjectSetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, UInt32(MemoryLayout<AudioObjectID>.size), &d)
    }

    /// The Mac's sound output.
    static func output() -> (name: String, eta: Bool) {
        var a = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultOutputDevice, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var dev = AudioObjectID(0), n = UInt32(MemoryLayout<AudioObjectID>.size)
        guard AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &n, &dev) == noErr else { return ("another output", false) }
        let text = { (sel: AudioObjectPropertySelector) -> String? in
            var a = AudioObjectPropertyAddress(mSelector: sel, mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
            var s: Unmanaged<CFString>?, n = UInt32(MemoryLayout<Unmanaged<CFString>?>.size)
            return AudioObjectGetPropertyData(dev, &a, 0, nil, &n, &s) == noErr ? s?.takeRetainedValue() as String? : nil
        }
        return (text(kAudioObjectPropertyName) ?? "another output", text(kAudioDevicePropertyDeviceUID) == "com.etaaudio.device")
    }
}
