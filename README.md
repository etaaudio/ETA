<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/eta-lockup-dark.svg">
    <img src="docs/images/logo/eta-lockup-light.svg" alt="ETA: aEther Transport Audio" width="480">
  </picture>
</h1>

**Bit-perfect audio from a computer to any DAC across the room, over the network, with the DAC's own clock in charge.**

ETA is an open protocol and a set of small programs. A **sender** (a Mac, a Linux box, or Windows in beta) shows up as an ordinary audio output: pick **ETA** and play anything. It sends the samples unchanged on a steady cycle. A **receiver** (any Linux box with a DAC: a Raspberry Pi, a mini PC, AudioLinux or GentooPlayer) plays them and reports how far it has got, and the sender adjusts its pace so the **DAC's clock** sets the speed. Nothing is resampled, and nothing is dropped or repeated to keep up.

![The sender's view in eta-tui: a FLAC album playing bit-perfect at 24-bit/96 kHz, no dropouts](docs/images/tui-sender.png)

> **Status: 0.1.0, pre-release.** Works end to end on the hardware in [docs/HARDWARE.md](docs/HARDWARE.md). There is **no authentication or encryption yet** ([SECURITY.md](SECURITY.md)): use it on a direct cable or a home network you trust.

## Platforms

| | Sender (plays to ETA) | Receiver (drives the DAC) |
|---|---|---|
| **macOS** (Apple Silicon) | ✅ Working | — |
| **Linux** (Raspberry Pi, x86-64, ARM64) | ✅ Working: an **ETA** output for ALSA apps (PipeWire: untested) | ✅ Working: `.deb`, Arch, Gentoo, portable tarball |
| **Windows** 10/11 | 🧪 **Beta**: test-signed driver, development machines only | — |

Sender and receiver talk over wired Ethernet (Wi-Fi works, experimentally). The protocol is open ([docs/SPEC.md](docs/SPEC.md)), so other senders and receivers can join.

## Install

You need a sender, a receiver with a DAC, and an Ethernet cable between them, or both on the same wired network. Any output the receiver's Linux can play to works: a USB DAC, a DAC HAT on a Raspberry Pi (I2S), HDMI, or S/PDIF out to an external DAC; the DAC's clock sets the pace either way. Tested so far with USB DACs.

### Receiver (Linux)

Raspberry Pi OS, Debian or Ubuntu (from [Releases](https://github.com/etaaudio/ETA/releases)):

```sh
sudo apt install ./eta-receiver_0.1.0_arm64.deb
```

It finds the wired port and the first USB DAC, and starts the receiver (for a DAC HAT or another output, pick it in `eta-tui` with `o`). Run `eta-tui` to watch it. Arch Linux / AudioLinux, Gentoo / GentooPlayer and other distributions: [docs/INSTALL.md](docs/INSTALL.md).

### Sender: macOS

Download `ETA-0.1.0-macOS.pkg` from [Releases](https://github.com/etaaudio/ETA/releases) and open it. It isn't notarized yet, so macOS asks first: choose **Open Anyway** in System Settings → Privacy & Security. Then choose **ETA: <your DAC>** in System Settings → Sound → Output.

### Sender: Linux

Included in the receiver package, switched off. Set the port toward the receiver, then start it, and play to the `eta` ALSA device (MPD, squeezelite, `aplay -D eta`):

```sh
sudo cp /usr/share/eta/eta-send.default /etc/default/eta-send   # edit ETA_IFACE
sudo systemctl enable --now eta-send
```

Details, PipeWire and the known limits: [docs/INSTALL.md](docs/INSTALL.md#2b-sender-linux).

### Sender: Windows (beta)

`eta-send.exe` with the **Speakers (ETA)** driver: bit-perfect for players in exclusive mode. The driver isn't signed by Microsoft yet, so it only installs on PCs with test signing turned on: try it on a development machine, not your everyday PC. **ETA Direct** (`eta-direct.dll`, installed alongside) is for DAWs and players that bypass the Windows mixer: choose the ASIO driver type in their audio settings, then **ETA Direct**. Same clocking, bit-perfect for 16/24/32-bit integer audio. Build and install: [windows/driver/README.md](windows/driver/README.md). Reports welcome in [Issues](https://github.com/etaaudio/ETA/issues).

Settings live where Windows keeps audio settings: **Win+R → `mmsys.cpl` → Speakers (ETA) → Properties → ETA** (or Settings → Sound → More sound settings) has the send cycle and the receiver's buffer level ([Settings](#settings-send-cycle-and-buffer-level)).

### Pairing and switching

The first time, pair them: a receiver pairs with the first sender it hears; to add more senders (up to 8), press `p` in `eta-tui` on the receiver. Pairing follows each device, so a sender can move between its Ethernet adapters and Wi-Fi without pairing again.

With several senders paired, **the newest music wins**: start playing on the PC while the Mac plays, and after a second and a half of sound the receiver switches to the PC; when the PC stops, the Mac carries on. A notification sound doesn't interrupt, and a computer that is only sending silence (an app holding its audio device open) lets the receiver go after 5 seconds.

Building from source, configuration and real-time tuning: **[docs/INSTALL.md](docs/INSTALL.md)**.

## Bit-perfect playback on the Mac

macOS mixes every app through its own audio system, so most players (Apple Music, Spotify) can't be bit-perfect. ETA's built-in player bypasses it and sends a file's own samples, at its own rate and bit depth, straight to the DAC.

**ETA Player** (in Applications after installing) is that player with a window: drag files or whole folders onto the playlist, double-click to play. Each track is read into RAM before it plays (and the next one while it plays), so playback never waits on the disk. The panel beside the playlist shows what eta-tui shows (receiver, DAC, buffer level, clock, glitches) and holds its settings: send cycle, receiver buffer, receiver DAC, network path and pairing. There's no volume control on purpose: set the level on the DAC or amplifier, so the samples stay untouched.

From the command line:

```sh
eta play ~/Music/Album            # a folder (in name order), or files: FLAC, ALAC, WAV, AIFF, CAF
eta pause      eta resume      eta next      eta prev      eta stop
```

Tracks in the same format play gaplessly. Lossy files (MP3, AAC) are skipped: they can't be bit-perfect. `eta-tui` on the Mac shows the track and position, with `space` to pause and `<` `>` to change tracks. Players with an exclusive (hog) mode, such as Audirvana or Roon, are bit-perfect through the "ETA" device too.

## Settings: send cycle and buffer level

Two settings shape how audio crosses the network. Neither touches the samples: playback is bit-perfect at every setting. They trade **latency, robustness and load**.

### Buffer level (receiver, 10–500 ms, default 50)

How much audio the receiver holds before the DAC. The DAC plays from this reserve while packets arrive, so it is what rides out a network hiccup.

| Buffer | Good for |
|---|---|
| **10–30 ms** | Lowest latency (video, games, live monitoring). Needs a direct cable and a quiet receiver; 10 ms wants a real-time kernel (`mode = busy`) |
| **50 ms** (default) | A direct cable or a quiet home switch |
| **100–150 ms** | A busy wired network |
| **200–500 ms** | Wi-Fi; 500 ms is the most robust, half a second behind |

The sender aims its clock loop at this level and reports it as the output latency, so a Mac keeps video in sync at any setting. A change restarts the stream (a short gap).

Change it on the receiver (`eta-tui` → `b`, or `buffer_ms` in `/etc/eta-rx.conf`), or from a sender over the network: `eta-tui` → `b` on the Mac or PC, or the Windows ETA tab.

![The buffer level picker in eta-tui](docs/images/tui-buffer.png)

### Send cycle (sender, 250 µs – 4 ms, default 500 µs)

How often the sender sends: every cycle it sends exactly the audio that is due, split into the same number of packets.

| Cycle | Packets | Good for |
|---|---|---|
| **250 µs** | 4,000 a second, smallest | The steadiest arrival on a quiet wired link; the most work for both ends |
| **500 µs** (default) | 2,000 a second | Wired networks |
| **1–2 ms** | 1,000–500 a second | Lighter load on small receivers and busy networks |
| **3–4 ms** | 333–250 a second, biggest | Wi-Fi: fewer, bigger packets |

Shorter cycles even out the flow into the receiver; longer ones cut per-packet overhead. A playing stream restarts at the new cycle. Receivers older than protocol revision 1.6 only take 500 µs, and the sender falls back to it by itself.

Change it on the sender: `eta-tui` → `c` (Mac, Windows), `eta cycle <µs>` (Mac), the Windows ETA tab, or `ETA_ARGS="--cycle <µs>"` in `/etc/default/eta-send` (Linux).

![The send cycle picker in eta-tui](docs/images/tui-cycle.png)

## Watch it

`eta-tui` runs on both ends and says in plain words whether it is playing cleanly. The screenshots below use sample data.

**Receiver:** status at a glance, with the buffer level, DAC and pairing a key away.

![The receiver's view](docs/images/tui-receiver.png)

| Output DAC (`o`) | Pairing (`p`) |
|---|---|
| ![The DAC picker](docs/images/tui-outputs.png) | ![The pairing popup](docs/images/tui-pairing.png) |
| **Network path on the sender (`i`)** | **Send cycle on the sender (`c`)** |
| ![The output path picker](docs/images/tui-picker.png) | ![The send cycle picker](docs/images/tui-cycle.png) |

Keys: `b` buffer level (10–500 ms; smaller is lower latency, bigger rides out network stalls) and `o` output DAC: both work on the receiver and, over the network, from the sender; `p` pairing, `u` unpair, `i` network path (Mac: automatic picks wired first, then Wi-Fi), `c` send cycle (sender: 250 µs–4 ms; longer means fewer, bigger packets), `q` quit.

## What works

| Part | State |
|---|---|
| **Mac sender** (Apple Silicon): an "ETA" output device for any app, `etad`, `eta` CLI | Working. Bit-perfect with players that use exclusive (hog) mode; the shared system mix is float |
| **Linux receiver** `eta-rx` (any ALSA DAC; Raspberry Pi, x86-64), systemd or OpenRC | Working; verified bit-perfect in loopback tests up to 1,411.2 kHz |
| **Pairing and discovery**: several senders per receiver, device IDs, Bonjour (DNS-SD) announcements | Working |
| **Switching between senders**: the newest music takes over; silent senders let go | Working (protocol revision 1.7) |
| **Adjustable send cycle** (250 µs – 4 ms) | Working; bit-perfect at every cycle in loopback tests |
| **Moving between networks** (sender: wired first, Wi-Fi when no cable answers, back to the cable when it returns) | Working |
| **`eta-tui`**: plain-language status, pairing, network, DAC and buffer pickers | Working |
| **Adjustable buffer** (10–500 ms, on the receiver; the sender follows it and reports it as latency) | Working; 10 ms tested on a Raspberry Pi 4 with a USB DAC |
| **Wi-Fi** | Experimental: plays, with occasional dropouts |
| **Linux sender**: an `eta` ALSA device (snd-aloop) sent by `eta-send.service`, clocked by the DAC | Working, verified bit-exact on a Raspberry Pi 4; the PipeWire output is untested |
| **Windows sender** `eta-send.exe`: the **Speakers (ETA)** driver (bit-perfect in exclusive mode), with an ETA settings tab in Sound properties | **Beta**: test-signed, development machines only; Microsoft signing in progress ([windows/driver](windows/driver/README.md)) |
| **Real-time `busy` mode** (`PREEMPT_RT`, isolated core) | Written, not yet tested |
| **DSD** | 🧪 **Beta**, Mac: DSF and DFF files in ETA Player and `eta play`, as native DSD or DoP (`eta dsd auto\|native\|dop`; auto picks native when the DAC lists it). Use `dop` for DACs or bridges that play only DoP. Bit-perfect checks pass for native DSD64–DSD1024; tested on one DAC so far (plays as DoP). Not yet from Windows, or through the ETA output device |

## How it works

*   [docs/SPEC.md](docs/SPEC.md): the ETA version 1 wire protocol (CC BY 4.0).
*   [docs/designs/eta_design.md](docs/designs/eta_design.md): architecture, clock loop, pacing, receiver, Mac plug-in contract.
*   [docs/status-socket.md](docs/status-socket.md): the status/control socket both ends serve (used by `eta-tui`).
*   [docs/spikes/M0.md](docs/spikes/M0.md): feasibility measurements (including Wi-Fi).

## Layout

| Path | What |
|---|---|
| `common/` | Protocol, timeline, clock loop, format conversion, test signal, histograms, config (plain C11, no dependencies) |
| `linux/` | Receiver `eta-rx`, sender `eta-send` (and its ETA device), `eta-tune`, `eta-hwstamp`, `setup-receiver.sh` |
| `mac/` | Core Audio plug-in, `etad`, `eta`, `dev_install.sh`, `eta-play.sh` |
| `windows/` | `eta-send.exe` (MSYS2), `drv-check.exe`, `eta-direct.dll` (ETA Direct) and `direct-check.exe`, and `driver/`: the ETA speaker driver (MS-PL, from Microsoft's SimpleAudioSample) |
| `tools/` | `eta-mkfile` (test-signal WAVs), `eta-tui` (status TUI, Rust) |
| `tests/` | Unit tests (`run.sh`) and the loopback test (`ci_loopback.sh`) |
| `packaging/` | Release packaging scripts |

## Contributing, testing, provenance

*   [CONTRIBUTING.md](CONTRIBUTING.md): building, testing, code style.
*   [docs/TESTING.md](docs/TESTING.md): every test and how to run it.
*   [PROVENANCE.md](PROVENANCE.md): **clean room.** ETA is an independent design. No contributor installs, inspects or packet-captures Diretta software, and no code is taken from BlackHole or other GPL projects; they are studied for ideas only.

## License

Code: MIT ([LICENSE](LICENSE)), except `windows/driver/`, which is derived from a Microsoft sample and stays under the MS-PL ([windows/driver/LICENSE-MS-PL](windows/driver/LICENSE-MS-PL)). Protocol specification: CC BY 4.0 ([docs/LICENSE-SPEC](docs/LICENSE-SPEC)).
