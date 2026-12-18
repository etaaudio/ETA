# ETA (ETA)

*   **Author:** etaaudio
*   **Status:** Proposed (revision 3)
*   **Date:** 2026-12-02

**Revision history.**

*   **2026-12-03:** `docs/SPEC.md` (wire spec, version 1) approved by the owner. The M1 gate is met.
*   **Revision 3** applies the re-check findings in `re_review_report.md`:
    *   Two blockers fixed: the XPC identity check, and the first-run pairing loop.
    *   Retuned clock gains that meet the ±300 ppm goal.
    *   The wire format now matches what the DAC accepts, because most USB DACs take only `S32_LE`.
    *   No system calls on the receiver's real-time core.
    *   Corrected BPF and audio work interval usage.
    *   Defined stream-start positions.
    *   Complete build and install commands.
*   **Revision 2** applied the first EGM review and the owner decisions:
    *   Redbook first, DSD optional.
    *   Stereo only.
    *   Real-time Linux receiver.
    *   Mac raw-Ethernet path chosen by measurement.
*   **Earlier revisions** are kept as `eta_design.rev1.md` and `.rev2.md`.

**Owner decisions in force:**

1.  **Redbook (16-bit/44.1 kHz) is the main use; DSD is optional.** DSD1024 is dropped if Milestone 0 finds no Mac player that can send it.
2.  **Stereo only** in v1.
3.  **Cycle consistency is the top priority** and covers the cable and the receiver. The receiver runs a real-time Linux kernel with throttling off.
4.  **Open protocol, Apple Silicon Macs only.**

--------------------------------------------------------------------------------

## Overview

ETA (ETA) is an open protocol and two programs that let an Apple Silicon Mac play audio from any app to a USB DAC (digital-to-analog converter) attached to a small Linux computer, over one direct Ethernet cable.

*   **On the Mac:** ETA adds a sound output device that appears in System Settings > Sound. Any app can play to it.
*   **On the Linux box:** a receiver program, `eta-rx`, writes the audio to the DAC through ALSA, the Linux kernel's audio interface. The box runs AudioLinux on a Raspberry Pi Compute Module or a small x86 PC.
*   **Bit-perfect:** in exclusive ("hog") mode, the sample values the app produces reach the DAC unchanged.
*   **Clock:** the DAC's own crystal sets the playback speed, and the Mac follows it. Nothing is resampled.
*   **Steady cycles:** packets leave the Mac every 0.5 ms, with the same number of packets in every cycle. With standard 1500-byte Ethernet frames, that is one packet per cycle for every PCM rate up to 352.8 kHz, including Redbook. The receiver works on the same 0.5 ms cycle.

The protocol is open: the spec is licensed CC BY 4.0, the code MIT. There is no license fee and no NDA.

**Predecessor documents:**

*   [concepts_brief.md](../../concepts_brief.md): superseded where it differs from this design.
*   [protocol_research.md](../../protocol_research.md): survey of Diretta, RAAT, NAA, DLNA, Dante and AES67.

### Milestones referred to in this document

*   **Milestone 0 (M0):** feasibility tests that settle the Open Questions before product code is written. M0 can start now.
*   **M1–M8:** build milestones, listed in Detailed Implementation Plan → Milestone order.

### Glossary

| Term | Meaning |
|---|---|
| **Audio frame** | One sample for every channel. For native DSD, one 32-bit DSD word per channel. |
| **ALSA** | The Linux kernel audio interface. `hw:` devices pass samples to the hardware with no conversion. |
| **AudioServerPlugIn** | A macOS sound driver that runs in user space inside an Apple audio host process, not in the kernel. |
| **BPF** | Berkeley Packet Filter. On macOS, `/dev/bpf*` lets a root process send and receive raw Ethernet frames. |
| **Cycle** | The fixed 500 µs period on which ETA sends and processes audio. |
| **DAC** | Digital-to-analog converter. |
| **DoP** | DSD over PCM: DSD bits carried inside 24-bit PCM samples, tagged with alternating `0x05`/`0xFA` marker bytes. |
| **DSD, DSD64…DSD1024** | Direct Stream Digital, a 1-bit audio format. DSD64 is 2.8224 MHz per channel; each step doubles it, so DSD1024 ("16×") is 45.1584 MHz. |
| **EtherType** | The 2-byte field in an Ethernet frame header that says which protocol is inside. |
| **Fair server** | A Linux scheduler mechanism (kernel 6.12 and later) that reserves a little time on each core for normal tasks, even when a real-time thread is running there. |
| **HAL** | The macOS Core Audio hardware abstraction layer, which runs AudioServerPlugIns. |
| **Hog mode** | An app taking exclusive control of a macOS audio device, so macOS does no mixing. |
| **Interface MTU** | The largest payload the network interface sends in one Ethernet frame: 1500 standard, up to 9000 with jumbo frames. |
| **Isolated core** | A CPU core Linux is told at boot not to schedule ordinary work on (`isolcpus`), not to run its periodic timer on (`nohz_full`), and not to run RCU callbacks on (`rcu_nocbs`). RCU is a kernel mechanism that defers some cleanup work to every core. |
| **Jumbo frames** | Ethernet frames carrying more than 1500 bytes of payload, here up to 9000. |
| **`max_packet`** | The largest ETA packet (ETA header plus samples, excluding Ethernet headers) agreed for a stream. At most 8,960 bytes. |
| **ppm / ppb** | Parts per million / billion. A 44.1 kHz clock running 50 ppm fast produces 44,102.2 samples per second. |
| **PI controller** | Proportional-integral feedback loop: the correction is a gain times the current error plus a gain times the accumulated error. |
| **Redbook** | CD audio: 16-bit, 44.1 kHz, stereo. |
| **`S16_LE`, `S24_3LE`, `S24_LE`, `S32_LE`** | ALSA PCM formats: 16-bit in 2 bytes; 24-bit packed in 3 bytes; 24-bit low-aligned in 4 bytes; 32-bit in 4 bytes. Most USB DACs present 24-bit audio as `S32_LE`, with the 24 bits in the top three bytes. |
| **Sample payload** | `max_packet` − 24 (the ETA audio header). |
| **Sample position** | A 64-bit count of audio frames since the stream opened. Every audio packet carries the position of its first frame. |
| **Stream generation** | A 16-bit number `etad` changes every time it opens a stream, so stale packets can be recognised and dropped. |
| **TLV** | Tag-length-value: an extensible field encoding used in control messages. |
| **UAC2** | USB Audio Class 2, the standard most USB DACs use. In asynchronous mode the DAC sets the pace. |

## The Problem

Listeners who want the DAC electrically isolated from the computer often feed it from a dedicated small Linux box connected by Ethernet. Ethernet's transformers block ground loops, the cable can be long, and the box next to the DAC does nothing but play audio.

On a Mac today, every way to do this gives up something:

