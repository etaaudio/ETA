# ETA: advanced

[Back to the simple page](../README.md)

**Bit-perfect audio from a computer to any DAC across the room, over the network, with the DAC's own clock in charge.**

ETA is an open protocol and a set of small programs. A **sender** (a Mac, a Linux box or a Windows PC) shows up as an ordinary audio output: pick **ETA** and play anything. It sends the samples unchanged on a steady cycle. A **receiver** (any Linux box with a DAC: a Raspberry Pi, a mini PC, AudioLinux or GentooPlayer) plays them and reports how far it has got, and the sender adjusts its pace so the **DAC's clock** sets the speed. Nothing is resampled, and nothing is dropped or repeated to keep up.

![The sender's view in eta-tui: a FLAC album playing bit-perfect at 16-bit/44.1 kHz, no dropouts](images/tui-sender.png)

> **Status:** works end to end on the hardware in [docs/HARDWARE.md](HARDWARE.md). There is **no authentication or encryption yet** ([SECURITY.md](../SECURITY.md)): use it on a direct cable or a home network you trust.

## The ETA system

ETA puts the parts together: installers, packages and ETA Player. The parts have their own repositories, which the other projects use too.

| Step | Project | What you download |
|---|---|---|
| Play and send | **ETA** (this one) | [ETA for Mac and Windows](https://github.com/etaaudio/ETA/releases/latest), with ETA Player |
| Play and send, with tone controls | [BAE Sender](https://github.com/etaaudio/bae-sender) | [BAE for Mac](https://github.com/etaaudio/bae-sender/releases/latest), next to ETA |
| Network | [The ETA protocol](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md) | nothing: it's what they all speak |
| Receive, on your own Linux | **ETA** (this one) | [The receiver](https://github.com/etaaudio/ETA/releases/latest) |
| Receive, a whole system | [ODE](https://github.com/etaaudio/open-design-endpoint-gentoo) | [An SD card image](https://github.com/etaaudio/open-design-endpoint-gentoo/releases): ETA, AirPlay and others, with a web page |
| Receive, ETA only | [Lyte OS](https://github.com/etaaudio/lyte-os) (experimental) | [SD card images](https://github.com/etaaudio/lyte-os/releases) for a Raspberry Pi 4 and a direct cable |

What each is built from (every arrow is a link in that repository, at an exact version):

```
eta-protocol ─▶ eta-sender ─┬─▶ eta-player ─▶ ETA
     │                      └─▶ ETA, BAE Sender
     ├────────▶ eta-receiver ─▶ ETA, ODE
     └────────▶ Lyte OS
eta-library ──▶ eta-player
```

- [eta-protocol](https://github.com/etaaudio/eta-protocol): the protocol and the code every program shares
- [eta-sender](https://github.com/etaaudio/eta-sender): the Mac, Windows and Linux senders
- [eta-receiver](https://github.com/etaaudio/eta-receiver): the receiver, `eta-setup` and `eta-tui`
- [eta-player](https://github.com/etaaudio/eta-player): ETA Player for the Mac and Windows, and what installs it on the Mac; [eta-library](https://github.com/etaaudio/eta-library) is its covers and search

## Platforms

| | Sender (plays to ETA) | Receiver (drives the DAC) |
|---|---|---|
| **macOS** (Apple Silicon) | ✅ Working | — |
| **macOS** (Intel) | 🧪 **Beta**: built and tested, not yet tried on Intel Mac hardware | — |
| **Linux** (Raspberry Pi, x86-64, ARM64) | ✅ Working: an **ETA** output for ALSA apps (PipeWire: untested) | ✅ Working: `.deb`, Arch, Gentoo, portable tarball |
| **Windows** 10/11 | ✅ ETA Direct (ASIO) and ETA Player on any PC. 🧪 **Beta**: the Speakers (ETA) driver, on Windows 11 with test signing only | — |

Sender and receiver talk over wired Ethernet (Wi-Fi works, experimentally). The protocol is open ([docs/SPEC.md](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md)), so other senders and receivers can join.

## Install

You need two machines: a **receiver** with the DAC and a **sender** where the music plays, joined by an Ethernet cable or the same wired network.

| | Receiver (rx) | Sender (tx) |
|---|---|---|
| **What it does** | Plays what a sender sends to its DAC; the DAC's clock sets the pace | Shows up as an audio output (**ETA**); sends what apps play to the receiver |
| **Typical machine** | A Raspberry Pi 3/4/5 or a small PC, usually headless, with a USB DAC, a DAC or S/PDIF HAT, or HDMI | A Mac, a Linux desktop or music server, or a Windows PC |
| **Runs** | `eta-rx` (Linux only) | Mac: plug-in + `etad`. Linux: `eta-send`. Windows: `eta-send.exe` + driver |

### Download and open (easiest)

Get the file for each machine from the **[latest release](https://github.com/etaaudio/ETA/releases/latest)** and open it:

| Machine | Download | Then |
|---|---|---|
| **Mac**, Apple Silicon | `ETA-<version>-macOS.pkg` | Open it and follow the steps (macOS 13+; ETA Player needs 14) |
| **Mac**, Intel (beta) | `ETA-<version>-macOS-x86_64.pkg` | The same |
| **Raspberry Pi** (64-bit Pi OS), **Debian, Ubuntu** | `eta-receiver_<version>_arm64.deb` (`_amd64` on a PC) | `sudo apt install ./eta-receiver_*.deb`, then `sudo eta-setup` (for a sender: `sudo eta-setup sender`) |
| **AudioLinux, Arch** | `eta-receiver-<version>-1-<arch>.pkg.tar.*` | `sudo pacman -U eta-receiver-*.pkg.tar.*`, then `sudo eta-setup` |
| **Gentoo, GentooPlayer, other Linux** | `eta-receiver-<version>-linux-<arch>.tar.gz` | Unpack it and run `sudo sh install.sh`, which runs `eta-setup` ([docs/INSTALL.md](INSTALL.md); Gentoo also has an ebuild) |
| **Windows 10/11** | `ETA-<version>-windows-setup.exe` | Run it, or use the one command [below](#or-one-command) |
| **Windows 11**, for testers | `ETA-<version>-windows-setup-tester-driver.exe` | The same with the beta driver Speakers (ETA), which needs Windows' test mode ([below](#sender-windows)) |

The Mac files aren't notarized yet: if macOS blocks one, allow it under System Settings → Privacy & Security → **Open Anyway**. Some releases also have a `.dmg`: drag **ETA Player** to Applications, open it and choose **Install** (macOS 14+). Every file's SHA-256 is in `SHA256SUMS`.

### Or one command

On **each** machine, receiver or sender, this does the same in one go. **Linux and Mac:**

```sh
curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh
```

It looks at the machine and suggests a role with its reasons (a DAC or a Pi points to receiver; a desktop with no DAC points to sender), which you confirm or change. It installs the right package from [Releases](https://github.com/etaaudio/ETA/releases) (Mac `.pkg`; `.deb` on Raspberry Pi OS, Debian and Ubuntu; the Arch package on AudioLinux and Arch; a tarball elsewhere) after checking its SHA-256. On Linux, **`eta-setup`** then picks the network port and DAC, writes the config, starts it and checks it. To choose the role yourself:

```sh
curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh -s -- --receiver
curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh -s -- --sender
```

Add `--yes` to accept every suggestion without questions, or `--dry-run` to see what it would do. Running it again updates ETA and keeps the settings and pairing. A **Raspberry Pi** needs **64-bit** Raspberry Pi OS (Pi 3, 4, 5 or Zero 2 W); the script says so if the card has the 32-bit one. Linux on a Chromebook and WSL can't take part ([why](HARDWARE.md)).

**Windows**, in an administrator PowerShell (right-click Start → **Terminal (Admin)**):

```powershell
irm https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.ps1 | iex
```

It downloads the latest `ETA-<version>-windows-setup.exe`, checks its SHA-256 against the release's `SHA256SUMS` and runs it. ETA uses the network Windows uses, or another one where the receiver answers. Running it again updates ETA. `$env:ETA_VERSION = '0.3.4'` first installs that version; `$env:ETA_DRIVER = '1'` takes the setup with the beta driver ([below](#sender-windows)).

### After installing

*   **Receiver:** `eta-setup check` says what is set up and whether it's working; `eta-tui` shows it live. Change the port or DAC with `sudo eta-setup --reconfigure`.
*   **Mac sender:** choose **ETA** in System Settings → Sound → Output (it appears once the receiver answers), then play. `eta status` and `eta-tui` show the link.
*   **Linux sender:** play to **ETA** (PipeWire / sound settings) or the `eta` ALSA device (MPD, squeezelite, `aplay -D eta`).

From source: `git clone --recurse-submodules https://github.com/etaaudio/ETA`, then `cd linux && sudo sh setup-receiver.sh` (receiver), `make -C eta-player/mac && sudo sh eta-player/mac/dev_install.sh` (Mac sender). Details, Wi-Fi and troubleshooting: [docs/INSTALL.md](INSTALL.md).

<a name="sender-windows-beta"></a>

### Sender: Windows

**ETA Direct (ASIO)** is the way to play from Windows: choose the ASIO driver type in your player's or DAW's audio settings, then **ETA Direct**. It bypasses the Windows mixer, follows the DAC's clock and is bit-perfect for 16/24/32-bit integer audio. It is a plain DLL (`eta-direct.dll`), not a kernel driver, so it installs on any PC.

**Speakers (ETA)**, for programs without ASIO, is a Windows driver and still **beta**. It is bit-perfect for players in exclusive mode, but Microsoft hasn't signed it yet, so it only installs on Windows 11 PCs with test signing turned on: try it on a development machine, not your everyday PC. It is only in the installer for testers, `ETA-<version>-windows-setup-tester-driver.exe`; with test signing off, or on Windows 10, that one adds ETA Direct and ETA Player without it. The normal installer has no driver and works on any PC. On a PC that has Speakers (ETA), it updates the rest and leaves the driver as it is.

Install with the [one command](#or-one-command) or `ETA-<version>-windows-setup.exe` from the [latest release](https://github.com/etaaudio/ETA/releases/latest); building it yourself: [windows/driver/README.md](https://github.com/etaaudio/eta-sender/blob/main/windows/driver/README.md). Reports welcome in [Issues](https://github.com/etaaudio/ETA/issues).

**ETA Player** (Start menu) looks and works like the Mac's. Drop files or folders on its playlist: lossless ones play bit-perfect, and MP3, AAC and WMA at up to four times their sample rate (Windows decodes these and Apple Lossless). **Library** shows the covers of your music folders, on this PC or a NAS, by color, tempo and key, genre or format, and [works like the Mac's](https://github.com/etaaudio/eta-library/blob/main/docs/ADVANCED.md): albums with the same cover are one, with a heading for each format, and Play plays the best. **Ctrl+F** searches it. The button at the top right with the PC, the receiver and the DAC opens the receiver: the play mode, other receivers and DACs, computers waiting to pair (**Allow**) and, under **Details for Experts**, every setting, the network to use and, for βETA OS, **Check for Update**. **⋯** has the small player (**Ctrl+Shift+M**), **Check for Updates…** and **Keep in Notification Area**, which starts it with Windows. To update a receiver from a file, drop the `.update` file on the window.

**Without a receiver**, ETA Player plays on the PC's own outputs: in the panel at the top right, choose a device under **Play To**. It takes the device for itself (WASAPI exclusive), past Windows' mixer and volume, so turn your amp down first. Drivers marked **(ASIO)** work too, except 32-bit ones. A song at a sample rate or bit depth the device can't play is skipped, with the reason. DSD goes as DoP, or as it is with an ASIO driver that takes it.

Settings live where Windows keeps audio settings: **Win+R → `mmsys.cpl` → Speakers (ETA) → Properties → ETA** (or Settings → Sound → More sound settings) has the send cycle and the receiver's buffer level ([Settings](#settings-send-cycle-and-buffer-level)).

### Pairing and switching

The first time, pair them: a receiver pairs with every sender it hears, up to 8. On a network you share with others, set `pair_all = off` in `/etc/eta-rx.conf` and restart eta-rx: then only the first pairs by itself (unpair the ones you don't want). More need no SSH: another sender on the **same computer** pairs by itself, and one on **another computer** shows in ETA Player under **Waiting to pair** (click **Allow**), or press `p` in `eta-tui` on the receiver. Pairing follows each device, so a sender can move between its Ethernet adapters and Wi-Fi without pairing again.

With several senders paired, **the newest music wins**: start playing on the PC while the Mac plays, and after a second and a half of sound the receiver switches to the PC; when the PC stops, the Mac carries on. A notification sound doesn't interrupt, and a computer that is only sending silence (an app holding its audio device open) lets the receiver go after 5 seconds.

Building from source, configuration and real-time tuning: **[docs/INSTALL.md](INSTALL.md)**.

## Bit-perfect playback on the Mac

**Apple Music is bit-perfect** through the "ETA" output when nothing changes the sound on the way:

- **Sound Check is off** (Music → Settings → Playback), or Music plays loud songs quieter. Quit Music and open it again after you change it.
- **ETA has the song's format:** its sample rate, and at least its bit depth. Choose it in Audio MIDI Setup; it doesn't change by itself. A 24-bit song at a 16-bit setting is rounded.
- **The volume is at 100%**, in Music and in macOS, the equalizer is off, and no other app makes a sound.

ETA's built-in player needs none of this: it bypasses macOS's audio system and sends a file's own samples, at its own rate and bit depth, straight to the DAC.

**ETA Player** (in Applications after installing) is that player with a window: drag files or whole folders onto it, double-click to play. A folder also joins the library: one album shows there, several go to the playlist as well. Each track is read into RAM before it plays (and the next one while it plays), so playback never waits on the disk. Closing the window or quitting stops the music and frees the output, also on a receiver; the small player and the yellow button don't. The panel beside the playlist shows what eta-tui shows (receiver, DAC, buffer level, clock, glitches) and holds its settings: send cycle, receiver buffer, receiver DAC, network path and pairing. There's no volume control on purpose: set the level on the DAC or amplifier, so the samples stay untouched.

From the command line:

```sh
eta play ~/Music/Album            # a folder (in name order), or files: FLAC, ALAC, WAV, AIFF, CAF
eta pause      eta resume      eta next      eta prev      eta stop
```

Tracks in the same format play gaplessly. Lossy files (MP3, AAC, WMA) play at up to four times their sample rate; they can't be bit-perfect. `eta-tui` on the Mac shows the track and position, with `space` to pause and `<` `>` to change tracks. Players with an exclusive (hog) mode, such as Audirvana or Roon, are bit-perfect through the "ETA" device too.

## Playing files on Linux and Windows (beta)

The Linux and Windows senders have the same bit-perfect player. On Windows, **ETA Player** drives it: drop files or folders on its playlist. Everywhere, `eta-tui` does:

```sh
eta-tui play ~/Music/Album        # a folder (in name order), or files: FLAC, WAV, AIFF, DSF, DFF
```

or press `f` in `eta-tui` to browse: `Enter` plays the folder from the file you choose, `a` plays a whole folder. The playlist shows in place of the buffer graph; `space` pauses, `<` `>` change tracks, `←` `→` seek 10 s, `x` stops. While a file plays, it is the sender's source, ahead of the ETA output device; when it stops, apps play through ETA again.

ETA decodes the files itself (its own FLAC decoder, checked bit-exact against the reference `flac` in CI), with nothing extra to install. Tracks in the same format play gaplessly; DSD goes as native DSD when the DAC lists it, otherwise as DoP, and as PCM when the DAC takes neither. On Linux the sender runs as root, so it opens each file as the user who asked for it: it plays only what you can read. ALAC isn't supported yet on Linux and Windows (it is on the Mac).

## Settings: send cycle and buffer level

Two settings shape how audio crosses the network. Neither touches the samples: playback is bit-perfect at every setting. They trade **latency, robustness and load**.

### Buffer level (receiver, 10–500 ms, from 1 ms in busy mode, default 50)

How much audio the receiver holds before the DAC. The DAC plays from this reserve while packets arrive, so it is what rides out a network hiccup.

| Buffer | Good for |
|---|---|
| **10–30 ms** | Lowest latency (video, games, live monitoring). Needs a direct cable and a quiet receiver; 10 ms wants a real-time kernel (`mode = busy`) |
| **50 ms** (default) | A direct cable or a quiet home switch |
| **100–150 ms** | A busy wired network |
| **200–500 ms** | Wi-Fi; 500 ms is the most robust, half a second behind |

The sender aims its clock loop at this level and reports it as the output latency, so a Mac keeps video in sync at any setting. A change restarts the stream (a short gap).

Change it on the receiver (`eta-tui` → `b`, or `buffer_ms` in `/etc/eta-rx.conf`), or from a sender over the network: `eta-tui` → `b` on the Mac or PC, or the Windows ETA tab.

![The buffer level picker in eta-tui](images/tui-buffer.png)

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

![The send cycle picker in eta-tui](images/tui-cycle.png)

### Two defaults, or your own

"Defaults" in ETA Player, or `eta-tui` → `d` on the sender, sets the buffer and the send cycle together:

| | Buffer | Send cycle | For |
|---|---|---|---|
| **ETA** | 20 ms | 0.5 ms | Live sound over a cable: what we test with. A receiver without a real-time kernel may need more |
| **ETA on Wi-Fi** | 200 ms | 4 ms | Music over Wi-Fi, which delivers in bursts |
| **Smooth** | 300 ms | 4 ms | The fewest packets, also for a weak network. A third of a second behind |
| **Stored** (ETA Player) | minutes of songs | whole songs | Weak Wi-Fi: the receiver stores the songs and plays on without a network. Not for live sound |

Smooth goes with ODE's Smooth mode, where the Pi 4's network chip then hands over several packets at a time. On Lyte OS it makes no difference to the interrupts yet: about 107 a second with either (Raspberry Pi 4, 44.1 and 192 kHz). The Mac and Linux senders change between the first two by themselves when the receiver is reached over Wi-Fi instead of the cable, or back. Pick any other buffer or send cycle and it is your own setting: it stays on both. A receiver just installed still starts at 50 ms.

### Questions about "Stored" in ETA Player

- **What does it do?** ETA Player sends whole songs, up to four times faster than they play, and the receiver keeps them in its memory. If the network goes away, the music plays on. Lost packets are sent again.
- **How much fits?** All of the receiver's memory but 100 MB. Calculated for a Raspberry Pi with 1 GB: about half an hour at 44.1 kHz or 7 minutes at 192 kHz; with 4 GB nearly 3 hours or 38 minutes.
- **Does it sound better?** No. The same samples arrive, only earlier.
- **Why is it grey?** The receiver can't store songs, or several receivers or DACs play together. βETA OS can from 1.2.3 and a receiver on Linux from ETA 1.2.7; Lyte OS and ODE learn it with their next releases. Hold the mouse over it to see the reason.
- **I pressed pause and it plays on?** Then the network is gone, and the receiver hasn't heard of the pause. ETA Player says "Pausing…" and tells it as soon as it can.
- **What about sound that isn't from ETA Player?** It plays as with Everyday.

### Questions about "Details for Experts" in ETA Player

![The receiver panel with Details for Experts open: the bars for send and buffer, the readings and the settings](images/eta-experts.png)

- **What do the three bars show?** The same stretch of time in each: the sends from the network, the receiver's memory and how full it is now, and the pieces that go to USB. The same time is lit up in the send and the USB bar, so you can compare them: two sends of 0.5 ms make one USB piece of 1 ms. "First 4 ms of 20 ms" means the bars show only the start of the buffer, because all of it would be too many pieces to see.
- **Where do I change them?** With the details open, click the icon at the top: your Mac has the send cycle, the receiver its buffer, the DAC the USB cycle.
- **Why is a size missing from a slider?** It doesn't fit the other two. Change one of those first.
- **Why did the music stop for a moment?** A new size restarts the stream.
- **Why is the USB cycle back on automatic?** The receiver forgets it when it restarts.
- **What are Interrupts and Programs?** Counts from the receiver itself. Lyte OS and βETA OS send them; others don't.
- **What does Auto do?** DSD: native if the DAC takes it. Network: the cable first.
- **What are the Sender modes?** Normal rests when silent. Priority starts at once and uses more CPU. Standby sends nothing until you press play.
- **What does "Move to another receiver" do?** When yours is gone, the music moves to another one by itself. Its amp may be louder.

## Watch it

`eta-tui` runs on both ends and says in plain words whether it is playing cleanly. The screenshots below use sample data.

**Receiver:** status at a glance, with the buffer level, DAC and pairing a key away.

![The receiver's view](images/tui-receiver.png)

| Output DAC (`o`) | Pairing (`p`) |
|---|---|
| ![The DAC picker](images/tui-outputs.png) | ![The pairing popup](images/tui-pairing.png) |
| **Network path on the sender (`i`)** | **Send cycle on the sender (`c`)** |
| ![The output path picker](images/tui-picker.png) | ![The send cycle picker](images/tui-cycle.png) |

Keys: `b` buffer level (10–500 ms, from 1 ms in busy mode; smaller is lower latency, bigger rides out network stalls) and `o` output DAC: both work on the receiver and, over the network, from the sender; `p` pairing, `u` unpair, `i` network path (Mac: automatic picks wired first, then Wi-Fi), `c` send cycle (sender: 250 µs–4 ms; longer means fewer, bigger packets), `q` quit.

## What works

| Part | State |
|---|---|
| **Mac sender** (Apple Silicon; Intel in beta): an "ETA" output device for any app, `etad`, `eta` CLI | Working; 🧪 **Beta** on Intel. Bit-perfect with Apple Music ([with these settings](#bit-perfect-playback-on-the-mac)) and with players that use exclusive (hog) mode |
| **Linux receiver** `eta-rx` (any ALSA DAC; Raspberry Pi, x86-64), systemd or OpenRC | Working; verified bit-perfect in loopback tests up to 1,411.2 kHz |
| **Pairing and discovery**: several senders per receiver, device IDs, Bonjour (DNS-SD) announcements | Working |
| **Switching between senders**: the newest music takes over; silent senders let go | Working (protocol revision 1.7) |
| **Moving to another receiver** when yours is turned off, with a switch to turn that off | Working in tests with simulated receivers; not yet tried on real ones |
| **Adjustable send cycle** (250 µs – 4 ms) | Working; bit-perfect at every cycle in loopback tests |
| **Moving between networks** (sender: wired first, Wi-Fi when no cable answers, back to the cable when it returns) | Working |
| **`eta-tui`**: plain-language status, pairing, network, DAC and buffer pickers | Working |
| **Adjustable buffer** (10–500 ms, from 1 ms in busy mode, on the receiver; the sender follows it and reports it as latency) | Working; 10 ms tested on a Raspberry Pi 4 with a USB DAC |
| **Wi-Fi** | Experimental: plays, with occasional dropouts |
| **Linux sender**: an `eta` ALSA device (snd-aloop) sent by `eta-send.service`, clocked by the DAC | Working, verified bit-exact on a Raspberry Pi 4; the PipeWire output is untested |
| **Windows sender** `eta-send.exe`, with **ETA Direct (ASIO)** and ETA Player | Working |
| **Speakers (ETA)**, the Windows driver (bit-perfect in exclusive mode), with an ETA settings tab in Sound properties | 🧪 **Beta**: test-signed, development machines only; Microsoft signing in progress ([windows/driver](https://github.com/etaaudio/eta-sender/blob/main/windows/driver/README.md)) |
| **File player on Linux and Windows**: `eta-tui play`, or `f` in eta-tui; FLAC, WAV, AIFF, DSF, DFF | 🧪 **Beta**: verified bit-perfect end to end in loopback tests (FLAC, WAV, AIFF); not yet tried on real hardware |
| **Multi-receiver**: one sender plays to up to 8 receivers in sync (`eta group`, `group` on eta-send's status socket, **Play together** in ETA Player, `g` in eta-tui) | 🧪 **Beta**: receivers held within 29.7 µs of each other in CI's simulation (100 ppm apart); not yet measured on real DACs |
| **Real-time `busy` mode** (`PREEMPT_RT`, isolated core) | Written, not yet tested |
| **DSD** | 🧪 **Beta**, Mac: DSF and DFF files in ETA Player and `eta play`, as native DSD, DoP or PCM (`eta dsd auto\|native\|dop\|pcm`; auto picks native when the DAC lists it, else DoP, else PCM; on Linux and Windows `dsd <mode>` on eta-send's status socket, and **DSD** in ETA Player's settings on Mac and Windows). Use `dop` for DACs or bridges that play only DoP. Bit-perfect checks pass for native DSD64–DSD1024; tested on one DAC so far (plays as DoP). Not yet from Windows, or through the ETA output device |

## How it works

*   [docs/SPEC.md](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md): the ETA version 1 wire protocol (CC BY 4.0).
*   [docs/designs/eta_design.md](designs/eta_design.md): architecture, clock loop, pacing, receiver, Mac plug-in contract.
*   [docs/status-socket.md](https://github.com/etaaudio/eta-protocol/blob/main/docs/status-socket.md): the status/control socket both ends serve (used by `eta-tui`).

## Layout

| Path | What |
|---|---|
| `eta-sender/` | Link to [eta-sender](https://github.com/etaaudio/eta-sender): `eta-send`, the Mac plug-in, `etad` and `eta`, the Windows sender, driver and ETA Direct. Holds `eta-protocol/` |
| `eta-receiver/` | Link to [eta-receiver](https://github.com/etaaudio/eta-receiver): `eta-rx`, `eta-setup`, `eta-tune`, `eta-tui`. Holds the same `eta-protocol/` |
| `eta-player/` | Link to [eta-player](https://github.com/etaaudio/eta-player): ETA Player for the Mac (`mac/`) and Windows (`windows/`), with the same `eta-sender/` and [eta-library](https://github.com/etaaudio/eta-library) |
| `linux/`, `windows/` | Build the parts for each system |
| `tests/` | Tests that need both ends (`ci_loopback.sh`), and `run.sh`, which runs every part's own |
| `packaging/` | Installers, packages and the release's source file |

## Contributing, testing, provenance

*   [CONTRIBUTING.md](../CONTRIBUTING.md): building, testing, code style.
*   [docs/TESTING.md](TESTING.md): every test and how to run it.
*   [PROVENANCE.md](../PROVENANCE.md): **clean room.** ETA is an independent design. No contributor installs, inspects or packet-captures Diretta software, and no code is taken from BlackHole or other GPL projects; they are studied for ideas only.

## License

Code: MIT ([LICENSE](../LICENSE)), except the Windows driver in eta-sender, which is derived from a Microsoft sample and stays under the MS-PL ([windows/driver/LICENSE-MS-PL](https://github.com/etaaudio/eta-sender/blob/main/windows/driver/LICENSE-MS-PL)). Protocol specification: CC BY 4.0 ([docs/LICENSE-SPEC](https://github.com/etaaudio/eta-protocol/blob/main/docs/LICENSE-SPEC)).
