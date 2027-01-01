// ETA's settings and status panel, for ETA Player and BAE Player. SPDX-License-Identifier: MIT
//
// The app brings a `Player` (tests/panel_stub.swift is the smallest one): etad's status, peers and interfaces as
// it answers them on its status socket, and run(_:), which sends it a command (eta-protocol/docs/status-socket.md).
import SwiftUI

/// eta-tui's sender view and settings: a simple card, and the rest for experts folded away.
struct EtaPanel: View {
    @ObservedObject var p: Player
    var pairedRow: ((_ name: String, _ caption: String, _ toggle: AnyView) -> AnyView)?   // the app's own row for the paired receiver (ETA Player: with its update)
    var pill: (() -> Void)?   // only the three icons, small, for a toolbar; a click calls this
    var over: Binding<Bool>?   // whether the mouse is over them
    var tag = false   // only their names, on glass
    var sidebar = false   // laid out like the sidebar of Apple's own apps: no boxes, small headings, rows with an icon, the details at the bottom
    @State private var confirmUnpair = false
    @State private var otherDacs = false   // the receiver's unused DACs, folded away
    @State private var details = false     // for experts, folded away
    @State private var drops = Dropouts()
    @AppStorage("receiverReadings") private var readings = false   // off until asked for: the Pi's own counts

    /// The mode picked, until the receiver holds it: etad refuses a buffer under two sends, so what makes room goes first. Given up after 8 s.
    @State private var want: Want?

    static let cycles: [(Int, String)] = [(125, "125 µs: for small buffers"), (250, "250 µs: steadiest on cable"), (500, "500 µs: default"), (1000, "1 ms"),
                                          (2000, "2 ms: less work for the Mac"), (3000, "3 ms"), (4000, "4 ms: Wi-Fi")]
    /// us; those the receiver can't do are left out: under 10 ms they show only when the receiver offers them (eta-tui's BUFFERS)
    static let buffers: [(Int, String)] = [(1_500, "1.5 ms: may click"), (2_000, "2 ms: may click"),
                                           (3_000, "3 ms: may click"), (4_000, "4 ms: may click"), (5_000, "5 ms: may click"), (6_000, "6 ms: may click"),
                                           (10_000, "10 ms: for real-time receivers"), (12_000, "12 ms"), (20_000, "20 ms"),
                                           (24_000, "24 ms"), (30_000, "30 ms: cable, quiet network"), (48_000, "48 ms"),
                                           (50_000, "50 ms: default"), (96_000, "96 ms"), (100_000, "100 ms: busy network"), (150_000, "150 ms"),
                                           (200_000, "200 ms: Wi-Fi"), (300_000, "300 ms: weak Wi-Fi"), (500_000, "500 ms: most reliable")]
    /// Pairs that had thousands of gaps a minute from a Mac to a Pi 4, on one direct cable: the menus leave them out.
    nonisolated static func plays(_ buffer: Int, _ cycle: Int) -> Bool { buffer > 1_000 && (buffer > 2_000 || 4 * cycle <= buffer) }
    var bufferUs: Int { Int(((n("buffer_ms") ?? 50) * 1000).rounded()) }
    var cycleUs: Int { p.status["cycle_setting_us"] as? Int ?? 500 }
    var minUs: Int { Int(((n("buffer_min_ms") ?? 10) * 1000).rounded()) }
    /// The mode that plays, or the one just picked; nil: the user's own values.
    var mode: PlayMode? { mode(want) }
    func mode(_ w: Want?) -> PlayMode? {
        (w == nil ? ahead : w?.ahead) == true ? .ahead : PlayMode.of(buffer: w?.buffer ?? bufferUs, cycle: w?.cycle ?? cycleUs, min: minUs, wifi: wifi == true)
    }
    /// Whole songs are sent ahead (SPEC 10.4); nil: a sender that can't, and Ahead isn't among the modes.
    var ahead: Bool? { p.status["ahead"] as? Bool }
    /// Why Ahead can't be used now.
    var aheadWhy: String? { (p.status["ahead_why"] as? String).map { $0.prefix(1).uppercased() + $0.dropFirst() } }
    /// Whole songs go over, not sends. Other sound plays the ordinary way in this mode too, and then has a level.
    var songs: Bool { mode == .ahead && (n("level_ms") ?? 0) == 0 }
    /// Seconds of songs in the receiver's memory.
    var stored: Double { n("stored_s") ?? 0 }
    static func long(_ s: Double) -> String { s < 60 ? "\(Int(s)) s" : "\(Int(s / 60)) min" }
    func want(for m: PlayMode) -> Want {
        Want(buffer: m.buffer(min: minUs, wifi: wifi == true), cycle: m.cycle(wifi: wifi == true), ahead: ahead.map { _ in m == .ahead }, until: ProcessInfo.processInfo.systemUptime + 8)
    }
    func pick(_ m: PlayMode) {
        want = want(for: m)
        pursue(bufferUs, cycleUs, ahead)
    }
    func pursue(_ buffer: Int, _ cycle: Int, _ ahead: Bool?) {
        guard var w = want else { return }
        if w.done(buffer, cycle, ahead) { want = nil; return }
        if let cmd = w.next(buffer, cycle, ahead) { p.run(cmd) }
        want = w
    }
    var bufferRows: [(Int, String)] {
        let min = Swift.max(Int(((n("buffer_min_ms") ?? 10) * 1000).rounded()), 2 * (p.status["cycle_setting_us"] as? Int ?? 500))
        // Only what fits the other choices: whole sends and whole USB pieces. A buffer under two pieces makes USB automatic again.
        let usb = usbAuto ? 0 : usbUs
        let rows = Self.buffers.filter { ($0.0 >= min && $0.0 % cycleUs == 0 && Self.plays($0.0, cycleUs) && (usb == 0 || 2 * usb > $0.0 || $0.0 % usb == 0)) || $0.0 == bufferUs }
        return rows.contains { $0.0 == bufferUs } ? rows : (rows + [(bufferUs, String(format: "%g ms", Double(bufferUs) / 1000))]).sorted { $0.0 < $1.0 }
    }
    /// Frames in that time, to the nearest one (eta-tui's `samples`).
    nonisolated static func samples(_ us: Int, _ rate: Int) -> Int { (us * rate + 500_000) / 1_000_000 }
    /// The rate the sizes are counted at: what plays, or what the sender is set to while nothing does. None for a DSD file: its bits aren't samples of that kind.
    var rate: Int? {
        if ((p.status["player"] as? [String: Any])?["dsd_rate"] as? Int ?? 0) > 0 { return nil }
        return (p.status["rate"] as? Int).flatMap { $0 > 0 ? $0 : nil }
    }
    func size(_ us: Int, _ name: String) -> String { rate.map { "\(name)  (\(Self.samples(us, $0)) samples)" } ?? name }

    func s(_ k: String) -> String { p.status[k].map { "\($0)" } ?? "—" }
    func n(_ k: String) -> Double? { p.status[k] as? Double ?? (p.status[k] as? Int).map(Double.init) }
    var rx: [String: Any] { p.status["rx"] as? [String: Any] ?? [:] }

    /// Over the air from here: nil while the path isn't known.
    var wifi: Bool? {
        (p.interfaces["interfaces"] as? [[String: Any]] ?? []).first { $0["name"] as? String == p.status["interface"] as? String }.map { $0["kind"] as? String == "wifi" }
    }
    var tell: Tell {
        Tell.of(p.status, recent: drops.recent(ProcessInfo.processInfo.systemUptime), wifi: wifi, smooth: mode == .smooth || mode == .ahead)
    }

