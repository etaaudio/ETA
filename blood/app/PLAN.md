# ETA Player's windows in Blood

2.8.1's Mac app (`eta-player/mac/App`, with the library's, the radio's and the receiver panel's views: about 12,000 lines of Swift, of which some 7,000 are
windows and their behaviour) decides what the windows say and do. This page says how they are made here, in which order, and what can't be the same yet.
Lines are estimates, without tests.

## How it is built

- **One state, one `draw`, one `on`.** `app.Window` holds what the windows show. `on` changes it by a message, `draw` paints it. Neither touches the system.
- **`player` decides about the music.** `on` calls it. What it leaves to do (`Player.todo`), the program does and answers with a message. Its tests
  already hold 2.8.1's promises about songs on their way, Pause, Next and Stop, so the windows don't repeat them.
- **The governor is inside ETA Player.** The thin-client role split is not a separate component. The governor, written in Blood, decides sender and receiver cycles and is part of network-wide load balancing: it assigns sender and receiver roles dynamically across the network, including when more than one machine can be the server. Role allocation is fully automatic, with no manual sender or receiver selection. Output devices stay in the right-side menu, ETA output or direct output, and the governor's automatic assignments feed that same menu.
- **Stand-ins** where a package isn't there yet: `app.Shelf` (albums, songs and a plain search) for `library`, `app.Stations` for `radio`, a made-up status for
  `etad`. The windows see only these small types, so the real packages are put in at one place each.
- **Drawn by `ui`**: everything inside a window. **AppKit, called from Blood through `objc`**: what belongs to the system, in the package `app.mac`: menu bar,
  status item, dark and light, files dropped, Now Playing and the media keys.
- **Packages**: `app` (state and drawing; tests need no Mac), `app.mac` (AppKit), `app.main` (the program, a few lines).
- **Tests** go through `ui.Scene` without a screen: clicks, keys and scrolling go in, and what VoiceOver says comes out. `ui.lint_layout` finds what overlaps.
  `eta-player --shot` draws any page to a PNG, in dark and light, here on Linux with wgpu and Mesa.

## Slices, the most used first

| | Slice | From 2.8.1 | Lines |
|---|---|---|---|
| 1 | **Main window**: the bar with Mix / Library, the colour of the cover, dark and light. **Mix**: the large header, the list (state, title, artist and why, album, plays, format, time), empty pages. **Player**: Previous, Play/Pause, Next, Stop, cover, names, time, quality, the line to seek. The alert "ETA" | ETAPlayer, MixPage | 700 |
| 2 | **Covers**: real pictures from files, the small and the large one, kept; the window's colour from the cover | Cover, CoverHue, Covers | 350 |
| 3 | **Library**: the row of leaning covers, its heading and names, the coloured bar with its bubble, the songs of the album in the middle, orders, editions. **Album**: header, songs, versions, menu "Play" | CoverFlow, Covers | 900 |
| 4 | **Search**: field in the bar, boxes, what it finds, suggestions, the colour wheel, Add All | SearchBubble | 450 |
| 5 | **Moods and numbers**: rings, mood row and pop-up, the five cards | MixPage, MixCards | 450 |
| 6 | **More menu, menu bar**, folders of the library, listening log, Album Art switch; drop and Add Music | ETAPlayer, Library, ListeningLog | 400 |
| 7 | **Receiver panel** with Play To and this Mac's own outputs; its icons in the bar and their names | EtaPanel, PlayTo | 1,100 |
| 8 | **Radio** | RadioView | 200 |
| 9 | **Install banner, updates**: of ETA, of the receiver (sheet), Switch to ODE, Uninstall | Install, CheckUpdate, UpdateReceiver | 500 |
| 10 | **System**: status item and its panel, Now Playing, media keys, no rest while music plays, Quit that stops the music first | MenuBar, MediaKeys | 500 |
| 11 | **DSP window**. Written from what users see (FEATURES.md and pictures), never from `Crossfeed.swift`, which is under the MPL | – | 400 |
| 12 | **All pictures of an album**; **Tidy Up Library**, Album Art, Release Dates, To Be Sorted, the Discogs key, with the ETA Meta add-on | CoverFlow, Tidy, ArtPicker, AlbumInside, ReleaseDates, OddNumbers | 1,900 |
| 13 | **iPhone remote, the Mac's side**: Bonjour, TLS with a shared key, the code to scan, Bluetooth, the Music app | Remote* , MusicApp | 700 |

