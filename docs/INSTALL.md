# Installing ETA

A **sender** (a Mac, a Linux machine, or a Windows PC) plays to a **receiver** (a Linux box with a DAC: USB, a Raspberry Pi DAC HAT, HDMI or S/PDIF). Connect them with one Ethernet cable, or put both on the same network.

## 0. The easy way: one command

On each machine (receiver and sender), on Linux or a Mac:

```sh
curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh
```

**Receiver or sender?** The script suggests one and says why; you confirm or change it.

| It suggests **receiver** when | It suggests **sender** when |
|---|---|
| a USB DAC, a DAC HAT or an S/PDIF HAT is connected | there is a desktop (where apps play) |
| it's a Raspberry Pi | there's music software (MPD, squeezelite, Roon Bridge) but no DAC |
| it runs headless | there's no DAC (only built-in or HDMI sound) |
| the receiver is already set up | the sender is already set up, or it's a Mac (Macs only send) |

Skip the question with `sh -s -- --receiver` or `sh -s -- --sender` after `sudo`. Other options: `--yes` (take every suggestion), `--version <x.y.z>`, `--dry-run`.

**What it installs:**

| System | Package | Then |
|---|---|---|
| Mac | `ETA-<version>-macOS.pkg` (Apple Silicon) or `ETA-<version>-macOS-x86_64.pkg` (Intel, beta) with `installer` (Core Audio restarts) | `eta status` |
| Raspberry Pi OS, Debian, Ubuntu (64-bit) | `eta-receiver_<version>_<arch>.deb` with apt (pulls in ALSA and Avahi) | `eta-setup receiver` or `eta-setup sender` |
| AudioLinux, Arch Linux (ARM) | `eta-receiver-<version>-1-<arch>.pkg.tar.*` with pacman | same |
| Gentoo, GentooPlayer, other glibc Linux | the tarball and its `install.sh` (systemd or OpenRC) | same |

