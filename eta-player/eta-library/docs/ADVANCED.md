# ETA Library: advanced

[Back to the simple page](../README.md)

The music library for ETA's players: your albums as a row of covers to flick through, sorted by color, by tempo, by key, by genre, by format, by artist or by decade, with a
search that looks through every tag.

**Status (2026-12-25):** new. Part of [ETA Player](https://github.com/etaaudio/ETA) on the Mac from its next version on; also runs as a small app of its own.

```
eta-library ─▶ ETA Player
```

## Try it

`make && open "build/ETA Library.app"` on macOS 14 or later, with Xcode or its Command Line Tools. Add a folder, on the Mac or a NAS.
This app plays through macOS, so not bit-perfect.

## Order

*   **Tempo**: slow to fast in steps of 10 BPM, and in each step round the Camelot wheel: 1A, 1B, 2A and so on to 12B. Neighbors on it are keys that go well together. From the BPM tags; an album without any is listened to, three songs of it, and shows "≈". Such a guess
    can be half or double the tempo you would tap. The key is always listened for, in the same three songs, and is a guess too: on 300 test songs put together from loops
    whose key is known, 65% were right and 70% had the right number. Key tags aren't read yet.
*   **Key** (click Tempo again; once more goes back): round the Camelot wheel, each key slow to fast. Albums without one come last.
*   **Color**: round the color wheel by the cover's strongest color, then white, grey and black covers.
*   **Genre**: A to Z, each by color. From the genre tags: the one most of the album's songs have, and the first of "Jazz; Fusion".
    "Hip-Hop" and "hip hop" are one genre. Albums without the tag come last.
*   **Format**: DSD first, DSD1024 to DSD64. Then lossless by sample rate, the highest first: 192 kHz, 96 kHz, 48 kHz and so on. Albums with the same rate stand by file type
    (FLAC, ALAC, WAV, AIFF), then by bits, then by artist and year. MP3 and the like come after that. `format:hi-res` finds lossless above 48 kHz or 16 bits, `format:cd` 44.1 or 48 kHz with 16 bits. An album counts as the format most of its songs have.
*   **Genre + Format** (double-click Genre or Format): A to Z, and within each genre by format as above.
*   **Artist**: A to Z, "The Beacons" under B, and each artist's albums from the first to the last.
*   **Decade**: by when an album first came out, the oldest first, to the day where the tags have it. An original date in the tags (`ORIGINALDATE` or `ORIGINALYEAR`, in ID3 `TDOR` or `TORY`) wins over the file's date,
    so a 2004 remaster of an album from 1977 stands in the 1970s, shows 1977 and is found by `year:1977`. Of several years in an album the earliest counts.
    January 1 counts as the year alone, as many programs write it so. Albums without a year come last. Its sections are decades, "1970s", and by artist letters.

The glass bar below the covers is the whole library. By color it runs round the color wheel, then from white to black; by tempo from slow to fast, by key round the Camelot wheel. By genre and by format one stands after the other. Each album has the same share, so the bar is always full, and a color, a genre or a sample rate is as long as the part of your albums that have it. The bubble is where you are: drag it or scroll on the bar, and the covers follow.
Click the bar to go there. Drag beside the bubble to show only those albums: it stretches over them. Drag beside it again, or click ✕, to show all of them.
By genre, format, artist and decade, the section you are in stands large above the covers, and the names of the sections stand along the bar: click one to go to its first album. Where there isn't room for all, the largest sections keep theirs, and the one you are in always shows. By tempo and by key, the album's own stands large there.
In every order but Color, the 10 BPM, key, genre, format, letter or decade you are in is lit, and the bubble is as long as it: drag it to go through them. By tempo and by key, each album has the color of its key on the Camelot wheel, grey without one; by genre, the covers of each genre run through their colors; by format, also within genres, each part has the color of its sample rate.
Below a cover are only its name and artist. Its format, genre, tempo, color and year are on the album's own page, where one drop is the color of its sample rate and the other that of the cover: 44.1 kHz red, 48 orange, 88.2 yellow, 96 green, 176.4 light blue, 192 blue, 352.8 magenta, 384 purple, 705.6 and 768 pale pink, DSD white. MP3 and the like have none. By tempo and by key there is also one for the key, with its Camelot number.
Scrolling over the covers goes faster once you have passed 20 albums in one go, up to ten times. Rest for half a second or turn back, and it goes album by album again.
The bar keeps its colors while you scroll. The window takes the color of a cover once you stop there.

Click the middle cover, or press Return, to open the album: its songs, and a button to play it. Click beside it, or press Escape, to go back to the covers. Another order leads back to them too, with that album in the middle.
Double-click a cover, also one at the side, to play its album.
On the album's page, double-click the cover to go through all its pictures: those in its folder and in folders there without music, such as "Scans", and those inside the songs.
Dropping an album that is in the library already, its folder or its songs, opens it too.

## Albums that are one

Albums with the same album tag and artist show as one, whatever their covers; not if their songs have the same numbers but other titles, as on two albums called "Kaleido". Albums with the same songs, each as long, are one too, whatever they are called.
Editions of an album by the same artist are one too, whatever their covers: "Undertow", "Undertow [2009 Mono Remaster]" and "Undertow (Deluxe Edition)", if at least half the songs of the shorter one are in the other, by title or as long in the same order. The album's page lists each edition under its own heading, and Play plays one of them. So are "Undertow (Live at Dover)", "(Demos)", "(Acoustic)" or "(2018 Mix)" if they have the same songs; "(Marlow's Version)" is another album.
Punctuation, "The", the year or artist before the title and "&" don't matter, and "Paper Album (Disk 2) [MFSL]" goes with "The Beacons (Paper Album) [Disc 2] [2009 Mono Remaster]". "Volume 1 (1980-1982)", "Volume 2 1982-1984" and so on of one artist, with no name of their own, are one box if they have no covers.
The name after the year in a box's title counts as the album's. Also, an album from a box, such as "The Complete Studio Recordings - 1971 Velvet Parallax IV", goes with "Velvet Parallax IV" if three quarters of the longer one's songs are in the other and about as long.
A label, a catalogue number or "Live" at the end of the title, as in "Early Lighting - RCA", needs most songs to be the same. A bonus disc, "(Side 4)", or a deluxe or live edition with none of the album's songs still goes with it, if there is only one album of that name and it isn't the artist's own: "Kaleido" can be any of several. "Sol Aveline" and "Sol Aveline and the Harbourmasters", or "Finch, Marlow" and "Marlow Finch", are the same artist here.
`EditionsButton`, the round button beside the orders, is lit while editions are one; a click shows each by itself instead; copies and other formats of one edition are still one album. The library remembers it. In a player's bar: `EditionsButton(on: $library.editions)`.
In `Unsorted`, where ETA Meta puts what it can't sort, the album tag is enough for songs of different artists. Songs that are still alone then are in one album, **Singles**, at the end in every order; one that an album has already, as good or better, isn't shown again. It is the same song if title, length and artist are the same, or if it has no artist and only one artist has such a song. This is only how it looks: no file moves.

