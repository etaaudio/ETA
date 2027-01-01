// The cards of Mix: the listener's own numbers (Insights.swift), from the listening log on this Mac. SPDX-License-Identifier: MIT
import SwiftUI

private extension Color {
    static let eta = Color(hue: 0.72, saturation: 0.5, brightness: 0.86)   // the purple of a window without a cover
    /// Told apart with any kind of colour blindness (Okabe and Ito's), and on both grounds. The names and numbers say the same.
    static let parts: [Color] = [0x0072B2, 0xE69F00, 0x009E73, 0xCC79A7, 0x56B4E9].map { Color(red: Double($0 >> 16) / 255, green: Double($0 >> 8 & 255) / 255, blue: Double($0 & 255) / 255) }
}

/// One line when there are no numbers, or no room for the cards: the songs stay in view.
struct MixCards: View {
    @ObservedObject var log: ListeningLog
    let library: () -> @Sendable () -> [MixSong], songs: Int   // songs: a change of the library
    let room: Bool   // the window is tall enough for them
    @AppStorage("mixCards") private var open = true
    @AppStorage("albumArt") private var art = true
    @State private var i: Insights?

    private struct Key: Equatable { let changes: Int, paused: Bool, songs: Int, day: Date }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            if log.paused {
                HStack(spacing: 8) { Text("The listening log is paused, so there are no numbers."); Button("Resume") { log.pause(false) }.buttonStyle(.link) }
            } else if let i {
                HStack(spacing: 8) {
                    Text(open && room ? Insights.span : "\(Insights.span): \(i.songs) song\(i.songs == 1 ? "" : "s"), \(MenuBarPanel.time(i.seconds))").fontWeight(.semibold)
                    if room { Button(open ? "Hide Numbers" : "Show Numbers") { open.toggle() }.buttonStyle(.link) }
                }
                if open && room { cards(i) }
            } else { Text("No numbers yet: the listening log is empty. Play a song, and it counts. The log stays on this Mac.") }
        }.font(.callout).foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .leading)
            .task(id: Key(changes: log.changes, paused: log.paused, songs: songs, day: Calendar.current.startOfDay(for: .now))) {
                guard let e = log.entries else { i = nil; return }
                let songs = library()
                let new = await Task.detached(priority: .userInitiated) { Insights(plays: e.plays, ends: e.ends, library: songs()) }.value
                if !Task.isCancelled { i = new }
            }
    }

    private func cards(_ i: Insights) -> some View {
        HStack(alignment: .top, spacing: 12) {
            StreakCard(i: i).frame(minWidth: 236)
            VStack(spacing: 12) {
                NumberCard(title: "Songs", number: i.songs.formatted(), below: Self.compared(i.songsToday == 0 ? "None yet today" : "\(i.songsToday) today", i.songsBefore.map { Double(i.songs - $0) }) { "\(Int($0).formatted()) " })
                NumberCard(title: "Time", number: MenuBarPanel.time(i.seconds), below: Self.compared("\(MenuBarPanel.time(i.secondsToday)) today", i.secondsBefore.map { i.seconds - $0 }) { MenuBarPanel.time($0) + " " })
            }.frame(minWidth: 176)
            GaugeCard(i: i).frame(minWidth: 184)
            GenresCard(shares: i.genres).frame(minWidth: 206)
            ArtistsCard(artists: i.artists, art: art).frame(minWidth: 206)
        }.frame(height: 270)
    }
    /// "3 today, 12 more than the 30 days before".
    private static func compared(_ today: String, _ more: Double?, _ say: (Double) -> String) -> String {
        guard let more else { return today }
        return today + (more == 0 ? ", as many as before" : ", \(say(abs(more)))\(more > 0 ? "more" : "less") than the 30 days before")
    }
}

