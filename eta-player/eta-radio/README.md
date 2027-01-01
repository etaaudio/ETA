<h1 align="center">ETA Radio</h1>
<p align="center">Internet radio for ETA Player.</p>

This is the radio of [ETA Player](https://github.com/etaaudio/ETA) on the Mac. **It comes with ETA Player**, so there is nothing to install here.

- **Your Stations**: keep the ones you like with a click on the star. [Jazz 88.3](https://www.jazz88.org) from San Diego is there from the start.
- **Find a station** by its name in [Radio Browser](https://www.radio-browser.info), a free directory made by its users. Stations show as they come in.
- **Streams**: a station with several is one row. Click its format to choose another; ETA remembers it.
- **MP3, AAC and FLAC** over a secure connection. When a station is lost, it is connected again.

Under the [MIT licence](LICENSE).

---

## What it sends, and to whom

A search sends the words you type to Radio Browser (ETA connects to it at the first letter), and playing a station tells it which one, because it counts how often each is played. Both say "ETA-Player" and its version, and nothing about you. A station sees your internet address, as with every radio on the internet.

Radio Browser's data is in the public domain. A station's sound belongs to the station: ETA plays it, and doesn't record it.

## Parts

| File | What it does |
|---|---|
| `RadioCore.c`, `.h` | Song titles in the stream, how long to wait for a lost station, and the head of the sound for ETA's player. In C, for every system |
| `RadioStream.swift` | Fetches and decodes a station with macOS's own decoders and writes it into a pipe |
| `Stations.swift` | Your stations, and the search in Radio Browser |
| `RadioView.swift` | What you see |

It doesn't play HLS, Ogg or Opus, nor stations without a secure connection. `make test` tests it with a made-up station on your Mac, without the internet (needs ffmpeg and python3); `make core-test` tests the C alone, on Linux too.
