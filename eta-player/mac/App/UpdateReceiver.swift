// Gives the receiver a new system from a file the user picks (SPEC 7.5). etad does the sending; this shows it.
// ETA Player never looks for newer versions: the file comes from the user. SPDX-License-Identifier: MIT
import SwiftUI
import UniformTypeIdentifiers
import XPC

extension Etad {
    /// Hands an update file to etad. ask: starts nothing, only says which version it would install. The version, or the error.
    static func update(_ url: URL, ask: Bool) -> (version: String?, error: String?) {
        let fd = open(url.path, O_RDONLY)
        guard fd >= 0 else { return (nil, "ETA Player can't read this file.") }
        let m = xpc_dictionary_create(nil, nil, 0)
        xpc_dictionary_set_string(m, "type", "update")
        xpc_dictionary_set_bool(m, "ask", ask)
        xpc_dictionary_set_fd(m, "fd", fd)
        close(fd)   // XPC keeps its own copy
        let c = xpc_connection_create_mach_service("com.etaaudio.etad.cli", nil, 0)
        xpc_connection_set_event_handler(c) { _ in }
        xpc_connection_resume(c)
        defer { xpc_connection_cancel(c) }
        let r = xpc_connection_send_message_with_reply_sync(c, m)
        guard xpc_get_type(r) == XPC_TYPE_DICTIONARY else { return (nil, "ETA's background service isn't running.") }
        if let e = xpc_dictionary_get_string(r, "error") { return (nil, String(cString: e)) }
        return (xpc_dictionary_get_string(r, "version").map { String(cString: $0) }, nil)
    }

    /// A βETA OS update that brings another system to put beside it: its data starts with "ETA-WITH-OTHER-1" (beta-os kernel/other.h),
    /// or it is larger than the 16 MB βETA OS keeps in memory.
    static func bringsOther(_ url: URL) -> Bool {
        guard let h = try? FileHandle(forReadingFrom: url) else { return false }
        defer { try? h.close() }
        let front = (try? h.read(upToCount: 180 + 16)) ?? Data(), size = (try? h.seekToEnd()) ?? 0
        return front.dropFirst(180).elementsEqual("ETA-WITH-OTHER-1".utf8) || size > 180 + (16 << 20)
    }
}

struct UpdateReceiver: View {
    @ObservedObject var p: Player
    @Binding var file: URL?   // dropped on the window or picked here
    @Environment(\.dismiss) private var dismiss
    @State private var version: String?   // what the file would install, once etad has read it
    @State private var error: String?
    @State private var started = false    // here: an older update's result isn't shown
    @State private var asked = false
    @State private var dropping = false
    @State private var ode = false        // the file puts ODE beside βETA OS
    @State private var understood = false // ODE's earlier trial start failed: the user has read what that means

    /// βETA OS says that ODE had its one trial start on this card and didn't stay. A new file with ODE still gets one.
    var noWayBack: Bool { p.status["rx_no_way_back"] as? Bool == true }

