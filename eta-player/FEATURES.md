# What ETA Player does, on the Mac and on Windows

Both are made from the same code where it is about music: reading tags, tempo and key, the orders, the search and which covers are the same are in [eta-library](https://github.com/etaaudio/eta-library)'s C, and both are tested with its `tests/answers.txt`. The windows, menus and drawing are each system's own, so those can differ.

A pull request that adds or changes a feature changes its row here: **yes**, **no** (it isn't planned, or can't be there) or **to do**. `tests/features.sh` checks the table, and reminds you when a change is in one app only.

| Feature | Mac | Windows |
|---|---|---|
| Library as a row of covers | yes | yes |
| Order by color, tempo, genre, format, artist | yes | yes |
| Decade, an order of its own: by when an album first came out, to the day where the tags have it | yes | yes |
| The genre, format, letter or decade you are in, large above the covers, and the sections' names along the bar | yes | yes |
| An original date in the tags wins over that of a later edition | yes | yes |
| Another click on Tempo: by key | yes | yes |
| Double-click on Genre or Format: by both | yes | yes |
| Faster scrolling after 20 albums | yes | yes |
| Double-click on a cover plays the album | yes | yes |
| Double-click on the cover of an open album: all its pictures, from its folders and its songs, as a small row of covers | yes | yes |
| Search with typos, colors, fields and suggestions, artists among them | yes | yes |
| A color wheel for the covers (`color:`), and Add All | yes | yes |
| Search for what is on a cover (`cover:`) | yes | no |
| Albums with the same cover are one, formats as versions | yes | yes |
| Albums with the same album tag and artist, or with the same songs, are one, whatever their covers | yes | yes |
| Loose songs that are still alone share one album, Singles, at the end in every order; one that an album has already stands behind that album | yes | yes |
| Editions of an album are one ("Ultramarine", "Ultramarine [2009 Mono Remaster]"), whatever their covers | yes | yes |
| A button beside the orders shows each edition by itself | yes | yes |
| Copies without a cover join their album | yes | yes |
| Discs in the order of their numbers | to do | yes |
| Tempo or key is remembered after a restart | yes | yes |
| Many files at once while reading folders | yes | yes |
| Tempo and key of songs without tags | yes | yes |
| Tempo and key of DSD files | to do | to do |
| A playlist of one's own, to add to, sort and clear | no | no |
| Mix in the playlist's place: ETA picks songs of the library that go together, by a mood (Calm, Balanced, Energetic), with a suggestions add-on signed by ETA, which comes with the player. Shuffle library takes any song, and is what plays without the add-on. Nobody edits the list, a click plays a song and the list goes on from there, and Next teaches it | yes | yes |
| The rings, in Mix and in the top bar between the search and DSP: which mood comes next. A double-click on those in Mix, or Refresh Mix under More, makes a new list | yes | yes |
| The listener's own numbers as cards in Mix, of the last 30 days, from the listening log: days in a row, songs, time, how many picks were heard to the end, genres, and top artists with guests | yes | yes |
| How often each song was played, and when last, in the list | yes | yes |
| A double-click on the cover in the play bar, or More, leads to where the song plays from: its album, Mix or the stations | yes | yes |
| Songs dropped on the window play right away, and the list stays as it is | yes | yes |
| A folder dropped on Mix, or chosen with Add Music there, joins the library | yes | yes |
| Radio: only by a double-click on Mix; stations of one's own and a search in Radio Browser | yes | to do |
| The same top bar over the covers, an open album, Mix and the radio: an order leads to the covers in that order | yes | yes |
| A click beside the covers, or Escape, leaves the search; the album in the middle stays there | yes | yes |
| Closing the window stops the music and frees the output, also on a receiver | yes | yes |
| The last song stays on show after Stop, closing and a restart, and the covers open at its album | yes | yes |
| The last song goes on where it was, after Stop, closing and a restart, another output or the radio (Mac); from its start only if it ended or can't be wound | yes | yes |
| ETA Player in the menu bar: a click minimizes its window or shows it again; a right-click shows the song, Play/Pause, Stop, Up Next and what the listening log has on it; View and More have "Show in Menu Bar". Windows: in the notification area, with "Show in Notification Area" under More, and Open and Exit in the panel | yes | yes |
| Play modes and the receiver's details | yes | yes |
| Plays on the computer's own outputs, past its mixer (Windows: WASAPI exclusive, Mac: Core Audio's hog mode) | yes | yes |
| Converts and dithers what such an output can't play, if wanted | yes | yes |
| WMA plays (versions 1 and 2; on the Mac no WMA Pro or Lossless), with its tags and cover | yes | yes |
| Lossy songs (MP3, AAC, WMA) play on such an output at four times their sample rate, through a linear-phase filter and with dither | yes | yes |
| Dither for every lossy song on such an output, also at its own sample rate | yes | yes |
| The ETA Filter on such an output, off until it is switched on, from an add-on signed by ETA, which comes with the player | yes | yes |
| Volume for such an output, with dither | yes | yes |
| A sample rate of one's own for each such output, from those it has; screens start with 48 kHz | yes | yes |
| Crossfeed for headphones, as in BAE, for each such output | yes | yes |
| Crossfeed's window with the stage and settings of one's own | yes | yes |
| Crossfeed as a resistor between the two sides | yes | yes |
| Crossfeed's modes: Off, Low, Medium, Strong, Custom and Resistor | yes | yes |
| Album Queue: long DSD songs that don't fit in the computer's memory load while they play | yes | yes |
| Plays songs as DSD64 to DSD256 (DoP) on such an output, with BAE's two modulators | yes | yes |
| DSD songs on such an output are converted to PCM, and go as DoP only if the user chooses it | yes | yes |
| DSD a receiver's DAC can't play is converted to PCM, with dither | yes | yes |
| Dither for a receiver: automatic, on (also for other apps' sound) or off, in the DSP window and the receiver's settings | yes | yes |
| Crossfeed for headphones on a receiver | yes | yes |
| DSP at the top of the window, whatever plays the music: a sine wave in the bar, smooth and orange while anything is on, chosen or by itself, else stepped, opens one window with every effect, each with what it does and what it does now, and crossfeed's stage below them; a double-click turns all of it on or off | yes | yes |
| One switch at the top for crossfeed, dither, the ETA Filter, a fixed sample rate and the DSD modes, as in Lyte: a double-click on DSP. Off turns every one of them off however often it is pressed, never turns one on, and is kept for each output, also after a restart; songs the output takes then reach it bit for bit at full volume. The volume stays as set. On turns crossfeed on and brings back what else was chosen | yes | yes |
| The same switch as All in the DSP window | yes | yes |
| ASIO drivers, with DSD as it is | no | yes |
| A Stop button in the player, which releases the output | yes | yes |
| Small player | no | yes |
| The song's name in the player opens its album; the song and its album are marked in the library | yes | yes |
| Small covers of the library are kept on this computer, so that they show at once | yes | yes |
| Large covers are kept, too | yes | yes |
| In the row, the five covers in the middle are sharp once it stands still, the others softer; a cover that has left the row is not read | yes | yes |
| cover.jpg or cover.png in an album's folder goes before the picture in the songs | yes | yes |
| Media keys | yes | yes |
| Plays along with Apple's Music app | yes | no |
| A listening log, kept only on this computer: the songs played, when and for how long, with Pause and Clear under More | yes | yes |
| Tidy Up Library (beta), with the ETA Meta engine | yes | yes |
| Its Covers step also saves a cover that is only inside the songs to the album's folder, as it is | yes | yes |
| Tidy Up Library ends with "To Be Sorted": albums whose track numbers look wrong, and songs that lost their album, where MusicBrainz agrees, with an ETA Meta that knows "renumber" and "strays" | yes | yes |
| An open album whose track numbers look wrong, and Singles, offer To Be Sorted | yes | yes |
| Album Art (beta): see every album's cover and pick another one, from the disk, online or a file of one's own, with the ETA Meta engine | yes | yes |
| Album Art shows an album's songs, and suggests an artist and title from the names of its files and folder when the tags don't have them | yes | yes |
| Album Art has a search icon on each album, which asks MusicBrainz at once | yes | yes |
| Album Art shows the likeliest picture of an album without a cover, faded, and how many it has to choose from | yes | yes |
| Album Art's Pick Covers goes through the albums without a cover, the ones with most pictures first | yes | yes |
| Album Art searches with the artist and title cleaned of disc numbers, formats, remaster and edition words, and shows the album's folder as it is | yes | yes |
| Release Dates (beta): find when each album first came out and add that to its files, with the ETA Meta engine | yes | yes |
| Updates for ETA Player and the receiver | yes | yes |
| Switch to ODE, for a βETA OS receiver that has ODE on its card | yes | yes |