    /// Revision 1.9: the group's members (status "group"), null for one receiver.
    var members: [[String: Any]] { p.status["group"] as? [[String: Any]] ?? [] }
    /// A selector for `group`: the DEVICE_ID, or the name for a receiver known only by MAC.
    static func sel(_ id: String, _ name: String) -> String { id.contains(":") ? name : id }
    /// The receivers playing together, in order (the first leads the clock): the group's, else the paired one.
    var chosen: [(key: String, sel: String)] {
        if !members.isEmpty {
            return members.map { m in let s = m["select"] as? String ?? ""; return (m["id"] as? String ?? s, s) }
        }
        guard let pd = p.peers["paired"] as? [String: Any], let id = pd["id"] as? String else { return [] }
        return [(id, Self.sel(id, pd["name"] as? String ?? ""))]
    }
    /// Receivers to choose from: the members, then every receiver heard (by DEVICE_ID, else MAC).
    var candidates: [(id: String, name: String)] {
        let seen = p.peers["seen"] as? [[String: Any]] ?? [], ingroup = p.peers["group"] as? [[String: Any]] ?? []
        // Typed steps: as one expression, Swift on the Intel CI runner gave up type-checking it.
        let heard: [[String: Any]] = ingroup + seen.filter { $0["status"] as? String != "discovered" }
        var all: [(id: String, name: String)] = members.map { d -> (id: String, name: String) in
            (d["id"] as? String ?? d["select"] as? String ?? "", d["name"] as? String ?? "")
        }
        all += heard.map { d -> (id: String, name: String) in (d["id"] as? String ?? "", d["name"] as? String ?? "") }
        var rows: [(id: String, name: String)] = []
        for r in all where !r.id.isEmpty && !rows.contains(where: { $0.id == r.id }) { rows.append(r) }
        return rows
    }

    typealias Rx = (id: String, name: String)

    /// The receivers to list: candidates, then ones only discovered (they get Pair).
    var receiverRows: [Rx] {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        var rows: [Rx] = candidates
        for d in seen {
            let id: String = d["id"] as? String ?? ""
            if id.isEmpty || rows.contains(where: { $0.id == id }) { continue }
            rows.append((id, d["name"] as? String ?? ""))
        }
        return rows
    }

    /// A receiver's status from peers: paired, available, refused, discovered ("paired" for group members).
    func receiverStatus(_ id: String) -> String {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        if let d = seen.first(where: { $0["id"] as? String == id }), let st = d["status"] as? String { return st }
        let ingroup: [[String: Any]] = p.peers["group"] as? [[String: Any]] ?? []
        if member(id) != nil || ingroup.contains(where: { $0["id"] as? String == id }) { return "paired" }
        return ""
    }

    func member(_ id: String) -> [String: Any]? {
        members.first { m in (m["id"] as? String ?? m["select"] as? String) == id }
    }

    /// etad takes no commands while it updates the receiver.
    var updating: Bool {
        ((p.status["update"] as? [String: Any])?["state"] as? String).map { !["done", "failed"].contains($0) } ?? false
    }
    /// For the card's receiver circle: those that can play now. Empty when there is nothing else to choose.
    var receiverChoices: [Choice] {
        let on = Set(chosen.map(\.key))
        return updating ? [] : Choice.useful(candidates.filter { on.contains($0.id) || ["paired", "available"].contains(receiverStatus($0.id)) }
            .map { Choice(id: $0.id, name: $0.name.isEmpty ? $0.id : $0.name, on: on.contains($0.id), command: "group " + Self.sel($0.id, $0.name)) })
    }
    /// The receiver's DACs. Lyte OS and βETA OS send their counts as lines of this list too (eta rx output shows them): nothing to play on.
    var dacs: [[String: Any]] { (p.status["rx_outputs"] as? [[String: Any]] ?? []).filter { !($0["name"] as? String ?? "").hasPrefix("interrupts/s") } }
    var dacChoices: [Choice] {
        updating || p.status["paired"] as? Bool != true ? [] : Choice.useful(dacs.compactMap { d in
            (d["id"] as? String).map { Choice(id: $0, name: d["name"] as? String ?? "?", on: d["current"] as? Bool == true || d["leader"] as? Bool == true, command: "rx output " + $0) }
        })
    }

    /// Under the name: the DAC, the status unless paired, and while several play the role, sync and slips.
    func receiverCaption(_ id: String, _ st: String) -> String {
        let seen: [[String: Any]] = p.peers["seen"] as? [[String: Any]] ?? []
        let d: [String: Any]? = seen.first { $0["id"] as? String == id }
        let m: [String: Any] = member(id) ?? [:]
        var parts: [String] = []
        let paired: String? = (p.peers["paired"] as? [String: Any])?["id"] as? String
        let dac: String? = d?["detail"] as? String ?? m["dac"] as? String
        parts.append(dac ?? (id == paired ? s("dac") : ""))
        parts.append(st == "paired" ? "" : st == "refused" ? "paired with another computer" : st)
        if chosen.count > 1 {
            parts.append(m["role"] as? String ?? "")
            let err: Double? = m["sync_error_us"] as? Double ?? (m["sync_error_us"] as? Int).map { Double($0) }
            if let e = err { parts.append(String(format: "sync %+.0f µs", e)) }
            if let n = m["slips"] as? Int { parts.append("\(n) slips") }
        }
        parts.append(m["last_error"] as? String ?? (members.isEmpty && s("state") == "FAULT" && chosen.first?.key == id ? "not responding" : ""))
        return parts.filter { !$0.isEmpty }.joined(separator: " · ")
    }

    /// The toggle plays to this receiver too; off leaves it out (one stays on).
    func setReceiver(_ r: Rx, _ v: Bool) {
        let list: [String] = v ? chosen.map(\.sel) + [Self.sel(r.id, r.name)] : chosen.filter { $0.key != r.id }.map(\.sel)
        p.run(list.isEmpty ? "group" : "group " + list.joined(separator: ","))
    }

    @ViewBuilder func receiverRow(_ r: Rx, paired pairedId: String?) -> some View {
        let st: String = receiverStatus(r.id)
        let caption: String = receiverCaption(r.id, st)
        let on: Bool = chosen.contains { $0.key == r.id }
        let name: String = r.name.isEmpty ? r.id : r.name
        let shown: Bool = r.id == pairedId || r.name == p.status["receiver"] as? String
        let label = VStack(alignment: .leading) {
            Text(name)
            if !caption.isEmpty { Text(caption).font(.caption).foregroundStyle(.secondary).monospacedDigit() }
        }
        HStack(spacing: 10) {
            if sidebar { Tile(icon: "cpu") }
            if st == "discovered" || st == "refused" {
                HStack { label; Spacer(); Button("Pair") { p.run("pair " + r.id) }.disabled(st == "refused") }
            } else {
                let isOn: Binding<Bool> = Binding(get: { on }, set: { setReceiver(r, $0) }), only: Bool = on && chosen.count == 1   // keep one receiver playing
                if shown, let pairedRow {
                    pairedRow(name, caption, AnyView(Toggle(name, isOn: isOn).labelsHidden().toggleStyle(.switch).controlSize(.mini).disabled(only)))
                } else {
                    Toggle(isOn: isOn) { label }.disabled(only)
                }
            }
        }
        .contextMenu { if r.id == pairedId { Button("Unpair…") { confirmUnpair = true } } }
    }

    @ViewBuilder func heading(_ t: String) -> some View {
        if sidebar { Text(t).font(.subheadline.weight(.semibold)).foregroundStyle(.secondary).padding(.top, 6) } else { Text(t) }
    }

    /// One list of receivers (SPEC 11.4): the toggle beside each name plays to it; turn on more to play
    /// to them together (multi-receiver, beta), the first turned on leading the clock. Right-click the paired one to unpair.
    /// ponytail: split into small typed pieces; CI's older Swift timed out type-checking it as one body.
    @ViewBuilder var receiversSection: some View {
        let pairedId: String? = (p.peers["paired"] as? [String: Any])?["id"] as? String
        let shownName: String? = p.status["receiver"] as? String
        let rows: [Rx] = receiverRows
        Section {
            ForEach(rows, id: \.id) { r in
                receiverRow(r, paired: pairedId)
                if r.id == pairedId || r.name == shownName { outputs.padding(.leading, 16) }
            }
            if rows.isEmpty { Text("No receivers found in the last minute").foregroundStyle(.secondary) }
        } header: { heading("Receivers") }
    }

    /// The paired receiver's outputs (revision 1.10), under its name: the ones playing, leader first,
    /// then the rest folded away. Turn on several to play them in sync; the first on leads the clock.
    @ViewBuilder var outputs: some View {
        let outs = dacs
        let inUse = outs.filter { $0["leader"] as? Bool == true } + outs.filter { $0["current"] as? Bool == true && $0["leader"] as? Bool != true }
        let ids = inUse.compactMap { $0["id"] as? String }
        let unused = outs.filter { !ids.contains($0["id"] as? String ?? "") }
        if outs.count > 1 { ForEach(inUse.indices, id: \.self) { i in dacToggle(inUse[i], ids) } }   // the only one: under the receiver's name, its switch could do nothing
        if !unused.isEmpty {
            DisclosureGroup("Other Outputs (\(unused.count))", isExpanded: $otherDacs) {
                ForEach(unused.indices, id: \.self) { i in dacToggle(unused[i], ids) }
            }
        }
    }

