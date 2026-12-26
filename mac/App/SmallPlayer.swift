// The small player: a little window over the other programs, in place of the large one. SPDX-License-Identifier: MIT
import SwiftUI

/// Card: the cover with everything below it. Folded: only the cover, the rest with the mouse over it.
final class SmallPlayer: NSObject, NSWindowDelegate {
    static let shared = SmallPlayer()
    weak var p: Player?
    private var small: NSWindow?, large: NSWindow?
    static func size(_ folded: Bool) -> NSSize { folded ? NSSize(width: 220, height: 220) : NSSize(width: 260, height: 392) }

    var shown: Bool { small != nil }

    func show() {
        guard small == nil, let p else { return }
        large = NSApp.windows.first { $0.isVisible && $0.canBecomeMain }
        let folded = UserDefaults.standard.bool(forKey: "smallPlayerFolded")
        let w = NSWindow(contentRect: NSRect(origin: .zero, size: Self.size(folded)), styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView], backing: .buffered, defer: false)
        w.title = "ETA Player"; w.titleVisibility = .hidden; w.titlebarAppearsTransparent = true
        w.isReleasedWhenClosed = false; w.level = .floating; w.delegate = self; w.isRestorable = false; w.isExcludedFromWindowsMenu = true
        let v = NSHostingView(rootView: SmallView(p: p)); v.sizingOptions = []; v.safeAreaRegions = []
        let box = NSView(frame: NSRect(origin: .zero, size: Self.size(folded))); v.frame = box.bounds; v.autoresizingMask = [.width, .height]; box.addSubview(v)
        w.contentView = box   // not v itself: as the window's content it would add room for a title
        // Resizable only so that the green button works: it brings back the large window. The size is fixed.
        w.collectionBehavior = [.fullScreenNone]
        if let z = w.standardWindowButton(.zoomButton) { z.target = self; z.action = #selector(back) }
        fix(w, Self.size(folded))
        w.setFrame(NSRect(origin: .zero, size: Self.size(folded)), display: false)
        w.center()
        if let at = UserDefaults.standard.string(forKey: "smallPlayerAt") { w.setFrameTopLeftPoint(NSPointFromString(at)) }
        if !NSScreen.screens.contains(where: { $0.visibleFrame.contains(NSRect(origin: w.frame.origin, size: w.frame.size)) }) { w.center() }   // that display is gone
        small = w
        lights(!folded)
        w.makeKeyAndOrderFront(nil)
        large?.orderOut(nil)
    }

    @objc func back() { small?.close() }

    /// Closed in any way: the large window is there again.
    func windowWillClose(_ n: Notification) {
        guard let w = small else { return }
        UserDefaults.standard.set(NSStringFromPoint(NSPoint(x: w.frame.minX, y: w.frame.maxY)), forKey: "smallPlayerAt")
        small = nil
        large?.makeKeyAndOrderFront(nil); large = nil
    }

    /// The other size; the upper left corner stays where it is.
    func fold(_ on: Bool) {
        guard let w = small else { return }
        let s = Self.size(on)
        w.minSize = Self.size(true); w.maxSize = Self.size(false)
        w.setFrame(NSRect(x: w.frame.minX, y: w.frame.maxY - s.height, width: s.width, height: s.height), display: true, animate: !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion)
        fix(w, s)
    }

    private func fix(_ w: NSWindow, _ s: NSSize) { w.minSize = s; w.maxSize = s }

    /// The window's three buttons.
    func lights(_ on: Bool) { for b in [NSWindow.ButtonType.closeButton, .miniaturizeButton, .zoomButton] { small?.standardWindowButton(b)?.isHidden = !on } }
}

struct SmallView: View {
    @ObservedObject var p: Player
    @AppStorage("smallPlayerFolded") private var folded = false
    @AppStorage("albumArt") private var art = true
    @State private var over = false
    @State private var scrub: Double?
    @Environment(\.accessibilityVoiceOverEnabled) private var spoken

