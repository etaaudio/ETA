# Changelog

All notable changes to ETA. Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow [SemVer](https://semver.org/); before 1.0 the protocol, file formats and command interfaces may change between minor versions.

## [Unreleased]

- **Windows without test signing: ETA Direct (ASIO).** The installer no longer stops when test signing is off. It installs ETA Direct (for DAWs and players with ASIO output), eta-send and ETA Player, and leaves out Speakers (ETA), whose driver is still test-signed. Nothing needs Secure Boot off. With test signing on, Speakers (ETA) is added as before; turn it on and run the installer again to add it later.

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
- **Names with accents and curly apostrophes:** status JSON kept only plain ASCII, so a sender named "BAE on Tommy’s MacBook Air" showed as "Tommy???s" in eta-tui's pairing list (every byte of the "’" became "?"). The receiver, the Linux and Windows sender and the Mac's etad now keep valid UTF-8 in names (`eta_utf8_len` in `common/eta_proto.h`) and replace only control characters and invalid bytes.

## [0.3.3] - 2026-12-14

- **Mac output's name:** the output in Sound settings and Audio MIDI Setup is now just "ETA", not "ETA: <DAC name>" (such as "ETA: Eitr 2"). The DAC and receiver show in `eta status` and eta-tui.
- **Mac sender's name:** a receiver now lists the Mac as "ETA on <Computer Name>" (the name in System Settings > General > Sharing, such as "ETA on Tom's MacBook Air") instead of its network hostname (`Toms-Air.localdomain`). It reads better in the receiver's pairing list and tells ETA apart from another sender on the same Mac, such as eta-bae's "BAE on ...". The receiver takes the name from each HELLO, so a Mac already paired shows it at once.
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
- Wi-Fi works but is experimental: bursts of up to ~42 ms cause occasional dropouts with the 50 ms buffer (docs/spikes/M0.md).
- Pairing follows MAC addresses; changing adapters or a rotating Private Wi-Fi Address needs re-pairing.
- macOS builds are ad-hoc signed (development installs only); no notarized installer yet.
- No DSD; no Windows sender yet.