About 8,500 lines, and about half as many of tests.

Slice 13 is as hidden as in 2.8.1: "iPhone Remote…" is in the menu only where the setting `iphoneRemote` exists, it is off until switched on, and nothing
listens before that. The iPhone's app is not part of this.

### Windows, sheets and dialogs

| What | Slice |
|---|---|
| "ETA Player", 1240 × 760, at least 1218 × 560, one window, no tabs. Closing it stops the music | 1, 10 |
| Alert "ETA" with OK, for every error | 1 |
| Search results (pop-up under the field), mood pop-up, all pictures of an album (pop-up) | 4, 5, 12 |
| Open panels: Add Music (files and folders), Add Folder…, an update file, a cover | 6, 9, 12 |
| Listening log: "Clear" / "Cancel" | 6 |
| "Unpair this Mac from the receiver?" | 7 |
| "Update the receiver" (sheet, 420 wide), "Switch to ODE?" / "Not Now", ETA's own update and Uninstall questions | 9 |
| Status item's panel, 320 wide | 10 |
| "Tidy Up Library", a window of its own; "Undo the last move?" | 12 |
| iPhone remote (pop-up with the code) | 13 |

### Menus and shortcuts

| Where | Items | Slice |
|---|---|---|
| App | Check for Updates…, Uninstall ETA…; Hide, Hide Others, Show All, Quit ⌘Q | 6, 9 |
| File | Show Window ⌘N, Close ⌘W | 6 |
| Edit | Undo, Redo, Cut, Copy, Paste, Select All (`ui` has them) | – |
| View | Show Album Art, Show in Menu Bar, Enter Full Screen ⌃⌘F | 6 |
| More | (in the library: folders, Tidy Up Library (Beta)…) Add Music…, Refresh Mix, Go to Where This Plays From, iPhone Remote…, Show Album Art, Show in Menu Bar, DSP…, Listening Log ▸ Pause, Clear… | 6, 11–13 |
| Right-click | Play (album's song), Play and star (station), Unpair… (receiver) | 3, 7, 8 |

Space plays and pauses, ⌘F searches, Escape closes what lies on top, then the album, then the search. In the covers: ← → Home End Return. Two fingers or the
wheel move the covers. ⌘Return searches online in Album Art. Media keys and headphone buttons: slice 10.

## What `ui` can't do yet (Blood 0.0.28)

| Missing | Way around | Left over |
|---|---|---|
| It doesn't say whether the Mac is dark or light | Ask `NSApp.effectiveAppearance` once a second and when the window changes; `WindowSpec.theme` follows | – |
| Files dropped on a window (`CAP_FILE_DROP` is only reserved) | An `NSView` of our own over the content that takes only drops, made with `objc.ClassBuilder` | To be tried on a Mac first |
| "Reduce motion", "Reduce transparency" (reserved, or absent) | Ask `NSWorkspace` once a second | – |
| Leaning covers: pictures are drawn flat only | Blood works the leaning picture out itself, in memory. All covers at rest lean by the same 62°, so each needs two; only those on their way through the middle are drawn again | Softer on their way |
| Liquid Glass on single parts: only behind a whole window, or a blur | The look 2.8.1 has before macOS 26: solid, with a rim and a shadow. `Style.glass` and `frost` where they come close | **Looks different from 2.8.1 on macOS 26** |
| A coloured glow or shadow | A small blurred picture in that colour | – |
| Own items in the menu bar: `ui` makes App, Edit, View and Window itself | Add ours to `NSApp.mainMenu` through `objc`; the items call an object of ours | – |
| Drop-down menus and pop-ups are part of the window, not windows of the system | `ui.kit`'s, drawn in the window | They can't reach over its edge |
| Status item, pop-over from the menu bar, Now Playing | AppKit and MediaPlayer through `objc` | – |
| VoiceOver's named extra actions ("Genre and Format", "Show Controls") | "Genre and Format" is a button of its own for VoiceOver; the status item is AppKit | One stop more |
| A canvas holds 256 strokes and 128 triangles | Split; the wheel and the bar of colours are pictures | – |

**Objective-C: none is planned.** `objc` calls AppKit, makes classes and passes blocks. If a call can't be made from Blood, the piece goes into
`app/mac/*.m`, is named here with its reason, and is as short as it can be. XPC to `etad` is a C interface that Blood calls itself.

## Which programs become one

Later, one app: the player, the menu bar panel (which is part of the player already in 2.8.1; as a separate thing it goes) and the `eta` command (the app's own
binary under another name: `eta status` asks the service and ends, without a window). They share the status, the settings and the words, and are installed
together. Each `main` is a few lines in a package of its own, so that joining them is one more line.

Apart: **`etad`**, the service. It runs as root, from boot, for every user, and holds the network card: nothing with a window belongs in it. **The audio
driver** is loaded by Core Audio into its own process and must stay small. The second process that has the sound of one of this Mac's outputs stays a process
too, so that a stuck output doesn't take the window with it, but it is the same binary, as in 2.8.1.

## macOS

Blood's compiler sets the floor: it builds for macOS 15.0 unless `MACOSX_DEPLOYMENT_TARGET` names another version, and it takes none under **14.4**, because its
threads wait with `os_sync_wait_on_address`, which macOS has from there (`compiler/emit/cc.blood`). Its own programs are released for macOS 15 on Apple silicon.
`ui`'s Mac code asks for what is newer than macOS 14 at run time.

2.8.1 supports macOS 14.0 and Intel. Macs with macOS 14 can update to 14.4 or later, so macOS 14.4 would take: that variable in every build, a Mac with macOS 14.4 to
run all of it on, and whatever that finds. 14.0 to 14.3 would take another way to wait in Blood's own runtime. Intel Macs can only be built for, not on. Nobody has
tried any of it, so none is promised.

## Order of work

Each slice: state and drawing, its tests, pictures in dark and light that were looked at, then a push. What only a Mac can show is listed below, to be built and
pictured there.

### Where this is (paused on December 31, 2026)

- **Slice 1, main window, Mix and the player: done**, with tests and pictures in dark and light. The alert "ETA" is only asked for (`Do.Say`); the program doesn't show it yet.
- **Slice 3, library and album: done**, with tests and pictures. 28 tests passed at the last run, which was before slices 4 to 6 began; `blood lint` had only advice then.
- **Slices 4, 5 and 6 (search, moods and cards, More menu): written, and they check and build. No tests yet, and nobody has looked at their pictures.** Of slice 6 the Mac's menu bar, the
  open panels, drops and the alerts are missing; `Do` only names what the program has to do.
- The program reads real songs from `--music` folders, or from ~/Music. Covers are still drawn, not taken from the files. Slice 2 and 7 to 13: not begun. Search and the service are still stand-ins: `search.blood`, `deck.blood`. The program makes no sound.
- **Next**: run all tests again, look at the pictures of slices 4 to 6 (`--shot FILE log`, `library,search,found`, `library,search,wheel`, `library,log,more`, `moods`), test them, and break the
  code on purpose in a few places. Then slice 7.
- **Known differences so far**: solid parts in place of Liquid Glass; songs don't show through under the bar; menus are drawn in the window; no tooltips yet.
- **Building**: `oracle/etad` doesn't bind, which stops `blood build` for the whole workspace. A workspace of only `eta`, `eta/disk`, `player`, `app` and `app/main` builds. Pictures on Linux need
  Clang 19, wgpu-native v29 in `/usr/local` and Mesa's Vulkan driver.

### To see on a Mac

Nothing was built or run on a Mac yet. First: `app/main` builds and opens; clicks in the bar arrive (it lies where the title bar is); the SF Symbols; how smoothly the covers glide; VoiceOver.
