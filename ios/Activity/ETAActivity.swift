// The Live Activity: what plays, with its buttons, on the Lock Screen and in the Dynamic Island. SPDX-License-Identifier: MIT
import AppIntents
import SwiftUI
import WidgetKit

struct LockScreen: View {
    let s: Shown, old: Bool
    var body: some View {
        VStack(spacing: 10) {
            HStack(spacing: 12) {
                Cover(s: s, side: 56)
                Names(s: s)
                Spacer(minLength: 0)
                Buttons(s: s, size: 22)
            }
            Position(s: s, old: old)
        }.padding(16).foregroundStyle(.white)
    }
}

struct Cover: View {
    let s: Shown, side: Double
    var body: some View {
        ZStack {
            Rectangle().fill(.white.opacity(0.15))
            if let p = s.picture.flatMap(Picture.init(data:)) { Image(p).resizable().scaledToFill() } else { Image(systemName: "music.note").font(.system(size: side * 0.45)) }
        }.frame(width: side, height: side).clipped().accessibilityHidden(true)
    }
}

struct Names: View {
    let s: Shown
    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(s.title).font(.headline)
            Text(s.artist).font(.subheadline).opacity(0.75)
        }.lineLimit(1)
    }
}

struct Buttons: View {
    let s: Shown, size: Double
    var body: some View {
        HStack(spacing: 4) {
            one("previous", "backward.fill", "Previous", size)
            one(s.playing ? "pause" : "play", s.playing ? "pause.fill" : "play.fill", s.playing ? "Pause" : "Play", size * 1.4)
            one("next", "forward.fill", "Next", size)
        }
    }
    func one(_ key: String, _ image: String, _ name: String, _ size: Double) -> some View {
        Button(intent: PressIntent(key, s.source)) { Image(systemName: image).font(.system(size: size)).frame(width: 44, height: 44).contentShape(Rectangle()) }
            .buttonStyle(.plain).accessibilityLabel(name)
    }
}

/// Where the song is. Once it is over, or the Mac didn't answer, a way to ask again: iOS doesn't let the app listen in the background.
struct Position: View {
    let s: Shown, old: Bool
    var body: some View {
        if s.lost || old {
            Button(intent: PressIntent("refresh", s.source)) {
                Label(s.lost ? "Mac not found. Try again" : "Show what plays now", systemImage: "arrow.clockwise").font(.footnote.weight(.medium)).frame(maxWidth: .infinity, minHeight: 28).contentShape(Rectangle())
            }.buttonStyle(.plain)
        } else if s.of > 0 {
            if s.playing { ProgressView(timerInterval: s.start...s.start.addingTimeInterval(s.of), countsDown: false).tint(.white).font(.caption).monospacedDigit() }
            else { ProgressView(value: min(s.at, s.of), total: s.of).tint(.white) }
        }
    }
}

#if os(iOS)
typealias Picture = UIImage
extension Image { init(_ p: Picture) { self.init(uiImage: p) } }

@main struct ETAActivity: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: RemoteActivity.self) { c in
            LockScreen(s: c.state, old: c.isStale).activityBackgroundTint(tone(c.state.hue, 0.3)).activitySystemActionForegroundColor(.white)
        } dynamicIsland: { c in
            DynamicIsland {
                DynamicIslandExpandedRegion(.leading) { Cover(s: c.state, side: 52) }
                DynamicIslandExpandedRegion(.center) { Names(s: c.state).frame(maxWidth: .infinity, alignment: .leading) }
                DynamicIslandExpandedRegion(.bottom) { VStack(spacing: 6) { Position(s: c.state, old: c.isStale); Buttons(s: c.state, size: 24) } }
            } compactLeading: { Cover(s: c.state, side: 22)
            } compactTrailing: { Image(systemName: c.state.playing ? "waveform" : "pause.fill").foregroundStyle(tone(c.state.hue, 1)).accessibilityLabel(c.state.playing ? "Playing" : "Paused")
            } minimal: { Cover(s: c.state, side: 22) }
        }
    }
}
#endif