    /// One receiver output: on plays it too, in sync; the first on leads the clock (revision 1.10).
    func dacToggle(_ o: [String: Any], _ ids: [String]) -> some View {
        let id = o["id"] as? String ?? "", on = ids.contains(id)
        return Toggle(isOn: Binding(get: { on }, set: { v in
            let next = v ? ids + [id] : ids.filter { $0 != id }
            if !next.isEmpty && next.count <= 4 { p.run("rx output " + next.joined(separator: " ")) }
        })) {
            Text((o["name"] as? String ?? "?") + (ids.count > 1 && ids.first == id ? " (sets the timing)" : ""))
        }.disabled(on && ids.count == 1)   // keep one playing
    }

    /// What plays: 44.1 kHz, or DSD64.
    var rateName: String {
        if let d = (p.status["player"] as? [String: Any])?["dsd_rate"] as? Int, d > 0 { return "DSD\(d / 44_100)" }
        return rate.map { String(format: "%g kHz", Double($0) / 1000) } ?? ""
    }

    /// The Pi's own counts, which Lyte OS and βETA OS send as the id of their DAC: "interrupts/s:7,memory:87.1MB,programs:2".
    /// Those it doesn't send are left out.
    var counts: [(name: String, value: String)] {
        guard let id = (p.status["rx_outputs"] as? [[String: Any]] ?? []).lazy.compactMap({ $0["id"] as? String }).first(where: { $0.hasPrefix("interrupts/s:") }) else { return [] }
        var v: [String: String] = [:]
        for part in id.split(separator: ",") {
            let kv = part.split(separator: ":", maxSplits: 1)
            if kv.count == 2 { v[String(kv[0])] = String(kv[1]) }
        }
        var rows: [(name: String, value: String)] = []
        if let n = v["interrupts/s"].flatMap({ Int($0) }) { rows.append(("Interrupts", "\(n) a second")) }
        if let n = v["programs"].flatMap({ Int($0) }) { rows.append(("Programs", "\(n)")) }
        return rows
    }
    /// The USB cycle: how much sound the receiver hands to USB at a time, for those that can change it (revision 1.13). 0: automatic.
    /// At most half the buffer: etad refuses more.
    var usbUs: Int { Int(((n("usb_block_ms") ?? 0) * 1000).rounded()) }
    var usbMost: Int { Int(((n("usb_block_max_ms") ?? 2) * 1000).rounded()) }   // 5 and 10 ms from revision 1.18
    var usbAuto: Bool { p.status["usb_block_auto"] as? Bool ?? true }
    var usbRows: [(us: Int, name: String)] {
        if usbUs == 0 { return [] }
        let name = { (us: Int) in String(format: "%g ms", Double(us) / 1000) }
        let fit = [125, 250, 500, 1_000, 2_000, 5_000, 10_000].filter { us in
            if !usbAuto && us == usbUs { return true }
            return us <= usbMost && 2 * us <= bufferUs && bufferUs % us == 0
        }
        return [(0, usbAuto ? "Automatic (now \(name(usbUs)))" : "Automatic")] + fit.map { ($0, name($0)) }
    }
    func usbCommand(_ us: Int) -> String { us == 0 ? "rx usb auto" : String(format: "rx usb %g", Double(us) / 1000) }
    /// A setting for the pop-up of an icon, with its sizes in samples. For experts, and none without a receiver.
    func menu(_ rows: [(Int, String)], _ now: Int, _ set: @escaping (Int) -> Void) -> Values? {
        !details || tell.lost ? nil : Values(rows: rows, now: now, set: set) { us in us == 0 ? "" : rate.map { "\(Self.samples(us, $0)) samples" } ?? "" }
    }
    func setBuffer(_ us: Int) { want = nil; p.run(String(format: "rx buffer %g", Double(us) / 1000)) }
    func setCycle(_ us: Int) { want = nil; p.run("cycle \(us)") }
    /// The send cycles that fit the buffer: at least two in it, and whole ones. The one in use stays in the list.
    var cycleRows: [(Int, String)] {
        let rows = Self.cycles.filter { (2 * $0.0 <= bufferUs && bufferUs % $0.0 == 0 && Self.plays(bufferUs, $0.0)) || $0.0 == cycleUs }
        return (rows.contains { $0.0 == cycleUs } ? rows : rows + [(cycleUs, String(format: "%g ms", Double(cycleUs) / 1000))]).sorted { $0.0 < $1.0 }
    }
    /// The three steps under each other: what is sent, the receiver's buffer, what goes to USB. The icons at the top change them.
    @ViewBuilder var steps: some View {
        if !tell.lost { PathPicture(fit: Fit(buffer: want?.buffer ?? bufferUs, cycle: want?.cycle ?? cycleUs, usb: usbUs), level: n("level_ms").map { $0 * 1000 } ?? 0, stored: stored, songs: songs) }
    }
    @ViewBuilder var readingRows: some View {
        if !counts.isEmpty { Toggle(isOn: $readings) { SettingLabel(name: "Interrupts and programs", icon: "gauge.with.needle") } }
    }

    /// What the experts' tiles show. Amber: worth a look.
    var tiles: [Reading] {
        let gaps = rx["gaps"] as? Int ?? 0, dry = rx["underruns"] as? Int ?? 0, late = p.status["late_cycles"] as? Int ?? 0, ppm = n("ppm"), level = n("level_ms") ?? 0
        let off = abs(ppm ?? 0) > 200   // no real DAC clock is further off
        var all = [
            Reading(icon: "waveform.path.ecg", name: "Dropouts", value: gaps + dry == 0 ? "None" : "\(gaps + dry)", note: "\(gaps) gap\(gaps == 1 ? "" : "s"), \(dry) empty, \(late) late", kind: gaps + dry == 0 ? .good : .bad),
            Reading(icon: "metronome", name: "Clock", value: ppm.map { String(format: "%+.1f ppm", $0) } ?? "—", note: ppm == nil ? "" : off ? "Differs from the DAC" : "Matches the DAC", kind: ppm == nil ? .ready : off ? .bad : .good),
            stored > 0 ? Reading(icon: "memorychip", name: "Buffer", value: Self.long(stored), note: "Songs sent ahead", kind: .ready) :
            Reading(icon: "memorychip", name: "Buffer", value: level > 0 ? String(format: "%.1f ms", level) : "—", note: level > 0 ? String(format: "of %g ms", Double(bufferUs) / 1000) + (rate.map { ", \(Self.samples(bufferUs, $0)) samples" } ?? "") : "Nothing is playing", kind: .ready)]
        if readings { all += counts.map { Reading(icon: $0.name == "Interrupts" ? "bolt" : "cpu", name: $0.name, value: $0.value, note: "", kind: .ready) } }
        return all
    }

