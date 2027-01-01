// Where the music goes: an ETA receiver, or one of this Mac's own outputs. SPDX-License-Identifier: MIT
import SwiftUI

/// The row at the panel's foot, with the menu of what there is.
struct PlayTo: View {
    @ObservedObject var p: Player
    @State private var all: [Here.Device] = []

    var body: some View {
        HStack(spacing: 10) {
            Tile(icon: "hifispeaker")
            Text("Play To")
            Spacer(minLength: 8)
            Menu {
                choice("ETA receiver", on: p.here == nil) { p.playTo(nil) }
                Divider()
                ForEach(all) { d in choice(d.name, on: p.here?.id == d.id) { p.playTo(d) } }
            } label: { Value(text: p.here?.name ?? "ETA receiver") }.menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden)
        }
        .padding(.horizontal, 16).frame(height: 48).overlay(alignment: .top) { Divider() }
        .task { while !Task.isCancelled { let now = await Task.detached { Here.all() }.value; if now != all { all = now }; try? await Task.sleep(for: .seconds(2)) } }   // one is plugged in
    }

    func choice(_ name: String, on: Bool, _ pick: @escaping () -> Void) -> some View { Toggle(name, isOn: Binding(get: { on }, set: { _ in if !on { pick() } })) }
}

/// In place of the receiver's settings.
struct HereCard: View {
    @ObservedObject var p: Player
    @AppStorage("convert") private var convert = true
    @AppStorage("volume") private var volume = 100.0
    @State private var rate = 0
    @State private var dop = false
    @State private var rates: [Int] = []
    @AppStorage("precise") private var precise = false
    @AppStorage("album queue") private var queue = true

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(p.here?.name ?? "", systemImage: "hifispeaker.fill").font(.headline).lineLimit(2).padding(.trailing, 40)   // clear of the ✕
            Text("Turn the volume down before you press play. Music can be much louder here than other sounds.")
            Toggle(isOn: Binding(get: { convert }, set: { on in convert = on; Task.detached { Here.shared.convert(on) } })) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Convert When Needed")
                    Text("Changes a song only if this device can't play it, or if you use the settings below. Lossy songs such as MP3 play at up to 4× their sample rate.").font(.caption).foregroundStyle(.secondary)
                }.frame(maxWidth: .infinity, alignment: .leading)
            }.toggleStyle(.switch).controlSize(.small)
            if convert {
                let dsd = p.player?["dop"] as? Bool == true
                HStack(spacing: 8) {
                    Image(systemName: volume < 0.5 ? "speaker.slash.fill" : "speaker.wave.2.fill").foregroundStyle(.secondary).frame(width: 22)
                    Slider(value: Binding(get: { volume }, set: { volume = $0.rounded(); Task.detached { Here.shared.setVolume() } }), in: 0...100).controlSize(.small).accessibilityLabel("Volume")
                    Text("\(Int(volume)) %").monospacedDigit().foregroundStyle(.secondary).frame(width: 46, alignment: .trailing)
                }.disabled(dsd).help(dsd ? "DSD can't be turned down" : "Below 100 %, the music is dithered: very quiet noise hides rounding errors")
            }
            HStack {
                Text("Sample Rate")
                Spacer(minLength: 8)
                Picker("Sample Rate", selection: Binding(get: { made ? rate : 0 }, set: { r in rate = r; if r > 0 { converts() }; if let id = p.here?.id { Here.choose(r, id); if r > 0 { Here.off(id, false) } }; Task.detached { Here.shared.dither(); Here.shared.rate() } })) {
                    Text("Automatic").tag(0)
                    ForEach(rates, id: \.self) { Text("\(String(format: "%g", Double($0) / 1000)) kHz").tag($0) }
                    if !Here.dsd(rates).isEmpty { Divider(); ForEach(Here.dsd(rates), id: \.self) { Text("DSD\($0) (DoP)").tag($0) } }
                }.labelsHidden().fixedSize()
            }.help("Automatic uses each song's own sample rate if this device supports it, and up to 4 times that for lossy songs. If a song has no sound, choose 48 kHz. Choose DSD only if your DAC supports DSD over PCM (DoP). DSD is often quieter.")
            if !Here.dsd(rates).isEmpty {
                HStack {
                    Text("DSD Songs")
                    Spacer(minLength: 8)
                    Picker("DSD Songs", selection: Binding(get: { dop }, set: { on in dop = on; Task.detached { Here.shared.dop(on) } })) { Text("Automatic").tag(false); Text("DoP").tag(true) }.labelsHidden().fixedSize()
                }.help("Automatic converts DSD songs to PCM. Choose DoP only if your DAC supports DSD over PCM: on others you hear only faint noise. It counts from the next song.")
            }
            if made, Here.dsd(rates).contains(rate) {
                HStack {
                    Text("DSD Modulator")
                    Spacer(minLength: 8)
                    Picker("DSD Modulator", selection: Binding(get: { precise }, set: { on in precise = on; Task.detached { Here.shared.precise(on) } })) { Text("Standard").tag(false); Text("Precision").tag(true) }.labelsHidden().fixedSize()
                }.help("How music is turned into DSD. Precision (7th order) has less noise near 20 kHz than Standard (5th order)")
            }
            Toggle(isOn: Binding(get: { queue }, set: { on in queue = on; Task.detached { Here.shared.queue(on) } })) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Album Queue")
                    Text("Long DSD songs that don't fit in this computer's memory load while they play.").font(.caption).foregroundStyle(.secondary)
                }.frame(maxWidth: .infinity, alignment: .leading)
            }.toggleStyle(.switch).controlSize(.small)
            if p.hereVolume >= 0, p.hereVolume < 0.995, p.player?["bit_perfect"] as? Bool == true { Label("This device's volume is at \(Int((p.hereVolume * 100).rounded())) %. For bit-perfect sound, set it to 100 %.", systemImage: "exclamationmark.triangle.fill").foregroundStyle(.orange) }
            if p.player?["dop"] as? Bool == true || p.player?["to_dsd"] as? Int ?? 0 > 0 { Label("If you hear only faint noise, this device doesn't support DSD over PCM (DoP).", systemImage: "exclamationmark.triangle.fill").foregroundStyle(.orange) }
            Text("While music plays, other apps have no sound on this device. Their sound comes back 5 seconds after the music stops. If you quit ETA Player, the music stops.").foregroundStyle(.secondary)
        }
        .font(.callout).fixedSize(horizontal: false, vertical: true).frame(maxWidth: .infinity, alignment: .leading).padding(16)
        .task(id: p.here?.id) { while let id = p.here?.id, !Task.isCancelled { let has = await Task.detached { (Here.rates(id), Here.rate(id), Here.dop(id)) }.value; (rates, rate, dop) = has; try? await Task.sleep(for: .seconds(2)) } }   // it may be plugged in later
    }
}

extension HereCard {
    /// DSD, like crossfeed, needs Convert When Needed; a plain rate without it says what plays.
    private var made: Bool { convert || rate > 1000 }
    private func converts() { if !convert { convert = true; Task.detached { Here.shared.convert(true) } } }
}

/// In the bar, in place of the way to the receiver.
struct HerePill: View {
    let name: String
    var body: some View { Label(name, systemImage: "hifispeaker.fill").labelStyle(.titleAndIcon).lineLimit(1).truncationMode(.tail).frame(maxWidth: 128).padding(.horizontal, 6).contentShape(Rectangle()) }
}
