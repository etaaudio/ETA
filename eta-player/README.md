<p align="center"><img src="https://raw.githubusercontent.com/etaaudio/ETA/main/docs/images/logo/eta-player.png" alt="ETA Player logo" width="128"></p>
<h1 align="center">ETA Player</h1>
<p align="center">Plays your music from a Mac or a Windows PC on a DAC across the room, bit-perfect.</p>

![The library in ETA Player: a row of album covers, with Red Clay Radio by Marlow Finch Trio in the middle](https://raw.githubusercontent.com/etaaudio/ETA/main/docs/images/eta-library.png)

**[Get it with ETA](https://github.com/etaaudio/ETA/releases/latest)**: one installer has the app and everything else you need. This is the project of the app itself, for the Mac and for Windows.

## Your music

- **A row of covers.** Sort it by color, tempo, key, genre, format, artist or decade, and drag the bubble along the glass bar to move through it.
- **A search that forgives typos.** It finds songs, artists and albums, and also `year:1970-1979` or `format:dsd`. Type `color:` for the color wheel.
- **One album for all its editions** on the Mac. Remasters and deluxe editions share a cover, each under its own heading.
- **Mix**: ETA picks songs from your library that go together, calm, balanced or energetic, and learns when you press Next. Cards show your own numbers, such as days in a row and top artists.
- **Internet radio** on the Mac: double-click Mix for your stations and a search for more.

## Your DAC

- **Bit-perfect** to a receiver across the room, or to a DAC on this computer, past the system's mixer.
- **The path at a glance:** your computer, the receiver and the DAC. The line is green while music plays.
- **Four play modes** for a receiver. Quick is for video, Everyday for most music, Smooth for weak Wi-Fi, and Stored sends whole songs ahead.
- **DSP, only if you want it.** The sine wave at the top opens one window with Crossfeed for headphones, Dither and how DSD is played. For a DAC on this computer it also has Volume and Sample Rate. A double-click on the sine wave turns the sound modes on or off.

The Mac and the Windows app differ in places: [FEATURES.md](FEATURES.md) lists what each can do. The picture shows the Mac app, and the music in it is made up.

Under the [MIT licence](LICENSE); `windows/dsd.h`, `windows/stage.c` and `mac/App/Crossfeed.swift` are from [BAE Sender](https://github.com/etaaudio/bae-sender), under the [Mozilla Public License 2.0](https://mozilla.org/MPL/2.0/).

---

## For developers

| Part | What it does here |
|---|---|
| `mac/App`, `mac/Installer` | The app and the script that installs ETA's parts |
| `windows` | The app for Windows 10 and 11, in C; `app.h` says which file has what |
| [eta-library](https://github.com/etaaudio/eta-library) | The covers, the search and the index; its C reads and sorts music for both apps |
| [eta-radio](https://github.com/etaaudio/eta-radio) | Internet radio on the Mac: your stations, the search, and the stream |
| [FEATURES.md](FEATURES.md) | What each of the two apps can do, for every pull request to keep |
| [eta-sender](https://github.com/etaaudio/eta-sender) | The ETA output and the service that sends the music |

`git clone --recurse-submodules https://github.com/etaaudio/eta-player`, then `make -C mac` builds `mac/build/ETA Player.app` and `sh tests/mac.sh` tests it. On Windows, in an MSYS2 UCRT64 shell with gcc and make: `make -C windows` builds `windows/eta-player.exe`; it plays through the ETA that is installed. `sh tests/run.sh` tests its library, search and tags, on Linux too. [ETA](https://github.com/etaaudio/ETA) takes this project in, passes on its version and `eta-tui`, and makes the installer. Questions and problems: [ETA's issues](https://github.com/etaaudio/ETA/issues).