/// Paper in light mode, a pale glass in dark. dark: always the darker one.
private struct Card<Content: View>: View {
    let title: String
    var dark = false
    @ViewBuilder let content: Content
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(title).font(.callout.weight(.bold)).foregroundStyle(.primary).accessibilityAddTraits(.isHeader)
            content
        }.padding(14).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            .background(dark ? Color(hue: 0.72, saturation: 0.45, brightness: 0.2) : scheme == .dark ? .white.opacity(0.09) : Color(red: 1, green: 0.995, blue: 0.98).opacity(0.92), in: RoundedRectangle(cornerRadius: 20, style: .continuous))
            .environment(\.colorScheme, dark ? .dark : scheme)
            .contentShape(Rectangle()).onTapGesture {}   // a click beside the cards leads to the library, one on them doesn't
            .accessibilityElement(children: .contain).accessibilityLabel(title)
    }
}

private struct Big: View {
    let text: String
    var size: CGFloat = 34
    var body: some View { Text(text).font(.system(size: size, weight: .bold, design: .rounded)).monospacedDigit().foregroundStyle(.primary).lineLimit(1).minimumScaleFactor(0.5) }
}

private struct NumberCard: View {
    let title: String, number: String, below: String
    var body: some View {
        Card(title: title) {
            Big(text: number, size: 30).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
            Text(below).font(.caption).foregroundStyle(.secondary).lineLimit(2).fixedSize(horizontal: false, vertical: true)
        }
    }
}

/// The days in a row with music, and a calendar of twelve weeks.
private struct StreakCard: View {
    let i: Insights
    var body: some View {
        Card(title: "Streak") {
            HStack(alignment: .firstTextBaseline, spacing: 6) { Big(text: "\(i.streak)").fixedSize(); Text(i.streak == 1 ? "day in a row" : "days in a row").foregroundStyle(.secondary) }
            Text("Longest: \(i.longest) day\(i.longest == 1 ? "" : "s")").font(.caption).foregroundStyle(.secondary)
            Spacer(minLength: 0)
            HStack(alignment: .top, spacing: 4) {
                ForEach(Array(i.weeks.enumerated()), id: \.offset) { n, week in
                    VStack(spacing: 3) {
                        Text(month(n)).font(.system(size: 9)).fixedSize().frame(width: 13, height: 11, alignment: .leading)
                        ForEach(week, id: \.day) { d in
                            RoundedRectangle(cornerRadius: 3.5).fill(d.played ? AnyShapeStyle(Color.eta) : AnyShapeStyle(.primary.opacity(0.1))).frame(width: 13, height: 13)
                                .overlay { if d.day == i.weeks.last?.last?.day { RoundedRectangle(cornerRadius: 3.5).strokeBorder(.primary, lineWidth: 1.2) } }
                        }
                    }
                }
            }.accessibilityElement(children: .ignore).accessibilityLabel("Music on \(i.weeks.joined().count { $0.played }) of the last \(i.weeks.joined().count) days")
        }
    }
    /// Over the first week that begins in a month.
    private func month(_ n: Int) -> String {
        guard let d = i.weeks[n].first?.day, n > 0, let before = i.weeks[n - 1].first?.day, !Calendar.current.isDate(d, equalTo: before, toGranularity: .month) else { return "" }
        return d.formatted(.dateTime.month(.abbreviated))
    }
}

/// How many of Mix's songs were heard to the end.
private struct GaugeCard: View {
    let i: Insights
    var body: some View {
        Card(title: "Good picks", dark: true) {
            Spacer(minLength: 0)
            ZStack(alignment: .bottom) {
                Half(part: 1).stroke(.white.opacity(0.18), style: StrokeStyle(lineWidth: 12, lineCap: .round))
                if let g = i.gauge, g > 0 { Half(part: Double(g) / 100).stroke(Color.eta, style: StrokeStyle(lineWidth: 12, lineCap: .round)) }
                Big(text: i.gauge.map { "\($0)%" } ?? "?").accessibilityLabel(i.gauge.map { "\($0) percent" } ?? "Not known yet")
            }.frame(height: 84).padding(.horizontal, 8)
            Text(i.gauge == nil ? "\(i.missing) more song\(i.missing == 1 ? "" : "s") from Mix, and you see how well it picks" : "\(i.heard) of \(i.ended) songs from Mix heard to the end")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true).frame(maxWidth: .infinity, alignment: .leading)
            Spacer(minLength: 0)
        }
    }
}