    /// A form puts a picker's menu at the right edge by itself, a sidebar doesn't, and greys its value: there it is a menu with the value and arrows of our own.
    @ViewBuilder func apart(_ picker: some View, _ now: String, _ label: some View) -> some View {
        if sidebar {
            HStack {
                label.layoutPriority(1)
                Spacer(minLength: 8)
                Menu { picker.pickerStyle(.inline).labelsHidden().toggleStyle(.automatic) } label: {   // not Apart(): a menu's choices are toggles, and it drew each one twice, dead
                    Value(text: now)
                }.menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).accessibilityLabel(now)
            }
        } else { picker }
    }

    /// One setting: a coloured icon, what it is and does now, and its menu.
    func setting(_ name: String, _ icon: String, _ now: Binding<String>, _ all: [(String, String)]) -> some View {
        let label = SettingLabel(name: name, icon: icon)
        return apart(Picker(selection: now) { ForEach(all, id: \.0) { Text($0.1).tag($0.0) } } label: { label }, all.first { $0.0 == now.wrappedValue }?.1 ?? now.wrappedValue, label)
    }

    /// What ETA does to the sound for a receiver: in view, as an output of this Mac has it.
    @ViewBuilder var sound: some View {
        setting("DSD", "waveform", Binding(get: { p.status["dsd"] as? String ?? "auto" }, set: { p.run("dsd \($0)") }), [("auto", "Automatic"), ("native", "Native"), ("dop", "DoP"), ("pcm", "PCM")])
            .help("Automatic: native DSD if the DAC takes it, else converted to PCM. Choose DoP only if your DAC supports it: on others you hear only faint noise.")
        if let dither = p.status["dither"] as? String {
            setting("Dither", "dice", Binding(get: { dither }, set: { p.run("dither \($0)") }), [("auto", "Automatic"), ("on", "On"), ("off", "Off")])
                .help("Automatic: only when ETA changes the sound: DSD converted to PCM, and crossfeed. On: also for other apps' sound. Off: never. Songs that are sent bit-perfect are never dithered.")
        }
    }

    @ViewBuilder func expert(_ paired: Bool) -> some View {
        steps
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 88), spacing: 8, alignment: .top)], spacing: 8) { ForEach(tiles) { ReadingTile(r: $0) } }.padding(.vertical, 4)
        let ifs = p.interfaces["interfaces"] as? [[String: Any]] ?? []
        let path = p.interfaces["mode"] as? String ?? "auto"
        setting("Network", "network", Binding(get: { path }, set: { p.run("interface \($0)") }),
                [("auto", "Automatic")] + ifs.map { f in
                    let name = f["name"] as? String ?? "?"
                    return (name, "\(f["label"] as? String ?? name) (\(name))\(f["link"] as? Bool == true ? "" : ", not connected")")
                })
        setting("Sender", "paperplane.fill", Binding(get: { p.status["sender_mode"] as? String ?? "normal" }, set: { p.run("sender \($0)") }), [("priority", "Priority"), ("normal", "Normal"), ("standby", "Standby")])
        readingRows
    }

    /// The switch for everything experts want, at the bottom of a sidebar.
    var detailsButton: some View {
        Button { details.toggle() } label: {
            HStack(spacing: 10) {
                Tile(icon: "slider.horizontal.3")
                Text("Details for Experts")
                Spacer()
                Image(systemName: "chevron.up").font(.caption.weight(.semibold)).foregroundStyle(.secondary).rotationEffect(.degrees(details ? 180 : 0))
            }.padding(.horizontal, 16).frame(height: 48).contentShape(Rectangle())
        }.buttonStyle(.plain).accessibilityValue(details ? "Shown" : "Hidden").overlay(alignment: .top) { Divider() }
    }

    @ViewBuilder func expertRows(_ paired: Bool) -> some View {
        expert(paired)
        if let queue = p.status["album_queue"] as? Bool {
            Toggle(isOn: Binding(get: { queue }, set: { p.run("play album-queue \($0 ? "on" : "off")") })) {
                SettingLabel(name: "Album Queue", icon: "square.stack.3d.down.right.fill", about: "Long DSD songs that don't fit in this computer's memory load while they play.")
            }
        }
        Toggle(isOn: Binding(get: { p.status["auto_switch"] as? Bool ?? true }, set: { p.run("autoswitch \($0 ? "on" : "off")") })) {
            SettingLabel(name: "Switch receivers automatically", icon: "arrow.triangle.swap", about: "If this one stops responding. The other amplifier may be louder.")
        }
    }

    var body: some View {
        Group {
            if tag {
                PathTag(tell: tell, name: s("receiver"), path: wifi.map { $0 ? "Wi-Fi" : "Cable" } ?? "", dac: p.status["dac"] as? String ?? "", rate: rateName)
            } else if let pill {
                Button(action: pill) { PathPill(tell: tell, name: s("receiver"), path: wifi.map { $0 ? "Wi-Fi" : "Cable" } ?? "", dac: p.status["dac"] as? String ?? "", rate: rateName, over: over) }.buttonStyle(.plain)
            } else {
            if sidebar {
                VStack(spacing: 0) {
                    List { sections.lineLimit(nil) }.listStyle(.sidebar).toggleStyle(Apart()).environment(\.defaultMinListRowHeight, 34)
                        .environment(\.controlActiveState, .key)   // it plays on behind other windows, and must stay readable there
                        .modifier(Hug())
                    if !tell.quiet { Warning(tell: tell).padding(.horizontal, 16).padding(.vertical, 12) }
                    detailsButton
                }
            } else {
                Form { sections }.formStyle(.grouped)
            }
            }
        }
        .onReceive(p.$status) { st in
            let ms = st["buffer_ms"] as? Double ?? Double(st["buffer_ms"] as? Int ?? 50)   // from `st`: p.status is still the one before
            pursue(Int((ms * 1000).rounded()), st["cycle_setting_us"] as? Int ?? 500, st["ahead"] as? Bool)
            let rx = st["rx"] as? [String: Any] ?? [:]
            drops.update(key: "\(st["peer_id"] ?? "") \(st["buffer_ms"] ?? "") \(st["cycle_setting_us"] ?? "")",
                         playing: st["state"] as? String == "STREAMING" && rx["output_running"] as? Bool == true,
                         count: ["gaps", "underruns"].compactMap { rx[$0] as? Int }.reduce(0, +), now: ProcessInfo.processInfo.systemUptime)
        }
        .confirmationDialog("Unpair this Mac from the receiver?", isPresented: $confirmUnpair) {
            Button("Unpair", role: .destructive) { p.run("unpair") }
        } message: { Text("To pair again, choose the receiver in this list when it shows as available.") }
    }

    @ViewBuilder var sections: some View {
        let paired = p.status["paired"] as? Bool == true
            let waiting = p.status["rx_waiting"] as? [[String: Any]] ?? []
            if paired && !waiting.isEmpty {   // revision 1.8: other computers asking the receiver to pair
                Section("Asking to Pair with \(s("receiver"))") {
                    ForEach(waiting.indices, id: \.self) { i in
                        let w = waiting[i], id = w["id"] as? String ?? ""
                        HStack {
                            Text((w["name"] as? String).flatMap { $0.isEmpty ? nil : $0 } ?? id)
                            Spacer()
                            Button("Allow") { p.run("rx pair \(id)") }
                        }
                    }
                }
            }
            Section {
                ReceiverCard(tell: tell, name: paired ? s("receiver") : "No receiver", path: wifi.map { $0 ? "Wi-Fi" : "Cable" } ?? "",
                             dac: p.status["dac"] as? String ?? "", rate: rateName, mode: mode, modes: PlayMode.allCases.filter { $0 != .ahead || ahead != nil }, aheadWhy: aheadWhy, buffer: want?.buffer ?? bufferUs, cycle: want?.cycle ?? cycleUs,
                             min: minUs, enabled: paired, receivers: receiverChoices, dacs: dacChoices, cycles: mode == .ahead ? nil : menu(cycleRows, cycleUs, setCycle), buffers: menu(bufferRows, bufferUs, setBuffer),
                             usbs: usbUs > 0 ? menu(usbRows.map { ($0.us, $0.us == 0 && usbAuto ? "Automatic: now \(ReceiverCard.ms(usbUs)) ms" : $0.name) }, usbAuto ? 0 : usbUs) { p.run(usbCommand($0)) } : nil, run: p.run, pick: pick, sidebar: sidebar, stepsBelow: details && !tell.lost)
                if let e = p.status["last_error"] as? String, !e.isEmpty { Text(e).foregroundStyle(.red).font(.caption) }
                if let old = p.status["switched_from"] as? String { Text("Now using \(s("receiver")). \(old) stopped responding.").foregroundStyle(.orange).font(.caption) }
                if let t = p.status["notice"] as? String { Text(t).foregroundStyle(.orange).font(.caption) }
            }
            if paired { Section("Sound") { sound } }
            if !sidebar {
                Section { DisclosureGroup("Details for Experts", isExpanded: $details) { expertRows(paired) } }
                if !tell.quiet { Section { Warning(tell: tell) } }
            } else if details {
                Section { expertRows(paired) }   // no heading: the row at the bottom says it
            }
            if details || tell.lost { receiversSection }   // without a receiver it is where one is paired; else the icons above choose
    }
}

/// A switch at the right edge, its label at the left: as a form does it by itself.
struct Apart: ToggleStyle {
    func makeBody(configuration c: Configuration) -> some View {
        HStack { c.label; Spacer(minLength: 8); Toggle(isOn: c.$isOn) { c.label }.labelsHidden().toggleStyle(.switch).controlSize(.mini) }
    }
}

