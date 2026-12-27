<p align="center"><img src="docs/images/logo/eta-player.png" alt="ETA logo" width="128"></p>
<h1 align="center">ETA</h1>
<p align="center">Play music from your computer to a DAC across the room, bit for bit.</p>

<p align="center"><b><a href="https://github.com/etaaudio/ETA/releases/latest">Download ETA for Mac and Windows</a></b></p>

![ETA Player on a Mac, playing Pangaea by Miles Davis to a receiver called Living Room](docs/images/eta-player.png)

## What you need

- A **Mac** or a **Windows PC** with your music
- A **Raspberry Pi** 3, 4 or 5 with an SD card. Use a spare card: everything on it is erased
- A **USB DAC**, connected to your amp or headphones
- A **network cable** from the Pi to your router

## Set it up

1. **Get the Pi ready.** Put [ODE](https://github.com/etaaudio/open-design-endpoint-gentoo#set-it-up) on the SD card. It turns the Pi into a player with ETA already on it.
2. **Install ETA on your computer**, from the [download page](https://github.com/etaaudio/ETA/releases/latest):
   - **Mac** (Apple Silicon, macOS 14 or later): the file that ends in `macOS.pkg`. If macOS blocks it, go to System Settings → Privacy & Security and choose **Open Anyway**.
   - **Windows** 10 or 11: the file that ends in `windows-setup.exe`.
3. **Turn your amp down.** ETA plays at full level and has no volume control, so the sound stays untouched.
4. **Open ETA Player**, drag music onto it, and double-click a song. Turn the amp up slowly. MP3 and AAC play too, but only lossless files such as FLAC, Apple Lossless, WAV and AIFF can be bit-perfect.

On a Mac you can also play from any app: choose **ETA** in System Settings → Sound → Output. Apple Music is then bit-perfect with [a few settings](docs/ADVANCED.md#bit-perfect-playback-on-the-mac); ETA Player is by itself.

## Your albums as covers

![The library in ETA Player: Miles Davis albums as a row of covers, with Pangaea in the middle](docs/images/eta-library.png)

Sort them by color, tempo, genre or format, and drag the bubble along the glass bar. With the color wheel in the search, new in the next version, you pick a color and see the covers that have it:

![The search in ETA Player with the color wheel: the drop is on blue, and the blue covers are listed below](docs/images/eta-search.png)

The small player stays above your other windows:

<p align="center"><img src="docs/images/eta-small.png" alt="The small player: the cover, the song, and the buttons" width="260"></p>

The pictures show ETA Player on a Mac, with sample data: version 2.0.5, and the next one for the color wheel.

## Good to know

- Use ETA on a home network you trust. It has **no password or encryption** yet.
- A cable works best. Wi-Fi is still an experiment.
- Something wrong? [Tell us](https://github.com/etaaudio/ETA/issues).

ETA is free, under the [MIT licence](LICENSE). The Windows driver is under the [MS-PL](https://github.com/etaaudio/eta-sender/blob/main/windows/driver/LICENSE-MS-PL).

<a name="sender-windows"></a>

---

**[Advanced](docs/ADVANCED.md)**: Intel Macs, Linux, the Windows driver, other receivers, the command line, buffer settings, how it works, and building it yourself.
