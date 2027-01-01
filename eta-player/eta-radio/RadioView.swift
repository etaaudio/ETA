// Radio in a player's window: the station that plays large at the top, the user's own below it, and the search. It uses the app's CoverView for its tile's size only. SPDX-License-Identifier: MIT
import SwiftUI

struct RadioView: View {
    @ObservedObject var stations = Stations.shared
    let now: Station?, song: String   // what plays, and what the station says about it
    let busy: Bool                    // it is on its way
    let play: (Station) -> Void, stop: () -> Void
    @State private var sel: String?
    @Environment(\.colorScheme) private var scheme

    private let side = EdgeInsets(top: 0, leading: 28, bottom: 0, trailing: 28)

    var body: some View {
        let looking = !stations.words.trimmingCharacters(in: .whitespaces).isEmpty
        List(selection: $sel) {
            if let top = now ?? stations.mine.first { header(top).listRowSeparator(.hidden).selectionDisabled().listRowInsets(EdgeInsets()) }
            field.listRowSeparator(.hidden).selectionDisabled().listRowInsets(side)
            if looking {
                title("Found")
                ForEach(stations.found) { row($0) }
                if !stations.says.isEmpty { Text(stations.says).foregroundStyle(.secondary).padding(.vertical, 12).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side) }
            } else {
                title("Your Stations")
                ForEach(stations.mine) { row($0) }
                if stations.mine.isEmpty { Text("Find a station, then click its star to keep it here.").foregroundStyle(.secondary).padding(.vertical, 12).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side) }
            }
            Text("The search asks Radio Browser (radio-browser.info), a free directory made by its users. It gets the words you type, and which station you play.")
                .font(.caption).foregroundStyle(.secondary).padding(.vertical, 16).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side)
        }
        .listStyle(.inset).scrollContentBackground(.hidden)
        .contextMenu(forSelectionType: String.self) { ids in
            if let s = station(ids) { Button("Play") { play(s) }; Button(stations.has(s) ? "Remove from Your Stations" : "Add to Your Stations") { stations.star(s) } }
        } primaryAction: { if let s = station($0) { play(s) } }   // double-click
    }

    private func station(_ ids: Set<String>) -> Station? { (stations.found + stations.mine).first { $0.streams.contains { ids.contains($0.id) } } }

    private func title(_ t: String) -> some View {
        Text(t).font(.headline).accessibilityAddTraits(.isHeader).padding(.top, 14).padding(.bottom, 4).listRowSeparator(.hidden).selectionDisabled().listRowInsets(side)
    }

    private var field: some View {
        HStack(spacing: 8) {
            Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
            TextField("Find a station", text: $stations.words, prompt: Text("Find a station by its name")).textFieldStyle(.plain)
            if stations.looking { ProgressView().controlSize(.small) }
            if !stations.words.isEmpty { Button { stations.words = "" } label: { Image(systemName: "xmark.circle.fill") }.buttonStyle(.plain).foregroundStyle(.secondary).help("Clear Search").accessibilityLabel("Clear Search") }
        }.padding(.horizontal, 14).frame(height: 36).frame(maxWidth: 420).background(.primary.opacity(0.09), in: Capsule()).padding(.vertical, 6)
    }

    /// As the playlist's: large, with a button to play it.
    private func header(_ s: Station) -> some View {
        let on = s.same(now)
        return HStack(spacing: 32) {
            RoundedRectangle(cornerRadius: 0).fill(.primary.opacity(0.1)).frame(width: 230, height: 230)
                .overlay { Image(systemName: "dot.radiowaves.left.and.right").font(.system(size: 84, weight: .light)).foregroundStyle(.secondary) }.accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 4) {
                Text(s.name).font(.system(size: 28, weight: .bold)).lineLimit(3)
                Text(on && !song.isEmpty ? song : s.place).font(.system(size: 24)).lineLimit(2)
                streams(s, on && !song.isEmpty ? s.line : s.sound).font(.callout.weight(.semibold)).foregroundStyle(.secondary)
                HStack(spacing: 12) {
                    Button { on ? stop() : play(s) } label: {
                        Label(on ? "Stop" : "Play", systemImage: on ? "stop.fill" : "play.fill").font(.title3.weight(.semibold))
                            .foregroundStyle(scheme == .dark ? .black : .white).frame(width: 130, height: 36).background(.primary, in: Capsule())
                    }
                    star(s).font(.title3.weight(.semibold)).frame(width: 36, height: 36).background(.primary.opacity(0.12), in: Circle())
                    if on, busy { ProgressView().controlSize(.small); Text("Connecting…").foregroundStyle(.secondary) }
                }.buttonStyle(.plain).padding(.top, 24)
            }
            Spacer(minLength: 0)
        }.padding(.horizontal, 28).padding(.vertical, 16)
    }

    /// What the stream is; a menu if the station has others. Another one plays at once if the station does.
    @ViewBuilder private func streams(_ s: Station, _ text: String) -> some View {
        if s.others?.isEmpty ?? true { Text(text) } else {
            Menu {
                Picker("Streams", selection: Binding(get: { s.id }, set: { id in
                    let new = stations.pick(s, id)
                    if s.same(now), now?.id != id { play(new) }
                })) { ForEach(s.streams) { Text($0.sound).tag($0.id) } }.pickerStyle(.inline)
            } label: { HStack(spacing: 5) { Text(text); Image(systemName: "chevron.down").imageScale(.small) }.contentShape(Rectangle()) }
                .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize().help("Streams").accessibilityLabel("Streams, \(s.sound)")
        }
    }

    private func star(_ s: Station) -> some View {
        let has = stations.has(s)
        return Button { stations.star(s) } label: { Image(systemName: has ? "star.fill" : "star").frame(width: 28, height: 28).contentShape(Rectangle()) }
            .buttonStyle(.plain).help(has ? "Remove from Your Stations" : "Add to Your Stations").accessibilityLabel(has ? "Remove from Your Stations" : "Add to Your Stations")
    }

    private func row(_ s: Station) -> some View {
        let on = s.same(now)
        return HStack(spacing: 14) {
            Group { if on { Image(systemName: "speaker.wave.2.fill").accessibilityLabel("Playing") } else { Image(systemName: "radio").foregroundStyle(.secondary).accessibilityHidden(true) } }.frame(width: 26)
            VStack(alignment: .leading, spacing: 1) {
                Text(s.name).fontWeight(on ? .semibold : .regular)
                if !s.place.isEmpty { Text(s.place).font(.callout).foregroundStyle(.secondary) }
            }.frame(maxWidth: .infinity, alignment: .leading)
            streams(s, [s.codec, s.kbits > 0 ? "\(s.kbits)" : ""].joined(separator: " ")).foregroundStyle(.secondary).frame(width: 104, alignment: .leading)
            star(s)
        }.lineLimit(1).frame(minHeight: 52).tag(s.id).listRowInsets(side)
    }
}