/// A mode on its way to the receiver: each command goes once.
struct Want {
    let buffer: Int, cycle: Int, ahead: Bool?, until: Double   // ahead nil: the sender doesn't know it
    private var sentBuffer = false, sentCycle = false, sentAhead = false
    init(buffer: Int, cycle: Int, ahead: Bool? = nil, until: Double) { self.buffer = buffer; self.cycle = cycle; self.ahead = ahead; self.until = until }

    func done(_ nowBuffer: Int, _ nowCycle: Int, _ nowAhead: Bool?) -> Bool {
        (nowBuffer == buffer && nowCycle == cycle && (ahead == nil || nowAhead == ahead)) || ProcessInfo.processInfo.systemUptime > until
    }
    /// Songs stop going ahead first, and start doing so last.
    mutating func next(_ nowBuffer: Int, _ nowCycle: Int, _ nowAhead: Bool? = nil) -> String? {
        if let ahead, !sentAhead, nowAhead == !ahead, !ahead || (nowBuffer == buffer && nowCycle == cycle) { sentAhead = true; return "ahead \(ahead ? "on" : "off")" }
        if nowCycle > cycle || nowBuffer == buffer {        // shorter sends first, longer ones last
            if sentCycle || nowCycle == cycle { return nil }
            sentCycle = true
            return "cycle \(cycle)"
        }
        if sentBuffer { return nil }
        sentBuffer = true
        return String(format: "rx buffer %g", Double(buffer) / 1000)
    }
}

/// Dropouts of the stream that plays, for the card's colour: amber for 30 s after the last one.
struct Dropouts {
    private var key = "", since = 0.0, seen: Int?, last: Double?

    /// Every status: `count` is the stream's gaps and dry moments so far. The first 3 s, the start, don't count.
    mutating func update(key k: String, playing: Bool, count: Int, now: Double) {
        if k != key || !playing || count < seen ?? 0 { key = k; seen = nil; last = nil; since = now }
        guard playing else { return }
        guard let s = seen else { if now - since >= 3 { seen = count }; return }
        if count > s { last = now; seen = count }
    }
    /// nil: none since this stream or setting began
    func recent(_ now: Double) -> Bool? { last.map { now - $0 < 30 } }
}

/// The ways to play. Anything else is the user's own.
enum PlayMode: CaseIterable {
    case quick, everyday, smooth, ahead
    var name: String { switch self { case .quick: "Quick"; case .everyday: "Everyday"; case .smooth: "Smooth"; case .ahead: "Stored" } }
    var icon: String { switch self { case .quick: "bolt"; case .everyday: "music.note"; case .smooth: "water.waves"; case .ahead: "square.stack" } }
    var about: String {
        switch self {
        case .quick: "For video and games. It has the shortest delay and works best with a cable."
        case .everyday: "For everyday listening. It adjusts to your cable or Wi-Fi."
        case .smooth: "For weak Wi-Fi. Sound starts half a second later, so don't use it for video."
        case .ahead: "For songs on weak Wi-Fi. The receiver stores whole songs, so they keep playing if the network stops."
        }
    }
    /// Everyday on Wi-Fi: WIFI_CYCLE_US and WIFI_BUFFER_US of eta-send/switch.h, which etad also sets by itself.
    func cycle(wifi: Bool) -> Int { self == .smooth ? 1_000 : self != .quick && wifi ? 4_000 : 500 }
    /// us; the shortest one the receiver allows, in whole sends, if it can't go this low
    func buffer(min: Int, wifi: Bool) -> Int {
        let cycle = cycle(wifi: wifi), us = switch self { case .quick: 5_000; case .everyday, .ahead: wifi ? 200_000 : 20_000; case .smooth: 500_000 }
        return Swift.max(us, (min + cycle - 1) / cycle * cycle)
    }
    static func of(buffer: Int, cycle: Int, min: Int, wifi: Bool) -> PlayMode? {
        [.everyday, .smooth, .quick].first { $0.cycle(wifi: wifi) == cycle && $0.buffer(min: min, wifi: wifi) == buffer }
    }
}

enum Tone {   // dark enough for white text on them
    static let purple = Color(red: 0.486, green: 0.227, blue: 0.929), blue = Color(red: 0.145, green: 0.388, blue: 0.922)
    static let green = Color(red: 0.102, green: 0.478, blue: 0.263), amber = Color(red: 1, green: 0.725, blue: 0.22)
}

/// The line at the top: how it plays, and what to do about it.
struct Tell: Equatable {
    enum Kind { case good, bad, ready }
    var kind: Kind, title: String, text: String
    var quiet = false   // nothing to do: the colour of the lines says enough
    var lost = false    // no receiver: what comes after it is unknown, and grey
    var tone: Color { switch kind { case .good: .green; case .bad: .orange; case .ready: .blue } }

    static func of(_ st: [String: Any], recent: Bool?, wifi: Bool?, smooth: Bool) -> Tell {
        if st["ok"] as? Bool == false { return Tell(kind: .bad, title: "ETA isn't running", text: st["error"] as? String ?? "", lost: true) }
        if let u = (st["update"] as? [String: Any])?["state"] as? String, !["done", "failed"].contains(u) { return Tell(kind: .ready, title: "Updating the receiver", text: "Keep it switched on") }
        if st["paired"] as? Bool != true { return Tell(kind: .ready, title: "No receiver yet", text: "Switch on a receiver, then pair it here", lost: true) }
        if st["sender_mode"] as? String == "standby" { return Tell(kind: .ready, title: "Standby", text: "No music is sent until you press play", quiet: true) }
        switch st["state"] as? String ?? "" {
        case "STREAMING" where (st["rx"] as? [String: Any])?["output_running"] as? Bool == true:
            if recent == true {
                let tips = [smooth ? nil : "Try Smooth", wifi == true ? "use a network cable" : nil].compactMap { $0 }.joined(separator: ", or ")
                return Tell(kind: .bad, title: "The sound dropped out", text: tips.isEmpty ? "The network may be busy" : tips.prefix(1).uppercased() + tips.dropFirst())
            }
            return Tell(kind: .good, title: "Playing well", text: recent == nil ? "No dropouts" : "No new dropouts", quiet: true)
        case "STREAMING", "PROBING", "OPENING": return Tell(kind: .ready, title: "Starting", text: "The music is on its way", quiet: true)
        case "DISCOVERING": return Tell(kind: .bad, title: "Looking for the receiver", text: "Check that it is switched on", lost: true)
        case "FAULT": return Tell(kind: .bad, title: "The receiver isn't responding", text: "Check its power and network", lost: true)
        default: return Tell(kind: .ready, title: "Ready", text: "Press play", quiet: true)
        }
    }
}

/// What to do about it, at the bottom of the panel: there only when there is something to do.
struct Warning: View {
    let tell: Tell
    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: tell.kind == .bad ? "exclamationmark.triangle.fill" : "info.circle.fill").font(.system(size: 26)).symbolRenderingMode(.palette).foregroundStyle(.white, tell.tone.gradient).frame(width: 30)
            VStack(alignment: .leading, spacing: 1) {
                Text(tell.title).fontWeight(.semibold)
                Text(tell.text).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 0)
        }.accessibilityElement(children: .combine)
    }
}

/// One number for the experts.
struct Reading: Identifiable, Equatable {
    let icon: String, name: String, value: String, note: String, kind: Tell.Kind
    var id: String { name }
}

struct ReadingTile: View {
    let r: Reading
    var color: Color { switch r.kind { case .good: .green; case .bad: .orange; case .ready: .blue } }
    var body: some View {
        VStack(alignment: .leading, spacing: 3) {
            HStack(spacing: 4) { Image(systemName: r.icon).symbolVariant(.fill); Text(r.name) }.font(.caption).lineLimit(1).foregroundStyle(color)
            Text(r.value).font(.title3.weight(.semibold)).monospacedDigit().lineLimit(1).minimumScaleFactor(0.7)
            if !r.note.isEmpty { Text(r.note).font(.caption).foregroundStyle(.secondary).lineLimit(2, reservesSpace: true).fixedSize(horizontal: false, vertical: true) }
        }
        .frame(maxWidth: .infinity, alignment: .leading).padding(8)
        .background(color.opacity(0.14), in: RoundedRectangle(cornerRadius: 10)).accessibilityElement(children: .combine)
    }
}

