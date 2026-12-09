# ETA: aEther Transport Audio

**Bit-perfect audio from a computer to a USB DAC across the room, over the network, with the DAC's own clock in charge.**

ETA is an open protocol and a set of small programs. A **sender** (a Mac, a Linux box, or Windows in beta) shows up as an ordinary audio output: pick **ETA** and play anything. It sends the samples unchanged on a steady cycle. A **receiver** (any Linux box with a DAC: a Raspberry Pi, a mini PC, AudioLinux or GentooPlayer) plays them and reports how far it has got, and the sender adjusts its pace so the **DAC's clock** sets the speed. Nothing is resampled, and nothing is dropped or repeated to keep up.

![The sender's view in eta-tui: playing, no dropouts](docs/images/tui-sender.png)

> **Status: 0.1.0, pre-release.** Works end to end on the hardware in [docs/HARDWARE.md](docs/HARDWARE.md). There is **no authentication or encryption yet** ([SECURITY.md](SECURITY.md)): use it on a direct cable or a home network you trust.

## Platforms

| | Sender (plays to ETA) | Receiver (drives the DAC) |
|---|---|---|
| **macOS** (Apple Silicon) | ✅ Working | — |
| **Linux** (Raspberry Pi, x86-64, ARM64) | ✅ Working: an **ETA** output for ALSA apps (PipeWire: untested) | ✅ Working: `.deb`, Arch, Gentoo, portable tarball |
| **Windows** 10/11 | 🧪 **Beta**: test-signed driver, development machines only | — |

Sender and receiver talk over wired Ethernet (Wi-Fi works, experimentally). The protocol is open ([docs/SPEC.md](docs/SPEC.md)), so other senders and receivers can join.

## Install

You need a sender, a receiver with a USB DAC, and an Ethernet cable between them, or both on the same wired network.

### Receiver (Linux)

Raspberry Pi OS, Debian or Ubuntu (from [Releases](https://github.com/etaaudio/ETA/releases)):

```sh
sudo apt install ./eta-receiver_0.1.0_arm64.deb
```

It finds the wired port and the USB DAC, and starts the receiver. Run `eta-tui` to watch it. Arch Linux / AudioLinux, Gentoo / GentooPlayer and other distributions: [docs/INSTALL.md](docs/INSTALL.md).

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

`eta-send.exe` with the **Speakers (ETA)** driver: bit-perfect for players in exclusive mode. The driver isn't signed by Microsoft yet, so it only installs on PCs with test signing turned on: try it on a development machine, not your everyday PC. Build and install: [windows/driver/README.md](windows/driver/README.md). Reports welcome in [Issues](https://github.com/etaaudio/ETA/issues).

### Pairing

The first time, pair them: a receiver pairs with the first sender it hears; to add more senders, press `p` in `eta-tui` on the receiver. Pairing follows each device, so a sender can move between its Ethernet adapters and Wi-Fi without pairing again.

Building from source, configuration and real-time tuning: **[docs/INSTALL.md](docs/INSTALL.md)**.

## Bit-perfect playback on the Mac

macOS mixes every app through its own audio system, so most players (Apple Music, Spotify) can't be bit-perfect. ETA's built-in player bypasses it and sends a file's own samples, at its own rate and bit depth, straight to the DAC:

```sh
eta play ~/Music/Album            # a folder (in name order), or files: FLAC, ALAC, WAV, AIFF, CAF
eta pause      eta resume      eta next      eta prev      eta stop
```

Tracks in the same format play gaplessly. Lossy files (MP3, AAC) are skipped: they can't be bit-perfect. `eta-tui` on the Mac shows the track and position, with `space` to pause and `<` `>` to change tracks. Players with an exclusive (hog) mode, such as Audirvana or Roon, are bit-perfect through the "ETA" device too.

## Watch it

`eta-tui` runs on both ends and says in plain words whether it is playing cleanly. The screenshots below use sample data.

**Receiver:** status at a glance, with the buffer level, DAC and pairing a key away.

![The receiver's view](docs/images/tui-receiver.png)

| Buffer level (`b`) | Output DAC (`o`) |
|---|---|
| ![The buffer level picker: 10 ms to 500 ms](docs/images/tui-buffer.png) | ![The DAC picker](docs/images/tui-outputs.png) |
| **Pairing (`p`)** | **Network path on the sender (`i`)** |
| ![The pairing popup](docs/images/tui-pairing.png) | ![The output path picker](docs/images/tui-picker.png) |

Keys: `b` buffer level (10–500 ms; smaller is lower latency, bigger rides out network stalls) and `o` output DAC: both work on the receiver and, over the network, from the sender; `p` pairing, `u` unpair, `i` network path (Mac: automatic picks wired first, then Wi-Fi), `c` send cycle (sender: 250 µs–4 ms; longer means fewer, bigger packets), `q` quit.

## What works

| Part | State |
|---|---|
| **Mac sender** (Apple Silicon): an "ETA" output device for any app, `etad`, `eta` CLI | Working. Bit-perfect with players that use exclusive (hog) mode; the shared system mix is float |
| **Linux receiver** `eta-rx` (any ALSA DAC; Raspberry Pi, x86-64), systemd or OpenRC | Working; verified bit-perfect in loopback tests up to 1,411.2 kHz |
| **Pairing and discovery**: several senders per receiver, device IDs, Bonjour (DNS-SD) announcements | Working |
| **Moving between networks** (sender: wired first, Wi-Fi when no cable answers, back to the cable when it returns) | Working |
| **`eta-tui`**: plain-language status, pairing, network, DAC and buffer pickers | Working |
| **Adjustable buffer** (10–500 ms, on the receiver; the sender follows it and reports it as latency) | Working; 10 ms tested on a Raspberry Pi 4 with a USB DAC |
| **Wi-Fi** | Experimental: plays, with occasional dropouts |
| **Linux sender**: an `eta` ALSA device (snd-aloop) sent by `eta-send.service`, clocked by the DAC | Working, verified bit-exact on a Raspberry Pi 4; the PipeWire output is untested |
| **Windows sender** `eta-send.exe`: the **Speakers (ETA)** driver (bit-perfect in exclusive mode) | **Beta**: test-signed, development machines only; Microsoft signing in progress ([windows/driver](windows/driver/README.md)) |
| **Real-time `busy` mode** (`PREEMPT_RT`, isolated core) | Written, not yet tested |
| **DSD** | Not yet |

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
| `windows/` | `eta-send.exe` (MSYS2), `drv-check.exe`, and `driver/`: the ETA speaker driver (MS-PL, from Microsoft's SimpleAudioSample) |
| `tools/` | `eta-mkfile` (test-signal WAVs), `eta-tui` (status TUI, Rust) |
| `tests/` | Unit tests (`run.sh`) and the loopback test (`ci_loopback.sh`) |
| `packaging/` | Release packaging scripts |

## Contributing, testing, provenance

*   [CONTRIBUTING.md](CONTRIBUTING.md): building, testing, code style.
*   [docs/TESTING.md](docs/TESTING.md): every test and how to run it.
*   [PROVENANCE.md](PROVENANCE.md): **clean room.** ETA is an independent design. No contributor installs, inspects or packet-captures Diretta software, and no code is taken from BlackHole or other GPL projects; they are studied for ideas only.

## License

Code: MIT ([LICENSE](LICENSE)), except `windows/driver/`, which is derived from a Microsoft sample and stays under the MS-PL ([windows/driver/LICENSE-MS-PL](windows/driver/LICENSE-MS-PL)). Protocol specification: CC BY 4.0 ([docs/LICENSE-SPEC](docs/LICENSE-SPEC)).