The Linux package holds both roles: `eta-setup sender` turns the receiver off and the sender on. Downloads are checked against the release's `SHA256SUMS`. It stops, with the reason, on 32-bit systems (a Pi 3, 4, 5 or Zero 2 W needs 64-bit Raspberry Pi OS), Linux on a Chromebook and WSL. Windows, in an administrator PowerShell: `irm https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.ps1 | iex`, which downloads the release's `ETA-<version>-windows-setup.exe`, checks its SHA-256 and runs it. Or run `ETA-<version>-windows-setup.exe` from the release yourself (it asks which network adapter faces the receiver, then runs `install.ps1`; `ETA-<version>-windows-setup-tester-driver.exe` adds the test-signed driver Speakers (ETA), for testers), or see [windows/driver/README.md](https://github.com/etaaudio/eta-sender/blob/main/windows/driver/README.md).

**Going back to an older version** keeps pairing and settings. Linux: the command above with `--version <x.y.z>` (`sh -s -- --version 0.5.4`). Mac: move **ETA Player** from Applications to the Trash, then open the older `.pkg`; without that step the newer ETA stays. Windows: run the older `ETA-<version>-windows-setup.exe`.

### Packages by hand

From the [Releases](https://github.com/etaaudio/ETA/releases) page:

*   **Raspberry Pi (64-bit Raspberry Pi OS):** `sudo apt install ./eta-receiver_<version>_arm64.deb`. It writes `/etc/eta-rx.conf` from the detected port and DAC, `mode = sleep`, and starts `eta-rx`; `sudo eta-setup` goes through the choices and checks it. For a sender, `sudo eta-setup sender`. Remove with `sudo apt remove eta-receiver` (`purge` also removes the config and pairing).
*   **Mac:** open `ETA-<version>-macOS.pkg` (`-x86_64.pkg` for Intel, beta: not yet tried on Intel Mac hardware; *About This Mac* says which). It asks for your password and installs ETA Player, the ETA output, `etad` and the `eta` / `eta-tui` commands. It needs macOS 13; ETA Player needs 14. Some releases also have a `.dmg` (macOS 14): drag **ETA Player** to Applications, open it from there and choose **Install** for the same parts. Neither is notarized yet: allow them under System Settings → Privacy & Security → Open Anyway. Remove with **ETA Player › Uninstall ETA…**, or `sudo sh "/Library/Application Support/ETA/uninstall.sh"`.

*   **AudioLinux, Arch Linux ARM (Arch):** `sudo pacman -U eta-receiver-<version>-<arch>.pkg.tar.*` (`aarch64` for a Raspberry Pi), or build it with `makepkg -si` in `packaging/arch`. AudioLinux in RAM mode: install in normal mode, as with any package.
*   **GentooPlayer, Gentoo:** the ebuild compiles on the machine. Add the overlay once, then emerge:
    ```sh
    sudo mkdir -p /var/db/repos/eta /etc/portage/repos.conf
    sudo git clone --depth 1 https://github.com/etaaudio/ETA /tmp/eta && sudo cp -r /tmp/eta/packaging/gentoo/. /var/db/repos/eta/
    printf '[eta]\nlocation = /var/db/repos/eta\n' | sudo tee /etc/portage/repos.conf/eta.conf
    echo 'media-sound/eta-receiver ~arm64 ~amd64' | sudo tee /etc/portage/package.accept_keywords/eta
    sudo emerge -av media-sound/eta-receiver
    sudo rc-update add eta-rx default && sudo rc-service eta-rx start
    ```
    Compiling on a Pi is slow; the tarball below needs no compiler.
*   **Any other Linux (glibc, systemd or OpenRC):** the prebuilt `eta-receiver-<version>-linux-<arch>.tar.gz`: unpack it and run `sudo sh install.sh`, which runs `eta-setup`.

All of them keep the pairing and settings of an install from before the rename (WaveField). The rest of this page builds from source.

## 1. Receiver (Linux)

Tested on a Raspberry Pi 4 with Raspberry Pi OS Lite 64-bit (Debian 13); any Linux with ALSA should work.

```sh
sudo apt install build-essential libasound2-dev libavahi-compat-libdnssd-dev git
git clone https://github.com/etaaudio/ETA && cd eta/linux
sudo sh setup-receiver.sh
```

`setup-receiver.sh` creates the `eta` user, builds and installs, then runs **`eta-setup`**, which does the rest:

*   **Network port:** Ethernet with a link first, then Wi-Fi (with a 200 ms buffer).
*   **DAC:** a USB DAC first, then a DAC or S/PDIF HAT, then HDMI; never the Pi's headphone jack or ETA's own loopback card. For an S/PDIF output (HiFiBerry Digi, for example) it asks the name of the DAC on the other end, which Linux can't see.
*   **Raspberry Pi HATs:** if a HAT is fitted but has no sound card, it says which `dtoverlay=` line is missing and offers to add it.
*   **Machines that can't take part** (a Chromebook's Linux, WSL, a VM on NAT): it stops and says why.

It shows each choice and lets you change it (`--yes` takes them all), writes `/etc/eta-rx.conf`, starts the receiver and checks that it came up and opened the DAC. Run `sudo eta-setup --reconfigure` after changing the network or DAC, and **`eta-setup check`** any time: it changes nothing and says what is set up, what is running and what is wrong.

Installed files: `/usr/bin/{eta-rx,eta-setup}`, `/usr/lib/eta/{eta-tune,eta-hwstamp}`, `/etc/eta-rx.conf`, `/etc/systemd/system/eta-rx.service`, `/var/lib/eta-rx/` (pairing). While `eta-rx` runs it also has `/run/eta-rx/eta-rx.sock` (status); that file is made when the receiver starts and gone when it stops, so its absence means the receiver isn't running.

This section is for the machine with the DAC. For a Linux machine that **sends**, see 2b.

### Configure `/etc/eta-rx.conf`

| Key | Default | Meaning |
|---|---|---|
| `interface` | none (required) | Port wired to the sender, e.g. `eth0` (or `wlan0`, experimental) |
| `alsa_device` | `hw:0` | The DAC; `aplay -l` lists cards (card 1 → `hw:1`). Up to 4, space-separated, play in sync; the first leads (SPEC 10.1) |
| `mode` | `busy` | `busy`: real-time polling (needs `PREEMPT_RT` and an isolated core). `sleep`: runs on any kernel, for trying it out |
| `dac_label` | unset | The name senders show for the DAC, for one Linux can't see (behind an S/PDIF output). Applies while `alsa_device` is in use |
| `hog` | `off` | `on` keeps the DAC open between streams, so no other player on the receiver can take it. `off` lets go 5 seconds after a stream ends |
| `pair_all` | `on` | Every sender on the network that asks pairs, up to 8. `off`: only the first, and the others wait until you let them in; safer on a network you share |
| `remote_control` | `on` | `off` stops paired senders changing `buffer_ms` and the DAC over the network (SPEC 7.4) |
| `buffer_ms` | `50` | Buffer level, 10–500 ms. Larger rides out network stalls (Wi-Fi: 200), smaller lowers latency; below about 30 needs `mode = busy` on a `PREEMPT_RT` kernel, which also allows 1 to 10 (`1.5`). `eta-tui` → `b` changes it live |
| `name` | hostname | Shown on the sender if the DAC has no name |
| `poll_cpu`, `irq_cpu` | 3, 2 | Busy mode: the core the polling thread owns, and the core network interrupts go to |
| `fair_server_ns` | unset | Kernel 6.12+ busy mode: fair-server runtime on `poll_cpu` |
| `sim_ppm` | 0 | Only with `--no-alsa`: simulated DAC clock offset; several values, one simulated DAC each |
| `state_dir` | `/var/lib/eta-rx` | Where the pairing is kept |

Start with `mode = sleep`:

```sh
sudo systemctl enable --now eta-rx
eta-rx --status
```

**Busy mode** (the low-jitter target) additionally needs a `PREEMPT_RT` kernel and `isolcpus=<n> nohz_full=<n> rcu_nocbs=<n>` on the kernel command line; `setup-receiver.sh` prints the exact line and file. This mode is not yet tested.

**After swapping DACs**, the Mac renames its device and updates the formats by itself. Only if `alsa_device` names a card (not its place, as `hw:0`), change it first and restart the receiver (`sudo systemctl restart eta-rx`).

## 2. Sender (Mac, Apple Silicon; Intel in beta)

Needs Xcode (or the Command Line Tools). `make -C eta-player/mac` builds for the Mac it runs on; `ARCH=x86_64` or `ARCH=arm64` builds for the other one.

```sh
make -C eta-player/mac
sudo sh eta-player/mac/dev_install.sh
```

This installs the plug-in (`/Library/Audio/Plug-Ins/HAL/ETA.driver`), the daemon (`/Library/Application Support/ETA/etad`, launchd job `com.etaaudio.etad`), the `eta` command, without `eta-tui`, which comes with the installer; it creates the `_eta` user and **restarts Core Audio** (audio cuts out for a moment). Builds are ad-hoc signed: fine on your own Mac, not for distributing to others.

From a downloaded release zip, clear the download quarantine first: `xattr -dr com.apple.quarantine <unzipped folder>`, then run `sudo sh mac/dev_install.sh` inside it.

```sh
eta status          # READY once the receiver answers
```

Choose **ETA** in **System Settings → Sound → Output** (or Option-click the menu-bar speaker), and play. For bit-perfect playback use ETA Player, a player with exclusive (hog) mode, or Apple Music with [these settings](ADVANCED.md#bit-perfect-playback-on-the-mac). Files can also be played directly: `eta play --file song.wav`, `eta play --stop`.

**Remove everything:** `sudo sh eta-player/mac/dev_install.sh --remove`.

### `eta-tui`

```sh
cd eta-receiver/tools/eta-tui && cargo build --release      # Rust 1.85 or newer
./target/release/eta-tui                       # Mac: the sender; on the receiver: the receiver
./target/release/eta-tui play ~/Music/Album    # a sender: play files (Linux and Windows: through eta-send)
```

Keys: `i` output path (sender), `p` pairing, `u` unpair, `f` play files (sender), `q` quit. Any admin user can use it on the Mac; on a Linux receiver or sender, members of group `eta` (`sudo usermod -aG eta $USER`; `eta-setup` does it). On a Linux machine running both, `eta-tui` shows the sender; `--socket /run/eta-rx/eta-rx.sock` shows the receiver.

## 2b. Sender (Linux)

A Linux machine (a Raspberry Pi, a desktop, a music server) can send too. Apps play to an **ETA** device; `eta-send` passes exactly what they play to the receiver, with the receiver's DAC clock setting the pace.

The device is the kernel's loopback card (`snd-aloop`), named ETA. Apps play to its first half, and `eta-send` reads the second half and steers the card's clock to the DAC's. Nothing is resampled. Integer formats (16, 24 and 32-bit) arrive bit-perfect; a float desktop mix is converted to 24-bit.

The receiver package (`.deb`) and `sudo make -C linux install` include it, switched off. To turn it on:

```sh
sudo eta-setup sender
```

It checks that the kernel has the loopback driver, picks the port toward the receiver, writes `/etc/default/eta-send` (`ETA_IFACE`), starts `eta-send` and checks it. If the receiver was also turned on here, it offers to turn it off. By hand instead: copy `/usr/share/eta/eta-send.default` to `/etc/default/eta-send`, set `ETA_IFACE`, then `sudo systemctl enable --now eta-send`.

A Linux sender has to be on the same local network as the receiver, with its own kernel: **not** Linux on a Chromebook (Crostini), WSL, or a VM or container on a NAT network (`eta-setup` explains, and see docs/HARDWARE.md).

Then play to it:

| App | Output |
|---|---|
| ALSA apps (`aplay`, MPD, squeezelite, Roon Bridge, HQPlayer NAA hosts) | `eta`, or `hw:CARD=ETA,DEV=0` |
| PipeWire desktops (GNOME, KDE) | **ETA** in sound settings (WirePlumber 0.5 rule, `/usr/share/wireplumber/wireplumber.conf.d/50-eta.conf`). For bit-perfect output, let PipeWire follow the music's rate (`default.clock.allowed-rates`) and keep the volume at 100%. |

Or play files with ETA's own player (beta): `eta-tui play <files or folders>`, or `f` in `eta-tui` to browse. FLAC, WAV, AIFF, DSF and DFF, bit-perfect, decoded by `eta-send` itself; while a file plays it comes before the ETA device. `eta-send` opens each file as the user who asked (`eta-tui` reaches it through `/run/eta-send/eta-send.sock`, group `eta`). On a machine without the loopback driver, `eta-send --iface <port> --player` sends only what you play this way.

The stream opens when an app starts playing and closes 3 s after it stops, so the receiver is free for other senders in between. Pair it on the receiver like any sender. Known limit: when a player closes the device, the last ~12 ms still queued may come out as silence (gapless players that keep the device open between tracks aren't affected).

Test: `sh tests/aloop_test.sh` on a Linux box with sudo (aplay → ETA card → `eta-send` → `eta-rx --verify`).

## 3. Pairing

A receiver pairs with every sender it hears, up to 8, and a sender with the first receiver it hears, so a single cable needs no setup. **On a network you share,** put `pair_all = off` in `/etc/eta-rx.conf` and restart eta-rx: then only the first sender pairs by itself. Senders already paired stay paired until you unpair them. To change it:

*   **TUI:** press `p` on either end, pick the device, Enter. A device paired elsewhere must be unpaired on its own end too.
*   **Mac:** `eta peers`, `eta pair <id>`, `eta pair --reset`.
*   **Receiver:** `sudo eta-rx --unpair` (the next sender to say hello pairs again).

**Several senders (a Mac and a Windows PC, say):** a receiver keeps up to 8 paired senders, and there's nothing to switch. With `pair_all = off`, pair the extra ones once from the receiver's TUI (`p`, pick the sender, Enter). Whichever sender starts playing first has the DAC until it stops; the other waits and takes over within about a second of the first one stopping. In the receiver's pairing popup, Enter on a paired sender unpairs just that one, and `u` unpairs them all.

Pairing follows the **device ID** that each end makes once and keeps: with another Ethernet adapter, or after switching between cable and Wi-Fi, you don't pair again. Only versions so old that they send no ID are recognised by their MAC address. The ID can be copied, so it is no protection ([SECURITY.md](../SECURITY.md)); key-based pairing is planned.

## 4. Wi-Fi (experimental)

ETA v1 was designed for a cable (2,000 packets/s, 50 ms buffer, no retransmission). Over Wi-Fi it plays, with occasional dropouts.

1. Mac: `eta interfaces`, then `eta interface en0` (or `i` in `eta-tui`).
2. Receiver: set `interface = wlan0` in `/etc/eta-rx.conf`, `sudo systemctl restart eta-rx`.
3. The pairing stays (section 3).
4. On the Mac, set **System Settings → Wi-Fi → (network) Details → Private Wi-Fi address** to **Fixed**, or the Mac's Wi-Fi MAC may change, which interrupts the music.

Back to the cable: `eta interface auto`, `interface = eth0`.

## 5. Troubleshooting

Start with **`eta-setup check`** on the receiver (and on a Linux sender): it lists the ports and sound cards it sees, checks the config against them, and says whether the service is running and why not.

| Look at | For |
|---|---|
| `eta-setup check` | Linux: config, ports, DACs, services, in plain words |
| `eta status`, `eta-tui` | Sender state, `last_error`, the receiver's view |
| `/Library/Logs/ETA/etad.log` | The Mac daemon; under 4 MB, the oldest lines go first |
| Console.app, filter `com.apple.audio` | The plug-in (load or signing refusals) |
| `eta-rx --status`, `journalctl -u eta-rx` | The receiver (state, gaps, underruns, `drops` by reason) |
| `/proc/asound/card*/stream0` | What the DAC accepts |

Common cases:

*   **"the receiver doesn't know this PC"** or, on the Mac, **"does not know this Mac yet"**: it was unpaired there, or it is paired with another computer or network adapter. Pair it from the receiver (section 3).
*   **macOS asks again whether ETA Player may read your music folder** (Mac): this happens once, with the first version after 2.7. ETA signs its Mac files with a new certificate from then on, and macOS keeps its answer by the certificate. Choose **Allow**. If you chose Don't Allow: System Settings → Privacy & Security → Files and Folders → ETA Player.
*   **No "ETA" device**: it appears only once `etad` has heard the receiver at least once; check `eta status`.
*   **Receiver shows no DAC**: it retries every second; check `alsa_device` and that nothing else holds the DAC.
*   **No `/run/eta-rx/eta-rx.sock`**: the receiver isn't running (the file exists only while it runs). `eta-setup check` shows its last messages.
*   **The DAC shows as the HAT's name** (`snd_rpi_hifiberry_digi`): normal for S/PDIF outputs; set `dac_label` (or `sudo eta-setup --reconfigure`).
*   **Device name is an old DAC**: `alsa_device` still names it. Change it and restart the receiver.