/// A filled symbol on a clear tile, all one size and one colour: colour is for the bars and the status.
struct Tile: View {
    let icon: String
    var body: some View {
        Image(systemName: icon).symbolVariant(.fill).font(.system(size: 13, weight: .medium))
            .frame(width: 26, height: 26).background(.primary.opacity(0.1), in: RoundedRectangle(cornerRadius: 6.5, style: .continuous))
    }
}

struct SettingLabel: View {
    let name: String, icon: String
    var about = ""
    var body: some View {
        HStack(spacing: 10) {
            Tile(icon: icon)
            VStack(alignment: .leading, spacing: 1) { Text(name); if !about.isEmpty { Text(about).font(.caption).foregroundStyle(.secondary).lineLimit(nil).fixedSize(horizontal: false, vertical: true) } }
        }
    }
}

/// How the network's, the memory's and USB's pieces go together, in us; usb 0: the receiver doesn't say.
struct Fit: Equatable {
    let buffer: Int, cycle: Int, usb: Int
    var networkBad: Bool { 2 * cycle > buffer }
    var usbBad: Bool { 2 * usb > buffer }
    var memoryBad: Bool { buffer <= 3_000 }
    /// The time every row shows: a few of the larger pieces, from the buffer's start. All of it would be stripes.
    var window: Int { let big = max(cycle, usb), small = min(cycle, usb > 0 ? usb : cycle); return min(buffer, max(big, min(4 * big, 16 * small))) }
    /// How the sends and the USB pieces compare: what is lit in the picture.
    var ratio: String {
        if usb == 0 { return "These settings fit together" }
        let n = Double(max(cycle, usb)) / Double(min(cycle, usb)), many = String(format: "%g", n)
        return cycle < usb ? "\(many) sends make 1 USB piece" : n > 1 ? "1 send makes \(many) USB pieces" : "1 send makes 1 USB piece"
    }
    /// What clashes, the worst first; nil: nothing does. 3 ms: measured on a Pi 4 over the cable, 2 gaps in 20 s, and 35 with 2 ms.
    var problem: String? {
        if networkBad { return "Each send is more than half the buffer. Choose a shorter send cycle or a larger buffer." }
        if usbBad { return "Each USB piece is more than half the buffer. Choose a shorter USB cycle or a larger buffer." }
        if memoryBad { return "The buffer is very small. In our tests, the sound had gaps at 3 ms or less." }
        if buffer % cycle != 0 { return "The sends don't fill the buffer evenly. Music can still play." }
        if usb > 0 && buffer % usb != 0 { return "The USB pieces don't fill the buffer evenly. Music can still play." }
        return nil
    }
}

/// A menu's value, with the arrows that say it can be changed.
struct Value: View {
    let text: String
    var body: some View { HStack(spacing: 4) { Text(text).lineLimit(1).minimumScaleFactor(0.85); Image(systemName: "chevron.up.chevron.down").font(.caption2.weight(.semibold)) }.contentShape(Rectangle()) }
}

/// What a setting can be, in us.
struct Values { let rows: [(Int, String)], now: Int, set: (Int) -> Void; var note: (Int) -> String = { _ in "" } }

/// The way of the sound inside the receiver: from the network, through its memory, to USB.
struct PathPicture: View {
    let fit: Fit, level: Double
    var stored = 0.0   // s of songs in its memory
    var songs = false   // sent whole: the send cycle and the buffer's size say nothing
    var problem: String? { songs ? nil : fit.problem }
    var window: Int { songs ? 4 * fit.usb : fit.window }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Grid(horizontalSpacing: 10, verticalSpacing: 12) {   // on one line each: icon, name, bar, size
                row("Send", "arrow.down", songs ? "Whole songs" : ms(fit.cycle), songs ? 0 : fit.cycle, Tone.blue, fit.networkBad || fit.buffer % fit.cycle != 0)
                row("Buffer", "memorychip", memory, 0, Tone.purple, fit.memoryBad)
                if fit.usb > 0 { row("USB", "cable.connector", ms(fit.usb), fit.usb, Tone.green, fit.usbBad || fit.buffer % fit.usb != 0) }
            }
            if let p = problem { Label(p, systemImage: "exclamationmark.triangle.fill").foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true) }
            else if !songs { Label(fit.ratio, systemImage: "checkmark.circle.fill").foregroundStyle(.green) }
            if !songs && window < fit.buffer { Text("First \(ms(window)) of \(memory)").foregroundStyle(.secondary) }   // else the bars show all of it
        }.font(.caption).padding(.vertical, 4)
    }

    func ms(_ us: Int) -> String { String(format: "%g ms", Double(us) / 1000) }
    var memory: String { songs || stored > 0 ? EtaPanel.long(stored) : ms(fit.buffer) }

    /// piece 0: one bar, as full as the memory is.
    func row(_ name: String, _ icon: String, _ size: String, _ piece: Int, _ color: Color, _ bad: Bool) -> some View {
        GridRow {
            Tile(icon: icon)
            Text(name).fixedSize().gridColumnAlignment(.leading)
            Canvas { g, s in
                let c = bad && !songs ? Color.orange : color
                func bar(_ x: CGFloat, _ w: CGFloat, _ c: Color) { g.fill(Path(roundedRect: CGRect(x: x, y: 0, width: Swift.max(1, w), height: s.height), cornerRadius: 2.5), with: .color(c)) }
                if piece == 0 {
                    bar(0, s.width, c.opacity(0.25))
                    if level > 0 || stored > 0 { bar(0, s.width * (stored > 0 ? 1 : Swift.min(1, level / Double(window))), c) }
                } else {
                    let w = s.width * CGFloat(piece) / CGFloat(window), gap = Swift.min(2, w / 3), lit = songs ? s.width : s.width * CGFloat(max(fit.cycle, fit.usb)) / CGFloat(window)   // the same time in both rows
                    var x: CGFloat = 0
                    while x < s.width - 0.5 { bar(x, Swift.min(w, s.width - x) - gap, x < lit - 0.5 ? c : c.opacity(0.4)); x += w }
                }
            }.frame(height: 18).accessibilityHidden(true)
            Text(size).monospacedDigit().foregroundStyle(.secondary).fixedSize().gridColumnAlignment(.trailing)
        }.font(.body).accessibilityElement(children: .combine)
    }
}

/// A receiver or DAC in a menu of the card.
struct Choice: Identifiable, Equatable {
    let id: String, name: String, on: Bool, command: String
    /// Only worth a menu if something else can be chosen, or several play and one could play alone.
    static func useful(_ all: [Choice]) -> [Choice] { all.contains { !$0.on } || all.count > 1 ? all : [] }
}

/// macOS's glass; without it, a plain shape.
struct Glass<S: InsettableShape>: ViewModifier {
    let shape: S
    @Environment(\.colorScheme) private var scheme

    func body(content: Content) -> some View {
        if #available(macOS 26, *) { content.glassEffect(.regular, in: shape) } else {   // its rim, its shadow and Reduce Transparency are macOS's
            content.background(scheme == .dark ? Color(white: 0.4) : .white, in: shape)
                .overlay { shape.strokeBorder(LinearGradient(colors: [.white.opacity(0.7), .white.opacity(0.1)], startPoint: .top, endPoint: .bottom), lineWidth: 1).allowsHitTesting(false) }
                .shadow(color: .black.opacity(0.22), radius: 5, y: 2)
        }
    }
}

/// The ways to play: a lens of glass over the chosen name. Click a name, or drag the lens. Every symbol stays sharp. No lens: values of the user's own.
struct ModeSlider: View {
    let mode: PlayMode?, modes: [PlayMode], aheadWhy: String?, pick: (PlayMode) -> Void
    @GestureState private var moved: CGFloat?   // how far the knob is dragged; nil again by itself, also when the drag breaks off
    @Environment(\.accessibilityReduceMotion) private var still
    @Environment(\.colorScheme) private var scheme

    /// The mode under the knob's middle.
    nonisolated static func at(_ x: CGFloat, _ width: CGFloat, _ all: [PlayMode]) -> PlayMode {
        let i = width > 0 && width.isFinite && x.isFinite ? Int((x + width / 2) / width) : 0
        return all[min(max(i, 0), all.count - 1)]
    }

