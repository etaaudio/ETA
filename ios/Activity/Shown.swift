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

/// A button on the Lock Screen or in the Dynamic Island. iOS wakes the app for it, without opening it.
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

/// The one colour behind everything: `hue` is the album's; none is grey.
func tone(_ hue: Double?, _ brightness: Double) -> Color { Color(hue: hue ?? 0, saturation: hue == nil ? 0 : 0.75, brightness: brightness) }
