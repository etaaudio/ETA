# player: status

## Governor

ETA Player holds the thin-client role split itself. Its governor, written in Blood, decides sender and receiver cycles and takes part in network-wide load balancing: it assigns sender and receiver roles dynamically across the network, not only for this machine. Role allocation is fully automatic, with no manual sender or receiver selection. Output devices stay in the right-side ETA Player menu, ETA output or direct output, and the governor's automatic assignments feed that same menu. There is no separate load-balancing component.

## Paused on 2026-12-31 at 04:13 UTC, as the user asked
- **Where I am:** slices 1, 3, 4, 5, 6 done. Slice 2 (the song list) is written. Nothing of mine runs, and no planted mistake is in `blood/`.
- **Last run, before the pause:** `blood test library` 52 of 52, `player` 123 of 123, `oracle.player` 14 of 14. After that only `oracle/player/shelf_tests.blood` (its loop tidied, one comparison more) and one line of `player/index_tests.blood` changed: `blood check` was fine, `oracle.player.shelf` 3 of 3, lint without a warning in my files; `player.index` was not run again. The whole workspace was never run in one go.
- **Half done:** breaking slice 2 on purpose. 120 places are listed in `tools/m9.txt` and `m10.txt` (`python3 tools/mutate.py m9.txt`, from `tools/`, works on a copy). Stopped after 13; start the list again, as what it printed of breaks that didn't compile is lost. Two went unnoticed and need a test: a heard tempo counting as much as a tagged one, and an accent mark behind a letter in a genre or a name.
- **Not begun, only read:** the folder scan (FolderScan.swift) and what the library does with it (`look`, `lookThrough`, `fill`, add and remove a folder, what is open and selected: Library.swift). Plan: one task owns the scan and gives jobs to hands over a channel; a hand that hangs is left behind in a scope as long as the app's, as Blood has no detached threads; seeing a picture and hearing a song are a service that the Mac app fills in.
- **Next:** finish the breaks, then the scan, then one run of the whole workspace and the final report.

## For whoever joins this
- `library/` is ../library's package as of 04:08:16 UTC (checksum fec7c63de9ee99ad before my changes), with two changes that should go into theirs: `Sortable.filed`, by which `.Artist` sorts (2.8.1 sorts by the plain name but breaks ties by the name as written), with its tests in order_tests and answers_tests; and `MFSL` and `TAKE` in titles.blood are `pub`.
- `eta/feed.blood`: `Cross.fade` and `Cross.frame` are `pub`, `Cross.begin` and `Cross.heading` are new. It behaves as before.
- New since the snapshot of 03:29: addon, album, together, order, words, search, hints, index.blood; `text.blood` gained `together`, `plain`, `order`, `natural`. Nothing public was renamed. **That snapshot may have the broken line in convert.blood described below.**

The spec is the Mac app of 2.8.1 (`mac/App`, `eta-library/*.swift`). "C": compared with 2.8.1's Windows C on the same inputs, where both apps agree.

| # | Slice | Mac source | State | Tests |
|---|---|---|---|---|
| 0 | This table | | done | |
| 1 | Playlists: the Mix list, and the player's queue | ETAList.swift, ETAPlayer.swift `Player` | done (list.blood, queue.blood, status.blood) | 54, and 1 with the C |
| 2 | The song list: order, albums, search, the saved library | Albums.swift, SameCover.swift, WordList.swift, Library.swift (its file) | written, tests pass; checking it by breaking it has only begun. Folder scan and the library's own state not written (album, together, order, words, search, hints, index.blood) | 32, and 3 with the C |
| 3 | Mix: the choosing | MixShuffle.swift, Chooser.swift, SuggestAddon.swift | done (mix.blood, chooser.blood, addon.blood) | 11, and 3 with the C |
| 4 | Listening log | ListeningLog.swift | done (log.blood, day.blood) | 11, and 2 with the C |
| 5 | Insights | Insights.swift | done (insights.blood) | 8, and 1 with the C |
| 6 | Sound to the device | windows/convert.h (both apps), device.h `quiet`, lossy.h | done (convert.blood); 20 breaks tried, 19 noticed, the other changes nothing. No DSD out (dsd.h has another license), no ETA Filter add-on | 6, and 4 with the C |
| 7 | Release dates | ReleaseDates.swift, FoundDates.swift | another agent's: ../playernet | |
| 8 | Updates | CheckUpdate.swift, Versions.swift | another agent's: ../playernet | |
| 9 | Phone remote | RemoteLink.swift, RemoteLibrary.swift, Remote.swift | another agent's: ../playernet | |
| 10 | Receiver update | UpdateReceiver.swift | another agent's: ../playernet | |