    var four: Bool { modes.count > 3 }   // too many for symbol and name side by side
    func name(_ m: PlayMode, on: Bool) -> some View {
        (four ? AnyLayout(VStackLayout(spacing: 1)) : AnyLayout(HStackLayout(spacing: 5))) {
            Image(systemName: m.icon).symbolVariant(.fill).foregroundStyle(on ? AnyShapeStyle(.tint) : AnyShapeStyle(scheme == .dark ? Color.white : Color.primary)).frame(height: 17)
            Text(m.name).font(four ? .callout : .body).fontWeight(on ? .semibold : .regular)
        }.lineLimit(1).minimumScaleFactor(0.8)
    }

    var body: some View {
        GeometryReader { g in
            let w = g.size.width / CGFloat(modes.count), start = mode.flatMap(modes.firstIndex).map { CGFloat($0) * w }
            let place = { (from: CGFloat, by: CGFloat) in min(max(from + by, 0), g.size.width - w) }
            let x = start.map { place($0, moved ?? 0) }
            let under = x.map { Self.at($0, w, modes) }
            ZStack(alignment: .leading) {
                HStack(spacing: 0) {
                    ForEach(modes, id: \.self) { m in
                        let why = m == .ahead ? aheadWhy : nil
                        Button { pick(m) } label: { Color.clear.frame(width: w, height: g.size.height).contentShape(Rectangle()) }
                            .buttonStyle(.plain).disabled(why != nil).help(why ?? m.about).accessibilityLabel(m.name).accessibilityAddTraits(m == mode ? .isSelected : [])
                    }
                }
                if let x {
                    Color.clear.frame(width: w, height: g.size.height).modifier(Glass(shape: Capsule())).overlay { Capsule().strokeBorder(.white.opacity(0.55), lineWidth: 1) }
                        .scaleEffect(moved == nil ? 1 : 1.06).offset(x: x).allowsHitTesting(false).accessibilityHidden(true)
                }
                HStack(spacing: 0) { ForEach(modes, id: \.self) { m in name(m, on: m == under).opacity(m == .ahead && aheadWhy != nil ? 0.4 : 1).frame(width: w, height: g.size.height) } }.allowsHitTesting(false).accessibilityHidden(true)
            }
            .contentShape(Rectangle())   // the track takes the drag, not the knob: that one moves away under it
            .highPriorityGesture(DragGesture(minimumDistance: 3).updating($moved) { v, m, _ in m = v.translation.width }
                .onEnded { v in if let start { let m = Self.at(place(start, v.translation.width), w, modes); if m != mode && (m != .ahead || aheadWhy == nil) { pick(m) } } })
            .animation(still ? nil : .spring(duration: 0.35, bounce: 0.25), value: mode).animation(still ? nil : .spring(duration: 0.3), value: moved == nil)
        }
        .frame(height: four ? 46 : 36).padding(3).background(.primary.opacity(0.09), in: Capsule())
        .accessibilityElement(children: .contain).accessibilityLabel("Play mode")
    }
}

/// A setting's sizes on a slider. The size goes out when the knob is let go; until the receiver has it, the knob stays there, 4 s at most.
struct SizeSlider: View {
    let name: String, values: Values
    @State private var picked: Int?
    @State private var dragging = false

    var body: some View {
        let us = picked ?? values.now, i = values.rows.firstIndex { $0.0 == us } ?? 0
        let text = values.rows.isEmpty ? [] : values.rows[i].1.split(separator: ":", maxSplits: 1).map { $0.trimmingCharacters(in: .whitespaces) }
        VStack(alignment: .leading, spacing: 8) {
            HStack { Text(name); Spacer(minLength: 12); Text(text.first ?? "").fontWeight(.semibold).monospacedDigit() }
            Slider(value: Binding(get: { Double(i) }, set: { picked = values.rows[min(max(Int($0.rounded()), 0), values.rows.count - 1)].0; if !dragging { send() } }),
                   in: 0...Double(max(values.rows.count - 1, 1))) { Text(name) } onEditingChanged: { dragging = $0; if !$0 { send() } }
                .labelsHidden().disabled(values.rows.count < 2).accessibilityValue(text.first ?? "")
            Text(([values.note(us)] + text.dropFirst()).filter { !$0.isEmpty }.joined(separator: " · ")).font(.caption).foregroundStyle(.secondary)
        }
        .task(id: values.now) { if !dragging { picked = nil } }
        .task(id: "\(picked ?? 0) \(dragging)") {
            guard picked != nil, !dragging else { return }
            do { try await Task.sleep(nanoseconds: 4_000_000_000); picked = nil } catch {}
        }
    }
    func send() { if let picked, picked != values.now { values.set(picked) } }
}

/// An icon whose pop-up holds a setting and what else could play. One choice plays alone: while several play, each line says so.
struct PopUp<Icon: View>: View {
    let what: String, all: [Choice], setting: String, values: Values?, run: (String) -> Void, circle: Icon
    @State private var open = false

    var body: some View {
        let several = all.filter(\.on).count > 1
        let does = "Choose " + [values == nil ? nil : "the \(setting.lowercased())", all.isEmpty ? nil : "a different \(what)"].compactMap { $0 }.joined(separator: " or ")
        Button { open.toggle() } label: { circle.contentShape(Rectangle()) }.buttonStyle(.plain).fixedSize().help(does).accessibilityHint(does)
            .popover(isPresented: $open, arrowEdge: .bottom) {
                VStack(alignment: .leading, spacing: 14) {
                    if let values { SizeSlider(name: setting, values: values) }
                    if values != nil && !all.isEmpty { Divider() }
                    if several { Text("\(all.filter(\.on).count) play together").font(.caption).foregroundStyle(.secondary) }
                    ForEach(all) { c in
                        Button { if several || !c.on { run(c.command) }; open = false } label: {
                            HStack(spacing: 8) {
                                Image(systemName: c.on ? "largecircle.fill.circle" : "circle").foregroundStyle(c.on ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
                                Text((several ? "Only " : "") + c.name); Spacer(minLength: 0)
                            }.contentShape(Rectangle())
                        }.buttonStyle(.plain).accessibilityAddTraits(c.on ? .isSelected : [])
                    }
                }.padding(18).frame(width: 270)
            }
    }
}

/// The receiver at a glance: how it plays, the way the music goes, and three ways to play.
struct ReceiverCard: View {
    let tell: Tell, name: String, path: String, dac: String, rate: String
    let mode: PlayMode?, modes: [PlayMode], aheadWhy: String?, buffer: Int, cycle: Int, min: Int, enabled: Bool
    var receivers: [Choice] = [], dacs: [Choice] = [], cycles: Values?, buffers: Values?, usbs: Values?
    let run: (String) -> Void, pick: (PlayMode) -> Void
    var sidebar = false, stepsBelow = false   // the three steps warn themselves

    @Environment(\.colorScheme) private var scheme
    var tone: Color { tell.tone }

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .top, spacing: 0) {
                chooser("Mac", [], "Send cycle", cycles, stop("laptopcomputer", "Your Mac", Bundle.main.infoDictionary?["CFBundleName"] as? String ?? "", menu: cycles != nil))
                line(tone)
                chooser("receiver", receivers, "Receiver buffer", buffers, stop("cpu", name + more(receivers), tell.lost ? "" : path, menu: !receivers.isEmpty || buffers != nil))
                line(tell.lost ? .gray.opacity(0.4) : tone)
                if tell.lost || dac.isEmpty { stop("speaker.wave.2", "DAC", "").opacity(0.4) } else {
                    chooser("DAC", dacs, "USB cycle", usbs, stop("speaker.wave.2", dac + more(dacs), rate, menu: !dacs.isEmpty || usbs != nil))
                }
            }.contentShape(Rectangle()).help(tell.title + ": " + tell.text)   // the status, with the mouse over the lines
                .accessibilityElement(children: .contain).accessibilityLabel(tell.title + ". " + tell.text)