    private var track: Track? { p.currentRow.flatMap { p.tracks.indices.contains($0) ? p.tracks[$0] : nil } }
    private var at: Double { scrub ?? p.player?["position_s"] as? Double ?? 0 }
    private var length: Double { p.player?["duration_s"] as? Double ?? 0 }

    var body: some View {
        let side = SmallPlayer.size(folded).width, seen = over || spoken
        VStack(spacing: 0) {
            CoverView(url: art ? track?.url : nil, side: side).modifier(Moves())
                .overlay { if folded, seen { all.environment(\.colorScheme, .dark) } }
                .overlay(alignment: .topTrailing) { if seen { change.padding(6) } }
            if !folded {
                VStack(spacing: 10) {
                    names
                    VStack(spacing: 0) {
                        line
                        HStack { Text(mmss(at)); Spacer(); Text(mmss(length)) }.font(.caption2).monospacedDigit().foregroundStyle(.secondary).overlay { path }
                    }
                    keys(18, 30)
                }.padding(.horizontal, 18).padding(.top, 11)
                Spacer(minLength: 0)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .background { Wash(url: art ? track?.url : nil) }
        .ignoresSafeArea()
        .onHover { over = $0 }
        .onChange(of: seen || !folded, initial: true) { SmallPlayer.shared.lights($1) }
    }

    /// Folded: everything on the darkened cover.
    var all: some View {
        ZStack {
            Color.black.opacity(0.55).modifier(Moves())
            keys(22, 26)
            VStack(spacing: 4) { path.padding(.top, 5).padding(.leading, 30); Spacer(); names; line }.padding(.horizontal, 13).padding(.bottom, 5)
        }.foregroundStyle(.white)
    }

    var names: some View {
        VStack(spacing: 1) {
            Text(track?.title ?? p.player?["track"] as? String ?? "Not Playing").fontWeight(.semibold)
            Text([track?.artist, track?.album].compactMap { $0 }.filter { !$0.isEmpty }.joined(separator: " — ")).font(.callout).opacity(0.75)
        }.lineLimit(1).allowsHitTesting(false)
    }

    var line: some View {
        Line(at: at, of: length) { s, done in
            scrub = s
            if done { p.run("play seek \(s)"); DispatchQueue.main.asyncAfter(deadline: .now() + 1) { scrub = nil } }   // until the new position arrives
        }.disabled(p.player == nil || length <= 0)
    }

    /// Mac, receiver, DAC. A click: the large window, where their settings are.
    var path: some View { EtaPanel(p: p, pill: { SmallPlayer.shared.back() }).scaleEffect(0.72).frame(width: 100, height: 18) }

    var change: some View {
        Button { folded.toggle(); SmallPlayer.shared.fold(folded) } label: {
            Image(systemName: folded ? "chevron.down" : "chevron.up").font(.system(size: 10, weight: .bold)).foregroundStyle(.white)
                .frame(width: 20, height: 20).background(.black.opacity(0.45), in: Circle()).contentShape(Circle())
        }.buttonStyle(.plain).help(folded ? "Show the player below the cover" : "Only the cover").accessibilityLabel(folded ? "Show Player" : "Only the Cover")
    }

    func keys(_ size: CGFloat, _ gap: CGFloat) -> some View {
        HStack(spacing: gap) {
            Button { p.run("play prev") } label: { Label("Previous", systemImage: "backward.fill") }
            Button { p.playPause(selected: nil) } label: {
                (p.player != nil && !p.paused ? Label("Pause", systemImage: "pause.fill") : Label("Play", systemImage: "play.fill")).font(.system(size: size * 1.35)).frame(width: size * 1.5)
            }.keyboardShortcut(.space, modifiers: [])
            Button { p.run("play next") } label: { Label("Next", systemImage: "forward.fill") }
        }.font(.system(size: size)).labelStyle(.iconOnly).buttonStyle(.plain).frame(height: size * 1.6)
    }
}

/// The window moves with it. Before macOS 15 only by its upper edge.
struct Moves: ViewModifier {
    func body(content: Content) -> some View { if #available(macOS 15, *) { content.gesture(WindowDragGesture()).allowsWindowActivationEvents(true) } else { content } }
}
