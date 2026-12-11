# Hardware

Design item 5. "Tested" means a stream played on that hardware; dates are 2026. Arrival p99.9 is the receiver's packet-arrival spacing (target 500 ± 50 µs).

## Senders

| Sender | OS | Network | Tested | Notes |
|---|---|---|---|---|
| MacBook Air (M1) | macOS 27.2 | USB gigabit adapter, direct cable | Dec 8: music and test signal via `eta-send-mac` and `etad`; arrival p99.9 620–740 µs (receiver not real-time) | BPF works. MTU 1500 |
| MacBook Air (M1) | macOS 27.2 | USB 2.5G adapter (`en3`), direct cable | Dec 8: `etad` + plug-in | MTU 1500 |
| MacBook Air (M1) | macOS 27.2 | Built-in Wi-Fi → access point → receiver Wi-Fi | Dec 8: plays; arrivals in bursts up to 42 ms; occasional dropouts | Experimental. Set Private Wi-Fi Address to Fixed |
| Raspberry Pi 4 (`eta-send`, loopback) | Debian 13, kernel 6.18 | veth | Dec 8: all 16 loopback runs bit-perfect; p99.9 520–550 µs | Test sender only |

**Mac Ethernet adapters** (from the design): built-in Ethernet supports MTU 9000; Thunderbolt 10 GbE (Aquantia) 9000; USB Realtek RTL8153/8156 is limited to 1500 by Apple's driver; ASIX AX88179 untested.

## Receivers

| Receiver | OS | Network | Tested | Notes |
|---|---|---|---|---|
| Raspberry Pi 4 Model B (8 GB) | Raspberry Pi OS Lite 64-bit (Debian 13), kernel 6.18, not `PREEMPT_RT` | Built-in Ethernet (`bcmgenet`) | Dec 8: `sleep` mode, music and test signal | MTU 1500, no hardware timestamps (software stamps used) |
| Raspberry Pi 4 Model B | same | Built-in Wi-Fi (`wlan0`) | Dec 8: plays, experimental | See Wi-Fi above |

**Reference receiver** (design target, not yet tested): a CM4/CM5 carrier or small x86 PC with an Intel i210 (`igb`) or i226 (`igc`) on PCIe, `PREEMPT_RT` kernel, isolated core: jumbo frames, interrupt-coalescing control and hardware receive timestamps. Raspberry Pi 5 built-in Ethernet: jumbo frames and timestamps unconfirmed.

## DACs

| DAC | Connection | Formats offered | Tested |
|---|---|---|---|
| Schiit Unison Modius E | USB, asynchronous | S16_LE, S24_3LE, S32_LE at 44.1–192 kHz | Dec 8: 16-bit/44.1 kHz music; 24-bit/192 kHz files bit-perfect from the Mac |
| Questyle M18i Max | USB | 32 device formats via the Mac | Dec 8: music from Mac apps |
| Eitr 2 | USB | 18 formats | Dec 8: 96 kHz from Mac apps over Wi-Fi |
| Raspberry Pi 4 headphone jack (bcm2835) | built-in | S16_LE at 44.1–192 kHz | Dec 8: ALSA output, underrun recovery, `--verify` pass |

**USB DACs in general:** most present 24-bit audio as `S32_LE` and some have no 16-bit mode; the sender converts to whatever the DAC lists, losslessly. Check `/proc/asound/card*/stream0` for what a DAC accepts. On asynchronous USB DACs the level reads a few ms low (frames in USB transit aren't counted); harmless, to be fixed with the clock tuning (M4).

**S/PDIF and coaxial outputs** (HiFiBerry Digi, Digi2 Pro and similar HATs, or a USB-to-S/PDIF converter): the receiver plays to the output, and the DAC on the other end of the cable sets nothing and can't be seen, because S/PDIF only carries audio one way. Linux, `eta-tui` and the sender show the output's own name (`snd_rpi_hifiberry_digi`, for example), and the formats are the output's, not the DAC's. `eta-setup` asks for the DAC's name and writes it as `dac_label` in `/etc/eta-rx.conf`, so senders show that instead. A HAT with an ID chip loads its overlay by itself, so `dtoverlay=` and `dtparam=i2s` lines in `config.txt` change nothing for it.

**Not usable as a sender or receiver:** Linux on a Chromebook (Crostini), WSL, and virtual machines or containers on a NAT network. ETA's packets (raw Ethernet, or link-local IPv6 UDP) only travel on the local network, and these sit on a private network behind their host; Crostini also can't load the loopback driver a Linux sender needs. A VM works with a bridged adapter, and a container with the host's network. `eta-setup` stops with this explanation.