    static let names = ["beta-os": "βETA OS", "lyte-os": "Lyte OS", "ode-os": "ODE"]
    static let ended = ["done", "failed"]
    var system: String { let s = p.status["rx_system"] as? String ?? ""; return Self.names[s] ?? s }
    var running: String { p.status["rx_version"] as? String ?? "" }
    var update: [String: Any]? {
        guard let u = p.status["update"] as? [String: Any], started || !Self.ended.contains(u["state"] as? String ?? "") else { return nil }
        return u
    }
    var busy: Bool { update.map { !Self.ended.contains($0["state"] as? String ?? "") } ?? false }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Update the receiver").font(.title3.bold())
            if let u = update { progress(u) } else { choose }
            HStack {
                Spacer()
                Button(update == nil && version != nil ? "Cancel" : "Close") { dismiss() }.keyboardShortcut(.cancelAction)
                if update == nil, let f = file, version != nil {
                    Button(!ode ? "Stop music and update" : noWayBack ? "Install ODE anyway" : "Install ODE and switch") { start(f) }
                        .buttonStyle(.borderedProminent).disabled(asked || (ode && noWayBack && !understood))
                }
            }
        }
        .padding(20).frame(width: 420)
        .task(id: file) { await look() }
    }

    @ViewBuilder var choose: some View {
        let name = p.status["receiver"] as? String ?? ""
        if system.isEmpty {
            Text(p.status["paired"] as? Bool == true ? "\(name.isEmpty ? "This receiver" : name) can't be updated from here yet. First, write a newer version to its card on your computer."
                                                     : "No receiver is connected.").fixedSize(horizontal: false, vertical: true)
        } else {
            LabeledContent(name.isEmpty ? "Receiver" : name, value: "\(system) \(running)")
            if version != nil, ode {
                Label("Install ODE beside βETA OS, and switch to it?", systemImage: "arrow.right.circle.fill").font(.headline)
                Text("ODE goes into the empty space on the same card. βETA OS stays. The card needs about 1 GB. Sending the file takes a few minutes; then the Pi starts ODE once. If ODE doesn't come up, switch the Pi off and on: βETA OS is back.")
                    .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                if noWayBack {
                    Label("ODE's earlier trial start on this Pi failed. If ODE doesn't start, going back to βETA OS means writing the card again on your computer.", systemImage: "exclamationmark.triangle.fill")
                        .foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true)
                    Toggle("I understand: if ODE doesn't start, going back means writing the card again.", isOn: $understood)
                }
            } else if let version {
                Label("\(system) \(running) becomes \(version)", systemImage: "arrow.right.circle.fill").font(.headline)
                Text("The music stops and the receiver restarts. This takes about a minute. If the new version doesn't work, the receiver goes back to the old one.")
                    .foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Button(file == nil ? "Choose an update file…" : "Choose another file…") { pick() }
                .frame(maxWidth: .infinity, minHeight: 54)
                .overlay { RoundedRectangle(cornerRadius: 8).stroke(dropping ? AnyShapeStyle(.tint) : AnyShapeStyle(.quaternary), style: StrokeStyle(lineWidth: 2, dash: [6])) }
                .onDrop(of: [.fileURL], isTargeted: $dropping) { providers in
                    _ = providers.first?.loadObject(ofClass: URL.self) { u, _ in if let u { Task { @MainActor in file = u } } }
                    return true
                }
        }
        if let error { Label(error, systemImage: "xmark.octagon.fill").foregroundStyle(.red).fixedSize(horizontal: false, vertical: true) }
    }

    @ViewBuilder func progress(_ u: [String: Any]) -> some View {
        let st = u["state"] as? String ?? "", new = u["version"] as? String ?? ""
        switch st {
        case "done" where ode: Label("Done. The Pi now starts ODE. If ODE doesn't show up in a few minutes, switch the Pi off and on: βETA OS comes back.", systemImage: "checkmark.circle.fill")
                .foregroundStyle(.green).fixedSize(horizontal: false, vertical: true)
        case "done": Label("Done. The receiver runs version \(new).", systemImage: "checkmark.circle.fill").foregroundStyle(.green)
        case "failed": Label(u["error"] as? String ?? "The update failed.", systemImage: "xmark.octagon.fill").foregroundStyle(.red)
                .fixedSize(horizontal: false, vertical: true)
        case "sending":
            let pc = u["percent"] as? Int ?? 0
            ProgressView(value: Double(pc), total: 100) { Text("Sending version \(new)") } currentValueLabel: { Text("\(pc)%").monospacedDigit() }
        default:
            ProgressView { Text(["writing": "The receiver is saving the update", "restarting": "The receiver is restarting", "keeping": "The new version works. Finishing the update"][st] ?? "Checking the receiver") }
                .frame(maxWidth: .infinity)
        }
        if busy { Text("Keep the receiver switched on.").foregroundStyle(.secondary) }
    }

    func pick() {
        let o = NSOpenPanel()
        o.allowedContentTypes = [UTType(filenameExtension: "update") ?? .data]
        if o.runModal() == .OK { file = o.url }
    }

    /// etad says what the file is, or why it isn't one for this receiver.
    func look() async {
        version = nil; error = nil; understood = false
        guard !busy, let f = file else { return }
        let beta = p.status["rx_system"] as? String == "beta-os"
        let r = await Task.detached { (Etad.update(f, ask: true), beta && Etad.bringsOther(f)) }.value
        if !Task.isCancelled { version = r.0.version; error = r.0.error; ode = r.1 }
    }

    func start(_ f: URL) {
        asked = true
        Task {
            let r = await Task.detached { () -> (error: String?, status: [String: Any]) in (Etad.update(f, ask: false).error, Etad.ask("status")) }.value
            asked = false
            if let e = r.error { version = nil; error = e } else { p.status["update"] = r.status["update"]; started = true }
        }
    }
}