Albums with the same cover show as one as well, if they have the same artist or the same title: a copy in another folder, a deluxe edition, or a compilation kept in a folder for each artist.
A song that is there twice in the same file type, sample rate and bit depth shows once, unless it is of another mastering; of two copies in one folder, with the same track number, the one with the higher bitrate. The same album in another format stays, under its own heading, the best format first; Play plays that one. Of several masterings, one by MFSL (Mobile Fidelity) comes first, also if only its folder's name says so, then the others, then the normal album, whatever their formats, and concerts and special mixes after it. Your files are never changed.

Discs with their number in the title, such as "(Disc 1)" and "(Disc 2)", become one album without the number. Two versions in the same format, such as mono and stereo, both stay and show their names. A copy without a picture joins the album with the same artist and title.

The cover may be another size or quality. If neither title begins with the other, it must be the same picture: concert series often change only a few small words. With an older index, copies with the very same picture are one at once; the other covers are looked at once more, also while music plays.

## Search

Every word must be in the song's title, artist, album, genre, composer, year or file name; capitals and accents don't matter.
Click beside the covers, or press Escape, to leave the search: the album in the middle stays there.
Fields narrow it down: `artist:"odalys verne"` `title:` `album:` `genre:` `composer:` `year:1959` `year:1970-1979` `bpm:118-126` `bpm:>140`
`color:blue` (red, orange, yellow, green, cyan, blue, purple, pink, white, grey, black) `cover:hat` `format:dsd` (`dsd256`, `hi-res`, `cd`, a sample rate such as `44.1`, or a file type such as `flac`; `format:` alone lists yours).

A sample rate is exact: `format:48` doesn't find 384 kHz. `format:44.1`, `44.1k`, `44.1khz` and `44.1 kHz` are the same, and so is `44`, as `88` is 88.2 and `176` is 176.4.
MP3, AAC and WMA count too, though the Format order has them under their own names: `format:44.1 format:flac` leaves them out. DSD goes by its own names, such as `dsd64`.
Without `format:`, a number is a word like any other, for titles and years; the search bubble then suggests the sample rate, if your library has it.

A color, with `color:` or without, finds blue covers first, then albums with "blue" in any tag or file name.

`color:` alone shows a color wheel: drag the drop, and the albums below follow. Let go, and it rests on the nearest color your covers have. White, grey and black stand below it. Click the color's name to keep it and search on.

`SearchBubble.swift` is the same search for a player's bar: `SearchBar` is a looking glass that grows into the field and stays as wide as the filter, and `SearchBubble` goes below it. It suggests filters while you type and lists what your library has for each,
the most albums first, and adds what it finds to a playlist. An album is one line; a song stands alone when no other song of its album fits.

When nothing fits as it is written, words may have a letter wrong, missing or too many: one from 5 letters, two from 8.

### Three processors

Each does what it is fastest at (100,000 songs, M1, typing with pauses, middle of 9 tries):

