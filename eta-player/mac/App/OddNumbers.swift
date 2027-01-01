// An open album whose track numbers look wrong, or Singles, the album at the end: a line above the player that offers To Be Sorted in Tidy Up Library. Which
// numbers do is in eta-library (eta_odd_tracks), from what the library knows already: no file is read, and ETA Meta isn't started. SPDX-License-Identifier: MIT
import SwiftUI

/// What to say about an album's folder.
struct OddNumbers: Equatable {
    let id: Album.ID, folder: String, text: String
    private let tags: String   // to know, once it is closed, whether they are still the same

    /// Nil: nothing looks wrong, or the user closed it and the tags are as they were.
    init?(_ a: Album, settings: UserDefaults = .standard) {
        guard let o = a.odd else { return nil }
        id = a.id; tags = Self.mark(a)
        let f = a.songs[0].folder
        folder = a.id.hasPrefix(f + "\n") ? f : (f as NSString).deletingLastPathComponent   // of "CD 1" the one it is in
        text = Int(o.kind) == ETA_ODD_HIGH ? "The track numbers look wrong: they go up to \(o.number)." : "The track numbers look wrong: \(o.songs) songs have number \(o.number)."
        if Self.closed(settings)[id] == tags { return nil }
    }
    /// Singles: some of its songs may have an album. For the whole music folder, as that is where the albums are.
    init?(singles a: Album, in folder: String, settings: UserDefaults = .standard) {
        id = a.id; tags = Self.mark(a); self.folder = folder; text = "Some of these songs may belong to an album."
        if Self.closed(settings)[id] == tags { return nil }
    }
    func close(_ settings: UserDefaults = .standard) {
        var c = Self.closed(settings)
        c[id] = tags
        settings.set(c, forKey: Self.key)
    }

    private static let key = "oddNumbersClosed"
    private static func closed(_ s: UserDefaults) -> [Album.ID: String] { s.dictionary(forKey: key) as? [Album.ID: String] ?? [:] }
    /// The same at every start, unlike Swift's own hash.
    private static func mark(_ a: Album) -> String {
        let all = a.songs.map { "\($0.track ?? 0)\t\($0.title)\t\($0.artist)\t\($0.albumArtist)\t\($0.album)" }.sorted().joined(separator: "\n")
        return String(all.utf8.reduce(14695981039346656037 as UInt64) { ($0 ^ UInt64($1)) &* 1099511628211 }, radix: 16)
    }
}

// MARK: - How it looks

/// The line, above the player.
struct OddLine: ViewModifier {
    @ObservedObject var library: MusicLibrary
    let ground: AnyView
    @State private var odd: OddNumbers?
    private var open: Album? { library.opened.flatMap { id in library.albums.first { $0.id == id } } }

    func body(content: Content) -> some View {
        VStack(spacing: 10) {
            if let odd {
                HStack(spacing: 10) {
                    Text(odd.text).font(.callout).lineLimit(2)
                    Button("To Be Sorted…") { TidyWindow.shared.show(library, ground: ground, rest: odd.folder) }.help("Opens Tidy Up Library with this folder. Nothing starts before you press Start.")
                    Button { odd.close(); look() } label: { Image(systemName: "xmark") }.buttonStyle(.plain).foregroundStyle(.secondary).help("Don't show this again for this album").accessibilityLabel("Close")
                }
                .padding(.horizontal, 16).padding(.vertical, 8).background(.regularMaterial, in: Capsule())
            }
            content
        }
        .onChange(of: open, initial: true) { look() }
    }
    /// The open album can be several folders with one cover: one line at a time.
    private func look() {
        guard let id = open?.id, let exe = MetaEngine.here, MetaEngine.sorts(exe) else { odd = nil; return }
        if let a = open, a.isSingles { odd = library.folders.first { a.songs[0].path.hasPrefix($0 + "/") }.flatMap { OddNumbers(singles: a, in: $0) }; return }
        odd = library.parts.lazy.filter { library.album(with: $0.songs[0].path) == id }.compactMap { OddNumbers($0) }.first
    }
}
