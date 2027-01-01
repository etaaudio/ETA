// mac/App/AlbumInside.swift: what Album Art suggests for songs without tags. make -C mac test-app
// SPDX-License-Identifier: MIT
import Foundation

@main struct Test {
    static func main() {
        var bad = 0
        func ck(_ what: String, _ ok: Bool) { if !ok { bad += 1; print("FAIL \(what)") } }
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent("eta-inside-\(getpid())"); defer { try? FileManager.default.removeItem(at: dir) }
        func of(_ folder: String, _ files: [String], artist: String = "", title: String = "", shared: Bool = false) -> AlbumInside {
            let d = dir.appendingPathComponent(folder)
            for f in files {
                let u = d.appendingPathComponent(f)
                try! FileManager.default.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true)
                try! Data().write(to: u)
            }
            return AlbumInside.read(d.path, artist: artist, title: title, shared: shared, kinds: ["wav"])
        }
        let comets = of("Paper Comets", ["Paper Comets - Track 1.wav", "Paper Comets - Track 2.wav", "Paper Comets - Track 10.wav", "notes.txt"])
        ck("artist and title from the names", comets.artist == "Paper Comets" && comets.title == "Paper Comets" && comets.guessed)
        ck("its songs, in order", comets.songs.map(\.name) == ["Track 1", "Track 2", "Track 10"])
        let both = of("Lanterns - Live In Session", ["01 One.wav", "02 Two.wav"])
        ck("both from the folder", both.artist == "Lanterns" && both.title == "Live In Session" && both.others == ["Lanterns - Live In Session"])
        let year = of("1976 - A Room at the Harbour", ["01 Harbour Lights Off.wav"])
        ck("a year is no artist", year.artist == "" && year.title == "A Room at the Harbour" && year.others.isEmpty)
        ck("nor part of the title", of("2010- PaperMoonrise", ["01 a.wav"]).title == "PaperMoonrise")
        ck("a title that is a year", of("1984", ["01 a.wav"]).title == "1984" && of("1973-03-04", ["01 a.wav"]).title == "1973-03-04")
        ck("songs by several", of("Mix", ["A - x.wav", "B - y.wav"]).artist == "")
        let tags = of("Some Folder", ["A - x.wav"], artist: "Blöma", title: "Lattice")
        ck("tags go first", tags.artist == "Blöma" && tags.title == "Lattice" && !tags.guessed && tags.others.isEmpty)
        ck("discs", of("Box", ["CD 1/01 a.wav", "CD 2/02 b.wav"]).songs.map(\.id).map { ($0 as NSString).lastPathComponent } == ["01 a.wav", "02 b.wav"])
        ck("other albums' songs are left out", of("Loose", ["A - x.wav"], artist: "A", title: "Other", shared: true).songs.isEmpty)
        ck("an empty folder", of("None", []).title == "None")

        // How many pictures an album without a cover has: invented albums, a picture is any bytes with its name
        func put(_ files: [String: String]) { for (f, d) in files { let u = dir.appendingPathComponent(f); try! FileManager.default.createDirectory(at: u.deletingLastPathComponent(), withIntermediateDirectories: true); try! Data(d.utf8).write(to: u) } }
        put(["Pix/Nora Vale - Glass Harbor/01 a.wav": "", "Pix/Nora Vale - Glass Harbor/IMG_2041.jpg": "1", "Pix/Nora Vale - Glass Harbor/Scans/back.jpg": "2",
             "Pix/Nora Vale - Glass Harbor/Scans/booklet 1.JPG": "3", "Pix/Nora Vale - Glass Harbor/Scans/same as back.jpg": "2", "Pix/Nora Vale - Glass Harbor/Scans/obi.tif": "4",
             "Pix/Nora Vale - Glass Harbor/notes.txt": "5",
             "Pix/Box/box-front.png": "6", "Pix/Box/CD 1/01 a.wav": "", "Pix/Box/CD 2/01 b.wav": "", "Pix/Box/CD 1/disc.jpg": "7",
             "Pix/Bare/01 a.wav": "", "Pix/Bare/Inner Album/01 b.wav": "", "Pix/Bare/Inner Album/cover.jpg": "8"])
        let pix = String(cString: realpath(dir.appendingPathComponent("Pix").path, nil))   // as the engine names folders: "/private/var", not "/var"
        let albums = ["Nora Vale - Glass Harbor", "Box", "Bare", "Bare/Inner Album"].map { pix + "/" + $0 }
        func files(_ a: String) -> [String] { AlbumInside.pictures(pix + "/" + a, among: albums, kinds: ["wav"]).map { String($0.dropFirst(pix.count + 1)) } }
        func pictures(_ a: String) -> Int { files(a).count }
        ck("pictures beside the songs and in Scans, the same bytes once, only those a cover can be made of", pictures("Nora Vale - Glass Harbor") == 3)
        ck("above CD 1 and CD 2, and in them", pictures("Box") == 2)
        ck("the grid shows the one named as a front, not the first by name", files("Box").first == "Box/box-front.png")
        ck("else the first by name", files("Nora Vale - Glass Harbor").first == "Nora Vale - Glass Harbor/IMG_2041.jpg")
        put(["Pix/Named/01 a.wav": "", "Pix/Named/a front.jpg": "a", "Pix/Named/folder.jpg": "b", "Pix/Named/Scans/cover.jpg": "c"])
        ck("folder.jpg beside the songs goes before all others", files("Named").first == "Named/folder.jpg")
        ck("another album's pictures aren't its own", pictures("Bare") == 0)
        ck("a folder that isn't there has none", pictures("Gone") == 0)

        // Pick Covers: the most pictures first, the same order otherwise; none: left out, and counted
        var tour = CoverTour([(id: 1, pictures: 1), (id: 2, pictures: 0), (id: 3, pictures: 5), (id: 4, pictures: 2), (id: 5, pictures: 5), (id: 6, pictures: 0)])
        ck("the most pictures first", tour.ids == [3, 5, 4, 1] && tour.none == 2)
        ck("several pictures need a choice", tour.album == 3 && !tour.quick)
        tour.back(); ck("nothing before the first", tour.album == 3)
        tour.chose(3); tour.skip(); ck("chosen, then skipped", tour.album == 4 && tour.used == [3])
        tour.skip(); ck("one picture: one click", tour.album == 1 && tour.quick)
        tour.back(); tour.back(); ck("back", tour.album == 5)
        tour.chose(5); tour.chose(4); tour.undone(3); tour.skip()
        ck("the end, and what was done", tour.album == nil && !tour.quick && tour.used == [4, 5] && tour.skipped == 2)
        tour.skip(); ck("nothing after the last", tour.album == nil)
        ck("no album without a cover", CoverTour([]).album == nil && CoverTour([(id: 1, pictures: 0)]).none == 1)
        print(bad == 0 ? "ok   what is in an album" : "\(bad) failed"); exit(bad == 0 ? 0 : 1)
    }
}