## For ../playernet: changes to what text.blood, track.blood and day.blood offer
**The copy of 03:28:43 has one line that was broken on purpose** (my check of the tests was running). In `player/convert.blood`, in `quiet`:
wrong `mark = if m != 0 { m } else { 0 }`, right `mark = if m != 0 && marker(b, have - 2) == ~m { m } else { 0 }`. Until it is put right, "DoP, silence behind it, and lossy songs" fails there. My own file is the one to take over.

Nothing in these three was renamed or taken out since; what `text.blood` gained is above. (It had `lower`, `apart`, `same`, `exact`, `trim`, `spaced`; `day.blood` had `number`, `begins`.)

## The same in both apps, and where they differ (from reading both; not measured yet)

There is no playlist of one's own in 2.8.1, in either app (FEATURES.md). The old one stays saved and unread. "Playlists" is the Mix list and the player's queue.

| Part | The same | The Mac app differs from Windows | Only the Mac app | Only Windows |
|---|---|---|---|---|
| Mix list | choose, stands, batch (50 before, at most 200), plays (keeps 100 played), ask, take, lose, open, ahead, following, led; fewer than 5 to come asks for more | Saved as JSON in the settings (`etaList`), only songs that can be played; Windows: `mix.txt`, "ETA list 1", tabs. Ids are UUIDs, not numbers. An unknown mood reads as shuffle | going back when a chosen song can't be played (`back(to:)`) | |
| Mix, the choosing | outcome of a song, weights, the three bands of tempo, no artist twice in a row, 25 at a time, 10 s for the add-on, the last 100 songs count, the words of the note | Names and genres compared in lower case; Windows also drops accents. No tempo is "none", not 0. No limit on genres (Windows: 101) | | starts the add-on as a Win32 process (suggest_run.h) |
| Listening log | `listening.jsonl`, one JSON object a line; a play counts after half the song or 30 s; a jump of 2 s or more doesn't count; choices beside plays | Reads strict JSON (Windows: key by key, forgiving). Writes seconds in full (Windows: 6 digits). Keeps the start's fraction in memory. The key is Unicode lower case, not plain text | numbers and top songs for a time (`stats`, `top`), what the engine learnt last (`learnt`) | |
| Insights | 30 days, 12 weeks, at least 10 plays, five genres and Other, whole percents that make 100, four artists with guests | Names in lower case with spaces joined; Windows: plain text, at most 12 names and 16 parts. Months and days are the calendar's | | |
| Song list | order, folders, discs, search and its colours, album pages (LibraryCore.c in both) | Case, accents and width folded as macOS does it. Saved as `library.json`, a JSON of columns; Windows: "ETA library 1", tabs. Odd track numbers go by the whole album, not by folder. All songs of an album count (Windows: the first 1000) | search by cover (`cover:`), the bubble with covers, albums and songs, the word list, the "on the cover" hints | discs in number order |
| Sound | convert.h is one file for both: rates, dither, volume, crossfeed, repair of lossy songs, DSD to the device | CoreAudio's formats | | WASAPI, ASIO (device.h) |
| Release dates | the same questions, the same rules for what counts, 30 days, 1.2 s between questions | `release-dates.json`. In its own window | undo of one find, albums side by side | in tidy.c, with the other tidying |
| Updates | which version is newer, testers, never a version that isn't signed, when it asks | other installer names (`-macOS.pkg`, `-macOS-x86_64.pkg`); "Downloading" where Windows says "Downloading it"; says when GitHub's limit ends | | |
| Receiver update | names, what brings the other system, the words of the dialogs, how it ends | | | |
| Phone remote | | | all of it | |

## Only Windows, for later
modes.h (the Mac's is EtaPanel.swift in eta-sender), the engine and its second process, tidy.c, suggest_run.h, the saved formats ("ETA library 1", "ETA list 1"), util.h, dates.h's Win32 parts, device.h (WASAPI, ASIO), the small player.
