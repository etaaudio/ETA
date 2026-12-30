# Changelog

All notable changes to ETA. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow [SemVer](https://semver.org/); before 1.1 the protocol, file formats and command interfaces may change between minor versions.

## [Unreleased]

## [2.8.0] - 2026-12-30

**Mix plays music from your library by mood, the last song goes on where it was, and one window has every sound effect**

What is new since 2.6.0. There is no 2.7. It is the same program as 2.8.0-beta.2.

**Mix** (Mac)

- **Mix takes the place of the playlist.** ETA picks songs from your library by the mood you choose: Calm, Balanced, Energetic or Shuffle library. A click plays a song, and the list goes on from there. Nobody edits the list. Your old playlist isn't shown any more, but it isn't deleted. Windows keeps its playlist.
- **Mix picks songs that go together with a suggestions add-on.** Without it, your library is shuffled, and Mix says so. The add-on doesn't come with this version. To install it, paste this into Terminal:

  ```sh
  d="$HOME/Library/Application Support/ETA/Add-ons"; mkdir -p "$d" && curl -fL -o "$d/eta-suggest" https://github.com/etaaudio/eta-addons/releases/download/eta-suggest-v0.1.0/eta-suggest && chmod +x "$d/eta-suggest"
  ```

- **The rings** are in Mix and in the top bar, beside DSP. A double-click on the rings in Mix makes a new list.
- **An album you choose plays whole and in order,** and so does what you choose in the search or on the iPhone. Then Mix goes on. Between two of Mix's songs there is a short gap.
- **A song you drop on the window plays right away.** A folder joins the library.
- **Your own numbers,** from the last 30 days: days in a row, songs, time, how many of Mix's picks you heard to the end, genres and top artists.
- **Internet radio** is behind a double-click on Mix. A station that drops out is asked again for a while.

**ETA Player** (Mac and Windows)

- **The last song goes on where it was,** also after Stop, after you close and open ETA Player, and on another output. Previous starts it again.
- **DSP** takes the place of the headphones in the bar. A click opens one window with every effect and what it does now. A double-click turns all of them off, and on again as you had them.
- **ETA Filter,** a little more sub-bass, is a beta add-on with its own switch in that window. It is for this computer's own outputs, not for receivers yet. With it, MP3, AAC and WMA songs have it by themselves while Dither is Automatic; lossless songs only if you switch it on. [How to install it](https://github.com/etaaudio/eta-addons/releases/tag/eta-filter-v0.1.0-beta.1).
- **MP3, AAC and WMA songs** on this computer's own outputs always get dither while Dither is Automatic. Lossless songs stay as they are.
- **Album Art shows which albums have pictures to choose from.** An album without a cover shows its likeliest picture, faded, and how many there are. Pick Covers opens those albums one after another.
- **Pause works while a song loads.** The song then waits until you press Play.

**ETA Player for Windows**

- **One album tag is one album,** as on the Mac, and so are the editions of an album. A new button beside the orders shows each edition by itself instead. Loose songs share one album, Singles. Your files aren't touched.
- **cover.jpg or cover.png in an album's folder** comes before the picture in the songs. ETA Player reads those covers once more after the update.
- **DSD songs on this PC's own outputs** are converted to PCM. Before, a DAC that doesn't know DoP played faint noise or nothing. If yours does, choose DoP under Play To, DSD Songs.
- **It warns before full volume** if Convert When Needed goes off while nothing plays.
- **Exiting ETA Player** stops the music on a receiver too, and frees it for others.

**ETA Player** (Mac)

- **It can live in the menu bar,** and does at first. A click on its icon minimizes the window or shows it again, and a right-click shows the song, Play/Pause, Stop and what comes next. "Show in Menu Bar" in the View menu turns it off.
- **A listening log** keeps which songs you played, when and for how long. It is on at first and stays on this Mac. More has Listening Log, with Pause and Clear….
- **A double-click on the cover in the play bar** leads to the album, Mix or the station that plays.
- **The iPhone remote** shows the last song also after Stop, and why a song didn't play.
- **The Small Player and the desktop widget are gone.**
- **ETA Player is signed with a new certificate.** macOS asks once more whether ETA Player may read your music folder: choose Allow. Add-ons signed with the old certificate work until the end of March 2027.

**Tidy Up Library**

- **Quick Scan,** a new button under Start, is there already, but it still does the full scan.

**Receivers and groups**

- **A group plays on** when its first receiver goes away.
- **A computer on a cable and Wi-Fi at once** no longer interrupts its own music, and a spare network adapter that fails doesn't stop it.
- **A receiver with a slow DAC** no longer starts over and over in a group.
- **An update of a receiver** may take its time on a slow network. One that hangs ends by itself, and music plays again.
- **ODE beside βETA OS:** a receiver that has both has a button that starts ODE. An update file that brings ODE is installed beside βETA OS, after a question.

**Windows installer**

- **ETA works for the person who installs it,** also from a standard account where you type an administrator's name and password. If ETA Player always said "ETA isn't running", run the new setup from your own account.
- **An update that can't replace a file changes nothing.** The version from before stays, whole, and plays on.

**Betas**

- **"Check for Updates…" in a beta** offers the next beta and then the release. A stable ETA is never offered a beta. To install one on Linux: `get-eta.sh --version 2.8.0-beta.2`.

## [2.8.0-beta.2] - 2026-12-30

The second test version of 2.8.0. ETA's add-ons come with it. On the Mac, Mix takes the playlist's place, and music stops or starts by itself in fewer cases. What is new since 2.6.0 is in the notes of [2.8.0-beta.1](https://github.com/etaaudio/ETA/releases/tag/v2.8.0-beta.1).

**Add-ons**

- **ETA's add-ons come with the installers:** the ETA Filter and the suggestions for Mix, on Mac and Windows, so that Mix picks songs that go together from the start. You don't download anything or open Terminal. An update of ETA replaces them, and leaves your own Add-ons folder alone. If you installed one yourself, the newer of the two runs; if yours doesn't say its version, ETA's runs. The search for covers and dates on the internet stays an add-on that you install yourself.
- **The ETA Filter is off until you switch it on** in the DSP window, for each output of this computer, so the update changes no sound. Before, with the add-on installed by hand, MP3, AAC and WMA songs had it by themselves while Dither is Automatic; if you want it, switch it on once. With it, the music is a little quieter and has a little more sub-bass.

**Mix on Windows**

- **Mix takes the place of the playlist,** as on the Mac. ETA picks songs from your library by the mood you choose: Calm, Balanced, Energetic or Shuffle library. A click plays a song, and the list goes on from there. Nobody edits the list. Your old playlist isn't shown any more, but it isn't deleted.
- **The rings** are in Mix and in the top bar. A double-click on the rings in Mix makes a new list.
- **An album you choose plays whole and in order,** and so does what you choose in the search. Then Mix goes on. Between two of Mix's songs there is a short gap.
- **A song you drop on the window plays right away.** A folder joins the library.
- **Your own numbers,** from the last 30 days: days in a row, songs, time, how many of Mix's picks you heard to the end, genres and top artists.
- **A listening log** keeps which songs you played, when and for how long. It is on at first and stays on this PC. More has Listening Log, with Pause and Clear….
- **A double-click on the cover in the play bar** leads to the album or Mix. One click still opens the small player, a moment later than before.

**ETA Player for Windows**

- **An icon in the notification area,** as the Mac has one in the menu bar. A click minimizes the window or shows it again, and a right-click shows the song, Play/Pause, Stop and what comes next. "Show in Notification Area" under More turns it off.
- **It opens with the covers,** with the album of the last song in the middle. A double-click on a cover plays the album.
- **All pictures of an album:** double-click the cover of an open album to go through scans of the booklet and the pictures inside its songs.
- **Large covers are sharp at once.** ETA Player keeps the 1000 you saw last on this PC, about 150 MB, also for when your NAS is off.
- **A library on a NAS is read faster,** and one file that hangs no longer holds up the others.
- **Tidy Up Library finds covers that are only inside the songs,** and saves the ones you leave ticked beside them. The songs stay as they are.
- **With the add-on for searches on the internet,** which you install yourself: To Be Sorted in Tidy Up Library, and a search icon on each album in Album Art.

**Receivers**

- **The lag in the status** is never a made-up number any more. If it is too large to report, beyond 2.1 seconds, it shows that limit.

## [2.8.0] - 2026-12-30

**Mix plays music from your library by mood, the last song goes on where it was, and one window has every sound effect**

What is new since 2.6.0. There is no 2.7. It is the same program as 2.8.0-beta.2.

**Mix** (Mac)

- **Mix takes the place of the playlist.** ETA picks songs from your library by the mood you choose: Calm, Balanced, Energetic or Shuffle library. A click plays a song, and the list goes on from there. Nobody edits the list. Your old playlist isn't shown any more, but it isn't deleted. Windows keeps its playlist.
- **Mix picks songs that go together with a suggestions add-on.** Without it, your library is shuffled, and Mix says so. The add-on doesn't come with this version. To install it, paste this into Terminal:

  ```sh
  d="$HOME/Library/Application Support/ETA/Add-ons"; mkdir -p "$d" && curl -fL -o "$d/eta-suggest" https://github.com/etaaudio/eta-addons/releases/download/eta-suggest-v0.1.0/eta-suggest && chmod +x "$d/eta-suggest"
  ```

- **The rings** are in Mix and in the top bar, beside DSP. A double-click on the rings in Mix makes a new list.
- **An album you choose plays whole and in order,** and so does what you choose in the search or on the iPhone. Then Mix goes on. Between two of Mix's songs there is a short gap.
- **A song you drop on the window plays right away.** A folder joins the library.
- **Your own numbers,** from the last 30 days: days in a row, songs, time, how many of Mix's picks you heard to the end, genres and top artists.
- **Internet radio** is behind a double-click on Mix. A station that drops out is asked again for a while.

**ETA Player** (Mac and Windows)

- **The last song goes on where it was,** also after Stop, after you close and open ETA Player, and on another output. Previous starts it again.
- **DSP** takes the place of the headphones in the bar. A click opens one window with every effect and what it does now. A double-click turns all of them off, and on again as you had them.
- **ETA Filter,** a little more sub-bass, is a beta add-on with its own switch in that window. It is for this computer's own outputs, not for receivers yet. With it, MP3, AAC and WMA songs have it by themselves while Dither is Automatic; lossless songs only if you switch it on. [How to install it](https://github.com/etaaudio/eta-addons/releases/tag/eta-filter-v0.1.0-beta.1).
- **MP3, AAC and WMA songs** on this computer's own outputs always get dither while Dither is Automatic. Lossless songs stay as they are.
- **Album Art shows which albums have pictures to choose from.** An album without a cover shows its likeliest picture, faded, and how many there are. Pick Covers opens those albums one after another.
- **Pause works while a song loads.** The song then waits until you press Play.

**ETA Player for Windows**

- **One album tag is one album,** as on the Mac, and so are the editions of an album. A new button beside the orders shows each edition by itself instead. Loose songs share one album, Singles. Your files aren't touched.
- **cover.jpg or cover.png in an album's folder** comes before the picture in the songs. ETA Player reads those covers once more after the update.
- **DSD songs on this PC's own outputs** are converted to PCM. Before, a DAC that doesn't know DoP played faint noise or nothing. If yours does, choose DoP under Play To, DSD Songs.
- **It warns before full volume** if Convert When Needed goes off while nothing plays.
- **Exiting ETA Player** stops the music on a receiver too, and frees it for others.

**ETA Player** (Mac)

- **It can live in the menu bar,** and does at first. A click on its icon minimizes the window or shows it again, and a right-click shows the song, Play/Pause, Stop and what comes next. "Show in Menu Bar" in the View menu turns it off.
- **A listening log** keeps which songs you played, when and for how long. It is on at first and stays on this Mac. More has Listening Log, with Pause and Clear….
- **A double-click on the cover in the play bar** leads to the album, Mix or the station that plays.
- **The iPhone remote** shows the last song also after Stop, and why a song didn't play.
- **The Small Player and the desktop widget are gone.**
- **ETA Player is signed with a new certificate.** macOS asks once more whether ETA Player may read your music folder: choose Allow. Add-ons signed with the old certificate work until the end of March 2027.

**Tidy Up Library**

- **Quick Scan,** a new button under Start, is there already, but it still does the full scan.

**Receivers and groups**

- **A group plays on** when its first receiver goes away.
- **A computer on a cable and Wi-Fi at once** no longer interrupts its own music, and a spare network adapter that fails doesn't stop it.
- **A receiver with a slow DAC** no longer starts over and over in a group.
- **An update of a receiver** may take its time on a slow network. One that hangs ends by itself, and music plays again.
- **ODE beside βETA OS:** a receiver that has both has a button that starts ODE. An update file that brings ODE is installed beside βETA OS, after a question.

**Windows installer**

- **ETA works for the person who installs it,** also from a standard account where you type an administrator's name and password. If ETA Player always said "ETA isn't running", run the new setup from your own account.
- **An update that can't replace a file changes nothing.** The version from before stays, whole, and plays on.

**Betas**

- **"Check for Updates…" in a beta** offers the next beta and then the release. A stable ETA is never offered a beta. To install one on Linux: `get-eta.sh --version 2.8.0-beta.2`.

**ETA Player** (Mac)

- **Mix takes the place of the playlist.** ETA picks songs from your library by the mood you choose: Calm, Balanced, Energetic or Shuffle library. A click plays a song, and the list goes on from there. Nobody edits the list. Your old playlist isn't shown any more, but it isn't deleted: 2.8.0-beta.1 still shows it. Windows keeps its playlist.
- **An album you choose plays whole and in order,** and so does what you choose in the search or on the iPhone. Then Mix goes on.
- **Mix picks songs that go together** with ETA's suggestions add-on, which comes with this version.
- **Between two of Mix's songs there is a short gap.** The songs of an album still follow each other without one.
- **Internet radio** is behind a double-click on Mix.
- **The rings** are in Mix and in the top bar, beside DSP. A double-click on the rings in Mix makes a new list.
- **Your own numbers,** from the last 30 days: days in a row, songs, time, how many of Mix's picks you heard to the end, genres and top artists. They come from the listening log and stay on this Mac.
- **A song you drop on the window plays right away,** then Mix goes on. A folder joins the library.
- **A double-click on the cover in the play bar** leads to the album, Mix or the station that plays.
- **A music folder no longer comes back or goes away by itself** if you close and open the window while a large library is being read.
- **The listening log counts a song once** that goes on where it was.

**ETA Player** (Mac and Windows)

- **Off in DSP turns every effect off,** the ETA Filter and dither too, and the icon says so. It stays off for that output after a restart, and On brings your choices back.
- **Pause works while a song loads.** The song then waits until you press Play. On a Mac that plays to a receiver, Pause also works right after you jump in a song.
- **Album Art's search keeps the words of a title,** and takes no year for an artist.

**ETA Player for Windows**

- **It warns before full volume** if Convert When Needed goes off while nothing plays. Before, the next song could start at full volume.
- **A loose song that an album already has** shows that album as playing.
- **Speakers (ETA), for testers:** the sound comes back by itself after its driver restarts or is updated.

**Radio** (Mac)

- **A station that drops out is asked again,** also if its server answers "not found" for a while.

**Receivers and groups**

- **A group plays on** when its first receiver goes away.
- **A computer on a cable and Wi-Fi at once** no longer interrupts its own music, and a spare network adapter that fails doesn't stop it.
- **A receiver with a slow DAC** no longer starts over and over in a group.
- **An update that hangs on a receiver** ends after 15 minutes, and music plays again.
- **If you unpair a computer,** its next song no longer starts on the receiver.

**Windows installer**

- **ETA works for the person who installs it,** also from a standard account where you type an administrator's name and password. Before, the administrator got the sender, and ETA Player always said "ETA isn't running". Run the new setup from your own account to repair that.
- **One account on a PC has the sender,** and an update leaves it there. If you run the setup from another account, it asks whether to move it to yours.
- **An update that can't replace a file changes nothing.** If another program holds one of ETA's files, the version from before stays, whole, and plays on. An update that was cut off is put right by the next one.

## [2.8.0-beta.1] - 2026-12-29

A test version of 2.8.0, and what is new since 2.6.0. There is no 2.7. The last song goes on where it was, Album Art helps you pick covers, and ETA Player for Windows gets the Mac's library.

**ETA Player** (Mac and Windows)

- **The last song goes on where it was,** also after Stop, after you close and open ETA Player, and on another output. If you choose the song that is playing, it plays on; Previous starts it again. Any other song starts at its beginning.
- **DSP** takes the place of the headphones in the bar. It is a sine wave: in steps while the sound modes are off, smooth and orange while they are on. A click opens one window with every effect and what it does now: Crossfeed, Dither and DSD for a receiver; Crossfeed, Dither, Volume and Sample Rate for this computer's own outputs. A double-click turns all sound modes on or off, as before. The sound and your settings stay as they are.
- **ETA Filter,** a little more sub-bass, is a beta add-on signed by ETA, with its own switch in that window. It is for this computer's own outputs, not for receivers yet. With the add-on, MP3, AAC and WMA songs have it by themselves while Dither is Automatic; lossless songs have it only if you switch it on. You install it by hand from [eta-addons](https://github.com/etaaudio/eta-addons): its files go in `~/Library/Application Support/ETA/Add-ons/eta-filter` on a Mac and `%LOCALAPPDATA%\ETA\Add-ons\eta-filter` on Windows. Without it, the row stays greyed.
- **MP3, AAC and WMA songs** on this computer's own outputs always get dither while Dither is Automatic, also at full volume. Lossless songs stay as they are.
- **Album Art shows which albums have pictures to choose from.** An album without a cover shows its likeliest picture, faded, and how many there are. Pick Covers opens those albums one after another. The search starts with a cleaned artist and title, and the album's folder is shown as it is on the disk.
- **The icons of Play Mode** are sharp, also those that aren't chosen.
- **"Check for Updates…" passes over a version that isn't published yet.** Before, a test version could offer one without an installer.

**ETA Player for Windows**

- **One album tag is one album,** as on the Mac. Albums with the same tag and artist, or with the same songs, show once. Loose songs share one album, Singles, at the end. Your files aren't touched.
- **Editions of an album are one album,** as on the Mac: "Ultramarine" and "Ultramarine [2009 Mono Remaster]" show once, with each edition under its own heading. A new button beside the orders shows each edition by itself instead.
- **cover.jpg or cover.png in an album's folder** comes before the picture in the songs, if the folder holds one album. ETA Player reads those covers once more after the update.
- **Album Art shows the album's songs,** with their lengths. Without tags, it suggests an artist and title from the names of the files and the folder.
- **The orders are in the top bar** over an open album and the playlist too.
- **DSD songs on this PC's own outputs** are converted to PCM, with dither. Before, they always went as DoP, and a DAC that doesn't know DoP played faint noise or nothing. If yours does, choose DoP under Play To, DSD Songs.
- **Exiting ETA Player** stops the music on a receiver too, and frees it for others.

**ETA Player** (Mac)

- **It can live in the menu bar,** and does at first. A click on its icon minimizes the window or shows it again, and a right-click opens a panel with the song, Play/Pause, Stop and the next three songs. "Show in Menu Bar" in the View menu turns it off.
- **A listening log** keeps which songs you played, when and for how long. It is on at first, stays on this Mac, and gives the menu bar panel its numbers: how often you played this song, and how long you listened today. A song counts after 30 seconds, or after half of a shorter one; radio and Apple's Music app aren't recorded. More has Listening Log, with Pause and Clear….
- **The iPhone remote shows more:** the last song also after Stop or a restart of ETA Player, that a song is loading or its disk isn't connected, and why a song didn't play.
- **The Small Player and the desktop widget are gone.** A click on the cover in the bar does nothing now. Windows keeps its small player.
- **ETA Player is signed with a new certificate.** macOS asks once more whether ETA Player may read your music folder: choose Allow. Add-ons signed with the old certificate work until the end of March 2027.

**Tidy Up Library**

- **Quick Scan,** a new button under Start, is there already, but in this beta it still does the full scan.

**Receiver**

- **Switch to ODE:** if ODE is on the card of your βETA OS receiver, the receiver's panel has a button that starts it. It asks first, as the music stops and the Pi restarts. ODE then starts every time; you go back on ODE's page, under System → βETA OS. Without a βETA OS that knows the switch, there is no button.
- **ODE beside βETA OS:** if you give ETA Player an update file that brings ODE, it asks "Install ODE beside βETA OS, and switch to it?" first. ODE goes into the empty space on the same card, which needs about 1 GB, and βETA OS stays. If ODE doesn't come up, switch the Pi off and on, and βETA OS is back.
- **An update sent to a receiver** is given up when it stands still, and no longer after 10 minutes, so a slow network can finish it.

**For testers**

- **Betas have their own number,** 2.8.0-beta.1, in every file and in ETA Player. "Check for Updates…" in a beta offers the next beta and then 2.8.0. A stable ETA is never offered a beta.
- **To install it on Linux:** `get-eta.sh --version 2.8.0-beta.1`.

## [2.6.0] - 2026-12-28

Faster covers, one album for all its editions, and a player that lets go of your DAC when you close it.

**Library** (Mac)

- **Covers load where you look.** They load from the middle out, at most two at a time, and covers that a quick swipe passes aren't read. With music on a NAS, a swipe past 200 albums reads about 20 covers instead of 400.
- **The five covers in the middle turn sharp** when the row stands still. The others stay small and a little softer.
- **Editions of an album are one album:** "Undertow", "Undertow [2009 Mono Remaster]" and "Undertow (Deluxe Edition)", with each edition under its own heading. So are concerts and special mixes with the same songs. Play plays one of them, a mastering by MFSL first. Your files aren't touched.
- **A new button beside the orders** shows each edition by itself instead.
- **A click beside the covers, or Escape, leaves the search.** The album in the middle stays there.

**ETA Player** (Mac)

- **Closing the window or quitting stops the music** and frees the DAC for other apps, also on a receiver. The small player and the yellow button keep playing.
- **The last song stays on show** after Stop and after a restart, and the covers open at its album.
- **The top bar is the same everywhere:** over the covers, an open album, the playlist and the radio. Add Music is in the More menu.

**Receiver**

- **For systems that ETA is part of:** a paired sender can send such a system a signed update, if the system allows it. It is off everywhere else.

ETA Player for Windows is the same as in 2.5.0.

## [2.5.0] - 2026-12-28

Lossy songs at four times their sample rate, a tidier library, and crossfeed with new modes.

**Music**

- **MP3, AAC and WMA songs play at four times their sample rate** (44.1 becomes 176.4 kHz), through a linear-phase filter and with dither, on your computer's own outputs and on ETA receivers. If your DAC doesn't take that rate, ETA uses the highest multiple it does take. Lossless songs, DSD and radio play as before.
- **WMA plays on the Mac:** standard WMA, versions 1 and 2, with its tags, length and covers. Copy-protected songs, WMA Pro, WMA Lossless and WMA Voice don't play there.

**Library**

- **One album tag is one album** (Mac): albums split over folders, or with different covers, show once. Albums with the same songs under other names show once too.
- **Loose songs share one album, Singles,** at the end (Mac). A loose song that an album already has stands behind that album. Your files aren't moved.
- **Two copies of a song in one folder show once:** the one with the higher bitrate. Your files aren't touched.
- **cover.jpg or cover.png in an album's folder** comes before the picture in the songs, if the folder holds one album (Mac).
- **Large covers are kept on the Mac,** so an open album shows at once the next time.
- **All pictures of an album:** double-click the cover of an open album to see them as a small row of covers, from its folders and its songs (Mac).

**Crossfeed**

- **Its modes** are Off, Low, Medium, Strong, Custom and Resistor. Moving a slider switches to Custom. Mono is gone.

**ETA Player for Windows**

- **The bar, the menu and crossfeed's window** look and work as on the Mac. Click the headphones for crossfeed; double-click them to turn all sound modes on or off.
- **Songs that showed "No format, 0 minutes"** have their format and length.
- **A click outside the search closes it.**

**To know:** a lossy song at four times its rate needs about four times the network, and a receiver holds a quarter of the minutes of it. A very loud one can clip a little.

If you go back to an older ETA Player for Windows, it has to read your music folders again.

## [2.4.0] - 2026-12-28

ETA was searched for states it could get stuck in, and what was found is fixed.

**Music and receivers** (all computers)

- **DACs that are slow to open** play. With one that took more than half a second, the music could stay silent for good.
- **Another computer that takes the receiver keeps it**, also when the message about that got lost. "Another sender took over" goes away once that computer stops.
- **A format your DAC refuses** no longer stops the music: ETA goes on in another one, or says why it can't.
- **Lost packets when a stream starts** no longer shorten the send cycle, and an old receiver's cycle no longer stays for the others.
- **Unpairing a receiver** stops it at once. If a receiver doesn't know your computer, ETA says so, and no longer that it's paired with another one.
- **Network adapters:** one that is pulled out no longer shows as connected, and plugging one in or out no longer cuts off a receiver's update.
- **Several receivers:** others can join after yours moved to another network adapter, a receiver with a very old version no longer stays silent as the second, and each one that can't join is named, once.
- **After a change of network**, music no longer starts by itself in a room another computer used within the last minute.
- **Songs:** a long DSD song no longer ends early because the NAS was away for a moment, and jumping to a damaged spot in a FLAC shows the right time.
- **On a slow drive**, a newly chosen song no longer waits for the one before to load.
- **With dither on**, sound that fits your DAC's bits is exact from the first sample.

**Receiver**

- **A new song in another format** can no longer crash the receiver or make noise when the end of the song before got lost.
- **When another computer takes over with music your DAC can't play**, your music goes on, and that computer says why.
- **A computer waiting for its turn** no longer gets the DAC between two songs of an album.
- **A sender you unpair stays out**, also when it was the only one, until you let it in again, unpair all, or restart the receiver.
- **A DAC you unplug** is gone from your computer within seconds, and back when you plug it in.
- **Several DACs on one receiver:** one that was unplugged joins in again. After a refused format, all of them are free for other programs.
- **A USB network adapter that was unplugged** comes back by itself, and no longer keeps a processor core busy.
- **With a buffer under 10 ms**, a song after a dropout no longer misses its first moment.
- **The first start** survives a power cut and a HAT that Linux doesn't recognise. Moving an old install finishes when you run it again.
- **After you choose another DAC**, the next start tunes the receiver for that one.
- **eta-tui:** quitting right after choosing a default saves both the buffer and the send cycle, "pair" takes the computer you marked, and a list another program plays no longer has eta-tui's names.

**ETA Player for Mac**

- **Next pressed several times** goes as many songs on, and the position no longer jumps when you drag it twice.
- **The time shown** no longer jumps to 0:00 and back at a pause or when you skip.
- **Radio:** Stop is at once, also while a station is still being fetched.
- **Standby pauses the song**, and a short pause between two videos no longer restarts your DAC when another receiver has joined.
- **A song your Mac's output can't play** is named when it is skipped.
- **iPhone remote:** Play no longer starts an older song, and the remote comes back after a network failure.
- **Library:** one folder without permission no longer stops tempos, keys and covers in the rest of your music. A folder you remove and add again keeps them. Quitting keeps the latest changes.
- **Covers** no longer jump while you drag them and folders are being read.
- **Albums on a NAS that is off** keep their colors when you choose Read Everything Again.

**ETA Player for Windows**

- **Tidy Up:** after you close it in the middle of a move, the library looks again once all files are back. Release Dates no longer uses an answer it threw away. You can search for covers online after using your own picture.
- **Requests to pair** go away once you allow them, or when the other computer gives up.
- **Songs another program starts**, such as eta-tui, show their own title and cover.
- **Small player:** starting ETA Player again no longer opens the large window beside it.
- **The position goes on** when a song ends while you hold its line, and the arrow keys go on from the row you clicked.
- **The bubble on the slab and the switch for the order** no longer get stuck after Alt+Tab, and the albums you chose stay chosen while music is read.
- **Library:** Read Everything Again reads everything. A folder you added just before closing is read at the next start. Tempos, keys and small covers come back with the drive or NAS.
- **A full disk** isn't written to twice a second any more, and half-decoded songs no longer stay on it.
- **Receiver panel:** no empty box when the receiver is lost, and slow lists open one menu, however often you click.
- **`eta-send --loopback`** begins with what plays now, not with up to 5 seconds of old sound.

**Installers**

- **ETA Player for Mac** no longer names the folder it was built in.
- **Updating a Linux sender** with the `.deb` no longer turns its receiver back on.
- **`get-eta.sh --receiver` on a machine that was a sender** turns the receiver on, and keeps its settings.
- **The Linux tarball installs the sender too**, on systems with systemd such as Fedora. On others `get-eta.sh --sender` says at once that it can't.
- **`get-eta.sh` installs nothing it can't check**: without a line for the file in the release's `SHA256SUMS` it stops, as on Windows.
- **`get-eta.sh` without a terminal**, as from `ssh` with a command, installs what it suggests. It ended without a word.
- **`get-eta.sh` knows the version the tarball installed**, so it no longer replaces a newer one with the latest release unasked.
- **Updating a Linux sender** with `apt` or `pacman` restarts it, so the new version sends right away.
- **Removing ETA from a Linux sender** stops the sender as well, and `apt purge` removes its settings too.
- **A Windows setup that didn't finish says so**, on its last page and in `get-eta.ps1`, which no longer calls ETA installed. Unattended, it returns 101, or 102 while eta-tui is open.
- **Ctrl-C in `eta-play`** (Mac) stops it also without `etad`, where it went on with the next file.
- **`get-eta.ps1` says at once that ETA is installed.** With ETA Player opened from the setup's last page, it waited until that was closed.
- **The driver for Speakers (ETA) needs Windows 11** (beta): it never installed on Windows 10. There, the installer for testers now says so before it starts, and installs the rest of ETA.
- **`uninstall.ps1` says when Speakers (ETA) isn't gone yet** (beta, Windows): only after a restart, or still installed, and how to remove it.
- **If only the driver for Speakers (ETA) can't be installed** (beta, Windows), the rest of ETA is, and the sender starts again.

## [2.3.0] - 2026-12-28

**Crossfeed and dither for receivers**

- **Crossfeed for headphones** works on a receiver too, not only on your computer's own outputs: Light, Medium, Strong, Mono or your own settings. DSD that is sent as DSD plays without it.
- **DSD your DAC can't play is converted to PCM** instead of skipped, and ETA Player says so.
- **DSD on Automatic never goes as DoP.** No DAC says whether it knows DoP, and one that doesn't plays only faint noise. If yours does, choose DoP under DSD.
- **Album Queue:** a long DSD song that doesn't fit in your computer's free memory, such as a whole side of a record, loads while it plays. On by default; you can turn it off.
- **Dither** is a setting of its own: Automatic, On or Off. Automatic dithers only what ETA itself changes; music that is sent bit-perfectly stays as it is.
- **On the command line of the Mac:** `eta crossfeed`, `eta dither`, `eta album-queue` and `eta dsd pcm`.

**ETA Player for Mac and Windows**

- **Crossfeed at the top of the window**, whatever plays the music: the headphones on the Mac, in the ⋯ menu on Windows.
- **Crossfeed, dither and the DSD mode go on and off together:** double-click the headphones on the Mac, or choose Sound Modes in the ⋯ menu on Windows. Off, ETA changes only what your DAC can't play; what you chose is kept for the next time.
- **One looking glass** that grows into the search and shows the filter.
- **Larger covers**, with only the album's name and artist under them. The rest is on the album's own page.
- **MP3, AAC and others stand under their own names** in the order by format, no longer under "Other".
- **Tempos and keys** are found with less reading from the disk.

**New on the Mac**

- **Radio.** Double-click Playlist to open it. Search stations by name, keep the ones you like with the star, and see the song that's playing. It plays on a receiver or on the Mac's own outputs: MP3, AAC and FLAC over secure connections. The search uses [Radio Browser](https://www.radio-browser.info), which gets the words you type and which station you play.
- **Album Art (beta) knows albums without tags:** it suggests an artist and title from the names of the files and the folder, and lists the album's songs.
- **DSD songs play on every output of the Mac,** such as its own speakers: they are converted to PCM. For a DAC that knows DoP, choose DoP under Play To.
- **DSD and Dither** are in plain view for a receiver.
- **Play Mode** is a glass lens that slides over Quick, Everyday and Smooth.
- **Menus in the album's color**, like the player at the bottom.

**New on Windows**

- **A Crossfeed window** with a drawing of the stage, and sliders for amount, cutoff and delay.
- **Glass menus**, which Windows 11 blurs.
- **Tempos and keys of up to eight songs at once**, and closing ETA Player keeps what was found.

**Fixed**

- **ETA on the Mac** could stop when it met a receiver that can't store songs after one that can.
- **A quick double or triple click in ETA Player for Mac** no longer plays another song of the album, and Stop works at once while a large song loads.
- **ETA Player for Mac no longer waits forever** at a song whose sample rate the DAC can't play: it skips it and says why.
- **ETA Player for Mac:** the first click on crossfeed for the Mac's own outputs is no longer lost.

## [2.2.0] - 2026-12-27

**ETA Player for Mac and Windows**

- **Tidy Up Library (beta).** Unpacks .zip files, sets extra copies aside, joins split albums and sorts songs into folders. You see every list before anything moves, and Undo takes it back. Risk of data loss: make a backup first. It never goes online. ETA Meta, which does this work, is free but not open source.
- **Album Art (beta), in Tidy Up.** See every album's cover and choose another picture from your computer.
- **Stop** releases the output at once.
- **The album that's playing glows** among the covers, and a click on the song's name opens it.
- **Decade** is an order of its own.
- **Search by sample rate**, such as 44.1 or 96.
- **Covers show at once**, because small copies are kept on your computer.
- **For your computer's own outputs:** choose the sample rate, convert what your device can't play, and add crossfeed for headphones or DSD.
- **Folders dropped on the playlist** join the library too.
- **Plainer words** in menus and messages.

**New on the Mac**

- **Plays without a receiver**, on the Mac's own outputs.
- **One menu for the library**, with the folders in it.

**Fixed**

- **ETA Player for Mac:** a cover that disappears while it's being read no longer stops it.

## [2.0.7] - 2026-12-27

**ETA Player on Macs without Liquid Glass**

ETA Player has the plain look by itself where macOS has no Liquid Glass. On macOS 14 these parts of it work better now:

- **The receiver panel** is only as tall as what it shows, without the large gap, and its ✕ keeps clear of a scroll bar that stays.
- **The small player** moves when you drag its cover, not only by the upper edge, and the first click on it counts when another app is in front. Its button for the size and the receiver's icons are a little lower, clear of the title bar.
- **Color, Tempo, Genre and Format** no longer touch the Playlist/Library switch. This one is for macOS 15 too.

Tested with macOS 14's code on a newer Mac, not yet on a real Mac with macOS 14. With Liquid Glass (macOS 26 and later) nothing changes.

## [2.0.6] - 2026-12-26

**ETA Player**

- **A color wheel in the search.** Choose Color and drag the drop: the albums below follow, and it comes to rest on the nearest color your covers have. Click the color's name to keep it and search on.
- **Add All** adds everything a search found to the playlist.
- **The search stays over the covers** after you close it, in the same place. Click it to go on, or clear it there.
- **Artists suggest themselves** while you type, also from part of the name: "bgees" suggests the Bee Gees. What you type after the name is kept.

**Installing on Windows**

- **The installer no longer asks for a network.** ETA uses the connected one Windows uses, and tries the others when no receiver answers there. To always use one, choose it under Network in ETA Player.

**Fixed**

- **Next and Previous end Standby on Linux and Windows too**, as on the Mac.
- **ETA Player for Windows: + in the search** also adds songs that were found in spite of a typo.
- **Security updates.**

## [2.0.5] - 2026-12-26

**ETA Player for Windows plays without a receiver too**

- **Play To** in the panel at the top right lists this PC's own outputs beside the ETA receivers, and remembers your choice.
- **Bit-perfect:** ETA Player takes the device for itself (WASAPI exclusive), past Windows' mixer and volume. It plays at full level: turn your amp down first.
- **ASIO drivers** work too, except 32-bit ones.
- **DSD** goes as DoP, or as it is with an ASIO driver that takes it.
- **A song the device can't play** is skipped, with the reason.

On a real PC, S/PDIF up to 24-bit/192 kHz, a monitor, ASIO up to 192 kHz with ETA Direct, and playing to a receiver as before worked. Not tried yet: other ASIO drivers, DSD on the PC's own outputs, and unplugging a device while it plays.

**Fixed**

- **An app that switches to a sample rate your DAC can't take is silent** until it plays one the DAC takes. Before, the stream went on at the old rate, and ETA still said it was bit-perfect.
- **ETA Direct** tells programs which sample rates the DAC takes and refuses the others. Not tried from a real player yet.

## [2.0.4] - 2026-12-26

**ETA Player for the Mac**

- **Albums on a NAS start sooner,** mostly in under half a second instead of 3 to 12 seconds, and the last album you ask for is the one that plays.
- **MP3, AAC, float and mono files play.** Where that isn't bit-perfect, ETA Player says so. More than two channels are still refused.
- **Double-click a cover** to play its album from the first song.
- **The remote plays a whole album** when its discs or folders were put together as one, in the format you chose.
- **Disc 1 comes first** in an album made of its discs, and each disc keeps its own track order.

**ETA Player for Windows**

- **It reads tags, hears tempo and key, sorts and searches with the same code as the Mac.**
- **Another click on Tempo sorts by key,** and that is remembered after a restart. A double-click on Genre or Format sorts by both.
- **Scrolling gets faster** after 20 albums.
- **Discs are in the order of their numbers,** and a disc with the same songs as another one, such as live, plays along with it.
- **A copy without its cover** joins its album, and discs that are put together lose "(Disc 1)" from their title.
- **Tilted covers and their reflections** have smooth edges.

**Installing on Windows**

- **Two installers for Windows.** The normal one, `ETA-<version>-windows-setup.exe`, has no driver and says nothing of Windows' test mode anymore. `ETA-<version>-windows-setup-tester-driver.exe` adds Speakers (ETA), the beta driver that needs test mode. The zips are split the same way. `get-eta.ps1` takes the one with the driver on a PC that already has it, or with `$env:ETA_DRIVER = '1'`.
- **Check for Updates…** keeps the kind of installer a PC has, from this version on. ETA Player 2.0.3 always takes the normal one: testers of Speakers (ETA) download the one with the driver by hand once.

## [2.0.3] - 2026-12-26

**ETA Player for the Mac**

- **Copies of an album are one as soon as you open ETA Player.** 2.0.2 had to look at every cover again first, and waited while music played.
- **Discs are one album:** "(Disc 1)" and "(Disc 2)" become one, without the number.
- **Mono and stereo** with the same cover are one album; both versions stay, by name.
- **A copy without its cover** joins the album with the same artist and title.

**ETA Player for Windows, all new.** It has not been tried on a real Windows PC yet.

- **ETA Player for Windows looks and works like the Mac's.** The playing album is at the top with its cover, the window takes its color, and the player floats over the playlist, in light and in dark mode.
- **The library, on Windows too:** flick through the covers of your music folders by color, tempo, genre or format, and drag over the glass bar to see only a part of them. As on the Mac, albums with the same cover are one, the tempo order also goes by key, and the bar is always full.
- **Search with Ctrl+F:** songs, artists, albums and colors, and filters such as `artist:`, `bpm:` or `format:`.
- **The receiver in one place:** a button at the top shows the PC, the receiver and the DAC, and in what color it plays. It opens the play modes, other receivers and DACs, and "Details for Experts".
- **A small player** that stays over other windows (Ctrl+Shift+M).
- **Media keys** and Windows' own media controls, with the cover.
- **Check for Updates…** in the ⋯ menu downloads the new installer, checks it and opens it.
- **"Stored" on Windows:** the fourth play mode, for weak Wi-Fi. The receiver stores whole songs and plays on without a network. It has not been tried with a real receiver and DAC yet.
- **Update a βETA OS receiver from Windows:** "Check for Update" beside the receiver, or drop an update file on the window. The old version comes back by itself if the new one doesn't work.
- **Choose the network on Windows:** in "Details for Experts". "Auto" takes a cable before Wi-Fi and never changes while music plays.

## [2.0.2] - 2026-12-26

- **Albums with the same cover are one.** If they have the same artist or the same title, copies, deluxe editions and compilations split by artist show as one album. A song that is there twice in the same format, sample rate and bit depth shows once. The same album in another format stands under its own heading, the best first, and Play plays that one. Your files are never changed.
- **By tempo, albums also go by key.** In each step of 10 BPM they run round the Camelot wheel, each key with its color. ETA Player listens for the key by itself.
- **The library's bar is always full:** each album has the same share. By format it has a color for each sample rate, by genre the colors of the covers.

## [2.0.1] - 2026-12-26

- **The receiver panel closes in one smooth movement.** Before, it shrank, nothing moved for a moment, and then the buttons beside it jumped into place. Now they glide along with it, and opening goes the same way back.

## [2.0.0] - 2026-12-26

All ETA projects carry the number 2.0. The protocol is the same: receivers and senders with 1.1 and 1.2 still play with it, and pairing and settings stay. Everything since 1.1.0 in one list: the [2.0.0 release](https://github.com/etaaudio/ETA/releases/tag/v2.0.0).

- **ETA Player for the Mac has [its own project](https://github.com/etaaudio/eta-player).** The installers stay here, and "Check for Updates…" works as before.
- **By format, the order is finer:** DSD first, then the sample rate from high to low, then the file type, and the bits last.
- **The library's bar keeps its colors while you scroll,** and the window takes the color of a cover only once you stop there. Both changed with every cover before.
- **Scroll on the bar** to move the bubble.
- **One scroll bar at a time** while the receiver panel is open.
- **Fixed: ETA Player could close** when you resized the window with the receiver panel open.
- **"Stored" with the cable out:** on a real Raspberry Pi with βETA OS, music at 192 kHz played on without a gap while the network cable was out for 38 seconds.

## [1.2.12] - 2026-12-26

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **More room for the covers:** the library's folders and orders are in the bar at the top.
- **The orders are on a glass slider:** Color, Tempo, Genre, Format. A double-click on Color or Tempo sorts by both.
- **Sections by format, high resolution first:** DSD1024 to DSD64, Hi-Res, CD.
- **Search by format:** `format:dsd`, `format:hi-res`, `format:cd` or a file type. Typing "dsd" or "flac" suggests it.
- **Back to the library with a click:** on the empty space around the album at the top, in the playlist too.
- **Click an artist's name** to see only their albums.
- **One glass bar shows the whole library:** dense where you have many albums, clear where you have few. Drag the bubble through the colors, and the covers follow. Drag beside it, and it stretches over the albums you pick.
- **The first start after an update is as quick as any other:** your library shows at once, and what is new in it is filled in quietly afterwards, once. The old index is kept beside the new one, and opens if that is ever damaged.
- **Large libraries open about a quarter faster.**
- **Fixed: ETA Player could close** when you picked a few albums of a large library while the covers were still moving.

## [1.2.11] - 2026-12-26

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **ETA Player on the Mac: search from anywhere.** The magnifying glass in the bar (⌘F) searches your library from the playlist too, and **+** puts an album or a song on the playlist. It replaces the field in the library. An album is one line, however many of its songs fit.
- **Filters suggest themselves.** Type "col" and *Color* comes up; click it, and the colors of your library are listed, those with the most albums first. Genre, year, tempo, artist and composer work the same way.
- **Colors find names too:** "blue" finds albums with a blue cover first, then those with blue in a name, a title or another tag.
- **Typos are forgiven:** when nothing fits, "mornign" finds *Morning*.
- **An album opens in the library.** Click the cover in the middle: the album shows with its songs, like the playlist. A click beside it, or Escape, goes back to the covers. The cover no longer starts to play by itself; *Play* or a double-click on a song does. Drop an album on the player that is in your library already, and it opens there.
- **Search what is on the covers:** `cover:hat` finds albums with a hat on the cover, and typing "hat" suggests it. macOS recognizes the pictures on the Mac itself, while your music is being added. It misses things, and only counts what it is fairly sure of. While music plays, only albums on the playlist are looked at; the others wait.
- **Faster search in large libraries:** the graphics chip finds the words, and the albums are sorted beforehand. With 100,000 songs a search with a typo takes under 0.01 seconds on an M1, before up to 0.04.
- **Fixed: songs added while music played never got their turn.** They now follow when the songs before them end, after a short pause.

## [1.2.10] - 2026-12-26

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **ETA Player on the Mac: a click beside the receiver panel closes it.** It always starts closed now.
- **Fixed: the receiver panel stayed purple in the library** when nothing played, whatever the colour of the window.
- **ETA Player on the Mac: macOS no longer asks again after every update** whether it may read your music folders. The first version with this asks once more; from then on macOS keeps your answer. "Open Anyway" stays: ETA is still not notarized.

## [1.2.9] - 2026-12-26

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **New: a small window for ETA Player on the Mac**, for while you do other things. Click the cover in the player, or View > Small Player (⇧⌘M). It stays above the other windows and shows the cover, the song, the position, the way to the DAC and the buttons. The arrow on the cover folds it to the cover alone; then the rest shows with the mouse over it. The green button brings the large window back.
- **New: widgets for the Mac's desktop and Notification Center**, small and medium. They show the song, its position and the way to the DAC, and have buttons: play and pause on the small one, previous and next too on the medium one. They work while ETA Player is closed. After an update, open ETA Player once; then right-click the desktop, choose Edit Widgets and search for ETA. macOS decides how often a widget may refresh, so a change may show a moment late.
- **ETA Player on the Mac: the receiver panel starts closed**, as its three icons in the bar. Click them to open it; left open, it is open the next time too.
- **Fixed: ETA Player on the Mac loaded for ever** when the playlist held songs of a folder that no longer answers, such as on a NAS that is off, even after that folder was removed from the library. Removing a folder now takes its songs off the playlist; a song that is playing plays on.
- **The library: a folder that you remove and add again shows at once.** Only changed files are read.
- **The library: changed or added album art shows** after *Look for Changed Files*. A known cover was never looked at again.

## [1.2.8] - 2026-12-25

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **ETA Player on the Mac: a long playlist shows while it loads**, instead of an empty window until every file has been read. Adding or removing a song meanwhile no longer loses the files that aren't read yet.
- **The library in ETA Player on the Mac: order by genre.** Albums stand by genre, then by artist, and the strip below the covers lights up the genre you are in. In a narrow window the orders are a menu.
- **The library: the covers follow the cursor** while you drag along the strip.
- **The library is faster.** Its search and its album lists run in C, and finding a tempo uses the graphics chip. It opens in about 60% of the time and saves in a third. Its index is now `library.json`; 1.2.6 and 1.2.7 keep their own, so you can go back to them.
- **Fixed: files that hang no longer stop the library**, for example on a NAS that doesn't answer.
- **ETA Player on the Mac: with "Stored", the send row in the details says "Whole songs".** It showed the send cycle, which stored songs don't use. The slider for it is gone in that mode.

## [1.2.7] - 2026-12-25

For ETA Player on the Mac and the receiver for Linux. Update a receiver only if it should store songs.

- **New: a fourth play mode for weak Wi-Fi, "Stored", in ETA Player on the Mac.** It sends whole songs ahead into the receiver's memory, all of it but 100 MB, so the music plays on for minutes without a network, and lost packets are sent again. For files from ETA Player; other sound plays as with Everyday. It needs a receiver that can store songs: this version's receiver for Linux with one DAC, βETA OS 1.2.3, or a coming Lyte OS or ODE. With others it is grey. Tested so far with the real sender and receiver code on computers and in emulators, not on a Raspberry Pi with a DAC. The command line has it as `eta ahead on` and `off`.
- **Fixed: up to 2 s of silence after a skip to another song, a jump within one, or between songs of different sample rates.** When the receiver opened the next stream very fast, ETA on the Mac missed it and waited. With a quick receiver about every seventh skip was hit.
- **ETA Player's app icon on the Mac has more depth.** The two pentagons and the golden wave float one above the other, each with its own shadow on the layer below.

## [1.2.6] - 2026-12-25

New for ETA Player on the Mac, and for the Mac and Linux senders over Wi-Fi. Receivers can stay as they are.

- **New: a library in ETA Player on the Mac.** Choose Library at the top left and add your music folders, on the Mac or a NAS: the albums stand in a row of covers to flick through, sorted by tempo, by the cover's color or by both. The search looks through titles, artists, albums, genres, composers, years and file names, and takes `bpm:118-126`, `color:blue` or `year:1970-1979`. An album you play joins the end of the playlist. Albums without a BPM tag are listened to; such a tempo shows "≈" and can be half or double. DSD files have no tempo yet. Albums show with their covers while a NAS is still being read, many files at once. When the app opens, the library shows at once; 15 seconds later only folders that changed are read, and "Look for Changed Files" in the folder menu also finds files that were only edited. A folder you drop on ETA Player joins the library: one album shows there at once, several go to the playlist as well. Drag along the colored strip below the covers to see only those albums, and drag again to see all of them.
- **A default for Wi-Fi.** When the receiver is reached over Wi-Fi, "Everyday" is a 200 ms buffer with 4 ms sends; back on the cable it is 20 ms with 0.5 ms again. The Mac and Linux senders change it by themselves. A buffer or send cycle you chose yourself stays, and so do Quick and Smooth.

## [1.2.5] - 2026-12-25

Groundwork in ETA Player on the Mac for something that isn't out yet. Nothing changes in how it looks or plays, and receivers can stay as they are.

## [1.2.4] - 2026-12-25

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **New: Apple's own media controls for ETA Player on the Mac.** The song shows in Control Center's Now Playing with its cover and position, and the media keys and headphone buttons steer it.
- **ETA Player on the Mac: more covers.** It reads the ones inside DSD files, and shows song and cover again after a restart while the music played on.
- **Fixed: the menus under Details for Experts work again.** In ETA Player 1.2.1 to 1.2.3 the choices for DSD, Network and Sender were grey, each with an empty line below, and none could be picked.
- **ETA Player on the Mac: the three icons take the sidebar button's place.** They stand at the far right of the bar; click them and they grow into the receiver, and the ✕ at the top closes it. While they are in the bar, hold the mouse over them to see the receiver, its connection, the DAC and its sample rate, or what to do when something is wrong.
- **ETA Player on the Mac: the receiver floats over the songs.** Opening or hiding it no longer moves the album, the songs or their columns. It is only as tall as what it shows (macOS 15 and newer), and covers the right end of the list while it is open.
- **ETA Player on the Mac: no more row of blocks under Play Mode.** The three bars under Details for Experts stay, and so does the warning when settings don't fit together.

## [1.2.3] - 2026-12-25

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **ETA Player on the Mac: the menus leave out buffers and send cycles that don't play.** On a Raspberry Pi 4 on a direct cable, buffers of 1 ms and below had thousands of gaps a minute with every send cycle tried, as did 2 ms with 1 ms sends and 1.5 ms with 0.5 ms sends. Pairs with none or a few gaps stay. New: 4 ms. A value already set stays until you change it.

## [1.2.2] - 2026-12-25

Changes ETA Player on the Mac only. Receivers can stay as they are.

- **ETA Player shows your Mac, the receiver and the DAC with the sidebar hidden too:** three small icons at the top, with the status as the colour of the lines between them. A click opens the sidebar. With the sidebar open they show only there.
- **The icons in ETA Player's sidebar are one colour.** Colour is for the bars and the status.

## [1.2.1] - 2026-12-25

ETA Player on the Mac has a new look. Receivers can stay as they are.

- **ETA Player has a new window.** The playing album has a large square cover and a Play button, with the songs below, all on one colour taken from the cover. The receiver is in a sidebar on the right, which can be hidden, and the player floats at the bottom on macOS's Liquid Glass. Before macOS 26, or with Reduce Transparency on, the same layout has a solid player. View menu, "Show Album Art", turns the covers off. Stop is in the "…" menu. A cover inside a DSD file isn't shown yet; a cover.jpg in its folder is.
- **The Receivers list in ETA Player has fewer rows** and shows only with "Details for Experts" open, or when no receiver is there. "Check for Update" is in the receiver's own row, and its version shows once you press it. With one DAC there is one switch, not two; more DACs bring their switches back.
- **The way of the music always shows in ETA Player:** your Mac, the receiver over cable or Wi-Fi, and the DAC with its sample rate.
- **A glass slider for Quick, Everyday and Smooth:** click a name or drag the knob. Smooth was called Safest before.
- **New icons in the receiver card:** white symbols on even tiles.
- **No headline while all is well:** the lines from your Mac to the DAC are green when it plays, blue when it is ready, orange when something is wrong. Hold the mouse over them for the status, or over a play mode for its description. A warning shows at the bottom, only when there is something to do. With no receiver, the DAC and the play modes are grey.
- **A new app icon in Liquid Glass:** ETA's pentagons and golden wave in layers.
- **"Details for Experts" is easier to read.** The chosen values stand out and have arrows, long texts are no longer cut off, and the readings are in smaller tiles. Three bars, send, buffer and USB, always show there with one scale, so their sizes can be compared. Their settings are in the icons at the top, each with a slider: your Mac has the send cycle, the receiver its buffer, the DAC the USB cycle. The explanations are now in the README.

## [1.2.0] - 2026-12-25

Receivers join the music by themselves. Tested on computers with pretend DACs, not with real receivers yet.

- **Turn on another receiver and it joins the music by itself,** in sync, while the first one plays on (SPEC 11.8). On a cable any receiver joins, on Wi-Fi one you played to before; at most eight. One you take out by hand stays out. One that can't play the current rate, can't keep in sync or plays for another computer doesn't join. The switch for moving to another receiver by itself turns this off too. Receivers need this version to stay in sync, Lyte OS 1.2.0 and βETA OS 1.2.2; older ones of those two can't play in a group, so nobody joins them.
- **Fixed (receiver): a receiver that entered a group while it played could start 20 ms early, over and over.** It counted what it queues to the DAC twice.

## [1.1.14] - 2026-12-25

Small buffers play far better from a Mac, and "Details for experts" has a new look. Receivers can stay as they are.

- **Fixed on the Mac: buffers of 2 to 4 ms ran empty again and again.** Every 2 s ETA looked up the names of the Mac's network adapters, about 33 ms in which the receiver's reports waited. They then made the buffer look too full, and ETA slowed the music down. The names are now looked up once, and a single report that is far off is left out. On a real Raspberry Pi 4 with βETA OS, 1 minute each: 4 ms without a gap, 2 and 3 ms with 0 to 4 gaps, where there were up to thousands.
- **New in ETA Player on the Mac: "Details for experts" shows its readings as tiles** and its settings with icons.
- Fixed in ETA Player on the Mac: in the picture of the buffers, long sizes no longer run over the bars.

## [1.1.13] - 2026-12-25

Fixes for music that kept stopping or stayed silent, most of them in ETA Player on the Mac.

- **Changing a setting in the middle of a song** (buffer, sends, USB cycle), or a dropout, no longer upsets the rest of it. ETA Player on the Mac opened a new stream and took the time already played for music waiting in the receiver. It then sent too slowly, by the most it may (500 ppm), until the buffer was empty: a stop every few seconds with a small buffer, about every 37 s with 20 ms. Early in a song it sent the start again, too fast, and the rest could stay silent. Since 1.1.5.
- **A speed correction no real DAC needs** (over 200 ppm) isn't kept for the next song.
- **Standby**: pressing play (start, resume, next, previous) sets the sender back to normal, on the Mac, Windows and Linux. Before, a song was shown as playing while nothing was sent.
- **After a dropout** the sender opens a new stream at once. It waited about 1.5 s for its own old stream.
- **Windows**: the sender takes only a speaker that answers as ETA's own.
- **Receiver**: a lost packet never brings back old sound.

## [1.1.12] - 2026-12-25

The picture of the network, the memory and USB in ETA Player on the Mac is now where you change them. Receivers can stay as they are.

- **The rows of the picture are menus.** With "Show readings and USB cycle" on, under "Details for experts", click a value to change the send cycle, the receiver's buffer or the USB cycle. The separate menus for the same values go away while the picture shows.
- **Sizes that clash are left out,** in these menus and in the usual ones: a send cycle or USB cycle has to fit the buffer in whole pieces, at least twice.
- **USB cycles of 5 and 10 ms,** for receivers that say they take them (protocol revision 1.18). No released receiver does yet: βETA OS will in its next version. They need a buffer of twice the size.

## [1.1.11] - 2026-12-25

New readings and one new setting in ETA Player on the Mac, for people who like to try things out. Off by default. Receivers can stay as they are.

- **New in ETA Player on the Mac: "Show readings and USB cycle",** under "Details for experts", off until you turn it on. It shows how the network's sends, the receiver's memory and its USB pieces go together, in a picture that turns orange and says what to change when they clash. Below it: the receiver's interrupts a second and running programs. For Lyte OS and βETA OS.
- **New: the USB cycle can be changed,** 0.125 to 2 ms or automatic, for receivers that offer it: βETA OS 1.2.0 does. A change stops the music for a moment, and it is automatic again when the receiver restarts. Also `eta rx usb` in the terminal, and `rx usb` on the status socket of Linux and Windows. It is there to try things out: nobody expects it to sound different.

## [1.1.10] - 2026-12-25

Two fixes in the senders. Receivers can stay as they are.

- **The Mac's log (`/Library/Logs/ETA/etad.log`) has the date and time on every line and stays under 4 MB.** When a receiver goes quiet, it also says how long ago the last packet came.
- Fixed: two receiver programs running at one address made every sender take each answer for a restart and ask again, without end. It now keeps to the one that came last while that answers.

## [1.1.9] - 2026-12-25

1.1.8 with one addition in ETA Player on the Mac. Receivers, Windows and Linux can stay as they are.

- **New in ETA Player on the Mac: choose the receiver or the DAC from the card.** With another receiver or DAC to choose from, its circle has a small arrow; click it and pick one. While several play together, each line says "Only …", as the others then stop.

## [1.1.8] - 2026-12-25

1.1.7 with a simpler ETA Player on the Mac, and fixes for Windows and Linux receivers. Receivers can stay as they are.

- **New: one simple card in ETA Player on the Mac** in place of the Receiver and Settings sections. A colour says how it plays, below it the way from your Mac to the DAC, and three ways to play: Quick (5 ms buffer), Everyday (20 ms) and Safest (500 ms). The blocks show how the sends fill the buffer.
- **Every setting is still there,** under "Details for experts". Your own values stay as they are.
- **Fixed: "Check for update" could stop with "GitHub refused to answer (403)".** GitHub allows 60 questions an hour for one internet connection. ETA now reads pages without that limit. Only a receiver's release without a SHA256SUMS list still needs one question, and if GitHub refuses it, ETA says when to try again.
- **Fixed (ETA Player for Windows): leftover pieces of old controls in the side panel.** When the panel moved (the Waiting to pair box appearing or going, a resize, a DPI change), the old pixels of the Receivers list, its note and Unpair stayed inside the group boxes, so Unpair showed twice and old text sat over the list. The group boxes now erase their insides, and the panel is repainted after each move.
- **ETA Player for Windows: Allow stays put.** A computer asking to pair can drop out of the receiver's list between polls, and the Waiting to pair box came and went with it, moving Allow and the whole panel from under the pointer. The box now stays for 30 s after the last request, with Allow still working, and goes once Allow is used. With one request waiting, Allow works without selecting it first.
- **Windows, Speakers (ETA):** no more crackle with players that push their sound without an event (WASAPI exclusive), and no slow drift behind the DAC's pace.
- **Windows, ETA Direct:** after a music program crashed while playing, ETA no longer repeats its last moments over and over.
- **Windows:** the installer says when Windows must restart before Speakers (ETA) works.
- **Linux receivers with direct USB:** the music comes back after the DAC is plugged in again, one slow or refused answer from a DAC no longer stops it, and it is used in busy mode only.
- **Linux receivers:** a saved latency also counts when the DAC is found late.
- **New for Linux receivers in busy mode, off by default: `net_collect`.** The polling thread collects the network packets itself, so the network adapter hardly interrupts any more. Tested in an emulator only.

## [1.1.7] - 2026-12-25

1.1.6, which was never published, with buttons that find updates, for the receiver and for ETA itself. It began as a pre-release and is stable since the first real update of a Raspberry Pi with it. It has everything from 1.1.1 to 1.1.6 below.

- **New: "Check for update" under the receiver in ETA Player.** It looks for a newer version of the receiver's system on GitHub and installs it if you press "Install". A receiver on a stable version is offered stable versions only. For βETA OS 1.2.0-beta.2 and newer.
- **New: "Check for Updates…" in the ETA Player menu,** for ETA itself. It gets the installer for your Mac and opens it. A pre-release is offered newer pre-releases, a stable version stable ones only.
- **Both look only when you press them,** never by themselves, and the request says nothing about you, the Mac or the receiver. Dropping a `.update` file keeps working.
- **Under "Receivers",** a line with the receiver's own counts no longer shows as an output you could switch on.
- **Fixed: the position shown jumped at a pause,** to about twice the time played, and stood at the old place when a new list started.

## [1.1.6] - not published

1.1.5 with one new thing in ETA Player on the Mac: it can update the receiver.

- **New: update the receiver from ETA Player.** Drop a `.update` file on the window, or press "Update Receiver". It shows the receiver's version and what it becomes, asks first, then shows how far it is. `eta rx update <file>` does the same. For βETA OS 1.2.0-beta.2 and newer; other receivers say that they can't.
- **ETA Player never looks for newer versions.** You choose the file.

## [1.1.5] - pre-release

1.1.4 with four more fixes in ETA Player on the Mac. Receivers can stay on 1.1.0.

- **Fixed: every song and every play after a pause lost its first moments,** up to 20 ms. They now begin at the first sample.
- **Fixed: a pause in the last moments of a song** could lose its end, and a very short rest at the end wasn't sent.
- **Fewer gaps on a busy Mac:** ETA Player's own thread waited behind other programs, at times longer than the 50 ms it works ahead.
- **Not a fix for whole notes that stay silent after a pause:** the Mac sent those notes. That is being looked into on the receiver.

## [1.1.4] - pre-release

1.1.3 with two more changes in ETA Player on the Mac. Receivers can stay on 1.1.0.

- **Fixed: ETA Player could stay paused** when play came right after pause. The last press now always counts.
- **A pause, a stop or a skip takes about half as long:** 9 instead of 17 ms at 0.5 ms sends.
- **Not tried by hand yet:** tested on a Mac with the player's own code.

## [1.1.3] - pre-release

1.1.2 with one more fix for the Mac. Receivers can stay on 1.1.0.

- **Fixed on the Mac: the next song in ETA Player could start late** when another app kept ETA's output open. ETA sent that app's silence after the player stopped, often at another sample rate, so the DAC had to change its rate twice before the next song.
- **Not tried by hand yet:** tested on a Mac with the sender's own code and simulated receivers.

## [1.1.2] - pre-release

1.1.1 with one fix for the Mac. Receivers can stay on 1.1.0.

- **Fixed on the Mac: a click when the music is paused.** ETA threw away the last moment of the music and went straight to silence. It now plays that moment and fades out over 5 ms. The same for a pause, a stop or a skip in ETA Player, and for several receivers together. DSD is left as it is.
- **Not tried by hand yet:** tested on a Mac with the sender's own code and simulated receivers.

## [1.1.1] - pre-release

1.1.0 with three fixes in the sender. Receivers can stay on 1.1.0.

- **Fixed on Linux: a program that asked the sender for its status and closed the connection before the answer stopped the sender,** and the music with it.
- **Fixed on the Mac: a group could stay silent while ETA said it was playing,** when the second receiver was turned on within 3 seconds of stopping the music.
- **Fixed on Linux and Windows: a track could play as noise or at the wrong speed** when the sample rate changed just as the stream started.
- **Not tried by hand yet:** the last two were tested with simulated receivers, the first in a virtual machine.

## [1.1.0] - 2026-12-24

From this release all ETA projects share one release number. 1.1.0 is the first one none of them had used, so there is no ETA 1.0.

- **A switch for moving to another receiver by itself,** on unless you turn it off. ETA Player on the Mac has it under Receivers, ETA Player on Windows in its ETA menu, eta-tui in the pairing window (`p`, then `m`); on a Mac also `eta autoswitch on|off`. Off, ETA waits for your own receiver, and says so when another one answers at its address. `pair_all = off` on a receiver still keeps every sender from moving to it.
- **ETA Player on the Mac shows ETA's version.** It always said 0.1.
- **Going back to an older version:** on Debian, Ubuntu and Raspberry Pi OS `get-eta.sh --version` failed, as apt refuses older packages unless told; now it works. On a Mac, move ETA Player to the Trash first, then open the older `.pkg`; else the newer one stays. Pairing and settings are kept.
- **Not tried by hand yet:** the switch was tested with simulated receivers, and its place in ETA Player on Windows only compiled.

## [0.5.4] - 2026-12-24

- **Turn one receiver off and another on, and the music moves there by itself,** on Mac, Windows and Linux, in about five seconds, without pressing play again. A swapped card in the same Raspberry Pi counts too. If the other one was on all along, ETA waits a minute, as yours may only be restarting. With several it takes the one turned on last, else the one you played to last. It never leaves a receiver that is playing, and stays with the new one when the old one returns. It doesn't move to a receiver that plays for another computer, to one with automatic pairing off, or over Wi-Fi to one you never played to. ETA Player and eta-tui say so when it happened. The volume stays where you set it; a stronger amplifier is still louder.
- **Fixed on the Mac: ETA crashed and restarted over and over when the first receiver of a group was gone.** Turning on a new receiver while the paired one was missing made such a group, and both flickered in the list. Since groups came (0.5.3 has it too).
- **A receiver that stops answering is switched off.** In a group the others play on; after a minute the missing one shows as off, "not answering", and stays off until you turn it on again. Turning on a new receiver while the old one is missing replaces it, instead of making a group of the two.
- **A new receiver that doesn't start gets ETA's default settings once:** 20 ms buffer, 0.5 ms sends. If they work, ETA keeps them and says so; if not, your own come back. When the receiver is playing for another computer, refuses to pair or finds no DAC, ETA says that instead and leaves the settings alone.
- **Fixed on Windows and Linux: starting a group could stop and start for a second.** The sender took a receiver's report of its own new stream for another computer's music.
- **5 ms in the buffer menus,** between 3 and 6 ms, in ETA Player (Mac and Windows), eta-tui and the ETA tab on Windows, for receivers that offer buffers under 10 ms. With 0.5 ms sends it played without gaps in three 20-second tests on a Raspberry Pi 4 over a cable, but like every buffer under 10 ms it may click.
- **ETA and BAE Sender on the same computer don't take a new receiver from each other.** When both see their receiver go and another come, the first to reach it plays; the other waits until it stops, or until you start new music there.
- **To turn the automatic switching off,** turn off automatic pairing on the receivers that must not take over: `pair_all = off` in `/etc/eta-rx.conf`, then restart eta-rx. They then ask before a new sender may play. There is no switch in the sender.
- **Not tried on a real Raspberry Pi yet:** the switching, the receivers shown as off and the default settings were tested with simulated receivers, against the code of the Mac app and of the Windows and Linux one. The crash was reproduced in a test, and all 13 crash reports from the Mac it happened on show the same place in the code.

## [0.5.3] - 2026-12-23

- **One sample count for each size, at the rate that plays.** The buffer and send cycle menus in ETA Player (Mac and Windows), eta-tui and the ETA tab on Windows showed the samples at both 44.1 and 48 kHz, with a note for the higher rates. Now 20 ms says 882 samples at 44.1 kHz and 3840 at 192, and changes with the music. For a DSD file only the ms show. Sizes are no longer named after a fixed number of samples, such as "12 ms: 512 samples": the time is the same, the number isn't.
- **The Windows sender is out of beta:** ETA Direct (ASIO) and ETA Player, on any PC. The Speakers (ETA) driver stays beta until Microsoft signs it.
- **Fixed: installing on a Mac from a downloaded .dmg.** macOS marks what a browser downloads, the installer passed the mark on to its background service, and macOS refuses to start a marked one. The installed parts no longer carry it, and a changed ETA Player installs nothing. The .pkg never had this.
- **Not tried on real hardware yet:** the new sample counts have been tested by programs, not clicked through by hand in the Mac and Windows apps; nor has installing from a .dmg.

## [0.5.2] - 2026-12-23

- **Two ready-made settings, and your own.** "Defaults" in ETA Player (Mac and Windows) and `d` in eta-tui on the sender set the receiver's buffer and the send cycle together: **ETA** (20 ms, 0.5 ms sends: live, what we test with) or **Smooth** (300 ms, 4 ms sends: the fewest packets, a third of a second behind). Every other pair is still yours to pick. Nobody's setting changes by updating.

## [0.5.1] - 2026-12-23

- **The squares show how a setting plays.** In ETA Player (Mac and Windows) and eta-tui the buffer's squares are green when it plays clear, yellow for rare gaps, orange for gaps and red when it doesn't play. Before there is music it is a forecast, measured on one Raspberry Pi 4 with one USB DAC over a cable; after 20 seconds of music the receiver's own gaps and dry moments decide.
- **ETA is built from three repositories of its own:** [eta-protocol](https://github.com/etaaudio/eta-protocol), [eta-sender](https://github.com/etaaudio/eta-sender) and [eta-receiver](https://github.com/etaaudio/eta-receiver), linked at exact versions. The programs, installers and download names are the same. To build from source, clone with `--recurse-submodules`, or download `ETA-<version>-source.tar.gz` from the release: GitHub's own "Source code" files leave the parts out.

## [0.5.0] - 2026-12-23

- **Buffers under 10 ms, for receivers in busy mode.** A receiver now tells its senders the smallest buffer it can do (SPEC 1.12), and the menus list sizes down to that: 1, 1.5 (64 samples), 2, 3 (128) and 6 ms (256). A send cycle of 125 µs (8,000 a second) makes 0.4 and 0.35 ms possible with a receiver that can; an older receiver gets the 500 µs cycle instead. They are marked "may click": one send later than the buffer is long is heard. eta-rx offers them from 1 ms, only in busy mode; the sender holds them with a faster speed control. The buffer must hold two send cycles. After a stall such a buffer goes back to its size, dropping what came late, instead of staying longer for minutes. Older senders and receivers go on as before, at 10 ms or more.
- **See how the buffer and the send cycle fit.** eta-tui (`b`, `c`) and ETA Player on Mac and Windows draw the buffer as a row of sends with its samples in both families, and warn when the last send is cut (with the nearest sizes that fit) or when the buffer is too small for the cycle.
- **Receivers pair every sender by default,** up to 8, not only the first. `pair_all = off` in `/etc/eta-rx.conf` brings back asking first, which is safer on a shared network: any computer with ETA there can otherwise interrupt the music. **This also applies to a receiver you update.** After changing it, restart eta-rx; senders already paired stay paired until you unpair them. While others are paired, a sender you unpair by itself stays out until you let it in or eta-rx restarts.
- **Buffer sizes in samples.** The receiver buffer can be picked as 512, 1,024, 2,048 or 4,096 samples (12, 24, 48 and 96 ms: a whole number of sends at every send cycle in the menus), beside the sizes in ms. In eta-tui, left and right step it by one send cycle. Every buffer and send cycle now shows its samples at 44.1 / 48 kHz: in eta-tui, ETA Player and the ETA tab on Windows. Nothing on the wire changes.
- **Fixed on the Mac: the buffer level drifted at longer send cycles.** How far the sender thought it was ahead depended on where in a cycle the receiver's report landed, and the two slid past each other over minutes. In a simulation the level wandered by 1.5 ms at a 2 ms cycle and 4 ms at 4 ms; now by less than 0.1 ms. The Windows and Linux sender still has this.
- **Mac: receivers that only take UDP.** etad now also speaks the IPv6 link-local UDP binding (SPEC 2.5), so it finds, pairs with and plays to a receiver without raw Ethernet, such as Lyte OS. Raw Ethernet gets three tries first and stays preferred. `paths` in the status says `udp` or `raw`.

## [0.4.8] - 2026-12-22

- **The receiver's helper thread wakes about 100 times a second instead of 1,000,** idle or playing. On a Raspberry Pi 4 it was the busiest waker on the cores beside the polling one. For a second after a control packet it still looks every 2 ms.
- **Fixed: a late wake-up no longer costs sound (Windows and Linux app audio).** When the system held eta-send up for more than about 30 ms, it still had that sound to send, but took the filled-up driver ring as having fallen behind and jumped past it: missing and repeated sound, and a few more jumps while it caught up. It now keeps what is still due, up to half a second.
- **Fixed: ETA (ASIO) with a large buffer.** With an ASIO buffer of 2,048 samples or more at 44.1 kHz, eta-send jumped around in the ring many times a second; with 512 or 1,024, a few times at the start. It now allows for the size of the buffer.
- **Fixed: ETA Player stayed on "loading" while the computer's own output was at a rate the DAC doesn't take (Windows and Linux).** eta-send waited for the ETA speaker to change rate before it looked at the player's queue, and nothing could change it: a Windows speaker at 384 kHz with a 192 kHz DAC blocked every file. The player's track now goes by its own rate, and the speaker is looked at again while waiting.
- **ETA Player (Windows): "late" under Glitches counts packets the receiver got too late,** no longer eta-send's own late wake-ups, which cost no sound.
- **The Windows installer says to close eta-tui** when that is what stops it, instead of "exit 1".
- **eta-tui: the Unpair question shows which key confirms it** (`y`); the line was cut off.
- **Mac packages built by hand carry nothing of the building computer:** no paths in eta-tui, root as the files' owner.

## [0.4.7] - 2026-12-22

- **Senders follow a receiver that was set up again.** A new card or a lost state directory gives a receiver a new DEVICE_ID, and a sender paired with the old one ignored everything it announced without a word: ETA Player stayed on "loading" until it was unpaired. eta-send (Linux, Windows) now takes the new DEVICE_ID when the same name answers at the same address. With another name it still doesn't, but says why in `last_error`, shown in ETA Player and eta-tui (SPEC 11.1).
- **The receiver shares its DAC.** eta-rx now lets go of the DAC 5 seconds after a stream ends, so another player on the same machine (AirPlay, Roon, UPnP...) can use it without switching ETA off. `hog = on` in `/etc/eta-rx.conf` keeps the old behaviour: the DAC stays with ETA from the first stream on.
- **Fixed: senders recover when the DAC was in use.** Playing to a receiver whose DAC another program held left the sender waiting for good. The receiver now reports NO_DAC, looks for the DAC every second and tells its senders when it is free again (SPEC 12.2).
- **Fixed: busy mode could freeze a system whose polling core is `nohz_full`.** eta-tune raised the core's kernel threads (`rcuc`, `ktimers`, `irq_work`) above the polling thread only on kernels without `nohz_full`. With it they rarely run, but when `ktimers` was starved inside an RCU section, RCU stalled and every command that waits for it hung for good: stopping services, remounting, saving settings (seen on a Raspberry Pi 4, kernel 6.18 PREEMPT_RT). They are now always raised, and eta-rx refuses busy mode unless they were.

## [0.4.6] - 2026-12-20

- **Sender mode: Priority, Normal or Standby** in ETA Player (Mac and Windows) and `s` in eta-tui, with the socket command `sender priority|normal|standby`. **Normal**, the new default, idles the sender while nothing streams: eta-send and etad's sender thread wake every 20 ms instead of every cycle and etad's control loop every 50 ms, so new sound takes up to 20–50 ms longer to start. **Priority** keeps the old always-ready behaviour. **Standby** sends nothing and frees the receiver, and the sender sleeps 100 ms at a time; on the Mac the output shows as "ETA (standby)". The mode is saved: a restart or reboot keeps it, Standby included.
- **ETA Player uses less CPU:** it polls once a second instead of 4 times (the clock shows seconds), skips polling while its window is minimized or covered (Mac), and redraws only when the status changes.

## [0.4.5] - 2026-12-18

- **Receiver: `mode = auto`.** Busy (real-time) mode when the real-time setup is complete, otherwise sleep mode, with the reason in the log, instead of refusing to start. `mode = busy` still refuses. `eta-rx --status` gains `mode`, `realtime` and `realtime_reason`. On kernel 6.12+, eta-tune now records the fair-server value in `/run/eta-rx/fair_server` for eta-rx's check, since eta-rx can't read debugfs.
- **eta-setup picks the mode from a list of measured boards** (`/usr/share/eta/measured-boards`): `auto` on a listed board, `sleep` on any other board and on Wi-Fi. It lists the Raspberry Pi 4 and 5, so they run busy mode on a real-time kernel with `poll_cpu` isolated; their 12-hour measurements are still to come. `eta-setup check` now shows whether the kernel is PREEMPT_RT, whether `poll_cpu` is isolated, and the mode the receiver is running.
- **For the coming Raspberry Pi image:** `eta-setup receiver --firstboot` and `eta-firstboot.service` set a receiver up with no one at the keyboard (eth0, a USB DAC or HAT, a missing HiFiBerry Digi overlay added with one reboot, the login user added to group `eta`). Packages install the unit but never enable it. `eta-rx.service` now starts only once `/etc/eta-rx.conf` exists, and the `.deb` installed in a chroot only enables the receiver.
- **Busy mode no longer freezes a kernel without `nohz_full`:** Raspberry Pi's RT kernel is built without it, so the polling core's own kernel threads (`rcuc`, `ktimers`, `irq_work`) still need short turns there. At priority 1 they starved under the polling thread and RCU stalled the whole system within minutes. On such a kernel eta-tune now raises them to priority 81, above the polling thread, and eta-rx refuses busy mode unless that was done. `eta-setup check` says when `poll_cpu` isn't `nohz_full`.
- **eta-tune moves the DAC's interrupts too:** the USB controller (or other device) behind the DAC now goes to `irq_cpu` like the network card. Network interrupts without MSI, such as the Pi 4's built-in Ethernet, are found by name, so `irq_cpu` now works there. An interrupt that can't be moved (the Pi 4's USB, behind its PCIe bridge) is checked to stay off `poll_cpu`, with a warning in the log if it ever ran there.
- **Windows without test signing: ETA Direct (ASIO).** The installer no longer stops when test signing is off. It installs ETA Direct (for DAWs and players with ASIO output), eta-send and ETA Player, and leaves out Speakers (ETA), whose driver is still test-signed. Nothing needs Secure Boot off. With test signing on, Speakers (ETA) is added as before; turn it on and run the installer again to add it later.
- **Fixed (Windows): no crunch from players in WASAPI exclusive event mode.** foobar2000's default exclusive output (and likely Infinity Player) fills each 10 ms packet only after Speakers (ETA) has started playing it, so the first 1–64 frames of every packet reached the receiver as stale audio from 20 ms earlier: 5% of frames wrong, heard as a crunch (#52). The driver now hands the first 3 ms of the playing packet to eta-send again on every 1 ms tick, so a late write is picked up before eta-send reads it; players that write ahead get the same bytes again. Test: the −72.5 dBFS noise file from foobar2000 in event mode, recorded from the driver with `drv-record`, is bit-exact over 19.6 s (before: 5.3% of frames wrong).
- **Windows sender: a DEVICE_ID and a HOST_ID, as on the Mac and Linux.** eta-send on Windows now keeps a DEVICE_ID in `%LOCALAPPDATA%\ETA\device_id` and sends it with a HOST_ID made from the computer's MachineGuid. A receiver can follow the PC when its address changes, and another sender (the Mac's Allow list) can now see it. A receiver already paired with the PC learns its ID from the next HELLO; nothing needs pairing again.

## [0.4.4] - 2026-12-18

- **Fixed (Mac): exclusive-mode players no longer distort.** ETA offered its integer formats as "non-mixable", an old integer mode real Mac DACs no longer use. Players built on Apple's standard output unit (Infinity Player among them) still hand over float samples, so in exclusive mode their floats reached the DAC read as integers: harsh distortion. The same flag left other apps locked out ("ETA is unmixable") after such a player stopped. The integer formats are now mixable, as on Apple's DACs: macOS converts the float to integer, which is exact for 16- and 24-bit music at 100% volume. Test: an AUHAL player in hog mode passes `eta-rx --verify`.

## [0.4.3] - 2026-12-16

- **Mac: no click between videos.** Switching YouTube videos in Chrome (or anything else that stops its audio for a moment) no longer glitches. ETA used to end the stream as soon as an app stopped playing and open a new one on the next sound, so the receiver restarted its DAC just as the new sound began. It now keeps the stream for up to 3 seconds after an app stops, sending silence, so the next sound simply carries on. The first sound after a longer quiet still opens a new stream. With several receivers playing together, the stream still ends at once.
- **Fixed (Linux and Windows senders): a refused receiver setting no longer stops the music.** When the receiver turned down an `rx pair`, `rx output` or `rx buffer` (ERROR BAD_SETTING: a sender it never heard of, an unknown DAC, a level out of range), eta-send dropped the receiver and started over, cutting what was playing. It now keeps playing and shows why in `last_error`, as SPEC 7.4 says and as the Mac's etad already did. Test: `ci_loopback.sh`'s refuse pass.

## [0.4.2] - 2026-12-15

- **Mac disk image opens laid out again:** the release build now arranges its window (the background, ETA Player, the arrow and Applications) without Finder, so downloaded `.dmg` files show it, not just ones built on a Mac.

## [0.4.1] - 2026-12-15

- **Mac: no dropouts in the first minutes after a restart:** at startup ETA now waits up to 30 seconds for Wi-Fi or Ethernet to connect. It used to start before the network was up and restart itself as soon as it was, and the receiver then dropped the first streams.
- **Mac: reinstalling no longer freezes sound apps:** the installer restarted Core Audio every time, and after each restart apps that use sound stalled for up to a few minutes while they reconnected. It now restarts Core Audio only when the ETA driver itself changed; otherwise the running driver reconnects to the new etad within a second.
- **ETA Player for Windows: one Receivers list, as on the Mac.** It replaces the Pairing box and the Receiver DAC list. Each receiver has a tick; tick more to play to them together (beta, `group`), the first ticked leading the clock, and while several play each shows its role, sync error and slips. The paired receiver's outputs sit under it, indented, the ones playing first (the leader marked "leads"); tick several to play them in sync (`rx output`, up to 4). Unused outputs fold under "Other outputs (n)". Unpair is in the paired receiver's right-click menu and stays as a button. Left as before, since eta-send on Windows refuses them: choosing the network adapter (set at install) and pairing a receiver that is only heard.
- **Linux and Windows senders pick up a new receiver output at once:** when the receiver ends the stream while music plays (switching or adding a DAC with `rx output` or ETA Player's ticks, a new buffer level, its idle timeout), eta-send now opens a new stream within half a second, as the Mac's etad does. Before, it waited for the next track or format change. It never takes the receiver from another sender this way: if one is playing, it waits.
- **Mac: more reliable clock memory per DAC:** ETA saves how fast each DAC's clock runs, so the next session starts in step. It now saves it only from a wired session that played for over a minute, since a measurement over Wi-Fi or one cut short can be off, and it ignores a saved value past ±200 ppm.

## [0.4.0] - 2026-12-15

- **Bug fixes and stability improvements** for the Windows driver and installer, the macOS daemon, the senders and the DSF decoder. Update every computer that runs ETA.
- **Multi-receiver (beta, protocol revision 1.9):** one sender now plays to up to 8 receivers at once, and they play together. The first receiver leads the clock; the others hold its lag (how long after a packet arrives its audio plays), which the sender relays in the new SYNC message about every 100 ms, by dropping or repeating single frames (two at a time for DoP). Pick them with `eta-send --receivers a,b` or `group a,b` on the status socket (Linux and Windows), `eta group a,b` or the app's **Play together** toggles (Mac), or `eta-tui group a,b` / key `g`. `status` shows each member's role, sync error and slips. Sync between separate receivers was measured in CI's simulation (two receivers 100 ppm apart, 29.7 µs worst) and not yet on hardware. Receivers before 1.9 still play in a group, unsynced. `dac_latency_us` in `eta-rx.conf` corrects for a DAC's own delay. `tools/eta-sync-measure.py` measures two DACs with a stereo ADC. With one receiver nothing changes. `rx output` and `rx pair` go to the first receiver.
- **Several DACs on one receiver (protocol revision 1.10):** eta-rx plays one stream on up to 4 ALSA devices at once, held within a frame of each other. `alsa_device` takes a space-separated list; the first leads (its position, delay and lag go into STATUS), the others follow it with the same slip rule as group followers and restart alone if they drift past 2 ms or underrun. A format or rate a follower can't play goes to the leader alone, and `status` says so per DAC (`dacs`). Pick them with `output <id> <id>` on the receiver, `rx output <id> <id>` on any sender, `eta rx output`, ETA Player's ticks, or Space in eta-tui's output view (`o`). `latency <id> <us>` sets each DAC's latency. Older receivers given several play the last one.
- **ETA Player (Mac): one Receivers list:** it replaces the separate pairing and play-together sections. Each paired receiver has a toggle, and turning on more plays to them together (beta); a receiver that is only heard shows **Pair**, and Unpair is in its right-click menu. Each receiver's outputs sit under its name, the ones playing first; unused ones fold under "Other outputs (n)".
- **ETA Player for Windows:** `eta-player.exe`, in the Start menu after installing, the counterpart of the Mac's ETA Player. Drop files or folders (FLAC, WAV, AIFF, DSF, DFF) on its playlist and they play bit-perfect through eta-send's own player, from RAM. It plays Apple Lossless (bit-perfect) and MP3, AAC and WMA too: Windows' Media Foundation decodes them to a 24-bit WAV that eta-send plays, and the window says lossy tracks aren't bit-perfect. Controls: with play/pause, previous/next, stop and a seek bar. Beside the playlist: the receiver's state, buffer, clock and glitches; **Waiting to pair** with **Allow** for other computers asking the receiver to pair; the send cycle and receiver buffer; Unpair. **ETA > Keep in notification area** (off by default) starts it with Windows in the tray, keeps it there when the window closes, and shows a notification when a computer is waiting to pair. **ETA > Uninstall ETA…** runs the uninstaller. Plain Win32 (`windows/player.c`): nothing more to install. The installer offers to open it when it finishes.
- **One-command install on Windows (beta):** `irm https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.ps1 | iex` in an administrator PowerShell downloads the latest `windows-setup.exe`, checks its SHA-256 against `SHA256SUMS` (refusing to run it without a matching line) and runs it. `get-eta.sh` on Windows now points there.
- **Receiver: a DAC plugged in or out shows at once:** the receiver checks its playback devices every 2 s and sends paired senders a new CAPS when they change, so ETA Player's **Receiver DAC** list (Mac and Windows) and eta-tui follow without switching devices first.
- **Receiver DAC from Linux and Windows:** eta-send reports the receiver's playback devices as `rx_outputs` and takes `rx output <id>`, as the Mac's etad does. ETA Player on Windows shows **Receiver DAC** and **Network path** (the adapter chosen at install) under Settings, and **Waiting to pair** only while a computer waits, at the top, as on the Mac.
- **DSD setting on Linux and Windows:** eta-send takes `dsd auto|native|dop` on its status socket and reports `"dsd"` in `status`, as the Mac's etad does, saved in its state folder. ETA Player shows it as **DSD** under Settings, on the Mac too (etad already took `dsd`). Before, Linux and Windows always picked auto.
- **Linux and Windows senders can let others pair (protocol revision 1.8):** eta-send now reports the receiver's waiting senders as `rx_waiting` in `status` and takes `rx pair <id>`, as the Mac's etad does, so Allow works from ETA Player on Windows (and from any client of the status socket on Linux).
- **drv-check plays quietly:** its test signal now peaks at -72 dBFS by default instead of full scale, since a running eta-send plays it on the receiver. `--level <dBFS>` sets it (down to -96 in a 32-bit format; `--level 0` is full scale). S16_LE needs `--level 0`.

## [0.3.4] - 2026-12-14

- **Pairing without SSH (protocol revision 1.8):** a second sender no longer needs eta-tui on the receiver.
  - **Same computer:** senders now send a HOST_ID, the same for every sender on one computer. A new sender on a computer that's already paired (BAE next to ETA on one Mac) pairs by itself.
  - **Another computer:** the receiver tells paired senders who is waiting to pair, and ETA Player shows them under "Waiting to pair" with an **Allow** button (`rx pair <id>` on the status socket).
  - Receivers keep each sender's HOST_ID in the pairing file (`host <hex>`; older files load as before). A sender that's already paired learns it from its next HELLO, so update the receiver and the senders, then let each sender say HELLO once.
- **Fixed:** a sender stopping while another one waited for the receiver could hang in "closing" (Linux: quit with "receiver never reported IDLE after CLOSE"), because the waiting sender took over at once. A close now ends once the receiver plays someone else's stream.
- **Fixed:** after the receiver restarted (an update, a reboot), a sender reopened its stream without saying HELLO, so the receiver didn't relearn its name or HOST_ID, and a second sender on the same computer didn't pair by itself. Senders now say HELLO again when the receiver has restarted.
- **macOS disk image is drag-to-Applications:** `ETA-<version>-macOS.dmg` holds ETA Player and a link to Applications on a styled window. ETA Player carries the driver, `etad` and the `eta` / `eta-tui` commands and installs them itself on first launch (one password prompt), offers **Update** when it carries newer ones (never older), and has **Uninstall ETA…** in its app menu. The `.pkg` puts ETA Player in Applications and runs the same `mac/Installer/install.sh`; so do `mac/dev_install.sh` and the release zip. The DMG needs macOS 14 (ETA Player's minimum); the `.pkg` still installs on 13.
- **Names with accents and curly apostrophes:** status JSON kept only plain ASCII, so a sender named "BAE on Alice’s MacBook Air" showed as "Alice???s" in eta-tui's pairing list (every byte of the "’" became "?"). The receiver, the Linux and Windows sender and the Mac's etad now keep valid UTF-8 in names (`eta_utf8_len` in `common/eta_proto.h`) and replace only control characters and invalid bytes.

## [0.3.3] - 2026-12-14

- **Mac output's name:** the output in Sound settings and Audio MIDI Setup is now just "ETA", not "ETA: <DAC name>" (such as "ETA: Eitr 2"). The DAC and receiver show in `eta status` and eta-tui.
- **Mac sender's name:** a receiver now lists the Mac as "ETA on <Computer Name>" (the name in System Settings > General > Sharing, such as "ETA on Alice's MacBook Air") instead of its network hostname (`Alices-Air.localdomain`). It reads better in the receiver's pairing list and tells ETA apart from another sender on the same Mac, such as eta-bae's "BAE on ...". The receiver takes the name from each HELLO, so a Mac already paired shows it at once.
- **Fixed (Mac):** a player asking the ETA output for 24-bit audio high-aligned in 4 bytes was given the low-aligned format, so each sample lost its top byte and played badly distorted. The plug-in now refuses that format, and big-endian or unsigned ones, so the player picks one it handles. Test: `make -C mac test-driver`.

## [0.3.2] - 2026-12-14

- **Windows installer (beta):** `ETA-<version>-windows-setup.exe`. It checks test signing first (the driver is test-signed: with it off, the installer explains the steps and changes nothing), asks which network adapter faces the receiver, then runs the zip's own `install.ps1`; its uninstaller in Apps & features runs `uninstall.ps1`. Unattended: `/VERYSILENT /IFACE="Ethernet 2"`. `packaging/windows-setup.sh` builds it (the zip, then Inno Setup); a Windows workflow builds the driver, sender and installer for pull requests touching Windows code, and releases attach the installer and the zip. Tested installing over an existing install on Windows 11.
- **Fixed (Windows):** updating with Sound settings open (or a DAW using ETA Direct) failed partway, leaving eta-send stopped: `install.ps1` couldn't overwrite the DLL in use. It now moves an in-use DLL aside (`*.old`, cleared on the next install).
- **Windows build:** `windows-zip.sh` finds Visual Studio 2022 with `vswhere` (any edition) and uses its 64-bit MSBuild: with WDK 10.0.26100 the 32-bit one failed (`Unable to load DLL x86\InfVerif.dll`).
- **Releases:** the release workflow drafts with whatever platforms built, naming any that are missing, so one stuck or failed platform no longer holds back the others.

## [0.3.1] - 2026-12-14

- **macOS disk image:** `ETA-<version>-macOS.dmg` (and `-x86_64.dmg`) holds the same installer package as the `.pkg`, as "Install ETA.pkg", with a read-me: install, Open Anyway, choose "ETA: <DAC>", check, remove. `packaging/macos-dmg.sh` builds it from `macos-pkg.sh`, so the two can't drift; the release workflow attaches both. `get-eta.sh` still installs the `.pkg`.
- **Fixed:** a Mac sender streaming native DSD reported its wire format as `?`, so eta-tui showed `DSD64 @ 2822400 Hz, native → ?`. It now says `DSD_U32_BE` / `DSD_U32_LE`.

## [0.3.0] - 2026-12-12

- **File player on Linux and Windows (beta):** `eta-tui play <files or folders>`, or `f` in eta-tui to browse, plays FLAC, WAV, AIFF, DSF and DFF bit-perfect through `eta-send`, with the Mac's `play` commands and `player` status. A playlist panel, `space` pause, `<` `>` tracks, `←` `→` seek. Tracks in one format are gapless; DSD goes native or as DoP. While a file plays it comes before the ETA output device. On Linux `eta-send` opens each file as the user who asked (the socket's peer credentials), so root can't be used to read what they can't. `eta-send --player` streams only what is played. Test: `ci_loopback.sh`'s player pass, verified bit-perfect.
- **Our own FLAC decoder** (`common/eta_flac.c`) and one decoder for every lossless format the players read (`common/eta_decode.c`; the Mac's DSD reader moved there). No new dependency. Test: `tests/decode_test.sh`, against the reference `flac`: every bit depth from 8 to 32, every block size, LPC order 32, all stereo modes, seeks, damaged files.
- **Linux sender status socket:** `/run/eta-send/eta-send.sock` (group eta): `eta-tui` now shows a Linux sender, and its `cycle` and `b` (receiver buffer) work there. `eta-setup sender` adds you to group eta.
- **ETA Player in the Mac package:** the `.pkg` (both chips) and the development zip now include ETA Player, installed in Applications and removed by `uninstall.sh`; before, only `make -C mac` with `dev_install.sh` installed it. It needs macOS 14; the rest of ETA runs on 13.
- **Intel Macs (beta):** the Mac sender (plug-in, `etad`, `eta`, `eta-tui`) now runs on Intel Macs as well as Apple Silicon, from its own package, `ETA-<version>-macOS-x86_64.pkg`. `get-eta.sh` installs it on an Intel Mac (and still picks the Apple Silicon one from a Rosetta Terminal). `make -C mac` builds for the Mac it runs on, `ARCH=x86_64|arm64` for the other; `packaging/macos-pkg.sh` and `macos-zip.sh` take the same `ARCH`. CI builds and tests both on their own hardware, installs each package for real and uninstalls it (`tests/mac_install_test.sh`), and releases include both packages. Beta: built and tested under Rosetta, not yet tried on Intel Mac hardware.

## [0.2.0] - 2026-12-11

- **`eta-setup` (Linux):** one command sets a machine up as a receiver or a sender and checks it. It picks the network port (wired with a link, then Wi-Fi with a 200 ms buffer) and the DAC (USB, then a DAC or S/PDIF HAT, then HDMI; no longer `hw:0`, which on a Pi is often the headphone jack), shows each choice to change, writes the config, starts the service and confirms it came up with the DAC open. It finds a Pi HAT whose overlay is missing and offers the `dtoverlay=` line, and stops with the reason on machines that can't take part (Chromebook Linux, WSL, NAT'd VMs and containers). `eta-setup check` changes nothing and reports config, ports, sound cards and services. `setup-receiver.sh`, the tarball's `install.sh` and every package's first config use it. Test: `tests/setup_test.sh`.
- **One-command install (Linux and Mac):** `curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh` on each machine. It suggests receiver or sender with its reasons (a DAC, a Pi or no desktop; a desktop, music software and no DAC, or a Mac), installs the right release package (Mac `.pkg`, `.deb`, Arch package or tarball) after checking it against the release's new `SHA256SUMS`, and runs `eta-setup`. It stops with the reason on 32-bit Raspberry Pi OS, Intel Macs, Chromebook Linux and WSL. `--receiver`, `--sender`, `--yes`, `--version`, `--dry-run`. README and INSTALL.md lead with it and explain the two roles.
- **`dac_label`** in `eta-rx.conf`: the name senders show for a DAC Linux can't see, such as one behind a HiFiBerry Digi's S/PDIF output.
- Docs: the status socket is made when `eta-rx` starts, not installed; S/PDIF outputs and unsupported environments in HARDWARE.md.

- **ETA Player (Mac):** a music player app for the bit-perfect player: drag and drop files or folders, double-click to play from any track, seek, and the eta-tui settings (send cycle, receiver buffer and DAC, network path, pairing) beside the playlist. `make -C mac` builds it; `dev_install.sh` puts it in Applications. etad now reads each track into RAM before playing it and preloads the next, so gapless changes never wait on the disk; `play_start` takes a `start` index, and the status socket takes `play seek <seconds>`. Fixed: the position shown after a pause started again from 0.

- **Switching between senders (SPEC 1.7):** the newest audio wins the receiver. A sender whose sound starts (its device starting, or sound after 2 s of silence) takes over a receiver playing from another paired sender after 1.5 s of sound, so notification sounds don't (OPEN TAKEOVER); that sender is told (ERROR TAKEN_OVER) and resumes when the receiver is free. A sender that has sent only digital silence for 5 s gives the receiver back, so an idle computer with an app holding its audio device no longer blocks the others; senders open only for sound. Receivers and senders before 1.7 keep the old first-come rule with BUSY.

- **Windows settings tab:** Speakers (ETA) → Properties (Win+R `mmsys.cpl`, or Settings → Sound → More sound settings; Speakers (ETA) → Properties) has an **ETA** tab with the send cycle and the receiver's buffer level. `eta-send` on Windows now takes `cycle <us>` (saved across restarts) and `rx buffer <ms>` on its status socket, so `eta-tui`'s `c` and `b` work there too. Fixed: about 1 in 5 status-socket replies on Windows never signalled their end to a client reading to EOF.

- **Linux sender device:** apps play to an **ETA** output (ALSA `eta`, and **ETA** in PipeWire desktops), and `eta-send --driver` sends it bit-perfect for integer formats, steering the kernel loopback card's clock to the DAC's. `eta-send.service` (off by default), module and ALSA/WirePlumber config ship in the receiver package. Test: `tests/aloop_test.sh` (verified on a Raspberry Pi 4).

- **Adjustable send cycle (SPEC 1.6):** 250 µs to 4 ms (default 500), so 4,000 down to 250 cycles a second: shorter is steadier on a quiet wire, longer sends fewer, bigger packets (lighter load, Wi-Fi). `eta cycle <us>`, `eta-tui` → `c` on the Mac, `eta-send --cycle`. Receivers accept any cycle in range and judge timing against it; a receiver before 1.6 refuses and the sender falls back to 500. Timing histograms now cover 0–8 ms.

- **Control the receiver from the Mac (SPEC 1.5):** the receiver lists its DACs in CAPS (OUTPUTS) and accepts SET from paired senders; `eta-tui` on the Mac has the same `b` (buffer level) and `o` (DAC) pickers as on the Pi (status socket `rx buffer <ms>`, `rx output <id>`). `remote_control = off` in eta-rx.conf turns it off.

- **Bit-perfect player:** `eta play <files or folders>` plays FLAC, ALAC, WAV, AIFF and CAF without macOS's mixer, decoded by AudioToolbox to the files' own samples (tested bit-exact against afconvert's FLAC/ALAC/AIFF/CAF output), at each file's rate and depth. A queue of up to 200 tracks, gapless within a format; `eta pause | resume | next | prev | stop` (no sudo for administrators); the status socket's `play ...` commands and `player` object; a now-playing line and keys in `eta-tui`. Lossy files are refused.

- **Adjustable buffer level (SPEC 1.4):** the receiver's `buffer_ms` (10–500 ms, default 50; below 40 ms it queues less to the DAC, in 1 ms ALSA periods) in `/etc/eta-rx.conf` or live with `eta-tui` (`b`) / the `buffer <ms>` command. It travels to senders in CAPS (new BUFFER_MS tag); the clock loop aims for it and the Mac's device reports it as latency, so A/V sync follows. A change restarts the stream at the new level. Senders without it, and receivers that don't send it, keep 50 ms.

## [0.1.1] - 2026-12-09

- **More receiver distributions:** an Arch package for AudioLinux and Arch Linux ARM (`packaging/arch`), a Gentoo ebuild with an OpenRC service for GentooPlayer (`packaging/gentoo`), and a prebuilt tarball whose `install.sh` works with systemd or OpenRC on any glibc Linux. CI builds and installs each in its own distribution (`.github/workflows/packages.yml`).
- **DNS-SD is loaded at run time:** `eta-rx` no longer links Avahi's compat library; with `libdns_sd.so.1` present it announces, without it everything else works. No build dependency.
- `make WERROR=` for distribution builds; `first-config.sh` writes the starting config for every package.

- **Renamed: WaveField Transport is now ETA (aEther Transport Audio).** Programs, paths, services and the Mac's output device use the new name (`eta-rx`, `etad`, `eta`, `eta-tui`, "ETA: <DAC>"). The wire format is unchanged. Installing over an older version keeps its pairing, device ID and settings.
- **Packages:** `ETA-<version>-macOS.pkg` (packaging/macos-pkg.sh) and `eta-receiver_<version>_<arch>.deb` for the Raspberry Pi (packaging/deb.sh), which detects the wired port and USB DAC.
- **Screenshots:** `eta-tui --svg <file>` saves a frame as a picture (README images).

- **Several paired senders:** a receiver pairs with up to 8 senders (SPEC revision 1.2). One plays at a time: a sender that opens while another plays gets the new ERROR `BUSY` and waits, then plays once the first stops. `pair <id>` adds a sender, `unpair <id>` removes one, `unpair` clears all; the TUI's pairing popup does both. `eta-send --driver` on Windows only holds the receiver while Windows is playing. `eta-send` ignores frames addressed to other MACs. The loopback test gained a two-sender run.

- **Windows driver:** Speakers (ETA), a virtual audio device built from Microsoft's SimpleAudioSample (MS-PL). `eta-send --driver` reads what Windows played and steers the device's clock to the DAC's: bit-perfect in exclusive mode, 44.1 kHz to 1,411.2 kHz. `drv-check.exe` verifies it (all formats pass). Test-signed only.
- **Mac:** volume control on the ETA device (skipped at 100%, so full volume stays bit-exact).
- **1,411.2 kHz PCM** (32x 44.1) on the receiver; the Mac's format table holds 64 entries (it was cutting off the top rates).

## [0.1.0] - 2026-12-08

First development release. Private; not yet for general use (see [SECURITY.md](SECURITY.md)).

### Added
- **Protocol:** ETA version 1 specification (`docs/SPEC.md`, CC BY 4.0) and the design document. EtherType `0x88B5` and UDP port 47111 are experimental values (SPEC 15).
- **Shared C code (`common/`):** packet encoding and validation, TLV helpers, the integer timeline, the clock-following loop, lossless format conversion, the test signal, lock-free histograms, config and atomic state files. Unit-tested on macOS and Linux (arm64).
- **Linux receiver `eta-rx`:** TPACKET_V2 packet ring, position-addressed receive ring, polling and helper threads, memory-mapped ALSA output with DAC retry, simulated output (`--no-alsa`), `--verify` bit-perfect checking, status socket (`status`, `peers`, `pair <id>`, `unpair`), drop counters by reason.
- **Receiver install:** `eta-tune`, `eta-hwstamp`, `setup-receiver.sh`, systemd unit, `make install`.
- **Test sender `eta-send`:** Linux (AF_PACKET) and macOS (BPF); WAV (format and rate from the file), raw files and the test signal.
- **Mac:** Core Audio plug-in ("ETA: <DAC>" output device whose name and formats follow the receiver's DAC), `etad` daemon (sender state machine, 500 µs sender thread, BPF on every Ethernet-type interface including Wi-Fi, CAPS cache, per-DAC clock state), `eta` CLI (`status`, `play`, `interfaces`, `interface`, `peers`, `pair`), `dev_install.sh`, `eta-play.sh`.
- **`eta-tui` (Rust):** live status for either end, output-path picker (sender), pairing popup (both ends).
- **Tools and tests:** `eta-mkfile` (test-signal WAVs), unit tests (`tests/run.sh`), unprivileged veth loopback test (`tests/ci_loopback.sh`: 16 format/rate/size runs, each verified bit-perfect).

### Known limitations
- No authentication or encryption (SECURITY.md).
- Real-time `busy` mode (PREEMPT_RT, isolated core) is written but untested.
- Wi-Fi works but is experimental: bursts of up to ~42 ms cause occasional dropouts with the 50 ms buffer.
- Pairing follows MAC addresses; changing adapters or a rotating Private Wi-Fi Address needs re-pairing.
- macOS builds are ad-hoc signed (development installs only); no notarized installer yet.
- No DSD; no Windows sender yet.