/// The upper half of a ring, from the left.
private struct Half: Shape {
    let part: Double
    func path(in r: CGRect) -> Path { Path { $0.addArc(center: CGPoint(x: r.midX, y: r.maxY - 6), radius: min(r.width / 2, r.height) - 8, startAngle: .degrees(180), endAngle: .degrees(180 + 180 * part), clockwise: false) } }
}

private struct GenresCard: View {
    let shares: [Insights.Share]
    private func colour(_ n: Int) -> Color { shares[n].kind == .genre ? .parts[n % Color.parts.count] : .gray.opacity(shares[n].kind == .other ? 0.75 : 0.4) }
    var body: some View {
        Card(title: "Genres") {
            if shares.isEmpty { Text("Play a few songs to see your genres.").font(.caption).foregroundStyle(.secondary) } else {
                GeometryReader { g in
                    HStack(spacing: 2) { ForEach(shares.indices, id: \.self) { n in Rectangle().fill(colour(n)).frame(width: max(2, (g.size.width - 2 * CGFloat(shares.count - 1)) * CGFloat(shares[n].percent) / 100)) } }.frame(maxWidth: .infinity, alignment: .leading)
                }.frame(height: 14).clipShape(Capsule()).accessibilityHidden(true)
                VStack(spacing: 7) {
                    ForEach(shares.indices, id: \.self) { n in
                        HStack(spacing: 8) {
                            RoundedRectangle(cornerRadius: 3).fill(colour(n)).frame(width: 12, height: 12)
                            Text(shares[n].name).foregroundStyle(.primary).lineLimit(1)
                            Spacer(minLength: 4)
                            Text("\(shares[n].percent)%").monospacedDigit()
                        }.accessibilityElement(children: .ignore).accessibilityLabel("\(shares[n].name), \(shares[n].percent) percent")
                    }
                }.padding(.top, 4)
            }
        }
    }
}

private struct ArtistsCard: View {
    let artists: [Insights.Artist], art: Bool
    var body: some View {
        Card(title: "Top artists") {
            VStack(alignment: .leading, spacing: 8) {
                ForEach(0..<4, id: \.self) { n in
                    if n < artists.count {
                        HStack(spacing: 10) {
                            picture(artists[n]).frame(width: 30, height: 30).clipShape(Circle())
                            VStack(alignment: .leading, spacing: 0) {
                                Text(artists[n].name).foregroundStyle(.primary)
                                Text(MenuBarPanel.time(artists[n].seconds)).font(.caption).monospacedDigit()
                            }.lineLimit(1)
                        }.accessibilityElement(children: .ignore).accessibilityLabel("\(n + 1), \(artists[n].name), \(MenuBarPanel.time(artists[n].seconds))")
                    } else {
                        HStack(spacing: 10) {
                            Circle().strokeBorder(.primary.opacity(0.25), style: StrokeStyle(lineWidth: 1.2, dash: [3, 3])).frame(width: 30, height: 30)
                            Capsule().fill(.primary.opacity(0.1)).frame(width: [104, 76, 92, 60][n], height: 9)
                        }.accessibilityHidden(true)
                    }
                }
            }
            if artists.count < 4 { Text("Play a few more songs to see your top artists.").font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true) }
        }
    }
    @ViewBuilder private func picture(_ a: Insights.Artist) -> some View {
        if art, let p = a.picture { CoverView(url: URL(fileURLWithPath: p), side: 32) } else { ZStack { Color.eta.opacity(0.35); Text(a.name.prefix(1).uppercased()).fontWeight(.semibold).foregroundStyle(.primary) } }
    }
}