1.  **Locked to one player app.** RoonBridge (RAAT, Roon's protocol), HQPlayer + NAA (its network audio adapter), squeezelite (Logitech Media Server) and UPnP renderers all work, but only their own player can use the link. Apple Music, browsers and video apps cannot. **If one player is enough for a listener, that player's own link is the better choice.**
2.  **Closed and licensed.** Diretta's macOS CoreAudio driver (preview, November 2026) is system-wide, but it is commercial, shared only under NDA, and bans reverse engineering.
3.  **Built for studios.** AES67 (Merging VAD on the Mac, aes67-linux-daemon on Linux) is open and system-wide. But it needs:
    *   PTP (Precision Time Protocol, a network-wide clock)
    *   a Linux kernel module
    *   session files

    It is centered on 48 kHz and has no DSD.
4.  **Not bit-perfect.** AirPlay (shairport-sync) resamples to the receiver's clock and is limited to 16-bit/44.1 kHz.

**Proposed solution:** a protocol for exactly one sender and one receiver on one cable.

*   The Linux receiver reports how far the DAC has played.
*   The Mac's virtual sound device adjusts its clock to match, so apps produce samples at the DAC's actual rate and nothing is resampled.
*   Packets go out on a fixed 0.5 ms cycle as raw Ethernet frames with a small header and no IP.

**What this does not fix.** A USB cable straight from the Mac to the DAC is already bit-perfect, and ETA does not claim better sound than USB. Its value is the combination none of the options above offers: system-wide, open, bit-perfect and DAC-clocked, over an isolated Ethernet link.

## Goals

Goals are in priority order. When two goals conflict, the higher one wins.

1.  **Steady cycles (top priority), on the cable and in the receiver.**
    *   **What it means:** the network and the receiver do the same small amount of work on the same 500 µs rhythm, so activity on the box next to the DAC is regular, with no bursts.
    *   **On the cable:** every cycle carries the same number of packets for a given format. Only the number of audio frames inside varies, by at most two (one from rounding, one from wake-up timing).
    *   **In the receiver:** `eta-rx` writes to ALSA once per cycle.
    *   **Beyond ETA's control:** the USB transfer timing to the DAC is set by the Linux USB audio driver and the DAC.
    *   **Targets, measured over 8 hours on the reference hardware** (first estimates; M0 confirms or revises them):
        *   **Arrival spacing:** 99.9% of spacings fall within 500 ± 50 µs, measured by the receiver network chip's hardware receive timestamps.
        *   **ALSA write spacing:** 99.9% fall within 500 ± 50 µs. This is measured on the receiver loop's own clock, so it shows the loop's regularity, not the DAC's.
        *   **Missing cycles:** zero. A missing cycle is a gap in packet sequence numbers outside stream start and format changes.
2.  **Low CPU per packet.**
    *   No system call per received packet; the kernel packet ring is shared memory.
    *   No sample conversion on the receiver at all: the Mac sends samples already in the exact ALSA format the DAC accepts.
    *   The receiver's polling core runs at 100% by design (Goal 1 ranks higher). The CPU limit in Goal 8 applies to the other cores.
3.  **System-wide output.** A macOS output device any CoreAudio app can select. Apple Silicon only. Stereo only.
4.  **Bit-perfect PCM.** With an integer physical format and the volume at 100%, sample values reach the DAC unchanged, whether the player writes integers or float (the HAL's float-to-integer conversion is exact for 16- and 24-bit samples). Padding a sample with zero bits to fit the DAC's container (for example, 16-bit into `S32_LE`) counts as unchanged. This is verified by a test signal played through a real player.
    *   **Primary:** 16-bit/44.1 kHz.
    *   **Also:** 16- and 24-bit at 48, 88.2, 96, 176.4, 192, 352.8, 384, 705.6, 768 and 1,411.2 kHz (32× 44.1), as far as the DAC accepts them.
    *   **Best effort:** 32-bit integer. Through float it keeps 24 bits; the low 8 bits are exact only when the player writes integers itself.
5.  **DSD (optional feature).**
    *   **Native DSD:** where the DAC supports native DSD in Linux at a rate, `etad` removes the DoP markers and sends native DSD in the DAC's layout.
    *   **DoP-only DACs:** DoP passes through as ordinary PCM.
    *   **DSD1024:** in scope only if M0 shows a Mac player can send it.
6.  **DAC-owned clock.** No resampling anywhere. The buffer level stays within ±10 ms of its 50 ms target, with zero gaps:
    *   in an 8-hour test with the DAC up to ±300 ppm off nominal
    *   from the first session with that DAC
7.  **Open, versioned wire spec.** `docs/SPEC.md`, approved before any M1 protocol code. Version mismatches are detected and reported, never silently misread.
8.  **Small receiver.** `eta-rx` is plain C using only libc and ALSA, under 2,500 non-blank, non-comment lines as counted by `cloc`. Outside its polling core it uses under 5% of one core at 192 kHz on the reference hardware.
9.  **Measurable.** Both ends keep counters and histograms. `eta status` on the Mac and `eta-rx --status` on Linux show:
    *   gaps, underruns and late packets
    *   arrival spacing and ALSA write spacing
    *   clock offset (ppm) and buffer level
    *   format and `max_packet`
    *   whether the stream is bit-perfect
10. **Installable.** A signed, notarized macOS `.pkg`. Install, upgrade and uninstall leave no stray files, launchd jobs, drivers or installer receipts. The receiver is a systemd service plus a tuning script.

## Non-Goals

*   Any claim that ETA sounds better than USB or any other link.
*   More than two channels.
*   More than one receiver, multi-room sync, multicast audio, or routing through switches or routers (switches are untested, not blocked).
*   Authentication or encryption. The link is one cable inside a home.
*   Compatibility with Diretta, or use of its name, formats or software.
*   Intel Macs, and Windows or Linux senders beyond the Linux test sender used for development.
*   DSD2048, and PCM above 768 kHz other than 1,411.2 kHz.
*   Retransmission of lost packets in v1 (a message type is reserved).
*   Recording (input) devices.
*   Low latency. End-to-end latency is about 50 ms plus the Mac's own audio buffer, chosen for reliability. macOS is told the value so video stays in sync.
*   Volume control on the device. Volume stays in the app or the DAC so samples stay unchanged.
*   Meeting the Goal 1 targets on hardware that can't. These setups work but are not held to the targets:
    *   a receiver with a USB Ethernet adapter
    *   a receiver without an isolated core

## Open Questions

Most of these are answered by Milestone 0. Each says what changes if the answer is no.

*   **Mac raw-Ethernet path.** Does BPF from `etad` send 2,000 packets per second within the Goal 1 spacing, with frames up to the interface MTU, and does `BIOCSETIF` re-bind work after privileges are dropped?
    *   **If BPF fails:** `NWEthernetChannel`, which needs Apple's custom-protocol entitlement and app-bundle packaging.
    *   **If both fail:** IPv6 link-local UDP, which is spec only until then.
*   **Mac send timing.** Can a time-constraint thread in a self-created audio work interval hit 500 ± 50 µs while the Mac runs UI, video and other audio?
*   **CoreAudio clock following.** Does the HAL accept timestamps implying a rate drifting up to ±500 ppm and changing up to 20 ppm/s, without IO overloads? Which `ClockAlgorithm` works best?
    *   **If 20 ppm/s is too fast:** the slew limit drops to what passes. Goal 6 then holds from the second session with a DAC, using the saved offset (see Clock following), rather than from the first.
*   **Which Apple process hosts the plug-in.** Is it `coreaudiod` or a separate sandboxed Core Audio driver helper, what is its code-signing identifier, and can it look up `etad`'s Mach service? The XPC identity check is written against this identifier.
*   **Device kept alive during faults.** While the cable is unplugged and the device stays "alive," do players keep playing silence without error?
*   **Receiver real-time setup.** With a `PREEMPT_RT` kernel, throttling off and the polling core isolated, does an 8-hour run show none of the following?
    *   RCU stall warnings
    *   kernel-thread backlog on the polling core
    *   arrival gaps over 1 ms
    *   thermal throttling

    The run covers fair-server runtime 0 and a small nonzero value.
*   **DSD player path (DSD feature only).** Do named players (HQPlayer, Audirvana) open a CoreAudio device at 1,411.2 kHz and 2,822.4 kHz and send DoP? Does `snd-usb-audio` accept the DAC's native DSD at those rates? If not, v1's DSD stops at the highest rate that works.
*   **Reference receiver board.** Does AudioLinux run a `PREEMPT_RT` kernel, with debugfs available, on a Compute Module 4/5 carrier with an Intel i210 or i226 network chip and working hardware receive timestamps?
*   **EtherType registration route (before 1.0).** Either an IEEE Registration Authority EtherType, or the OUI-extended EtherType `0x88B7` with a project OUI. Cost unknown. `0x88B5` (IEEE local experimental) is used until then.

## Critical User Journeys (CUJs)

### CUJ 1: First-time setup

*   **Given**: an Apple Silicon Mac and a Linux box running AudioLinux with a USB DAC, joined by one Ethernet cable. On a Mac with one Ethernet port, the Mac's own internet connection moves to Wi-Fi.
*   **When**: the user runs the receiver setup script on the Linux box and reboots it, then installs the ETA `.pkg` on the Mac.
*   **Then**:
    *   Within 5 seconds of both being up, a device named `<receiver name> : <DAC name>` appears in System Settings > Sound and stays there with no app playing.
    *   Redbook needs no IP address, DHCP server or manual network setup.
    *   For one packet per cycle above 352.8 kHz, or for DSD512 and up, the Mac's MTU is set to 9000 in System Settings, once.

### CUJ 2: Redbook bit-perfect playback

*   **Given**: CUJ 1 is complete. Audirvana (or Roon) has the ETA device selected with exclusive mode on. The DAC accepts only `S32_LE`.
*   **When**: the user plays a 16-bit/44.1 kHz FLAC file.
*   **Then**:
    *   The DAC locks to 44.1 kHz.
    *   `eta status` shows `bit-perfect: yes`, `format: S16 → S32_LE 44100 2ch`, `max_packet: 1500`, `packets/cycle: 1` and zero gaps.
    *   `eta-rx --status` shows arrival and ALSA write spacing within 500 ± 50 µs.

### CUJ 3: Playback from a non-exclusive app

*   **Given**: the ETA device is the system output.
*   **When**: the user plays music in Apple Music, which does not take hog mode.
*   **Then**: audio plays through macOS's mixer, and system sounds play through the same device. `eta status` shows `bit-perfect: no`.

### CUJ 4: DSD playback (optional feature)

*   **Given**: a player outputs DSD256 as DoP in exclusive mode. The DAC supports native DSD256 in ALSA.
*   **When**: the user plays a DSD256 track.
*   **Then**:
    *   The Mac device runs at 705.6 kHz.
    *   `etad` detects the markers before sending any of that audio, removes them, and opens the stream as native DSD: 352,800 words/s, at most 1,424 bytes per cycle, one packet at `max_packet` 1500.
    *   `eta-rx` writes it to ALSA unchanged, and the DAC shows DSD256.
    *   At each switch between PCM and DSD, ETA sends at least 50 ms of format-correct silence.

### CUJ 5: Cable unplugged and reconnected

*   **Given**: playback is running.
*   **When**: the user unplugs the cable for 10 seconds, then plugs it back in.
*   **Then**:
    *   Within 500 ms the output goes silent. The device stays alive and selected, and the player shows no error.
    *   Audio resumes within 2 seconds of reconnecting. Both ends count the outage.
    *   If the receiver stays unreachable for more than 60 seconds, the device is marked unavailable.

### CUJ 6: Long listening session

*   **Given**: a DAC whose crystal runs 80 ppm fast relative to the Mac, used with ETA for the first time.
*   **When**: the user plays music for 8 hours.
*   **Then**:
    *   Zero gaps and zero underruns.
    *   The buffer level stays within ±10 ms of 50 ms throughout; the predicted peak error is about 2 ms.
    *   The clock offset settles near +80 ppm within about 5 minutes and is saved for the next session.
    *   **Measured in `test_clock` (2026-12-04):** peak level error 1.9 ms at ±80 ppm and 6.9 ms at ±300 ppm; the offset estimate settles within ±2 ppm in 280–345 s. Starting from a saved offset, the peak is 0.1 ms.

### CUJ 7: Developer verifies the link

*   **Given**: test files generated by `eta-mkfile`. Each starts with a sync preamble that identifies the seed and start index.
*   **When**: a player plays them in exclusive mode through the ETA device, and `eta-rx --verify` runs on the receiver.
*   **Then**:
    *   `eta-rx` skips leading silence, locks onto the preamble, and checks every following sample against the expected signal.
    *   It reports zero mismatches and exits 0.
    *   On a mismatch it prints the sequence number, sample position, and expected and received bytes, and exits 1.

### CUJ 8: MacBook with a USB Ethernet adapter

*   **Given**: a MacBook Air with a USB Realtek RTL8156 adapter, which Apple's driver limits to MTU 1500.
*   **When**: the user plays Redbook, then 352.8 kHz, then 768 kHz.
*   **Then**:
    *   Redbook and 352.8 kHz run at one packet per cycle.
    *   768 kHz runs at a fixed 3 packets per cycle.
    *   All three are bit-perfect.

## Technical Plan (Architecture)

### Components

```text
 Mac (Apple Silicon)                                       Linux box (AudioLinux, PREEMPT_RT)
┌──────────────────────────────────────────────┐          ┌───────────────────────────────────┐
│ App (Audirvana, Roon, Music, browser...)     │          │ eta-rx                            │
│        │ CoreAudio                           │          │  polling thread (isolated core,   │
│        ▼                                     │          │  SCHED_FIFO, never sleeps):       │
│ ETA.driver (in an Apple audio host)    │          │   ├ reads kernel packet ring      │
│   timeline anchor; copies samples            │          │   ├ receive ring (by position)    │
│        │                                     │          │   └ one ALSA mmap write per cycle │
│        ▼                                     │          │  helper thread (housekeeping core)│
│ Shared memory: header + caps + sample ring   │          │   ├ STATUS, CAPS, PROBE_OK        │
│        │                     ▲ rate offset   │          │   ├ ALSA open/reopen, hot-plug    │
│        ▼                     │               │ Ethernet │   └ status socket                 │
│ etad (launchd daemon)                        │ (direct) │                                   │
│   ├ sender thread: 500 µs cycle ─────────────┼──────────┼──► audio packets                  │
│   ├ control: discovery, PROBE, OPEN ◄────────┼──────────┼─── CAPS, STATUS, ERROR            │
│   └ clock controller (PI)                    │          │        ALSA hw: ──► USB ──► DAC   │
│ eta (CLI)                                    │          │ eta-tune (runs at service start)  │
└──────────────────────────────────────────────┘          └───────────────────────────────────┘
```

| Component | Runs where | Job |
|---|---|---|
| `ETA.driver` | Inside an Apple Core Audio host process | Presents the output device and copies app audio into shared memory. Spaces its timestamps by the rate offset `etad` writes, and publishes the resulting timeline anchor. Does no networking. |
| `etad` | launchd daemon on the Mac. Starts as root, then runs as user `_eta` | Finds and pairs the receiver, and publishes its capabilities to the plug-in. Converts samples to the DAC's format, sends one cycle of packets every 500 µs, and runs the clock loop. |
| `eta` | Mac command line | Status, histograms, pairing reset, and playing test signals or WAV/DSF/DFF files directly. |
| `eta-rx` | systemd service on Linux | Two threads. The polling thread moves samples from the kernel packet ring to ALSA. The helper thread does all control messaging and ALSA setup. |
| `eta-tune` | Linux script, run at service start | Applies the real-time and network-chip settings. |
| `eta-send` | Linux command line (development) | Test sender, so the protocol and receiver can be tested without a Mac. |
| `eta-mkfile` | Command line on both | Writes test-signal WAV and DSF files with a sync preamble. |

**Why two processes on the Mac.**

*   **The audio callback must never wait.** The plug-in's callback must not make network calls, take locks or allocate memory; a stall there causes dropouts in every app.
*   **The plug-in can't open the network.** Raw Ethernet needs root (BPF) or an entitlement the plug-in's Apple host can't carry.
*   **So the work is split.** The plug-in only moves bytes into shared memory, and `etad` does everything else. If `etad` crashes, macOS audio keeps running and launchd restarts it.

### Timeline: one clock shared by the plug-in and `etad`

**Goal:** apps produce samples at exactly the DAC's rate, and `etad` reads them on the same timeline, so the Mac's shared ring never drifts.

**The plug-in owns the timeline.**

*   **How macOS learns the rate:** the plug-in reports timestamp pairs through `GetZeroTimeStamp`. Each pair says "sample *X* happened at host time *T*," once per lap of the ring (`kAudioDevicePropertyZeroTimeStampPeriod` = ring length in frames).
*   **No number grows with time:** each lap is built from the previous one:

    ```text
    ticks_per_lap(k) = nominal_ticks_per_lap × 10⁹ ÷ (10⁹ + ppb)    (integer; remainder carried to the next lap)
    host(k)          = host(k−1) + ticks_per_lap(k)
    sample(k)        = sample(k−1) + ring_frames
    ```

*   **When the rate offset takes effect:** `ppb` is the plug-in's current rate offset, read once per lap. When it starts or reconnects, the plug-in moves its offset toward the value in shared memory at no more than the slew limit (20 ppm/s), never in one step.
*   **The anchor:** after each lap the plug-in publishes `sample(k)`, `host(k)` and the `ppb` it used in shared memory, under a sequence counter. Readers retry if the counter changed during the read.
*   **The reported rate never changes:** the nominal sample rate stays fixed (exactly 44,100, for example). Only the timestamp spacing moves.

**`etad` reads on the same timeline.** Each cycle the sender thread does this:

1.  Read the anchor (retrying on a sequence change).
2.  Read `now`.
3.  Compute, with signed 128-bit arithmetic:

    ```text
    frames_per_tick = frame_rate × (10⁹ + anchor.ppb) ÷ 10⁹ × (timebase_numer ÷ timebase_denom) ÷ 10⁹
    target_pos      = anchor.sample + (now − anchor.host) × frames_per_tick
    due             = target_pos − read_pos
    ```

Why this is safe:

*   `now − anchor.host` is under one lap (250 ms), so nothing overflows however long the stream runs.
*   The HAL writes output at least its safety offset ahead of play time, and the safety offset is one cycle. So samples up to `target_pos` are always already in the ring.
*   The Mac ring level (`write_pos − read_pos`) stays near the HAL's write-ahead. It is reported as a diagnostic.

**At stream open:**

*   `etad` sets `read_pos = target_pos` and records `stream_base = read_pos` in shared memory.
*   Wire sample position = Mac ring position − `stream_base`, so the first frame sent is position 0.

**On a format change:**

*   The plug-in resets its timeline at its next IO start (new `sample(0)` and `host(0)`) and increments `format_epoch`.
*   `etad` closes the stream and opens a new one, with a fresh `read_pos` and `stream_base`.

**Mac ring overrun:**

*   **When it happens:** `etad` falls so far behind that `target_pos − read_pos` exceeds the ring length minus the write-ahead.
*   **What `etad` does:** jumps `read_pos` forward to `target_pos` and counts a gap. The wire position jumps by the same amount, so the receiver fills silence.

### Clock following: the control loop

**What is controlled.** One number, the **buffer level**, as a signed value in milliseconds:

```text
level = (sender_pos − played_pos) ÷ frame_rate
```

*   **`sender_pos`:** the wire position just past the last frame `etad` sent.
*   **`played_pos`:** the wire position of the next frame the DAC will play. The receiver computes it as `committed_pos − snd_pcm delay`, where `committed_pos` is the position just past the last frame written to ALSA.
*   **Why it stays correct:** the receive ring is addressed by wire position, and silence fill advances positions like real audio. So the level stays correct across lost packets, late drops and underruns.
*   **What it covers:** frames in flight, in the receive ring and in the ALSA buffer.

**Target:** 50 ms, of which about 20 ms is queued in ALSA and the rest is in the receive ring.

**Control law.** `etad` applies it once per STATUS, 10 times per second:

```text
error_ms        = level_ms − 50                         (average of the last 10 STATUS = 1 second)
correction_ppm  = Kp × error_ms + Ki × ∫ error_ms dt
rate_offset_ppb = −correction_ppm × 1000                (negative: a too-full buffer slows the Mac)
```

**Gains:** `Kp = 28 ppm per ms` and `Ki = 0.4 ppm per (ms·s)`.

*   **Why these:**
    *   The buffer level changes by 10⁻³ ms per second for each ppm of rate difference.
    *   These gains give the loop a natural frequency of 0.02 rad/s and damping of 0.7.
    *   The peak level error is about 0.023 ms per ppm of DAC offset: 1.8 ms at 80 ppm, 6.9 ms at 300 ppm. That is inside ±10 ms across Goal 6's range.
    *   The offset estimate settles in about 5 minutes.
*   **Slew limit:**
    *   The controller's first response is 0.028 ppm/s per ppm of offset. A 20 ppm/s slew limit therefore stays out of the way up to about 700 ppm, beyond the ±500 ppm cap.
    *   M0(b) checks that the HAL accepts 20 ppm/s.
*   **Measurement noise:** `test_clock` checks that it doesn't make the offset jitter by more than the slew limit allows.
    *   **Measured:** with ±1 ms of noise on the played position, the applied offset wanders about ±20 ppm around the DAC's rate, through the proportional term. The level still holds within ±0.1 ms, and the offset estimate (the integral) stays within ±2 ppm. M4 measures the real noise of `snd_pcm_delay`; if the wander matters, a longer level average is the first fix.

**Limits:** the offset is capped at ±500 ppm and changes by at most 20 ppm per second.

**Saved offset:**

*   When a stream closes after settling, `etad` saves the offset and integral to `state/clock-<DAC name>`.
*   At the next start with that DAC, and after a `etad` restart, the controller starts from the saved values instead of zero. Repeat sessions then start near zero error.

**Startup:** integration begins when the first STATUS shows ALSA running.

**Pauses:**

| Event | What the loop does |
|---|---|
| 500 ms without a STATUS | The offset and integral freeze |
| Receiver underrun | Integration pauses until the level is back within ±20 ms. The integral is kept, because it holds the DAC's offset. The 1 s level average restarts, so readings from before the underrun can't end the pause early. |
| Sender underrun (the app was late, not the clock) | Same as receiver underrun |

**Latency reported to macOS:**

*   `kAudioDevicePropertyLatency` = 50 ms, the level target. It covers network, receive ring and ALSA.
*   `kAudioDevicePropertySafetyOffset` = one cycle. It covers `etad` reading up to the current timeline position.

### Pacing: the 500 µs cycle

**Why 500 µs:**

*   **DSD1024 fits:** at 500 µs, native DSD1024 (at most 5,656 bytes per cycle) fits one 8,960-byte packet with room to spare.
*   **Redbook stays small:** its packets stay small and frequent (at most 192 bytes).
*   **It's a round value:** 2,000 cycles per second.
*   **750 µs would also fit DSD1024,** but leaves less margin for wake-up jitter.

**Sender thread (`etad`) setup:**

1.  Set the Mach time-constraint policy. Period, computation and constraint are converted from µs to Mach ticks with `mach_timebase_info`. The computation value includes the spin margin.
2.  Create an audio work interval with `AudioWorkIntervalCreate(name, OS_CLOCK_MACH_ABSOLUTE_TIME, NULL)` (macOS 12+), and join it with `os_workgroup_join`. Keep the join token, and call `os_workgroup_leave` on exit.

**Each cycle:**

1.  Sleep with `mach_wait_until` until shortly before the deadline, then spin to the deadline. The early-wake margin is a compile-time constant set from M0.
2.  Call `os_workgroup_interval_start` with start = now and deadline = now + the compute budget.
3.  Compute `due` from the timeline.
4.  Read `due` frames from the ring and convert them to the stream's wire format (see Sample formats; for native DSD, see DSD).
5.  Split the frames into exactly `packets_per_cycle` packets. Earlier packets take the extra frame. Packets can carry zero frames.
6.  Write the headers into preallocated buffers and send the packets back to back.
7.  Call `os_workgroup_interval_finish`.

**Timing rules:**

*   **Deadlines:** `start + n × 500 µs`, so timing errors never accumulate.
*   **Late cycles:** if the thread wakes more than one cycle late, it sends one cycle's packets carrying all frames due, up to packet capacity. It skips the missed deadlines and counts a late cycle. It never sends a burst of cycles.
*   **Sender underrun:** if the ring holds fewer frames than due, the thread still sends `packets_per_cycle` packets and counts a sender underrun. The wire position does not skip, so the stream runs late and the receiver sees it as a lower buffer level.

**Packets per cycle** are fixed when a stream opens:

```text
packets_per_cycle = ceil(max_due × bytes_per_frame ÷ sample_payload)
max_due           = frames due in one cycle at +500 ppm, rounded up, plus 1 for wake-up jitter
```

| Wire format (stereo) | Max bytes per cycle | Packets at `max_packet` 1500 (payload 1,476) | Packets at `max_packet` 8,960 (payload 8,936) |
|---|---|---|---|
| **Redbook as `S16_LE`** | **96** | **1** | **1** |
| **Redbook as `S32_LE`** (most USB DACs) | **192** | **1** | **1** |
| 96 kHz, `S32_LE` | 400 | 1 | 1 |
| 192 kHz, `S24_3LE` | 588 | 1 | 1 |
| 192 kHz, `S32_LE` | 784 | 1 | 1 |
| 352.8 kHz, `S32_LE` | 1,424 | 1 | 1 |
| 384 kHz, `S32_LE` | 1,552 | 2 | 1 |
| 768 kHz, `S32_LE` | 3,088 | 3 | 1 |
| Native DSD256 | 1,424 | 1 | 1 |
| Native DSD512 | 2,832 | 2 | 1 |
| Native DSD1024 | 5,656 | 4 | 1 |

### Transport

**Default:** raw Ethernet frames with EtherType `0x88B5`, no IP.

**Addressing:**

*   HELLO is sent to the Ethernet broadcast address on each candidate interface.
*   Every other message goes to the peer's MAC address, learned from the message it answers.
*   Ethernet pads frames shorter than 60 bytes, so receivers find a packet's real length from its header: frame count × bytes per frame for audio, the length field for control.

**Mac sending path, chosen by M0:**

*   **BPF (preferred).** At start, as root, `etad` opens two `/dev/bpf*` descriptors per wired interface: one to send, one to receive. On each:
    1.  `BIOCSBLEN` (before attaching)
    2.  `BIOCSETIF`
    3.  `BIOCIMMEDIATE`
    4.  `BIOCSHDRCMPLT` (send side)
    5.  `BIOCSSEESENT 0` (receive side, so `etad` doesn't read its own packets)
    6.  `BIOCSETF` with a filter matching EtherType `0x88B5`; after pairing, the receive filter is narrowed to the peer's MAC

    Then it drops privileges to user `_eta`. The descriptors are kept for the life of the process, including across sleep.

    *   **Sending:** one synchronous `write()` per packet.
    *   **Receiving:** a dispatch read source, with reads of exactly the `BIOCSBLEN` size.
    *   **If an interface disappears** (adapter unplugged), `etad` exits and launchd restarts it as root. That also covers adapters plugged in later.
    *   **Risk:** Apple has not committed to keeping BPF.
*   **`NWEthernetChannel` (second choice).** Needs the `com.apple.developer.networking.custom-protocol` entitlement, which needs Apple's approval and a provisioning profile, and so an app-bundle wrapper. Sends are asynchronous `dispatch_data_t` objects from a preallocated pool, each returned by its completion handler.

**Receiver:**

*   An `AF_PACKET` socket with a `TPACKET_V2` memory-mapped ring.
*   The kernel writes each packet into a slot that `eta-rx` reads without system calls.
*   V2 (one slot per packet) is used rather than V3, because V3 hands packets over only when a block fills or times out.

**UDP binding (SPEC 2.5, revision 1.1):** IPv6 link-local UDP on port 47111, now a normative optional binding. Built in M1 after the owner chose it for the Windows sender (no capture driver needed) and Wi-Fi: `eta-rx` listens on it next to raw Ethernet (UDP reads are syscalls, so the UDP path is not held to Goal 1), and `eta-send --udp` speaks it (`net_tx_udp.c`, POSIX; a Winsock twin for Windows). `max_packet` subtracts 48 bytes of IP and UDP headers from the MTU, and pairing follows the link-local address.

**`max_packet` agreement:**

1.  Each end reads its interface MTU (`SIOCGIFMTU`).
2.  The receiver reports its maximum in CAPS.
3.  The sender proposes the smaller of the two, capped at 8,960, and sends one PROBE padded to that size.
4.  If no PROBE_OK arrives after 3 tries 200 ms apart, the sender falls back to 1500 and records why.

**Other traffic:** a direct cable also carries macOS's own background traffic (IPv6 neighbor discovery, mDNS). It is small and rare, and its effect on arrival spacing is measured in M0.

### Wire format (version 1)

**Byte order:** header fields are little-endian. Samples are in the stream's wire format, which is always an ALSA format the DAC listed in CAPS.

**Audio packet header (24 bytes):**

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | magic: bytes `0x57 0x46` ("WF") |
| 2 | 1 | version = 1 |
| 3 | 1 | type = `0x01` (audio) |
| 4 | 2 | stream generation |
| 6 | 2 | audio frame count in this packet (may be 0) |
| 8 | 4 | sequence number: 0 at each OPEN, +1 per packet, wraps at 2³² |
| 12 | 4 | flags: bit 0 = first packet of its cycle; others 0 |
| 16 | 8 | wire position of the first frame (0 at OPEN). A zero-frame packet carries the position of the next frame. |
| 24 | … | samples |

**Control packet:** an 8-byte header, then TLVs. The header holds magic, version, type, the sender's own 2-byte session epoch and a 2-byte payload length.

**Messages:**

| Type | Name | From | Purpose |
|---|---|---|---|
| `0x10` | HELLO | sender | Find or re-find a receiver. Lists supported protocol versions. |
| `0x11` | CAPS | receiver | Receiver and DAC names, `(format, rate)` pairs the DAC accepts in ALSA, max packet, state |
| `0x12` | OPEN | sender | Start a stream: wire format, wire rate, generation, `max_packet`, packets per cycle |
| `0x13` | OPEN_OK | receiver | Stream opened; ALSA buffer and period chosen |
| `0x14` | CLOSE | sender | Stop the stream |
| `0x15` / `0x16` | PROBE / PROBE_OK | sender / receiver | Confirm a packet size end to end |
| `0x20` | STATUS | receiver | Every 100 ms to the paired sender: state, `played_pos`, ALSA delay, receive-ring level, counters, spacing summaries |
| `0x21` | NACK | receiver | Reserved; not sent in v1 |
| `0x7F` | ERROR | either | Error code and supported versions |

**Decisions the design fixes:**

*   **Stream generation:** `etad` alone sets it, starting from a random value at each `etad` start.
*   **Session epoch:** each side's is random at each process start. A changed epoch tells the other side its peer restarted.

**Everything else goes in `docs/SPEC.md`,** approved before any M1 code. It must contain:

*   the TLV tag table
*   value encodings: UTF-8 strings, the CAPS `(format, rate)` pair layout, the STATUS counter and spacing-summary layout, and how lists longer than 255 bytes repeat a TLV
*   format enum values, flag bits, and error codes with the required response to each
*   the PROBE padding rule, and how a version is chosen from HELLO's list
*   the HELLO broadcast rule and peer addressing
*   the length rule for padded short frames
*   the full sender and receiver state × event tables, with timers, retry counts and idempotency rules
*   sequence and position rules
*   silence values per format
*   one hex example per message

### Connection states

**Pairing happens at first contact:**

1.  An unpaired receiver answers the first HELLO it hears with CAPS.
2.  It pairs with that sender and saves its MAC to `/var/lib/eta-rx/peer`.
3.  From then on it answers only that sender, and sends STATUS to it every 100 ms in every state, whether or not a stream is open.

`etad` saves the receiver's MAC to `state/peer` when it first receives CAPS. `eta pair --reset` (Mac) and `eta-rx --unpair` (Linux) each clear their own side; after both, the next HELLO pairs again.

**`etad` (sender):**

```text
start ──► DISCOVERING ──(CAPS)──► READY ──(IO running, size not yet probed)──► PROBING ──(PROBE_OK or fallback)──► OPENING
READY ──(IO running, size known)──► OPENING ──(OPEN_OK)──► STREAMING
STREAMING ──(format_epoch or DoP mode changed)──► OPENING          (CLOSE, then OPEN with a new generation)
STREAMING ──(IO stopped)──► CLOSING ──(STATUS shows idle)──► READY
READY / PROBING / OPENING / STREAMING / CLOSING ──(no STATUS for 500 ms, after the first STATUS of the session)──► FAULT
FAULT ──(STATUS or CAPS from peer)──► READY
```

*   **Discovery:** starts when `etad` starts. HELLO goes out every 1 s in DISCOVERING and FAULT.
*   **Retries:** OPEN is retried every 200 ms up to 5 times, then FAULT. CLOSE is retried every 200 ms until STATUS shows idle.
*   **Conditions, not events:** in READY, if IO is running, `etad` moves on to OPENING (or PROBING) by itself. So recovering from FAULT resumes a playing stream.
*   **Receiver restart:** a new receiver epoch means the receiver restarted. `etad` goes to READY, and re-opens if IO is running.
*   **DAC unplugged:** an empty CAPS while STREAMING (receiver in NO_DAC) sends `etad` to READY, and the plug-in's grace rule applies.

**`eta-rx` (receiver):** UNPAIRED → IDLE → STREAMING, plus NO_DAC.

| Event | What the receiver does |
|---|---|
| OPEN for its current generation | Answers OPEN_OK again, so retries are harmless |
| OPEN with a new generation while streaming | Empties the receive ring. Reopens ALSA if the format changed. Starts the new stream. |
| CLOSE | Stops accepting audio, lets ALSA play out what is queued (at most about 20 ms), then drops the stream and goes IDLE |
| No packets from the paired sender for 2 s while streaming | Goes IDLE as if closed |
| NO_DAC | Answers HELLO with CAPS listing no formats. The helper thread retries opening the DAC every 1 s. |
| ERROR | Sent for an unsupported version, or an OPEN for a format not in CAPS |

### Plug-in ↔ `etad` contract

**Two Mach services, both listed in the launchd plist:**

*   **`com.etaaudio.etad`, for the plug-in.**
    *   The plug-in finds it through the `AudioServerPlugIn_MachServices` Info.plist key and sends one `attach` message.
    *   `etad` replies with the shared-memory region, created with `mmap(MAP_ANON|MAP_SHARED)` and sent with `xpc_shmem_create`. The plug-in maps it with `xpc_shmem_map` and touches every page once, outside the IO callback.
    *   The listener requires the peer to be Apple's Core Audio host, using `xpc_connection_set_peer_code_signing_requirement` with `anchor apple and identifier "<host identifier>"`. M0(g) supplies the identifier.
    *   This check proves the peer is a Core Audio host, not that it is ETA's driver. That is enough, because the region holds only audio for the device.
*   **`com.etaaudio.etad.cli`, for the `eta` command.**
    *   `status` and `histo_dump` are open to any local user.
    *   `pair_reset` and `play_*` require the peer to be root or an admin. The check uses `xpc_connection_get_euid` and `mbr_check_membership` against the admin group.
    *   No code-signing check is needed, so development builds work unchanged.

All further communication is through shared memory:

| Field | Written by | Purpose |
|---|---|---|
| `magic`, `layout_version` | etad | The plug-in refuses to attach on a mismatch (version skew after an upgrade) |
| `caps_seq`, `caps_generation`, `device_name[64]`, `formats[32]` | etad | What the device shows and offers. Written under the `caps_seq` sequence counter so the plug-in never reads half an update. `etad` also caches the last CAPS on disk, so the device appears at boot before the receiver answers. |
| `link_state` | etad | DISCOVERING / READY / STREAMING / FAULT, mirroring the sender state |
| `daemon_heartbeat` | etad | Incremented every cycle; stale after 200 ms |
| `rate_offset_ppb` | etad | Clock correction (signed 64-bit) |
| `read_pos`, `stream_base` | etad | Frames read; Mac position of wire position 0 |
| `io_running`, `format_epoch`, `format`, `bytes_per_frame`, `ring_frames` | plug-in | IO state and current physical format. The plug-in writes the format fields, then increments `format_epoch`. |
| `bit_perfect` | plug-in | 1 when the current physical format is integer |
| `anchor` (sequence, sample, host, ppb) | plug-in | The timeline, written once per lap |
| `write_pos`, `plugin_heartbeat`, `late_io` | plug-in | Frames written; incremented each IO cycle; count of IO cycles that missed the HAL deadline |
| sample ring | plug-in | 250 ms at the current rate (at least the HAL's largest IO buffer) |

**Layout:**

*   Fields written by different sides sit on separate 128-byte cache lines (Apple Silicon's line size).
*   Positions and heartbeats are 64-bit atomics.
*   The ring is sized for the largest format: 2,822.4 kHz × 8 bytes × 0.25 s ≈ 5.6 MB.

**How caps reach macOS.** The plug-in checks `caps_generation` 4 times per second on a background queue, then:

*   **Name, the device list, `DeviceIsAlive`:** reported with `PropertiesChanged`.
*   **Publishing the device for the first time:** `PropertiesChanged` on the plug-in object for `kAudioPlugInPropertyDeviceList` and `kAudioObjectPropertyOwnedObjects`.
*   **Anything that affects IO** (available or current formats, nominal rate, `ZeroTimeStampPeriod`): requested with `RequestDeviceConfigurationChange` and applied in `PerformDeviceConfigurationChange`.

**Restarts.**

*   **Detection:** when `etad` restarts, the plug-in sees the XPC connection interrupted and the heartbeat stop.
*   **Meanwhile:** it sets its own local "link down" flag, keeps reporting timestamps at its current offset, and discards audio.
*   **Re-attach:** it tries again every 1 s. On success it swaps to the new region with an atomic pointer swap, and unmaps the old one after two IO cycles.
*   **No rate jump:** the new `etad` restores the saved clock offset before publishing, and the plug-in slews to it.

**Device liveness** belongs to the plug-in, because `etad` may be dead:

*   The device is published once any CAPS exists, live or cached.
*   It is marked not alive after 60 continuous seconds without `link_state` READY or STREAMING and a fresh heartbeat. That includes the case where the receiver is never found.
*   It becomes alive again as soon as both return. While the link is down, audio is discarded.

### Sample formats and bit-perfect

**The rule:** the receiver never converts samples. `etad` produces each stream in an ALSA format the DAC listed in CAPS.

**The plug-in advertises:**

*   float formats for mixing
*   integer formats (16-bit, 24-bit packed, 24-in-32 low-aligned, 32-bit), only at depths and rates the DAC can carry without loss. They are mixable, as on Apple's own DACs: players built on AUHAL always write float, and a non-mixable integer format would put those floats in the stream as integers.

Clients choose the physical format; the HAL owns hog mode.

**Choosing the wire format.** `etad` picks the first format in this order that the DAC lists at the stream's rate:

| Physical format | Wire format preference | Conversion in `etad` (value-preserving) |
|---|---|---|
| 16-bit | `S16_LE`, then `S32_LE`, then `S24_3LE` | none; `<<16`; `<<8` packed to 3 bytes |
| 24-bit (either layout) | `S32_LE`, then `S24_3LE`, then `S24_LE` | `<<8`; pack to 3 bytes; sign-extend into 4 bytes |
| 32-bit | `S32_LE` | none |
| float (non-hog) | the DAC's widest integer format | scale to 24-bit without dither, clip at full scale, then as 24-bit; `bit_perfect` = 0 |

"Bit-perfect" means sample values are preserved, with zero padding where the DAC's container is wider than the source.

### DSD (optional feature)

**Rates:**

*   A native DSD rate is carried as a word rate: DSD rate ÷ 32 per channel. DSD256 is 352,800 words/s.
*   The matching DoP device rate is twice the word rate (705.6 kHz for DSD256), because a DoP sample carries 16 DSD bits.
*   For each native DSD rate in CAPS, the plug-in advertises the matching DoP rate, if not already offered as PCM.

**Native DSD on the wire:**

*   Formats: `DSD_U32_BE` or `DSD_U32_LE`, whichever the DAC lists, with byte order set by `etad`.
*   DACs offering only `DSD_U8` or `DSD_U16` are treated as having no native DSD.
*   OPEN carries the word rate.
*   In DSD mode `due` is rounded down to an even number of DoP frames. The odd frame waits for the next cycle.

**DoP-only DACs:** `etad` does not unwrap. DoP travels as PCM in the DAC's PCM format, and the DAC decodes it.

**DoP detection (native-DSD path only).** It runs while `bit_perfect` = 1 and the device rate is a DoP rate for a native DSD rate in CAPS.

*   **Marker byte position:** the marker is the most significant byte of each 24-bit sample. That is byte 2 of a low-aligned 4-byte container, byte 2 of packed 24-bit, and byte 3 of a 32-bit sample.
*   **At open:** `etad` checks the first 32 frames waiting in the ring. It opens as DSD only if every frame has alternating markers on both channels.
*   **While streaming PCM:** each cycle it scans `[read_pos, read_pos + due + 32)`; the HAL write-ahead guarantees those frames exist. If markers start, it sends only the frames before the first marker frame, then re-opens as DSD.
*   **While streaming DSD:** frames are checked as they are converted. On the first bad marker, `etad` sends silence (`0x69` bytes) for the rest of that cycle and re-opens as PCM.
*   **At a DoP-only device rate with no markers** (a rate the DAC doesn't accept as PCM): `etad` sends silence and counts it.

**Packing:** two DoP samples per channel (16 DSD bits each, older first) form one 32-bit DSD word.

**Files:** `eta play` converts DSF (LSB-first, 4,096-byte per-channel blocks) and DFF (MSB-first, byte-interleaved) to the DAC's DSD layout directly. That is the DSD1024 path when no player can send DoP at 2,822.4 kHz.

**Switching:** on every PCM/DSD switch, the receiver's helper thread reopens ALSA in the new format, with at least 50 ms of format-correct silence first.

### Receiver (`eta-rx`)

**Real-time setup (owner decision).** `eta-tune` applies these, and `eta-rx` checks them at start:

*   **Kernel:** `PREEMPT_RT`, shown in `uname -v`.
*   **Throttling off:** `kernel.sched_rt_runtime_us = -1`.
*   **Fair server (kernel 6.12 and later):** the polling core's runtime is set through debugfs (`/sys/kernel/debug/sched/fair_server/cpu<N>/runtime`). `eta-tune` mounts debugfs if needed.
    *   **Which value:** M0(d) decides between 0, which the kernel warns may cause starvation, and a small nonzero value that fits inside the ±50 µs target.
    *   **Without debugfs on 6.12+:** `eta-rx` refuses busy mode and says why.
*   **Isolated core:** `eta-rx` reads `/sys/devices/system/cpu/isolated` and refuses to start in busy mode if the polling core isn't listed.
*   **Network interrupts:** on other cores. `irqbalance` is stopped. Interrupt threads keep the real-time default priority (50), below `eta-rx`.
*   **Network chip:**
    *   interrupt coalescing off
    *   Energy-Efficient Ethernet off
    *   hardware receive timestamps on, via `SIOCSHWTSTAMP` with filter "all", set by `eta-tune` through a small helper
*   **Cooling:** a heatsink is required, because a core at 100% in a fanless case can throttle.

**Polling thread.** One `SCHED_FIFO` thread at priority 80, pinned to the isolated core, never sleeping. It makes **no system calls except** `snd_pcm_avail_update` and `snd_pcm_mmap_commit` once per cycle.

*   **Between cycle boundaries:** check the next packet-ring slot (acquire ordering). For each ready packet:
    1.  Validate the header and source.
    2.  Record its hardware timestamp in the arrival histogram (`tp_sec`/`tp_nsec`, hardware when `tp_status` has `TP_STATUS_TS_RAW_HARDWARE`; software fallbacks are counted).
    3.  Copy samples into the receive ring at their wire position.
    4.  Hand the slot back (release ordering).

    Control packets are copied to a lock-free queue for the helper thread.
*   **At each 500 µs boundary** (`CLOCK_MONOTONIC`):
    1.  Call `snd_pcm_avail_update` once.
    2.  Write from the receive ring into ALSA's memory-mapped area, keeping about 20 ms queued.
    3.  Record the write time.
*   **Pauses:** while the helper thread reopens ALSA, the polling thread skips ALSA writes but keeps receiving.
*   **Snapshot:** each cycle it publishes counters, positions and histogram snapshots under a sequence counter.

**Helper thread.** Runs on a housekeeping core, at normal priority. It:

*   sends STATUS every 100 ms from the snapshot
*   answers HELLO, PROBE and OPEN
*   opens and reopens ALSA, including format switches and NO_DAC retries
*   serves the status socket

**Copies:** audio is copied twice: kernel packet ring → receive ring → ALSA buffer.

**ALSA:**

*   access `SND_PCM_ACCESS_MMAP_INTERLEAVED`, period 5 ms, buffer 40 ms (nearest allowed)
*   `start_threshold` set to the boundary, so only an explicit `snd_pcm_start` starts playback
*   **Start rule:** once the receive ring holds 50 ms (the level target) beyond `committed_pos` (highest received position − `committed_pos`), write 20 ms into ALSA, then call `snd_pcm_start`. SPEC 8.1 forbids starting below 30 ms and asks for 50; starting at 30 left the loop 20 ms under target and drove the offset to its cap in the M1 loopback test.
*   on an underrun: `snd_pcm_prepare`, refill by the same rule, start again, count it
*   `committed_pos` advances with every frame written, including silence fill

**Receive ring:**

*   200 ms capacity, allocated once at the largest format before memory is locked
*   missing positions become format-correct silence when ALSA reaches them
*   packets for positions already played, or more than 200 ms ahead, are dropped and counted
*   duplicates overwrite identical data; wrong-generation packets are dropped

**`sleep` mode:** a `poll()` loop with no real-time requirement, for CI and development only. It is not held to Goal 1.

### Hardware compatibility

**Mac:**

| Ethernet on the Mac | Max MTU | Notes |
|---|---|---|
| Built-in Ethernet: Mac mini, Mac Studio, iMac | 9000 (one report: payloads over 8,968 fail on macOS 15.5) | Reference |
| Thunderbolt 10 GbE (Aquantia AQC107/AQC113: OWC, Sonnet, QNAP) | 9000 | Supported |
| USB Realtek RTL8153 / RTL8156 | 1500 (Apple's driver limit on Apple Silicon) | Supported; one packet per cycle up to 352.8 kHz and DSD256 |
| USB ASIX AX88179 | Unconfirmed | Test in M0 |
| Wi-Fi | — | Not supported |

**Receiver:**

| Receiver | Notes |
|---|---|
| **CM4/CM5 carrier with Intel i210 (`igb`) or i226 (`igc`) on PCIe, or a small x86 PC with the same** | **Reference.** Jumbo frames, coalescing control, and hardware receive timestamps. On CM4, PCIe interrupts may not be pinnable to a chosen core, but they still stay off the polling core. |
| Raspberry Pi 4 / CM4 built-in Ethernet (`bcmgenet`) | MTU 1500. No hardware timestamps; arrival spacing uses software timestamps. |
| Raspberry Pi 5 built-in Ethernet (RP1, `macb`) | Jumbo and timestamp support unconfirmed |
| Any board + USB 3 Ethernet adapter | Works; not held to Goal 1 |

**USB DAC:**

*   Most present 24-bit audio as `S32_LE`, and some have no 16-bit mode. `etad` converts to whatever the DAC lists.
*   Native DSD needs the DAC to expose a native format in `snd-usb-audio`, sometimes through the `quirk_flags` module option (`QUIRK_FLAG_DSD_RAW`).
*   Check `/proc/asound/card*/stream0` for what the DAC offers.

### Failure handling

| Event | Detected by | Response | Heard |
|---|---|---|---|
| Cable unplugged | No STATUS for 500 ms | FAULT; offset frozen. The device stays alive and discards audio; the plug-in marks it not alive after 60 s. | Silence; resumes within 2 s of reconnect |
| Receiver restarts | New receiver epoch | READY; re-open with a new generation | Short gap |
| App changes format or rate | `format_epoch` | CLOSE, then OPEN | Short gap (DAC relocks) |
| DAC unplugged | ALSA error | Receiver goes NO_DAC and sends empty CAPS; same 60 s rule | Silence |
| `etad` crash | Heartbeat stale 200 ms | Plug-in sets link down, discards audio, and re-attaches when launchd restarts `etad`. The saved offset is restored. | Short gap; apps see no error |
| Network adapter unplugged (Mac) | BPF error | `etad` exits; launchd restarts it and it reopens BPF as root | As cable unplugged |
| Mac ring overrun (`etad` stalled) | `target_pos − read_pos` too large | Skip forward, count a gap | Brief dropout |
| Version mismatch after upgrade | `layout_version` or protocol version | Refuse to attach or connect; log why | Device unavailable until both match |
| Mac sleep / wake | Power notifications | CLOSE before sleep; on wake, keep the BPF descriptors and rediscover | — |
| Packet loss | Sequence gap | Silence fill; counted | Brief dropout |
| Receiver underrun | ALSA xrun | Refill by the start rule, restart, count | Dropout |

### Security

*   **Peer filtering:** after pairing, both ends accept packets only from the paired peer on one interface. Everything else is dropped before parsing.
*   **Parsing:** every length field is bounds-checked, and the parser is fuzzed in CI.
*   **Privileges:** `etad` starts as root only to open BPF devices, then runs as the dedicated user `_eta`, which owns `/Library/Application Support/ETA/state`. It parses packets only after dropping privileges.
*   **XPC access:** the plug-in service accepts only Apple's Core Audio host. Pairing reset and playback on the CLI service need an admin or root user.
*   **No authentication or encryption on the wire** (Non-Goals).

## Alternatives Considered

### Alternative A: Use Diretta (CoreAudio driver + Diretta Target)

*   **Pros**: Exists today, with the same plug-in-plus-daemon layout, pacing and raw-Ethernet audio.
*   **Cons**:
    *   Closed, commercial, NDA-only protocol.
    *   Its preview terms ban reverse engineering, including by AI.
    *   Commercial hardware needs a paid license.
*   **Reason for Rejection**: The goal is an open protocol anyone can implement without a license.

### Alternative B: AES67

*   **Pros**: Open standard with a Mac driver (Merging VAD) and Linux receivers.
*   **Cons**:
    *   Needs PTP on both ends, so the receiver follows a network clock instead of the DAC crystal.
    *   Needs a kernel module on Linux, multicast, and SDP session files.
    *   44.1 kHz and high rates are optional, and there is no DSD.
*   **Reason for Rejection**: Wrong clock model for an asynchronous USB DAC, and too much machinery for one cable.

### Alternative C: Player-specific links (RAAT, NAA, squeezelite, UPnP)

*   **Pros**: Mature, bit-perfect, and follow the DAC clock. Receiver software is free.
*   **Cons**: Only that player can use the link.
*   **Reason for Rejection**: Fails "any app." For listeners who use one player, these are the better choice (see The Problem).

### Alternative D: AVB / IEEE 1722

*   **Pros**: An open standard already carrying audio in raw Ethernet frames.
*   **Cons**:
    *   Needs gPTP timing.
    *   Needs AVB-capable network cards with hardware timestamping.
    *   Designed around AVB switches.
    *   No DSD.
*   **Reason for Rejection**: Same clock-model problem as AES67, plus hardware requirements.

### Alternative E: Forward the DAC to the Mac as a USB device (USB/IP or VirtualHere-style)

*   **Pros**:
    *   The Mac would use Apple's own USB audio driver, so it is system-wide, bit-perfect and DAC-clocked, with whatever DSD the DAC offers.
    *   No custom audio driver.
*   **Cons**:
    *   No open macOS USB/IP client exists, and a client needs a signed, approved system extension.
    *   USB audio is isochronous (fixed-schedule) traffic, and carrying it over TCP adds latency and timing variation the USB driver isn't built for.
*   **Reason for Rejection**: Not available as open software on macOS, and it moves the timing problem rather than solving it.

### Alternative F: TCP with a large buffer (RAAT/NAA style)

*   **Pros**:
    *   TCP handles loss and order.
    *   Large buffers absorb any delay.
    *   Least code of the options considered.
*   **Cons**:
    *   Seconds of latency put video out of sync.
    *   TCP sends in bursts of varying size.
*   **Reason for Rejection**: Breaks Goal 1 and the system-wide use case.

### Alternative G: IPv6 link-local UDP as the default

*   **Pros**:
    *   No root or entitlement on the Mac.
    *   Standard tools decode it.
*   **Cons**:
    *   48 more header bytes per packet, half again the size of a 96-byte Redbook payload.
    *   The full IP stack runs for every packet on both ends.
*   **Reason for Rejection**: Works against Goals 1 and 2. Kept as a spec-only fallback.

### Alternative H: Mac resamples to the DAC clock

*   **Pros**: A fixed plug-in clock is simpler.
*   **Cons**: Every sample changes, and DSD can't be resampled this way.
*   **Reason for Rejection**: Breaks Goals 4 and 5.

### Alternative I: DoP on the wire for all DSD

*   **Pros**: DSD would look like ordinary PCM, with no Mac-side inspection.
*   **Cons**:
    *   Doubles the bytes. DSD1024 as DoP (11,290 bytes per cycle) doesn't fit one packet.
    *   Native-DSD DACs would need the receiver to inspect and repack every sample.
*   **Reason for Rejection**: Breaks one packet per cycle at DSD1024 and adds receiver work. DoP *is* sent unchanged to DoP-only DACs, where no conversion is needed at all.

### Alternative J: Send on each HAL IO cycle instead of a 500 µs timer

*   **Pros**: No separate timer thread.
*   **Cons**: HAL IO cycles are large (often 5–20 ms) and change with the app's buffer size, so packets would be bursty.
*   **Reason for Rejection**: Breaks Goal 1.

### Alternative K: Interrupt-driven receive as the default

*   **Pros**: Almost no CPU use between packets.
*   **Cons**: Each packet waits for an interrupt, scheduling and a wake-up, which makes the receiver's activity irregular.
*   **Reason for Rejection**: Owner decision: cycle consistency covers the receiver, and Goal 1 ranks above Goal 2. Kept as `sleep` mode for CI and development.

### Alternative L: AF_XDP receive path

*   **Pros**: Skips more of the kernel network stack than `AF_PACKET`.
*   **Cons**: Needs eBPF and libxdp/libbpf, which breaks the "libc and ALSA only" rule.
*   **Reason for Rejection**: `TPACKET_V2` already avoids a system call per packet. Revisit only if measurements show kernel jitter.

### Alternative M: Feed-forward clock rate estimate

*   **Pros**: Faster settling from startup.
*   **Cons**: A second mechanism (a line fit over the first 10–30 s).
*   **Reason for Rejection**: The retuned gains and the saved per-DAC offset meet Goal 6 without it. Revisit only if `test_clock` disagrees.

### Alternative N: Receiver converts sample formats

*   **Pros**: `etad` would send the app's format unchanged.
*   **Cons**: Receiver CPU would rise and the receiver code would grow, against Goals 2 and 8, for work the Mac does with negligible cost.
*   **Reason for Rejection**: The Mac converts. The receiver only copies.

--------------------------------------------------------------------------------

## Non-Functional Requirements

*   **Performance:**
    *   **Receiver:** one isolated core at 100% by design, under 5% of one other core at 192 kHz, and memory under 16 MB.
    *   **Mac:** the sender thread wakes 2,000 times per second; `etad` uses under 3% of one M1 performance core for PCM.
*   **Latency:** about 50 ms after the HAL's own buffer, reported to macOS.
*   **Bandwidth:**
    *   **Redbook as `S32_LE`:** about 2,000 × (192 + 24 + 14) bytes ≈ 3.7 Mbit/s.
    *   **Native DSD1024:** about 90 Mbit/s of samples plus overhead, so gigabit is required above DSD512. ETA shows a warning when the link negotiates 100 Mbit/s.
*   **Upgrades:**
    *   The protocol version and `layout_version` stop mismatched parts from talking.
    *   The installer stops `etad`, replaces files, restarts the audio service, then starts `etad`.

### Risks & Mitigations

| Risk | Mitigation |
|---|---|
| BPF and `NWEthernetChannel` both unusable on the Mac | UDP fallback (spec only until needed) |
| Apple declines the custom-protocol entitlement | BPF is the preferred path and needs none |
| Apple removes or restricts BPF in a future macOS | `NWEthernetChannel` kept as a measured second option |
| HAL rejects 20 ppm/s timestamp changes | Lower slew limit; Goal 6 then relies on the saved per-DAC offset from the second session on |
| Apple changes which process hosts HAL plug-ins | M0(g) records the host identifier; the identity check is one string to update |
| Real-time spin starves kernel work | No system calls on the polling core except two ALSA calls; core isolation required and checked; 8-hour stall test in M0 |
| Fair-server runtime 0 starves per-core work queued by other cores | M0(d) compares 0 with a small nonzero value; `eta-rx` checks the configured value |
| Thermal throttling of the polling core | Heatsink required; M0 logs throttling over 8 hours |
| No Mac player sends DSD1024 | DSD is optional; DSF/DFF playback through `eta play` |
| Link negotiates 100 Mbit/s | Status warning; gigabit listed as required above DSD512 |
| Mac's only Ethernet port used by the ETA cable | Documented in setup: internet moves to Wi-Fi |

--------------------------------------------------------------------------------

### Additional Resources

*   [concepts_brief.md](../../concepts_brief.md), [protocol_research.md](../../protocol_research.md)
*   Review reports in the project folder: `zoom_out_report.md`, `comprehension_report.md`, `critic_report.md`, `intermediate_zoom_out_report.md`, `implementation_readiness_report.md`, `re_review_report.md`
*   **Apple:**
    *   `CoreAudio/AudioServerPlugIn.h` and the NullAudio sample driver
    *   `AudioWorkIntervalCreate` and `os_workgroup`
    *   Network framework `nw_ethernet_channel`
    *   `bpf(4)`
    *   XPC, notarytool and `pkgbuild` documentation
*   **Linux:**
    *   ALSA PCM API
    *   `Documentation/networking/packet_mmap.rst` and `Documentation/networking/timestamping.rst`
    *   `tools/testing/selftests/net/psock_tpacket.c`
    *   `PREEMPT_RT`, `isolcpus` and fair-server documentation
*   **Reference code:** libpcap `pcap-bpf.c`
*   **Jumbo-frame sources:**
    *   [Jeff Geerling on Pi jumbo frames](https://www.jeffgeerling.com/blog/2020/setting-9000-mtu-jumbo-frames-on-raspberry-pi-os/)
    *   [Apple forums: RTL8156 MTU cap](https://developer.apple.com/forums/thread/821356)
    *   [MacRumors: 10GbE jumbo limit](https://forums.macrumors.com/threads/apple-10gbe-module-jumbo-frame-limit.2385587/)

### Future Improvements

*   Retransmission (NACK), if 8-hour tests show gaps.
*   Multichannel.
*   Feed-forward clock estimate (Alternative M), if needed.
*   Fixed-size padded packets, if equal packet sizes turn out to matter.
*   A Wireshark dissector for ETA frames.
*   A registered EtherType before 1.0.
*   Receivers on microcontrollers using the raw Ethernet transport.

--------------------------------------------------------------------------------

## Detailed Implementation Plan

### Repository layout and conventions

One repository, `eta-transport`.

*   **Shared code (`common/`):** plain C11 with no dependencies. It holds protocol encoding, the timeline and cycle math, the clock controller, format and DSD conversion, the test signal, histograms and config parsing. Both platforms compile the same files, so all of it is tested on Linux in CI.
*   **Mac code:** C, because the real-time paths use C APIs (AudioServerPlugIn, BPF, XPC, Mach).
*   **Build:**
    *   Linux: Make.
    *   Mac: an Xcode project generated from a committed XcodeGen `project.yml`.
*   **Constants:** all tuning values are compile-time constants in `common/eta_tuning.h`, set from M0 and M4 results. Config files hold only what a user must choose.
*   **Paths and conditional items:**
    *   Every path is relative to the repository root, and every file is new.
    *   Items marked *conditional* are created only if M0 shows they are needed.

### Install layout

**Mac (from the `.pkg`):**

| Path | Contents | Owner, mode |
|---|---|---|
| `/Library/Audio/Plug-Ins/HAL/ETA.driver` | Plug-in bundle | root:wheel 0755 |
| `/Library/Application Support/ETA/etad` | Daemon | root:wheel 0755 |
| `/Library/Application Support/ETA/etad.conf` | Config (kept on upgrade) | root:wheel 0644 |
| `/Library/Application Support/ETA/state/` | Pairing, caps cache, saved clock offsets | `_eta`:wheel 0700 |
| `/Library/Application Support/ETA/uninstall.sh` | Uninstaller | root:wheel 0755 |
| `/Library/LaunchDaemons/com.etaaudio.etad.plist` | launchd job | root:wheel 0644 |
| `/usr/local/bin/eta` | CLI | root:wheel 0755 |

**Linux (from `setup-receiver.sh`):**

| Path | Contents |
|---|---|
| `/usr/bin/eta-rx` | Receiver |
| `/usr/lib/eta/eta-tune`, `/usr/lib/eta/eta-hwstamp` | Tuning script and timestamp helper |
| `/etc/eta-rx.conf` | Config (`eta-rx` default `--config` path; `eta-tune` reads the same file) |
| `/etc/systemd/system/eta-rx.service` | Unit |
| `/var/lib/eta-rx/` | Pairing (`peer`) |
| `/run/eta-rx/eta-rx.sock` | Status socket (created at run time) |

### Target Files to Create

#### Documentation

##### 1. `./README.md`
*   **Proposed Changes**: Covers:
    *   what ETA is, and supported hardware (with a pointer to `docs/HARDWARE.md`)
    *   install steps for both ends: boot parameters and where they go, and the optional Mac MTU setting
    *   how to read the status output
    *   the clean-room statement

##### 2. `./LICENSE`, `./docs/LICENSE-SPEC`
*   **Proposed Changes**: MIT for code; CC BY 4.0 for `docs/SPEC.md`.

##### 3. `./PROVENANCE.md`
*   **Proposed Changes**:
    *   every external source consulted, with URL, date, and what was taken (ideas only)
    *   the rule that no contributor installs, inspects or packet-captures Diretta software
    *   seeded from `protocol_research.md` and the owner's Diretta bandwidth screenshot (throughput only)

##### 4. `./docs/SPEC.md`
*   **Proposed Changes**: the normative wire protocol (RFC 2119 wording), with every item listed under Technical Plan → Wire format. **Approved before any M1 protocol code.** `common/eta_proto.h` must match it.

##### 5. `./docs/HARDWARE.md`
*   **Proposed Changes**:
    *   the compatibility tables, each row with a "tested" column: date, OS or kernel version, and measured arrival p99.9
    *   the `QUIRK_FLAG_DSD_RAW` workaround
    *   "gigabit required above DSD512"

##### 6. `./docs/TESTING.md`
*   **Proposed Changes**:
    *   how to run every test
    *   the development install (item 48)
    *   the 8-hour test and its pass criteria (Goals 1 and 6)
    *   the manual failure-table checklist, including version mismatch, `layout_version` refusal and "device appears within 5 s"
    *   each milestone's exit test
    *   the test machines: Mac mini (sender), a Linux PC for `eta-send` in M1, and CM4 + i210 (receiver)

##### 7. `./docs/spikes/M0.md`
*   **Proposed Changes**:
    *   the method and results for each M0 test
    *   a dated decision list (Mac path, host identifier, slew limit, fair-server value, `ClockAlgorithm`, deployment target, DSD rates)
    *   a revised design resolving every conditional item

#### Shared C code (`./common/`)

##### 8. `./common/eta_proto.h`, `./common/eta_proto.c`
*   **Proposed Changes**:
    *   **Constants from SPEC.md:** magic, version, types, TLV tags, format enum (`S16_LE`, `S24_3LE`, `S24_LE`, `S32_LE`, `DSD_U32_BE`, `DSD_U32_LE`), flags, error codes (`ETA_E*`), EtherType `0x88B5`, `ETA_AUDIO_HDR` 24, `ETA_MAX_PACKET` 8960.
    *   **Structs:** `eta_audio_hdr` (generation, frames, seq, flags, pos) and `eta_ctrl_hdr`.
    *   **Functions:**
        *   `int eta_audio_hdr_write(uint8_t *buf, const eta_audio_hdr *h)`
        *   `int eta_audio_hdr_read(const uint8_t *buf, size_t len, eta_audio_hdr *h)`
        *   `int eta_ctrl_begin(uint8_t *buf, size_t cap, uint8_t type, uint16_t epoch)`
        *   `int eta_ctrl_add_tlv(uint8_t *buf, size_t cap, uint8_t tag, const void *val, uint8_t len)`
        *   `int eta_ctrl_finish(uint8_t *buf)`
        *   `int eta_ctrl_next_tlv(const uint8_t *buf, size_t len, size_t *off, uint8_t *tag, const uint8_t **val, uint8_t *vlen)`
        *   `int eta_validate(const uint8_t *buf, size_t len, uint16_t bytes_per_frame)`
        *   `uint16_t eta_bytes_per_frame(eta_format f)` (stereo)
        *   `void eta_silence(eta_format f, uint8_t *buf, uint32_t frames)` (zero for PCM, `0x69` for DSD)
    *   All functions return 0 or a negative `ETA_E*`. Nothing allocates.

##### 9. `./common/eta_timeline.h`, `./common/eta_timeline.c`
*   **Proposed Changes**: the math from Technical Plan → Timeline, using signed `__int128` intermediates.
    *   **Structs:**
        *   `eta_timebase {uint32_t numer, denom;}`
        *   `eta_lap {uint64_t host, sample, rem; uint32_t ring_frames, frame_rate; eta_timebase tb;}`: holds the rate and timebase rather than a rounded `nominal_ticks`, because 250 ms is not a whole number of host ticks and rounding once per lap would bias the clock by about 0.2 ppm
        *   `eta_anchor {_Atomic uint32_t seq; uint64_t sample, host; int64_t ppb;}`
    *   **Functions:**
        *   `void eta_lap_next(eta_lap *l, int64_t ppb)`
        *   `void eta_anchor_publish(eta_anchor *a, const eta_lap *l, int64_t ppb)`: writer side of the sequence counter
        *   `eta_anchor_val eta_anchor_read(const eta_anchor *a)`: reader side, retries; returns a plain copy. The anchor's fields are C11 atomics so the cross-process sequence lock is defined behavior
        *   `int64_t eta_target_pos(const eta_anchor *a, uint64_t now_ticks, uint32_t frame_rate, const eta_timebase *tb)`: signed result
        *   `uint32_t eta_packets_per_cycle(uint32_t frame_rate, uint16_t bytes_per_frame, uint16_t sample_payload)`
        *   `uint32_t eta_split(uint32_t due, uint32_t packets, uint32_t cap_frames, uint32_t out[])`: returns frames placed; if `due` exceeds `packets × cap_frames`, sends the capacity and leaves the rest for the next cycle

##### 10. `./common/eta_clock.h`, `./common/eta_clock.c`
*   **Proposed Changes**:
    *   **State:** `eta_clock` holds the gains state, the integral, the last 10 levels, the last STATUS time, a pause flag and the current ppb.
    *   **Functions:**
        *   `void eta_clock_init(eta_clock *c, uint32_t frame_rate, int64_t saved_ppb, double saved_integral)`
        *   `int64_t eta_clock_on_status(eta_clock *c, uint64_t sender_pos, uint64_t played_pos, bool alsa_running, uint64_t now_ns)`: computes a signed level and returns `rate_offset_ppb`
        *   `int64_t eta_clock_tick(eta_clock *c, uint64_t now_ns)`: freezes after 500 ms without STATUS
        *   `void eta_clock_underrun(eta_clock *c)`: receiver or sender underrun; pauses integration until within ±20 ms
        *   `void eta_clock_save(const eta_clock *c, int64_t *ppb, double *integral)`
    *   Gains, cap and slew come from `eta_tuning.h`.

##### 11. `./common/eta_format.h`, `./common/eta_format.c`
*   **Proposed Changes**:
    *   `eta_format eta_choose_wire(eta_phys p, uint32_t rate, const eta_caps *caps)`: applies the preference table
    *   `void eta_convert(eta_phys p, eta_format w, const uint8_t *in, uint8_t *out, uint32_t frames)`: `<<16`, `<<8`, 3-byte packing, sign extension, float → 24-bit with clipping
    *   Tested byte-exact against vectors.
    *   Built in M1, because Redbook to `S32_LE` DACs needs it.

##### 12. `./common/eta_dsd.h`, `./common/eta_dsd.c` (DSD feature)
*   **Proposed Changes**:
    *   `bool eta_dop_check(const uint8_t *frames, uint32_t n, eta_phys p)`: all `n` frames carry alternating markers on both channels, at the marker byte for `p`
    *   `uint32_t eta_dop_first_marker(const uint8_t *frames, uint32_t n, eta_phys p)`: index of the first marker frame, or `n`
    *   `void eta_dop_to_dsd32(const uint8_t *in, eta_phys p, uint8_t *out, uint32_t words_per_channel, bool big_endian)`
    *   `void eta_dsf_to_dsd32(...)` and `void eta_dff_to_dsd32(...)`: file-block conversion for `eta play`

##### 13. `./common/eta_testsignal.h`, `./common/eta_testsignal.c`
*   **Proposed Changes**:
    *   Each sample is `hash(seed, index, channel)`, an xorshift64-based mix.
    *   A sync preamble of 1,024 frames encodes the seed and start index.
    *   The preamble also carries the source depth (16, 24 or 32 bits), uses only the top 16 bits of each sample, and repeats its payload every 16 frames, so sync works after a lost start and through zero padding.
    *   **Functions** (`eta_ts {seed, start, bits}` holds the stream parameters):
        *   `int eta_ts_fill(const eta_ts *t, eta_format f, uint64_t pos, uint32_t frames, uint8_t *buf)`: stream positions 0–1023 are the preamble, then signal from `start`
        *   `int64_t eta_ts_sync(eta_ts_sync_state *s, eta_format f, const uint8_t *buf, uint32_t frames, eta_ts *out)`: fed any chunk size; returns the offset where the signal starts, or −1
        *   `uint32_t eta_ts_check(const eta_ts *t, eta_format f, uint64_t index, const uint8_t *buf, uint32_t frames, eta_mismatch *first)`: returns mismatched samples, where `eta_mismatch {uint64_t index; uint32_t channel; uint8_t expected[4], got[4];}`
    *   **Variants:** checks the zero-padded wire format against a 16- or 24-bit source (built). A DoP signal and its native output come in M6.

##### 14. `./common/eta_histo.h`, `./common/eta_histo.c`
*   **Proposed Changes**:
    *   `eta_histo` has 200 buckets of 10 µs, an overflow bucket and an exact maximum, under a sequence counter: one writer never waits, readers retry.
    *   **Functions:**
        *   `void eta_histo_add(eta_histo *h, uint32_t us)`
        *   `void eta_histo_reset(eta_histo *h)`: at OPEN, so summaries cover "since OPEN"
        *   `void eta_histo_snapshot(const eta_histo *h, eta_histo_snap *out)`
        *   `void eta_histo_summary(const eta_histo_snap *s, uint16_t *p50, uint16_t *p99, uint16_t *p999, uint16_t *max)`: percentiles are bucket lower edges (10 µs resolution); values saturate at 65,535 as ARRIVAL_SUMMARY needs

##### 15. `./common/eta_conf.h`, `./common/eta_conf.c`
*   **Proposed Changes**:
    *   **Format:** `key = value` lines, `#` comments, trimmed whitespace. Unknown keys are logged and ignored; missing keys take defaults.
    *   **Functions:**
        *   `int eta_conf_load(const char *path, eta_conf_kv *kv, size_t n)`, where `eta_conf_kv {const char *key; char value[128]; const char *dflt;}`
        *   `int eta_state_save(const char *path, const void *data, size_t len)`: writes a temporary file, `fsync`, renames, then `fsync`s the directory
        *   `ssize_t eta_state_load(const char *path, void *data, size_t cap)`
    *   A value too long for its 128-byte slot makes `eta_conf_load` fail rather than truncate.

##### 16. `./common/eta_tuning.h`
*   **Proposed Changes**: every tuning constant:
    *   gains 28 / 0.4, ±500 ppm cap, 20 ppm/s slew
    *   50 ms target, 20 ms ALSA fill, 30 ms start margin, 200 ms receive ring, 250 ms Mac ring
    *   500 µs cycle, early-wake margin, time-constraint period/computation/constraint, compute budget
    *   500 ms STATUS timeout, 2 s receiver idle timeout, 60 s liveness grace

#### Linux receiver (`./linux/eta-rx/`)

##### 17. `./linux/eta-rx/main.c`
*   **Proposed Changes**:
    *   **Flags:** `--config <path>` (default `/etc/eta-rx.conf`), `--status`, `--unpair`, `--verify`, `--no-alsa`, `--foreground`.
    *   **Exit codes:** with `--verify`, exits 0 with zero mismatches and 1 otherwise; it stops after `--seconds n`, or when the sender closes.
    *   **Startup:**
        1.  Load config.
        2.  In busy mode, check the isolated core, `sched_rt_runtime_us` = −1, `PREEMPT_RT`, and on 6.12+ the fair-server value. Refuse with a clear message otherwise.
        3.  Allocate rings at maximum size, `mlockall`.
        4.  Start the helper thread on a housekeeping core.
        5.  Pin the polling thread and set `SCHED_FIFO` 80.
    *   **Owns:** the session epoch and the receiver state.

##### 18. `./linux/eta-rx/poll.c`
*   **Proposed Changes**: the polling thread loop (Technical Plan → Receiver):
    *   packet-ring reads
    *   receive-ring writes
    *   one ALSA mmap write per cycle
    *   snapshot publishing
    *   the control-packet queue to the helper

    No other system calls.

##### 19. `./linux/eta-rx/helper.c`
*   **Proposed Changes**: the helper thread:
    *   pairing (first HELLO, saved to `/var/lib/eta-rx/peer`)
    *   the state machine
    *   CAPS, PROBE_OK, OPEN_OK, STATUS and ERROR sends
    *   ALSA open, reopen and hot-plug retries
    *   the status socket

##### 20. `./linux/eta-rx/net.c`
*   **Proposed Changes**:
    *   **Socket:** `AF_PACKET`/`SOCK_RAW` on EtherType `0x88B5`, bound to the interface.
    *   **Ring:** `TPACKET_V2` with `tp_frame_size` 16384, `tp_block_size` 65536, `tp_block_nr` 128, `tp_frame_nr` 512.
    *   **Timestamps:** `PACKET_TIMESTAMP` with `SOF_TIMESTAMPING_RAW_HARDWARE`.
    *   **Functions:**
        *   `int net_next(net_t *n, net_pkt *p)`: non-blocking; returns a slot view with timestamp and hardware flag
        *   `void net_release(net_t *n, net_pkt *p)`
        *   `int net_send(net_t *n, const uint8_t dst[6], const uint8_t *buf, size_t len)`: helper thread only
    *   Drops anything not from the paired peer, after pairing.

##### 21. `./linux/eta-rx/ring.c`
*   **Proposed Changes**:
    *   `int ring_put(ring_t *r, uint64_t pos, const uint8_t *s, uint32_t frames)`
    *   `uint32_t ring_take(ring_t *r, uint8_t *dst, uint32_t frames)`: fills missing positions using `eta_silence`
    *   `int64_t ring_ahead(const ring_t *r, uint64_t committed_pos)`
    *   `void ring_reset(ring_t *r, eta_format f)`

##### 22. `./linux/eta-rx/alsa_out.c`
*   **Proposed Changes**:
    *   **Probe:** reports `(format, rate)` pairs for every format in the enum at 44.1–768 kHz, plus the DSD word rates for DSD64–DSD1024.
    *   **Open:** `MMAP_INTERLEAVED`, 5 ms period, 40 ms buffer, `start_threshold` = boundary.
    *   **Calls:**
        *   `alsa_write_cycle()` (polling thread): `avail_update`, then `mmap_begin`/`commit` from the ring
        *   `alsa_start()`
        *   `alsa_recover()`
        *   `played_pos = committed_pos − snd_pcm_status_get_delay`
    *   **Threads:** open, reopen and probe run only on the helper thread.

##### 23. `./linux/eta-rx/sim_sink.c`
*   **Proposed Changes**: used with `--no-alsa`.
    *   Advertises a fixed CAPS: `S16_LE` and `S32_LE` at every PCM rate, `DSD_U32_BE` at every DSD word rate, 2 channels, `max_packet` = interface MTU.
    *   Drains the receive ring once per cycle at nominal rate × (1 + `sim_ppm` ÷ 10⁶), using `CLOCK_MONOTONIC_RAW`, and reports what it drains as played.

##### 24. `./linux/eta-rx/status.c`
*   **Proposed Changes**:
    *   **Socket:** `--status-socket <path>` (default `/run/eta-rx/eta-rx.sock`). Created with `fchown` to group `eta`, mode 0660.
    *   **Output:** `--status` prints `key: value` lines (state, format, `max_packet`, counters, histogram summaries, level, ppm, software-timestamp fallbacks).

##### 25. `./linux/eta-rx/verify.c`
*   **Proposed Changes**: with `--verify`:
    1.  skips leading silence
    2.  locks onto the sync preamble (`eta_ts_sync`)
    3.  checks every following frame with `eta_ts_check` before it enters the ring

    It logs the first mismatch, prints a summary and sets the exit code.

##### 26. `./linux/eta-rx/eta-rx.conf`
*   **Proposed Changes**: keys and defaults:

    | Key | Default |
    |---|---|
    | `interface` | none |
    | `name` | hostname |
    | `alsa_device` | `hw:0` |
    | `mode` | `busy` |
    | `poll_cpu` | 3 |
    | `irq_cpu` | 2 |
    | `fair_server_ns` | set from M0 |
    | `sim_ppm` | 0 |

##### 27. `./linux/eta-rx/eta-rx.service`
*   **Proposed Changes**:
    *   `ExecStartPre=+/usr/lib/eta/eta-tune`
    *   `ExecStart=/usr/bin/eta-rx --foreground`
    *   `User=eta`, `Group=audio`, `SupplementaryGroups=eta`
    *   `RuntimeDirectory=eta-rx`, `StateDirectory=eta-rx`
    *   `AmbientCapabilities=CAP_NET_RAW CAP_SYS_NICE CAP_IPC_LOCK`
    *   `Restart=always`, `RestartSec=5`

##### 28. `./linux/eta-tune`
*   **Proposed Changes**: a POSIX shell script that reads `/etc/eta-rx.conf` (`key = value`) with `sed`. Each step is its own command, logs success or the reason it failed, and continues:
    1.  `sysctl kernel.sched_rt_runtime_us=-1`
    2.  If `uname -r` ≥ 6.12, mount debugfs if needed, then write `fair_server_ns` to `/sys/kernel/debug/sched/fair_server/cpu<poll_cpu>/runtime`
    3.  `systemctl stop irqbalance`
    4.  For each IRQ in `/sys/class/net/<if>/device/msi_irqs/`, write `irq_cpu` to `/proc/irq/<n>/smp_affinity_list`
    5.  `ip link set <if> mtu 9000`, falling back to the current MTU
    6.  `ethtool -C <if> rx-usecs 0`, then `ethtool -C <if> tx-usecs 0`
    7.  `ethtool --set-eee <if> eee off`
    8.  `/usr/lib/eta/eta-hwstamp <if>`
    9.  Warn if `poll_cpu` isn't in `/sys/devices/system/cpu/isolated`

##### 29. `./linux/eta-hwstamp.c`
*   **Proposed Changes**: a 30-line helper that calls `SIOCSHWTSTAMP` with `HWTSTAMP_FILTER_ALL` on an interface. It avoids depending on linuxptp's `hwstamp_ctl`.

##### 30. `./linux/setup-receiver.sh`
*   **Proposed Changes**:
    *   creates the `eta` group and user
    *   installs per the Install layout
    *   prints the boot parameters built from `poll_cpu` (`isolcpus=<n> nohz_full=<n> rcu_nocbs=<n>`) and the file to put them in (`/boot/firmware/cmdline.txt` or the AudioLinux equivalent)
    *   checks for `PREEMPT_RT` and debugfs

##### 31. `./linux/Makefile`
*   **Proposed Changes**: builds `eta-rx` (with `-lasound`), `eta-send`, `eta-mkfile` and `eta-hwstamp` with `-O2 -Wall -Wextra -Werror`. Targets:
    *   **`test`:** `../tests/*.c` with `-fsanitize=address,undefined`.
    *   **`coverage`:** `--coverage`, then `gcovr -r .. --filter '../common/' --fail-under-line 90 .`.
    *   **`fuzz`:** clang `-fsanitize=fuzzer,address`, output at `linux/fuzz_proto`.
    *   **`analyze`:** `clang --analyze` on `common/` and `linux/`.
    *   **`shellcheck`:** every `*.sh` and script that exists in the tree.
    *   **`loc`:** runs `cloc --json` over the `eta-rx` sources and the `common/` files it links, and fails above 2,500 code lines.
    *   **`install`**.

#### Linux and cross-platform test tools

##### 32. `./linux/eta-send/main.c`, `./linux/eta-send/net_tx.c`
*   **Proposed Changes**:
    *   **`main.c`:**
        *   runs the sender state machine
        *   runs the 500 µs cycle (`clock_nanosleep(TIMER_ABSTIME)`, then spin)
        *   runs the clock loop
        *   keeps a local timeline that advances with `eta_lap_next` and the current offset
    *   **`net_tx.c`:** `net_tx_open`, `net_tx_send`, `net_tx_recv`, on an `AF_PACKET` datagram socket (the kernel writes the Ethernet header).
    *   **Runs unprivileged for tests:** inside `unshare -rn` (a user and network namespace) with a veth pair, so the loopback test needs no root. Real-time priority is best effort.
    *   **Flags:**
        *   `--iface <if>`
        *   `--format S16_LE|S24_3LE|S24_LE|S32_LE` (built in M1); `DSD_U32_BE|DOP` in M6, where DOP sends DoP PCM in `S32_LE`
        *   `--rate <Hz>`: the PCM rate, or the DSD word rate for `DSD_U32_BE`
        *   `--max-packet <bytes>` (default: interface MTU)
        *   `--seconds <n>`
        *   `--testsignal <seed>` or `--file <path>` (headerless interleaved data)

##### 33. `./tools/eta-mkfile.c`
*   **Proposed Changes**:
    *   **Writes:** test-signal WAV (16/24/32-bit PCM, and DoP at DoP rates) and DSF, each starting with the sync preamble.
    *   **Flags:** `--format`, `--rate`, `--seconds`, `--seed`, `--out`.
    *   **Builds** on both platforms: Makefile and `project.yml` target.

#### Mac plug-in

##### 34. `./mac/Driver/ETADriver.c`
*   **Proposed Changes**: started from Apple's NullAudio sample. One device, one output stream, stereo.
    *   **Formats:** from `formats[]`, per Technical Plan → Sample formats and DSD.
    *   **Properties:**
        *   `ZeroTimeStampPeriod` = `ring_frames`
        *   `ClockAlgorithm` and `ClockIsStable` as chosen in M0
        *   `SafetyOffset` = one cycle, `Latency` = 50 ms
        *   `DeviceIsAlive` by the liveness rule
        *   no volume or mute
    *   **`GetZeroTimeStamp`:** `eta_lap_next` with the slewed ppb, then `eta_anchor_publish`.
    *   **IO callback:** copies into the ring, advances `write_pos` and the heartbeat.
        *   If the ring would overflow because no sender is reading, it overwrites the oldest data and counts it.
        *   If the local link-down flag is set, it discards audio.
        *   **Late-write check:** if `mCurrentTime` is past `mOutputTime` + the IO buffer size, the HAL missed its deadline. The callback counts it in `late_io` and still copies the audio. It does not return an error, because that would make the HAL stop IO.
    *   **Prior art: BlackHole** (ExistentialAudio, GPL-3.0). Studied for ideas only. **No code is copied**, because ETA code is MIT; NullAudio stays the base. What it confirms or adds:
        *   **Following an outside clock works.** Its "Internal Adjustable" clock source changes host ticks per frame in `GetZeroTimeStamp`, and apps follow. ETA's `rate_offset_ppb` uses the same lever. ETA keeps its integer carry, because BlackHole's float `PreviousTicks` gathers rounding error over hours.
        *   **Ring indexed by sample time:** `mOutputTime.mSampleTime % ring_frames`, so a dropped IO cycle leaves a gap instead of shifting later audio.
        *   **Late-write check** (above).
        *   **Plug-in tests without `coreaudiod`:** its test program links the driver source and calls the property functions directly with `assert`. Add the same in M2 as a macOS-only `tests/test_driver.c`.
        *   **Installer permissions** (for item 52): bundle owned `root:wheel`, folders 755, files 644, executables 755.
    *   **Background queue:** XPC attach and re-attach; the `caps_generation` poll and the two change paths; the liveness timer.

##### 35. `./mac/Driver/Info.plist`
*   **Proposed Changes**: copied from NullAudio.
    *   Bundle ID `com.etaaudio.driver`.
    *   `CFPlugInFactories` (factory UUID fixed in the file).
    *   `CFPlugInTypes` mapping `443ABAB8-E7B3-491A-B985-BEB9187030DB` to it.
    *   `AudioServerPlugIn_MachServices` = [`com.etaaudio.etad`].

##### 36. `./mac/Shared/eta_shm.h`
*   **Proposed Changes**: the shared-memory struct (Technical Plan → Plug-in ↔ `etad` contract), with:
    *   128-byte alignment per writer
    *   `formats[32]` of `{uint8_t format; uint32_t rate;}`
    *   `device_name[64]` UTF-8
    *   `ETA_SHM_LAYOUT_VERSION`

##### 37. `./mac/Shared/eta_xpc.h`
*   **Proposed Changes**: service names, and every message with its keys, types, sender and reply.

    | Service | Message | Request keys | Reply |
    |---|---|---|---|
    | `com.etaaudio.etad` | `attach` | — | `shmem` (xpc_shmem), `layout_version` (uint64) |
    | `com.etaaudio.etad.cli` | `status` | — | dictionary: `state` (string), `format` (string), `rate` (uint64), `max_packet` (uint64), `packets_per_cycle` (uint64), `bit_perfect` (bool), `ppm` (double), `level_ms` (double), `gaps`, `late`, `underruns` (uint64), `rx` (dictionary of the receiver's last STATUS) |
    | `com.etaaudio.etad.cli` | `histo_dump` | — | data |
    | `com.etaaudio.etad.cli` | `pair_reset` (admin) | — | — |
    | `com.etaaudio.etad.cli` | `play_start` (admin) | `format`, `rate`, `source`, `seed` or `path`, `seconds` | — |
    | `com.etaaudio.etad.cli` | `play_stop` (admin) | — | — |

#### Mac daemon

##### 38. `./mac/Daemon/etad_main.c`
*   **Proposed Changes**:
    1.  As root: open the BPF descriptor pairs for every wired interface, read the saved clock offsets and pairing, and create the shared memory.
    2.  Drop to `_eta` (`setgid`, `setgroups`, `setuid`).
    3.  Start both XPC listeners, the control queue and the sender thread.
    4.  On `SIGTERM` (a dispatch signal source with `SIG_IGN`), send CLOSE, save the clock state and exit.

##### 39. `./mac/Daemon/control.c`
*   **Proposed Changes**:
    *   the sender state machine and timers (Technical Plan → Connection states)
    *   PROBE and `max_packet` agreement
    *   wire-format choice (`eta_choose_wire`)
    *   CAPS publishing under `caps_seq`, and the caps cache
    *   the pairing file
    *   clock-loop calls, with save and restore of the per-DAC offset
    *   interface choice: `interface` from config, or `auto`, which sends HELLO on every wired interface and pins the first with a CAPS
    *   sleep and wake through `IORegisterForSystemPower` on a dispatch queue: `IOAllowPowerChange` on `kIOMessageCanSystemSleep` and `kIOMessageSystemWillSleep`; keep the BPF descriptors and rediscover on wake
    *   exit on interface loss
    *   **Scope:** M2 builds PCM; M6 adds DoP-mode re-opens; M7 adds the full failure table.

##### 40. `./mac/Daemon/sender.c`
*   **Proposed Changes**: the sender thread per Technical Plan → Pacing.
    *   **Uses:** `eta_anchor_read`, `eta_target_pos`, `eta_convert` and `eta_split`.
    *   **Buffers:** preallocated packets.
    *   **Counters:** overrun skip, late cycles and sender underruns.
    *   **Histogram:** send spacing (diagnostic).
    *   **Scope:** M2 builds PCM; M6 adds the DoP scan and `eta_dop_to_dsd32`.

##### 41. `./mac/Daemon/source_test.c`
*   **Proposed Changes**: for `eta play`. It writes test-signal frames or decoded file data into the ring in place of the plug-in, and publishes its own timeline with `eta_lap_next` and the current offset.
    *   **Inputs:** WAV (PCM), DSF and DFF.
    *   **While `play` runs:** `etad` ignores the plug-in's `io_running`. The device shows as busy.
    *   **Scope:** M2 builds the test signal and WAV; M6 adds DSF and DFF.

##### 42. `./mac/Daemon/transport_bpf.c`
*   **Proposed Changes**:
    *   **`bpf_open(ifname, &tx, &rx)`:** sets up per Technical Plan → Transport, with `BIOCSBLEN` set to 32 KiB first.
    *   **`bpf_set_peer(rx, mac)`:** replaces the filter after pairing.
    *   **`bpf_send(tx, buf, len)`:** a synchronous `write()`.
    *   **Receiving:** a dispatch read source on `rx`, reading 32 KiB at a time and walking the `bpf_hdr` records.

##### 43. `./mac/Daemon/transport_nw.c` *(conditional: only if BPF fails M0)*
*   **Proposed Changes**:
    *   `nw_ethernet_channel` on the interface found through `nw_path_monitor` → `nw_path_enumerate_interfaces` → `nw_interface_get_name`.
    *   Sends from a pool of preallocated `dispatch_data_t`, each returned by its completion handler.
    *   Needs item 47.

##### 44. `./mac/Daemon/transport_udp.c` *(conditional: only if both raw-Ethernet paths fail)*
*   **Proposed Changes**: bound to `[::]:port` with `IPV6_BOUND_IF`, `IPV6_JOIN_GROUP ff02::1` and `IPV6_DONTFRAG`.

##### 45. `./mac/Daemon/stats.c`
*   **Proposed Changes**: answers `status` and `histo_dump` from histogram snapshots, counters and the receiver's last STATUS.

##### 46. `./mac/Daemon/etad.conf`
*   **Proposed Changes**: one key, `interface` (default `auto`).

##### 47. `./mac/Daemon/Helper-Info.plist`, `./mac/Daemon/etad.entitlements` *(conditional: only with item 43)*
*   **Proposed Changes**:
    *   Bundle ID `com.etaaudio.helper`, packaged as `ETAHelper.app`.
    *   Entitlements: `com.apple.developer.networking.custom-protocol`, `com.apple.application-identifier` (`TEAMID.com.etaaudio.helper`) and `com.apple.developer.team-identifier`.
    *   Profile at `Contents/embedded.provisionprofile`.
    *   The launchd plist then uses `BundleProgram`.

#### Mac CLI, build and installer

##### 48. `./mac/dev_install.sh`
*   **Proposed Changes**: for development, M2 onward.
    1.  Copies the built driver, daemon, plist and CLI to the Install layout paths.
    2.  Creates the `_eta` user if missing (`dscl`).
    3.  Runs `launchctl bootstrap system` and `killall coreaudiod`.

    Builds are signed ad hoc (`codesign -s -`); macOS accepts ad-hoc-signed HAL plug-ins on a development machine. `--remove` undoes it.

##### 49. `./mac/CLI/eta_main.c`
*   **Proposed Changes**: connects to `com.etaaudio.etad.cli`. Subcommands:
    *   `eta status`
    *   `eta histo --dump <file.csv>`
    *   `eta pair --reset`
    *   `eta play --format <f> --rate <Hz> (--testsignal <seed> | --file <path.wav|.dsf|.dff>) [--seconds n]`
    *   `eta play --stop`

##### 50. `./mac/project.yml`
*   **Proposed Changes**: XcodeGen spec with:
    *   **Targets:**
        *   `ETA.driver` (`type: bundle`, `WRAPPER_EXTENSION = driver`)
        *   `etad` (tool)
        *   `eta` (tool)
        *   `eta-mkfile` (tool)
    *   **Shared scheme:** `All`.
    *   **Settings:** arm64, `-O2`, Hardened Runtime; deployment target from M0.

##### 51. `./mac/Installer/com.etaaudio.etad.plist`
*   **Proposed Changes**: keys:

    | Key | Value |
    |---|---|
    | `Label` | `com.etaaudio.etad` |
    | `Program` | `/Library/Application Support/ETA/etad` |
    | `MachServices` | `{com.etaaudio.etad: true, com.etaaudio.etad.cli: true}` |
    | `KeepAlive` | true |
    | `RunAtLoad` | true |
    | `ProcessType` | Interactive |
    | `AssociatedBundleIdentifiers` | [`com.etaaudio.driver`] |

##### 52. `./mac/Installer/preinstall`, `postinstall`, `uninstall.sh`
*   **Proposed Changes**:
    *   **preinstall:**
        1.  `launchctl bootout system/com.etaaudio.etad` (errors ignored).
    *   **postinstall:**
        1.  Create the `_eta` user if missing.
        2.  Create `state/` owned by `_eta`.
        3.  Don't overwrite `etad.conf` or `state/`.
        4.  `killall coreaudiod`.
        5.  `launchctl bootstrap system /Library/LaunchDaemons/com.etaaudio.etad.plist`.
    *   **uninstall.sh:**
        1.  Boot out the daemon.
        2.  Remove every Install layout path.
        3.  Delete the `_eta` user.
        4.  `pkgutil --forget com.etaaudio.pkg`.
        5.  `killall coreaudiod`.

##### 53. `./mac/Installer/build_pkg.sh`
*   **Proposed Changes**:
    1.  `cd mac && xcodegen`
    2.  `xcodebuild -scheme All -configuration Release DSTROOT="$STAGE/root" install`, with the install paths per the Install layout set in `project.yml`
    3.  Sign in this order, each with `codesign --force --timestamp --options runtime --sign "$ETA_APP_ID"`:
        1.  the driver bundle
        2.  `eta`
        3.  `etad`, with its profile if conditional item 47 applies

        Never use `--deep`.
    4.  `pkgbuild --analyze --root "$STAGE/root" components.plist`, then set `BundleIsRelocatable` to false
    5.  `pkgbuild --root "$STAGE/root" --component-plist components.plist --identifier com.etaaudio.pkg --version "$VERSION" --scripts mac/Installer --install-location / ETA-component.pkg`
    6.  `productbuild --package ETA-component.pkg --sign "$ETA_INSTALLER_ID" ETA.pkg`
    7.  `xcrun notarytool submit ETA.pkg --key "$ETA_ASC_KEY" --key-id "$ETA_ASC_KEY_ID" --issuer "$ETA_ASC_ISSUER" --wait`
    8.  `xcrun stapler staple ETA.pkg`

    Signing identities and keys come from environment variables; none are stored in the repository.

#### Tests and CI

##### 54. `./tests/test_proto.c`
*   **Proposed Changes**:
    *   round-trips every message
    *   checks SPEC.md hex examples byte for byte
    *   checks every validation rule, including short padded frames

##### 55. `./tests/test_timeline.c`
*   **Proposed Changes**:
    *   **Rates and offsets:** every rate from 44.1 kHz to the DSD1024 word rate, over 8 simulated hours, at −500, 0 and +500 ppm. Also with the offset changing every second at up to 20 ppm/s.
    *   **Assertions:**
        *   `due` changes by at most 2 frames between cycles
        *   total frames match the integral of the rate within one frame
        *   no overflow
        *   a negative `now − anchor.host` is handled
        *   `eta_packets_per_cycle` matches the Pacing table
        *   `eta_split` respects capacity

##### 56. `./tests/test_clock.c`
*   **Proposed Changes**:
    *   **Setup:** a simulated DAC at −300, −80, 0, +80 and +300 ppm, consuming in 1 ms bursts with ±1 ms of reporting noise. STATUS every 100 ms, over 8 simulated hours. Each run starts from both zero and a saved offset.
    *   **Assertions:**
        *   level within 50 ± 10 ms from the first session
        *   no step beyond 20 ppm/s
        *   settles within ±2 ppm in under 10 minutes
        *   freeze after 500 ms without STATUS
        *   pause on receiver and sender underruns
    *   **Records:** the measured peak and settling time for CUJ 6.

##### 57. `./tests/test_format.c`, `./tests/test_dsd.c`
*   **Proposed Changes**:
    *   **Format:** byte-exact conversions for every physical-to-wire pair, and the preference table.
    *   **DSD:**
        *   `eta_dop_check` and `eta_dop_first_marker` for each physical format's marker byte
        *   no false positive on 10 minutes of random PCM
        *   DoP → DSD32 big- and little-endian
        *   DSF and DFF block conversion against reference vectors

##### 58. `./tests/test_testsignal.c`, `./tests/test_conf.c`
*   **Proposed Changes**:
    *   **Test signal:** fill, sync and check round trips, including zero-padded wire formats and an offset start.
    *   **Config:** parsing, and atomic state save.

##### 59. `./tests/fuzz/fuzz_proto.c`, `./tests/fuzz/corpus/`
*   **Proposed Changes**: a libFuzzer target over `eta_validate` and the TLV iterator, seeded with SPEC.md examples.

##### 60. `./tests/ci_loopback.sh`, `./tests/ci/eta-rx.conf`
*   **Proposed Changes**:
    *   **Setup:** a veth pair at MTU 9000 (`sudo ip link`), plus the CI config (`mode = sleep`, no pinning, no `SCHED_FIFO`, status socket in a temporary directory).
    *   **Each run:** `eta-rx --no-alsa --verify --seconds 20` against `eta-send`, at `--max-packet 1500` and `8960`.
    *   **PCM pairs:** S16_LE at 44.1/48 kHz; S32_LE at 44.1/96/192/384/768 kHz; S24_3LE at 192 kHz.
    *   **DSD pairs:** DSD_U32_BE at the DSD64/256/1024 word rates, only when `ETA_DSD=1` (from M6).
    *   **Pass:** every run exits 0.

##### 61. `./.github/workflows/ci.yml`
*   **Proposed Changes**:
    *   **Linux job (from M1):**
        1.  `apt-get install libasound2-dev gcovr cloc shellcheck clang`
        2.  `make -C linux`, then `test`, `coverage`, `analyze`, `shellcheck`, `loc`
        3.  `./linux/fuzz_proto -max_total_time=60 tests/fuzz/corpus`
        4.  `sudo tests/ci_loopback.sh`
    *   **macOS job (added in M2):**
        1.  `brew install xcodegen`
        2.  `cd mac && xcodegen && xcodebuild -scheme All build CODE_SIGNING_ALLOWED=NO`

### Milestone order

| # | Milestone | Files | Exit test |
|---|---|---|---|
| **M0** | Feasibility tests | 7, throwaway code | `docs/spikes/M0.md` complete; this design revised for every conditional item and Open Question |
| **M1** | **SPEC.md approved first.** Then shared code and Linux-to-Linux PCM. | 1–6, 8–11, 13–33, 54–56, 57 (format part), 58–61 (Linux job) | CI loopback passes for PCM. On reference hardware: 1 hour of Redbook from `eta-send` on a Linux PC. 99.9% of arrival spacings within 500 ± 50 µs; `--verify` exits 0. |
| **M2** | Mac sender from a test source | 36–42, 45, 46, 48, 49, 50, 51, 61 (macOS job) | After `dev_install.sh`, `eta play --testsignal` for 1 hour → `eta-rx --verify` exits 0 |
| **M3** | Plug-in, Redbook through a real player | 34, 35 | A 10-minute `eta-mkfile` Redbook WAV played in Audirvana (exclusive mode): `eta-rx --verify` exits 0, zero gaps. Also on an `S32_LE`-only DAC. |
| **M4** | Clock loop on hardware | tuning in 10 and 16 | 8-hour test passes Goals 1 and 6 on two different DACs, one at least 100 ppm off nominal |
| **M5** | All PCM rates and switching | 22, 34 | `--verify` through a player at every rate the DAC supports. At each switch, `--verify` reports only silence between the two streams. |
| **M6** | DSD (optional feature) | 12, 57 (DSD part), 22, 34, 39, 40, 41, 60 (`ETA_DSD=1`) | CUJ 4 on a native-DSD DAC; DoP passthrough on a DoP-only DAC; DSD1024 if M0(f) passed, otherwise via `eta play` of a DSF |
| **M7** | Faults and the 1500 fallback | 39 | CUJ 5 and CUJ 8; every failure-table row checked by hand |
| **M8** | Installer | 52, 53 | Clean install, upgrade and uninstall on a fresh Mac (no files or receipts left); notarization passes |

**M0 tests:**

*   **(a) Mac network path:** BPF vs `NWEthernetChannel`. Measure send cost, allocation and spacing at MTU 1500 and 9000, and check that `BIOCSETIF` re-binds as `_eta`.
*   **(b) Plug-in clock:** timestamps with synthetic ±500 ppm drift at 20 ppm/s; choose `ClockAlgorithm`.
*   **(c) Mac send timing:** spacing under load, with the corrected work interval calls.
*   **(d) Receiver real time:** `PREEMPT_RT`, throttling off, isolated core, fair server at 0 and nonzero. 8 hours each, with hardware timestamps, stall, kernel-thread backlog and thermal logs.
*   **(e) Fault behavior:** the device kept alive during an unplug.
*   **(f) DSD (only if DSD is wanted):** players at 1,411.2 and 2,822.4 kHz, and `snd-usb-audio` at DSD word rates.
*   **(g) Plug-in host:** the host process identifier and Mach service lookup.
*   **(h) Mac Ethernet adapter:** whether the AX88179 supports MTU 9000.

**Per-milestone scope of shared files:**

*   `alsa_out.c`: PCM up to 192 kHz in M1, all rates in M5, DSD in M6.
*   `ETADriver.c`: Redbook formats in M3, all PCM in M5, DoP rates in M6.
*   `control.c` and `sender.c`: PCM in M2, DoP in M6, the full failure table in M7.
*   `source_test.c`: test signal and WAV in M2, DSF and DFF in M6.
*   `eta_clock.c`: built and simulated in M1, tuned on hardware in M4.
*   Conditional items 43, 44 and 47: created only if M0 calls for them.

### Verification Plan

*   **Build:** `make -C linux`; `cd mac && xcodegen && xcodebuild -scheme All build`.
*   **Unit tests:** `make -C linux test` runs tests 54–58 under AddressSanitizer and UndefinedBehaviorSanitizer.
*   **Static analysis:** `-Wall -Wextra -Werror`, `make -C linux analyze` and `make -C linux shellcheck`.
*   **Fuzzing:** `./linux/fuzz_proto -max_total_time=60 tests/fuzz/corpus` in CI. No crash allowed.
*   **Coverage:** `make -C linux coverage`; fails below 90% line coverage of `common/`.
*   **End to end:**
    *   **CI loopback:** `sudo tests/ci_loopback.sh`.
    *   **Reference hardware:** Mac mini built-in Ethernet → CM4 + i210 (AudioLinux, `PREEMPT_RT`) → USB DAC. At least one DAC that accepts only `S32_LE`.
    *   **Bit-perfect through CoreAudio:** `eta-mkfile` files played in exclusive mode by a named player, with `eta-rx --verify`.
    *   **Goal 1:** receiver hardware-timestamp arrival histogram, ALSA write histogram and sequence-gap count, from `eta-rx --status`.
        *   Pass: 99.9% within 500 ± 50 µs for both, and zero gaps.
        *   Run idle, during 4K video playback, and during a large file copy on the Mac.
    *   **Soak:** 8 hours, logging `eta status` every minute (level, ppm, gaps, histogram summaries), `dmesg` (no RCU stalls), kernel-thread run queues on the polling core, and the board's throttling status.
    *   **Receiver CPU:** `mpstat -P ALL 1` for 10 minutes at 44.1 and 192 kHz. The polling core is expected at 100%; the other cores must stay within Goal 8.
    *   **Adapter matrix:** the cycle test for each row of `docs/HARDWARE.md`, with results recorded there.

--------------------------------------------------------------------------------

*Drafted with EGM*