            VStack(alignment: .leading, spacing: 12) {
                if sidebar { Text("Play Mode").font(.subheadline.weight(.semibold)).foregroundStyle(.secondary).padding(.bottom, -4) }
                ModeSlider(mode: mode, modes: modes, aheadWhy: aheadWhy, pick: pick)
                if !stepsBelow, let problem { Label(problem, systemImage: "exclamationmark.triangle.fill").font(.caption).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true) }
            }.disabled(!enabled || tell.lost).opacity(enabled && !tell.lost ? 1 : 0.4)
        }.padding(.vertical, 6)
    }

    func line(_ color: Color) -> some View {
        Capsule().fill(color).frame(height: 5).frame(maxWidth: .infinity).padding(.horizontal, -12).frame(height: 48).contentShape(Rectangle()).help(tell.title + ": " + tell.text)
    }

    /// One colour, as Apple draws its toolbars: only the lines are coloured, they say how it plays.
    func stop(_ icon: String, _ title: String, _ text: String, menu: Bool = false) -> some View {
        VStack(spacing: 2) {
            Image(systemName: icon).symbolVariant(.fill).font(.system(size: 20)).frame(width: 48, height: 48).background(.primary.opacity(0.1), in: Circle())
                .overlay(alignment: .bottomTrailing) {
                    if menu { Image(systemName: "chevron.down.circle.fill").font(.system(size: 17)).symbolRenderingMode(.palette).foregroundStyle(scheme == .dark ? Color.black : .white, scheme == .dark ? Color.white : .black) }
                }.padding(.bottom, 4)
            Text(title).font(.callout).lineLimit(1).minimumScaleFactor(0.75)
            Text(text).font(.caption).foregroundStyle(.secondary).lineLimit(1)
        }.frame(width: 94).accessibilityElement(children: .combine)
    }

    /// " +1": others play along.
    func more(_ c: [Choice]) -> String { let n = c.filter(\.on).count; return n > 1 ? " +\(n - 1)" : "" }

    /// The circle, with a pop-up when there is something to choose: a setting, and what else could play.
    @ViewBuilder func chooser(_ what: String, _ all: [Choice], _ setting: String, _ values: Values?, _ circle: some View) -> some View {
        if all.isEmpty && values == nil { circle } else { PopUp(what: what, all: all, setting: setting, values: values, run: run, circle: circle) }
    }

    static func ms(_ us: Int) -> String { String(format: "%g", Double(us) / 1000) }
    /// The next size that holds whole sends; whole ms from 10 up.
    func near(_ up: Bool) -> Int? {
        let ok = { (b: Int) in b % cycle == 0 && b >= min && b >= 2 * cycle && (b < 10_000 || b % 1000 == 0) }
        return up ? stride(from: buffer / 125 * 125 + 125, through: 500_000, by: 125).first(where: ok)
                  : stride(from: (buffer - 1) / 125 * 125, through: 125, by: -125).first(where: ok)
    }
    /// Nil when the sends fit; else what is wrong, and what would fit.
    var problem: String? {
        if mode == .ahead { return nil }   // whole songs
        if buffer < 2 * cycle { return "This buffer is too small for two sends. Choose \(Self.ms(2 * cycle)) ms or more, or a shorter send cycle." }
        if buffer % cycle == 0 { return nil }
        return "Music still plays, but the sends don't fit evenly. " + [near(false), near(true)].compactMap { $0 }.map(Self.ms).joined(separator: " or ") + " ms would fit."
    }

}

/// A list no taller than its rows, so that what follows it sits right below.
struct Hug: ViewModifier {
    @State private var height: CGFloat?
    func body(content: Content) -> some View {
        if #available(macOS 15, *) {
            content.onScrollGeometryChange(for: CGFloat.self) { $0.contentSize.height + $0.contentInsets.top + $0.contentInsets.bottom } action: { _, h in height = h }
                .frame(maxHeight: height)
        } else { content.background { ScrollSize { h, _ in if height != h { height = h } } }.frame(maxHeight: height) }
    }
}

/// How tall the rows of the list in front of it are, and the list itself. For macOS 14, where SwiftUI doesn't tell.
struct ScrollSize: NSViewRepresentable {
    let tell: (_ rows: CGFloat, _ list: CGFloat) -> Void

    func makeNSView(context: Context) -> Probe { Probe() }
    func updateNSView(_ v: Probe, context: Context) { v.tell = tell; v.soon() }

    final class Probe: NSView {
        var tell: (CGFloat, CGFloat) -> Void = { _, _ in }
        private weak var list: NSScrollView?
        private var tries = 0
        private var foot: CGFloat?   // the room below the last row, known once the list is too short for its rows

        override func viewDidMoveToWindow() { tries = 0; soon() }
        override func hitTest(_ p: NSPoint) -> NSView? { nil }
        func soon() { DispatchQueue.main.async { [weak self] in self?.measure() } }   // not while SwiftUI lays out

        @objc private func measure() {
            guard window != nil else { return }
            if list?.window == nil { find() }
            guard let list, let rows = list.documentView else {
                tries += 1; if tries < 20 { DispatchQueue.main.asyncAfter(deadline: .now() + 0.05) { [weak self] in self?.measure() } }   // the list may come after this
                return
            }
            var h = rows.frame.height
            if let t = rows as? NSTableView {   // it is never shorter than its place, its rows are
                guard t.numberOfRows > 0 else { return }
                let end = t.rect(ofRow: t.numberOfRows - 1).maxY
                if h > list.contentView.bounds.height + 0.5 { foot = h - end }
                h = end + (foot ?? t.rect(ofRow: 0).minY)
            }
            tell(h + list.contentInsets.top + list.contentInsets.bottom, list.frame.height)
        }

        /// The nearest list at the same place in the window.
        private func find() {
            NotificationCenter.default.removeObserver(self)
            let here = convert(bounds, to: nil), middle = NSPoint(x: here.midX, y: here.midY)
            func inside(_ v: NSView) -> NSScrollView? {
                if let s = v as? NSScrollView { return s.convert(s.bounds, to: nil).contains(middle) ? s : nil }
                for u in v.subviews { if let s = inside(u) { return s } }
                return nil
            }
            var up = superview
            while let u = up, list?.window == nil { list = inside(u); up = u.superview }
            guard let list, let rows = list.documentView else { return }
            for v in [list, rows] {
                v.postsFrameChangedNotifications = true
                NotificationCenter.default.addObserver(self, selector: #selector(changed), name: NSView.frameDidChangeNotification, object: v)
            }
        }
        @objc private func changed() { soon() }
    }
}

/// The way of the sound with the panel closed: the three icons, small. With the mouse over them `over` is set, for a PathTag below.
struct PathPill: View {
    let tell: Tell, name: String, path: String, dac: String, rate: String
    var over: Binding<Bool>?
    @State private var soon: Task<Void, Never>?   // a mouse only passing by shows nothing
    var body: some View {
        HStack(spacing: 6) {
            disc("laptopcomputer")
            line(tell.tone)
            disc("cpu")
            line(tell.lost ? .gray.opacity(0.4) : tell.tone)
            disc("speaker.wave.2").opacity(tell.lost || dac.isEmpty ? 0.4 : 1)
        }.padding(.horizontal, 6).contentShape(Rectangle()).accessibilityElement(children: .ignore).accessibilityLabel(about)
            .onHover { on in
                soon?.cancel()
                soon = Task { @MainActor in try? await Task.sleep(for: .milliseconds(on ? 250 : 80)); if !Task.isCancelled { over?.wrappedValue = on } }
            }
            .onDisappear { soon?.cancel(); over?.wrappedValue = false }
    }
    var about: String { (tell.lost ? [tell.title, tell.text] : [tell.title, name, dac, rate]).filter { !$0.isEmpty }.joined(separator: ", ") }
    func line(_ c: Color) -> some View { Capsule().fill(c).frame(width: 14, height: 3) }
    func disc(_ icon: String) -> some View { Image(systemName: icon).symbolVariant(.fill).font(.system(size: 14)).frame(width: 24, height: 24) }
}

/// What the icons of the PathPill stand for, on glass below them. The status only when there is something to do: else the lines say it.
struct PathTag: View {
    let tell: Tell, name: String, path: String, dac: String, rate: String
    var body: some View {
        VStack(spacing: 8) {
            if !tell.quiet { column(tell.title, tell.text) }
            if !tell.lost {
                HStack(alignment: .top, spacing: 22) {
                    column("Your Mac", ""); column(name, path); if !dac.isEmpty { column(dac, rate) }
                }
            }
        }.fixedSize().padding(.horizontal, 18).padding(.vertical, 11).modifier(Glass(shape: RoundedRectangle(cornerRadius: 20)))
    }
    func column(_ title: String, _ text: String) -> some View {
        VStack(spacing: 2) { Text(title).fontWeight(.medium); if !text.isEmpty { Text(text).font(.caption).foregroundStyle(.secondary) } }
    }
}
