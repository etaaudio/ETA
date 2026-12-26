// Steers the Mac's Music app for the iPhone remote, with Apple's own scripting commands. SPDX-License-Identifier: MIT
//
// macOS asks once whether ETA Player may control Music. Music's sound goes to the Mac's sound output, not through ETA Player.
import AppKit
import CoreAudio
import ScriptingBridge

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
        p.note = out.eta ? "Not bit-perfect: macOS mixes it" : "Plays on \(out.name), not on ETA"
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
        case .play: if !playing { app.perform(Selector(("playpause"))) }   // Music has no plain "resume"; it opens by itself
        case .pause: if playing { app.perform(Selector(("pause"))) }
        case .next: app.perform(Selector(("nextTrack")))
        case .previous: app.perform(Selector(("backTrack")))   // the start of the song first, as everywhere
        case .seek: if let at, at.isFinite, at >= 0 { app.setValue(at, forKey: "playerPosition") }
        case .song, .receiver, .mode: break
        }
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