| | Does | Before | Now |
|---|---|---|---|
| Graphics chip | finds a word, typos too, in a list of all the different words | 9.4 ms | 0.7–1.4 ms |
| Processor | puts the albums in all four orders beforehand, in the background | | |
| Neural engine | names what is on the covers, once for each album | | 7–13 ms a cover |
| | A whole search with a typo | 20–39 ms | 4–9 ms |

The word list (`WordList.swift`) is made again after each change, in about half a second for 100,000 songs. Until it is there, and on a Mac whose graphics chip
can't, C does the search. With fewer than 20,000 different words C is faster, and does it always. The list knows single words: with a typo, a match no longer runs
from the end of one word into the next.

A click on an artist's name shows only their albums: `artist:"=arlo"`, with the `=` for the whole name. Without it, `artist:arlo` finds Marlow Finch Trio too.

`cover:hat` finds albums with a hat on the cover; `cover:` alone lists what is on yours. macOS's own picture recognition names it, on the Mac itself. Only what it is
at least half sure of counts: with 50 jazz covers it then named nothing that wasn't there, but it missed most trumpets.
The covers are looked at while the songs are read. While music plays, only those of albums in the queue are; the others get their turn when it stops.

### What we tried

We tried several ways to find words with typos, on an M1 (average of six words):

| Way | 3,000 songs on a NAS | 100,000 songs |
|---|---|---|
| C, all cores | 0.2 ms | 9.4 ms |
| Swift, all cores | 0.2 ms | 9.1 ms |
| Rust, all cores | 0.3 ms | 11 ms |
| C, Rust or Swift, one core | 1 ms | 51–56 ms |
| Graphics chip | 0.4 ms | 2.5 ms |
| List of all the different words, one core | under 0.01 ms | 1.0–1.4 ms |
| Letter patterns as vectors: processor, graphics chip, or neural engine allowed | 0.8–0.9 ms | 4.3–4.9 ms |

The vectors
compare whole words, so they are a poor fit for half-typed ones. We also tried macOS's
built-in AI: 1.3 seconds for a sentence, and it made up artists. Apple's language vectors for song titles, to find "winter" songs
without the word: some good finds, more wrong ones, 0.3–10 ms a title.

## Reading a NAS

Albums show with their covers while the folder is still being read. Many files are read at once, and one that doesn't answer for
30 seconds is left for the next time. When the NAS is off or stops answering, everything found before stays; so does what was found in a folder that ETA Player has
no permission to read, and the music around it is read as usual. The folder menu names both under *Can't Be Read Now*. The thumbnails, recycle
bins and snapshots that Synology and QNAP keep in a share are left out.

## Opening it again

What was found before shows at once, and is taken to be there. 15 seconds later it looks quietly for differences: only folders where
something was added, deleted or renamed since are read. Some tag editors write into a file without its folder changing: *Look for Changed Files* in the folder menu finds those,
and looks at every album's cover again.

An index from an older version opens as fast as any other. What it lacks (formats, things on covers, and then keys, which take longest) is filled in quietly 15 seconds later, the albums on screen first, and while music plays only those in the queue. Tags and
tempo aren't read again. `library.before.json` is the index as the last version left it: it opens if `library.json` can't be read, which is then kept as `library.damaged ….json`.

Songs are heard four at a time, but read from the disk one after the other, so that a hard disk or a NAS need not jump between them. What is found goes into the index together, every 30 seconds and when the player closes: the whole file is written each time.

A folder removed from the library keeps what was read from its songs in the index: added again, they show at once, and only changed files are read.
The player hears of it with `LibraryView(library:play:removed:)`, and can take the songs off its playlist. The music itself is never copied or deleted.

## Not yet

DSD files have a tempo here only if a tag says so, and no key: macOS can't decode them.

## For programmers

`Library.swift` (reading and keeping the index), `Albums.swift` (songs, albums, search and order: reads no files, needs no Mac), `SameCover.swift` (which albums are one), `LibraryCore.c` with `SongTags.c` and `SongSound.c` (in C, for ETA Player on Windows too: tags, formats, tempo, key, the orders, a search's terms, which covers are the same), `FolderScan.swift` (many files at once), `SongTags.swift` (what a file says, from the C), `SoundFormat.swift` (sample rate and bit depth), `Tempo.swift` (listening) `CoverFlow.swift` (the view) and `SearchBubble.swift` (the search in a bar), to compile into the player:

```swift
@StateObject var library = MusicLibrary()
LibraryView(library: library) { urls, first in /* play urls, starting with number first */ }
```

Compile `LibraryCore.c`, which takes in the other two, with any C compiler and link it, and give Swift its header: `swiftc -import-objc-header LibraryCore.h` (in Xcode,
include it in the bridging header). The `Makefile` here does both.

They need ETA Player's `Cover.swift` and `CoverHue.swift`. `from-eta/` has copies of them for this
repo's own app and tests; a player that has them leaves these out. `make test` needs ffmpeg; `make core-test` tests the C alone, on Linux too.
`make index-bench` times opening and saving the index, only reading yours.
`python3 tests/many_albums.py <new folder>` makes 1,000 albums to flick through.

MIT, see `LICENSE`.
