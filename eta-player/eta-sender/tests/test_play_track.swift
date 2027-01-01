// The panel's card: its modes, its coloured line and its sample counts: make -C mac test-panel
import AppKit
@main struct TestPlayTrack {
    @MainActor static func main() {
        func ck(_ ok: Bool, line: Int = #line) { if !ok { fatalError("line \(line)") } }
        ck(EtaPanel.samples(20_000, 44_100) == 882 && EtaPanel.samples(20_000, 192_000) == 3840 && EtaPanel.samples(500_000, 768_000) == 384_000)
        func panel(_ st: [String: Any], _ seen: [(String, String, String)] = [], group: [[String: Any]]? = nil) -> EtaPanel {
            let p = Player()
            p.status = (["paired": true, "receiver": "Pi", "group": group as Any] as [String: Any]).merging(st) { $1 }
            p.peers = ["paired": ["id": "aa", "name": "Pi"], "seen": seen.map { ["id": $0.0, "name": $0.1, "status": $0.2] }]
            return EtaPanel(p: p)
        }
        // modes
        ck(PlayMode.of(buffer: 5_000, cycle: 500, min: 500, wifi: false) == .quick && PlayMode.of(buffer: 20_000, cycle: 500, min: 500, wifi: false) == .everyday && PlayMode.of(buffer: 500_000, cycle: 1_000, min: 500, wifi: false) == .smooth)
        ck(PlayMode.of(buffer: 20_000, cycle: 1_000, min: 500, wifi: false) == nil && PlayMode.of(buffer: 300_000, cycle: 4_000, min: 500, wifi: false) == nil)
        ck(PlayMode.quick.buffer(min: 10_000, wifi: false) == 10_000 && PlayMode.quick.buffer(min: 5_100, wifi: false) == 5_500 && PlayMode.of(buffer: 10_000, cycle: 500, min: 10_000, wifi: false) == .quick)
        ck(PlayMode.of(buffer: 20_000, cycle: 500, min: 20_000, wifi: false) == .everyday)
        ck(PlayMode.of(buffer: 200_000, cycle: 4_000, min: 500, wifi: true) == .everyday && PlayMode.of(buffer: 20_000, cycle: 500, min: 500, wifi: true) == nil && PlayMode.of(buffer: 500_000, cycle: 1_000, min: 500, wifi: true) == .smooth)
        // from any setting to any mode, and etad never refuses: a buffer holds two sends
        for from in [(500_000, 1_000), (20_000, 500), (5_000, 500), (300_000, 4_000), (500, 250), (1_000, 125), (8_000, 4_000)] {
            for m in PlayMode.allCases where m != .ahead {
                var (buf, cyc) = from, w = Want(buffer: m.buffer(min: 500, wifi: false), cycle: m.cycle(wifi: false), until: 0), sent = 0
                while let c = w.next(buf, cyc) {
                    sent += 1
                    if c.hasPrefix("cycle ") { cyc = Int(c.dropFirst(6))! } else { buf = Int(Double(c.dropFirst(10))! * 1000) }
                    ck(buf >= 2 * cyc && sent <= 2)
                }
                ck(PlayMode.of(buffer: buf, cycle: cyc, min: 500, wifi: false) == m)
            }
        }
        // songs sent ahead: Everyday's sizes and then "ahead on"; away from it, "ahead off" goes first. A sender that doesn't know it hears nothing of it
        func way(_ from: (Int, Int, Bool?), _ m: PlayMode) -> [String] {
            var (buf, cyc, on) = from, all: [String] = []
            let e = panel(["buffer_ms": Double(buf) / 1000, "buffer_min_ms": 0.5, "cycle_setting_us": cyc].merging(on.map { ["ahead": $0] } ?? [:]) { $1 })
            var w = e.want(for: m)
            while !w.done(buf, cyc, on), all.count < 9, let c = w.next(buf, cyc, on) {
                all.append(c)
                if c.hasPrefix("ahead ") { on = c == "ahead on" } else if c.hasPrefix("cycle ") { cyc = Int(c.dropFirst(6))! } else { buf = Int(Double(c.dropFirst(10))! * 1000) }
            }
            ck(w.done(buf, cyc, on) && e.mode(w) == m); return all
        }
        ck(way((500_000, 1_000, false), .ahead) == ["cycle 500", "rx buffer 20", "ahead on"] && way((20_000, 500, false), .ahead) == ["ahead on"])
        ck(way((20_000, 500, true), .smooth) == ["ahead off", "rx buffer 500", "cycle 1000"] && way((20_000, 500, true), .everyday) == ["ahead off"])
        ck(way((20_000, 500, nil), .smooth) == ["rx buffer 500", "cycle 1000"])
        ck(panel(["ahead": true, "buffer_ms": 48]).mode == .ahead && panel(["ahead": false, "buffer_ms": 20, "buffer_min_ms": 0.5]).mode == .everyday)
        ck(panel(["ahead_why": "no receiver"]).aheadWhy == "No receiver" && [0.4, 59.9, 60, 400].map(EtaPanel.long) == ["0 s", "59 s", "1 min", "6 min"])
        // what the real Pi played (at most a few gaps a minute) stays in the menus, what it didn't is left out
        for (b, c) in [(4000, 2000), (4000, 1000), (4000, 500), (4000, 125), (3000, 1000), (3000, 500), (3000, 125), (2000, 500), (2000, 250), (2000, 125), (1500, 250), (1500, 125), (5000, 500), (20000, 500)] { ck(EtaPanel.plays(b, c)) }
        for (b, c) in [(2000, 1000), (1500, 500), (1000, 500), (1000, 250), (1000, 125), (750, 250), (750, 125), (500, 250), (500, 125)] { ck(!EtaPanel.plays(b, c)) }
        // the circles' menus
        func say(_ c: [Choice]) -> [String] { c.map { ($0.on ? "*" : "") + $0.name + ": " + $0.command } }
        let pi = ("aa", "Pi", "paired"), den = ("bb", "Den", "available")
        ck(panel([:], [pi]).receiverChoices.isEmpty)
        ck(say(panel([:], [pi, den]).receiverChoices) == ["*Pi: group aa", "Den: group bb"])
        ck(panel([:], [pi, ("bb", "Den", "discovered"), ("cc", "X", "refused"), ("dd", "Y", "not answering")]).receiverChoices.isEmpty)
        ck(say(panel([:], [pi, ("0a:0b:0c:0d:0e:0f", "Old", "available")]).receiverChoices).last == "Old: group Old")   // known by address only: by name
        let two = [["id": "aa", "name": "Pi", "select": "aa"], ["id": "bb", "name": "Den", "select": "bb"]]
        ck(say(panel([:], [pi, den], group: two).receiverChoices) == ["*Pi: group aa", "*Den: group bb"])
        ck(panel(["update": ["state": "sending"]], [pi, den]).receiverChoices.isEmpty && !panel(["update": ["state": "done"]], [pi, den]).receiverChoices.isEmpty)
        func out(_ id: String, _ name: String, _ on: Bool) -> [String: Any] { ["id": id, "name": name, "current": on, "leader": on] }
        let eitr = out("interrupts/s:9,memory:87.1MB", "Eitr 2", true), counts = [out("cpu1:preempt:3", "interrupts/s by source", false), out("x", "interrupts/s:7", false)]
        ck(panel(["rx_outputs": [eitr] + counts]).dacChoices.isEmpty)       // the counts are no DACs, though the DAC's id looks like one
        ck(say(panel(["rx_outputs": [eitr] + counts + [out("usb2", "Bifrost", false)]]).dacChoices) == ["*Eitr 2: rx output interrupts/s:9,memory:87.1MB", "Bifrost: rx output usb2"])
        ck(panel(["paired": false, "rx_outputs": [eitr, out("usb2", "Bifrost", false)]]).dacChoices.isEmpty)
        // the Pi's own counts
        func read(_ id: String) -> [String] { panel(["rx_outputs": [out(id, "Eitr 2", true)] + counts]).counts.map { "\($0.name): \($0.value)" } }
        ck(read("interrupts/s:9,memory:87.1MB,programs:2,cores:5+1+0+1") == ["Interrupts: 9 a second", "Programs: 2"])
        ck(read("hw:1,0").isEmpty && panel([:]).counts.isEmpty)
        // the experts' tiles
        func tile(_ st: [String: Any], _ i: Int) -> String { let r = panel(st).tiles[i]; return "\(r.value)|\(r.note)|\(r.kind)" }
        ck(tile(["rx": ["gaps": 1, "underruns": 0]], 0) == "1|1 gap, 0 empty, 0 late|bad" && tile([:], 0) == "None|0 gaps, 0 empty, 0 late|good")
        ck(tile(["ppm": -500.0], 1) == "-500.0 ppm|Differs from the DAC|bad" && tile(["ppm": -23.4], 1) == "-23.4 ppm|Matches the DAC|good" && tile([:], 1).hasSuffix("ready"))
        ck(tile(["stored_s": 400.0, "buffer_ms": 20], 2) == "6 min|Songs sent ahead|ready")
        ck(tile(["level_ms": 19.8, "buffer_ms": 20], 2) == "19.8 ms|of 20 ms|ready" && tile([:], 2).hasPrefix("—"))
        ck(tile(["level_ms": 19.8, "buffer_ms": 20, "rate": 44_100], 2) == "19.8 ms|of 20 ms, 882 samples|ready")
        // stored songs have no sends to show, compare or warn about; other sound in that mode has
        ck(panel(["ahead": true]).songs && panel(["ahead": true, "stored_s": 57.0, "level_ms": 0.0]).songs && !panel(["ahead": true, "level_ms": 20.0]).songs && !panel(["ahead": false]).songs)
        let tight = Fit(buffer: 3_000, cycle: 2_000, usb: 125)
        ck(PathPicture(fit: tight, level: 0).problem != nil && PathPicture(fit: tight, level: 0, songs: true).problem == nil)
        ck(PathPicture(fit: tight, level: 0, songs: true).window == 500 && PathPicture(fit: tight, level: 0).window == tight.window)
        // the USB cycle's menu: up to half the buffer, and none where the receiver offers none
        func usb(_ ms: Double, _ auto: Bool, buffer: Double) -> [String] {
            let x = panel(["usb_block_ms": ms, "usb_block_auto": auto, "buffer_ms": buffer]); return x.usbRows.map { "\($0.name): \(x.usbCommand($0.us))" }
        }
        ck(usb(2, true, buffer: 20) == ["Automatic (now 2 ms): rx usb auto", "0.125 ms: rx usb 0.125", "0.25 ms: rx usb 0.25", "0.5 ms: rx usb 0.5", "1 ms: rx usb 1", "2 ms: rx usb 2"])
        ck(usb(0.125, false, buffer: 0.5) == ["Automatic: rx usb auto", "0.125 ms: rx usb 0.125", "0.25 ms: rx usb 0.25"])
        func fits(_ buffer: Double, _ cycle: Int, usb: Double = 1, auto: Bool = true) -> EtaPanel {
            panel(["buffer_ms": buffer, "buffer_min_ms": 0.5, "cycle_setting_us": cycle, "usb_block_ms": usb, "usb_block_auto": auto, "usb_block_max_ms": 10.0])
        }
        ck(fits(3, 500).cycleRows.map(\.0) == [125, 250, 500, 1000] && fits(3, 2000).cycleRows.map(\.0) == [125, 250, 500, 1000, 2000])
        ck(fits(20, 500).cycleRows.map(\.0) == [125, 250, 500, 1000, 2000, 4000])
        // whatever is picked from the menus of settings that fit, fits
        for b in EtaPanel.buffers.map(\.0) { for c in EtaPanel.cycles.map(\.0) where 2 * c <= b && b % c == 0 { for u in [0, 125, 250, 500, 1000, 2000, 5000, 10_000] where 2 * u <= b && (u == 0 || b % u == 0) {
            let e = fits(Double(b) / 1000, c, usb: Double(u == 0 ? 125 : u) / 1000, auto: u == 0)
            func good(_ b: Int, _ c: Int, _ u: Int) -> Bool { let f = Fit(buffer: b, cycle: c, usb: 2 * u > b ? 0 : u); return !f.networkBad && !f.usbBad && b % c == 0 && (f.usb == 0 || b % f.usb == 0) }
            ck(e.bufferRows.allSatisfy { good($0.0, c, u) } && e.cycleRows.allSatisfy { good(b, $0.0, u) } && e.usbRows.allSatisfy { good(b, c, $0.us) })
        } } }
        func most(_ ms: Double, buffer: Double) -> String { panel(["usb_block_ms": 2.0, "usb_block_auto": true, "usb_block_max_ms": ms, "buffer_ms": buffer]).usbRows.last!.name }
        ck(most(10, buffer: 20) == "10 ms" && most(10, buffer: 15) == "5 ms" && most(5, buffer: 20) == "5 ms" && most(5, buffer: 10) == "5 ms" && most(5, buffer: 8) == "2 ms" && most(2, buffer: 20) == "2 ms")
        ck(usb(0, false, buffer: 20).isEmpty && panel([:]).usbRows.isEmpty)
        // the picture of network, memory and USB
        // the slider: dropped past the middle, the knob goes to the next name, and never past the ends
        ck([-50, 0, 49, 51, 149, 151, 900].map { ModeSlider.at($0, 100, [.quick, .everyday, .smooth]) } == [.quick, .quick, .quick, .everyday, .everyday, .smooth, .smooth])
        ck(ModeSlider.at(900, 100, PlayMode.allCases) == .ahead)
        ck(ModeSlider.at(0, 0, PlayMode.allCases) == .quick && ModeSlider.at(.nan, .nan, [.everyday, .smooth]) == .everyday)
        ck(PlayMode.allCases.map(\.name) == ["Quick", "Everyday", "Smooth", "Stored"])
        ck(PlayMode.allCases.allSatisfy { NSImage(systemSymbolName: $0.icon, accessibilityDescription: nil) != nil })   // a misspelt symbol shows nothing
        // the picture: a few pieces
        ck(Fit(buffer: 20_000, cycle: 500, usb: 1000).window == 4_000 && Fit(buffer: 3_000, cycle: 500, usb: 1000).window == 3_000 && Fit(buffer: 20_000, cycle: 500, usb: 0).window == 2_000 && Fit(buffer: 20_000, cycle: 4000, usb: 125).window == 4_000)
        ck([(500, 1000), (1000, 1000), (4000, 500), (500, 0)].map { Fit(buffer: 20_000, cycle: $0.0, usb: $0.1).ratio } == ["2 sends make 1 USB piece", "1 send makes 1 USB piece", "1 send makes 8 USB pieces", "These settings fit together"])
        func clash(_ b: Int, _ c: Int, _ u: Int) -> String { (Fit(buffer: b, cycle: c, usb: u).problem ?? "fits").components(separatedBy: ".")[0] }
        ck(clash(20_000, 500, 2_000) == "fits" && clash(5_000, 500, 125) == "fits" && clash(500_000, 1_000, 0) == "fits")
        ck(clash(6_000, 4_000, 125).hasPrefix("Each send") && clash(3_000, 500, 2_000).hasPrefix("Each USB piece") && clash(3_000, 500, 125).hasPrefix("The buffer is very small"))
        ck(clash(5_000, 2_000, 125).hasPrefix("The sends") && clash(5_000, 500, 2_000).hasPrefix("The USB pieces"))
        for b in EtaPanel.buffers.map(\.0) { for c in EtaPanel.cycles.map(\.0) { for u in [0, 125, 250, 500, 1_000, 2_000] {
            let f = Fit(buffer: b, cycle: c, usb: u); ck(f.window > 0 && f.window <= b && f.window / min(c, u > 0 ? u : c) <= 32)
        } } }
        // dropouts: not the start; amber for 30 s; a new setting starts afresh
        var d = Dropouts()
        for s in 0...10 { d.update(key: "a", playing: true, count: 7, now: Double(s)) }
        ck(d.recent(10) == nil)
        d.update(key: "a", playing: true, count: 8, now: 11); ck(d.recent(11) == true && d.recent(40) == true && d.recent(42) == false)
        d.update(key: "b", playing: true, count: 8, now: 43); ck(d.recent(43) == nil)
        d.update(key: "b", playing: true, count: 9, now: 44); d.update(key: "b", playing: true, count: 9, now: 47); ck(d.recent(47) == nil)
        d.update(key: "b", playing: true, count: 10, now: 48); ck(d.recent(48) == true)
        d.update(key: "b", playing: false, count: 0, now: 49); ck(d.recent(49) == nil)
        // the coloured line
        func t(_ st: [String: Any], _ recent: Bool? = nil, wifi: Bool? = true, smooth: Bool = false) -> String {
            let x = Tell.of(["ok": true, "paired": true].merging(st) { $1 }, recent: recent, wifi: wifi, smooth: smooth); return "\(x.kind) \(x.title): \(x.text)"
        }
        let play: [String: Any] = ["state": "STREAMING", "rx": ["output_running": true]]
        ck(t(play) == "good Playing well: No dropouts" && t(play, false) == "good Playing well: No new dropouts")
        ck(t(play, true) == "bad The sound dropped out: Try Smooth, or use a network cable")
        // the headline only shows when there is something to do
        let q = { (st: [String: Any], recent: Bool?) in Tell.of(["ok": true, "paired": true].merging(st) { $1 }, recent: recent, wifi: true, smooth: false).quiet }
        ck(q(play, nil) && q(play, false) && q([:], nil) && !q(play, true) && !q(["paired": false], nil) && !q(["state": "FAULT"], nil))
        ck(t(play, true, wifi: false) == "bad The sound dropped out: Try Smooth" && t(play, true, smooth: true) == "bad The sound dropped out: Use a network cable")
        ck(t(play, true, wifi: false, smooth: true) == "bad The sound dropped out: The network may be busy" && t(play, true, wifi: nil, smooth: true).hasSuffix("busy"))
        let lost = { (st: [String: Any]) in Tell.of(["ok": true, "paired": true].merging(st) { $1 }, recent: nil, wifi: true, smooth: false).lost }   // what comes after the receiver is grey
        ck(lost(["state": "FAULT"]) && lost(["state": "DISCOVERING"]) && lost(["paired": false]) && !lost(play) && !lost(["state": "READY"]))
        ck(t(["state": "READY"]) == "ready Ready: Press play" && t(["state": "FAULT"]).hasPrefix("bad The receiver isn't responding") && t(["paired": false]).hasPrefix("ready No receiver"))
        ck(t(["state": "FAULT", "update": ["state": "restarting"]]).hasPrefix("ready Updating") && t(["state": "READY", "update": ["state": "done"]]).hasPrefix("ready Ready"))
        ck(t(["state": "STREAMING"]).hasPrefix("ready Starting") && t(["ok": false, "error": "x"]) == "bad ETA isn't running: x" && t(["sender_mode": "standby"]).hasPrefix("ready Standby"))
        print("ok   the receiver card: modes, dropouts, what it says")
    }
}
