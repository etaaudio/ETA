// What the Live Activity shows, and what its buttons do. Compiled into the app and the activity. SPDX-License-Identifier: MIT
import AppIntents
import SwiftUI
#if os(iOS)
import ActivityKit

struct RemoteActivity: ActivityAttributes { typealias ContentState = Shown }
#endif

/// iOS takes 4 KB at most, so the picture is a small one.
struct Shown: Codable, Hashable {
    var source = "files", playing = false, title = "", artist = ""
    var start = Date(), of = 0.0, at = 0.0     // while it plays the clock runs on from `start`; paused it stands at `at`
    var picture: Data?, hue: Double?
    var lost = false                           // the last press didn't reach the Mac

    /// The same but for the clock's jitter: no need to draw again.
    func same(_ o: Shown) -> Bool {
        guard playing ? abs(start.timeIntervalSince(o.start)) < 2 : abs(at - o.at) < 2 else { return false }
        var o = o
        o.start = start; o.at = at
        return o == self
    }
}

/// A button on the Lock Screen. iOS wakes the app for it, without opening it.
struct PressIntent {
    @Parameter(title: "Button") var key: String
    @Parameter(title: "Music from") var source: String
    static var title: LocalizedStringResource = "Remote Button"
    static var isDiscoverable = false
    @MainActor static var steer: (String, String) async -> Void = { _, _ in }   // the app fills it in
    init() {}
    init(_ key: String, _ source: String) { self.key = key; self.source = source }
    @MainActor func perform() async throws -> some IntentResult { await Self.steer(key, source); return .result() }
}
#if os(iOS)
extension PressIntent: LiveActivityIntent {}
#else
extension PressIntent: AppIntent {}
#endif

/// Siri talks to the same session as the buttons. Output is spoken, not changed.
struct WhatPlayingIntent: AppIntent {
    static var title: LocalizedStringResource = "What is playing in ETA"
    static var isDiscoverable = true
    @MainActor func perform() async throws -> some IntentResult & ProvidesDialog {
        await PressIntent.steer("what", "files")
        let line = Mac.shared.said ?? [Mac.shared.now.files.title, Mac.shared.now.files.artist].filter { !$0.isEmpty }.joined(separator: ", ")
        return .result(dialog: IntentDialog(stringLiteral: line.isEmpty ? "Nothing is playing in ETA." : line))
    }
}

struct WhichOutputIntent: AppIntent {
    static var title: LocalizedStringResource = "Which output in ETA"
    static var isDiscoverable = true
    @MainActor func perform() async throws -> some IntentResult & ProvidesDialog {
        let name = Mac.shared.outputName
        return .result(dialog: IntentDialog(stringLiteral: name.isEmpty ? "ETA output" : name))
    }
}

struct PlayETAIntent: AppIntent {
    static var title: LocalizedStringResource = "Play in ETA"
    static var isDiscoverable = true
    @MainActor func perform() async throws -> some IntentResult { await PressIntent.steer("play", "files"); return .result() }
}

struct PauseETAIntent: AppIntent {
    static var title: LocalizedStringResource = "Pause in ETA"
    static var isDiscoverable = true
    @MainActor func perform() async throws -> some IntentResult { await PressIntent.steer("pause", "files"); return .result() }
}

struct StopETAIntent: AppIntent {
    static var title: LocalizedStringResource = "Stop in ETA"
    static var isDiscoverable = true
    @MainActor func perform() async throws -> some IntentResult { await PressIntent.steer("stop", "files"); return .result() }
}

struct ETAShortcuts: AppShortcutsProvider {
    static var appShortcuts: [AppShortcut] {
        AppShortcut(intent: PlayETAIntent(), phrases: ["Play in \(.applicationName)", "Play ETA"], shortTitle: "Play", systemImageName: "play.fill")
        AppShortcut(intent: PauseETAIntent(), phrases: ["Pause in \(.applicationName)", "Pause ETA"], shortTitle: "Pause", systemImageName: "pause.fill")
        AppShortcut(intent: StopETAIntent(), phrases: ["Stop in \(.applicationName)", "Stop ETA"], shortTitle: "Stop", systemImageName: "stop.fill")
        AppShortcut(intent: WhatPlayingIntent(), phrases: ["What is playing in \(.applicationName)", "What's playing in ETA"], shortTitle: "Now Playing", systemImageName: "music.note")
        AppShortcut(intent: WhichOutputIntent(), phrases: ["Which output in \(.applicationName)", "What output is ETA using"], shortTitle: "Output", systemImageName: "hifispeaker.fill")
    }
}

/// The one colour behind everything: `hue` is the album's; none is grey.
func tone(_ hue: Double?, _ brightness: Double) -> Color { Color(hue: hue ?? 0, saturation: hue == nil ? 0 : 0.75, brightness: brightness) }
