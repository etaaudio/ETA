# Roon and Tune to ETA receivers, without Core Audio

*   **Author:** ETA Audio
*   **Status:** Approved by the owner. Nothing is built; Step 0, the test with the real Roon and Tune, decides whether it will be
*   **Date:** 2026-12-24

--------------------------------------------------------------------------------

## Overview

Roon Server or Tune sends music to ETA's background service on the same Mac. The service passes it to an ETA receiver over ETA. macOS's sound system, Core Audio, is not in the path.

```text
Roon or Tune ──► ETA's service on the Mac ──► ETA (cable or network) ──► ETA receiver ──► DAC
```

To them, the receiver chosen in ETA Player looks like a Squeezebox: an older network player that both still support. One new program serves both, because both speak the same protocol.

**In this document, "Roon" stands for whichever of the two is in use,** except where Tune is named.

## The Problem

Roon can already play to ETA on a Mac, through the "ETA" sound output. That has three limits:

1.  **Roon doesn't show where the music goes.** It shows an output called "ETA", not the receiver's name, and offers the rates of a Mac sound device.
2.  **Core Audio is in the path.** Bit-perfect playback depends on settings outside ETA: Roon's exclusive mode, ETA's volume at 100%, and no other app playing.
3.  **The usual way around it leaves ETA out.** With Roon Bridge on the receiver, Roon sends to the Pi with its own protocol, so ETA doesn't carry the music. Of our systems, only ODE offers Roon Bridge.

**What this does not fix.** With exclusive mode on and the volume at 100%, today's path can already deliver every sample unchanged. This design doesn't claim to sound better. It gives control: the receiver by name inside Roon, and fewer settings that can change the music.

**The strongest reason not to build it.** Roon's help page says it doesn't support or test software that imitates a Squeezebox: "you are on your own". A Roon update could break this. Tune's website does name Squeezelite, the best-known imitation, as a supported player, so the work isn't lost if Roon stops accepting it. The "ETA" sound output stays as the way back for both.

## Goals

In priority order. If two goals conflict, the higher one wins.

1.  **Core Audio is not used.** From Roon Server to the ETA packets, no sample passes through a macOS sound device. Check: ETA's own sound output stays idle while Roon plays.
2.  **Bit-perfect.** With Roon's volume control and sound processing off, the samples that reach the DAC are the same as in the file. Check: play a known test file from Roon and compare every sample at the receiver.
    *   16- and 24-bit stereo.
    *   44.1, 48, 88.2, 96, 176.4 and 192 kHz, where the DAC accepts them.
    *   Roon is told the highest rate the DAC accepts. If a song has a lower rate that this DAC skips, the music stops and ETA Player names the rate. Nothing is converted.
3.  **The receiver shows up in Roon.** Roon shows one player: the receiver that is turned on in ETA Player, with its name. With several turned on, they are still one player, because they play the same music together. Choosing another receiver happens in ETA Player.
4.  **The DAC sets the pace.** As with the rest of ETA, nothing is resampled. Check: 1 hour from Roon with no gaps and no dropouts, on the safe settings (20 ms buffer, 0.5 ms sends).
5.  **Roon's buttons work.** Play, pause, next, previous and jumping within a song. Songs in the same format follow each other without a gap.
6.  **One switch.** "Show in Roon and Tune" in ETA Player, off at first. While it is off, nothing new runs or listens on the network.
7.  **Our own open code.** Written from public descriptions of the protocol, under our MIT license. No code is copied from Squeezelite, whose GPL license doesn't fit ours.

## Non-Goals

*   Tune's own protocol (OAAT), and Tune Bridge, which is Tune's remote access and not an audio output.
*   Roon and Tune at the same time on one Mac. Both need the same port (3483), so only one can be the server.
*   Roon Ready. It is made for hardware makers and needs Roon's approval.
*   Any claim that it sounds better.
*   Apple Music, Spotify and browsers. They still use Core Audio.
*   Choosing a receiver inside Roon, or different songs on two receivers at the same time.
*   Joining receivers into a group inside Roon. ETA Player stays the place for that.
*   Rates above 192 kHz, and DSD, in the first version. Users report that Roon stops at 192 kHz/24-bit for this kind of player. The "ETA" sound output still covers higher rates.
*   A volume control in Roon. The volume stays fixed so the samples stay unchanged.
*   Windows and Linux in the first version.
*   Roon Server or Tune on another computer, in the first version. They must run on the same Mac as ETA.
*   Changes to the receivers or to the ETA protocol.

## Open Questions

These need a small test with a real Roon Server and a real Tune before anything is built. If both answer no to the first, this design stops.

*   **Does the current Roon accept an imitation at all?** The reports from users that we found are from 2016 to 2022.
*   **What does Roon send?** Is it always lossless, and does it change the samples or the rate for this kind of player? How does it describe 88.2, 176.4 and 192 kHz? The public protocol pages list no codes for them.
*   **Does Tune accept it, and up to which rate?** Its website names Squeezelite players but gives no rate for them.
*   **Does Tune free the port when it isn't used, and does Roon?** That decides what the setup steps say about switching between them.
*   **Does Roon show the name we give?** If not, the user names each receiver once in Roon.

## Critical User Journeys (CUJs)

### CUJ 1: First-time setup

*   **Given**: a Mac with Roon Server and ETA, and an ETA receiver that is turned on in ETA Player. No Lyrion (Logitech Media Server) runs on the network: Roon's help page says the two clash.
*   **When**: the user turns on "Show in Roon and Tune" in ETA Player, and turns on Squeezebox support in Roon's settings.
*   **Then**: the receiver appears in Roon's audio settings within 10 seconds. The user enables it there once.

### CUJ 2: Play an album

*   **Given**: setup is done, and the Mac's own sound output is the built-in speakers.
*   **When**: the user picks the player with the receiver's name in Roon and plays an album.
*   **Then**: the music comes from the receiver's DAC at the album's own rate. Mac alert sounds stay on the Mac's speakers. The songs follow each other without a gap.

### CUJ 3: The receiver goes away

*   **Given**: Roon is playing to a receiver.
*   **When**: the receiver is unplugged.
*   **Then**: Roon stops within a few seconds instead of appearing to play. When the receiver is back, it returns in Roon under the same name, without a new setup.

### CUJ 4: Tune instead of Roon

*   **Given**: Tune runs on this Mac, and Squeezebox support is off in Roon.
*   **When**: the user turns on "Show in Roon and Tune".
*   **Then**: the receiver shows up as a zone in Tune, and plays the same way.

### CUJ 5: A Roon update breaks it

*   **Given**: a new Roon version no longer accepts the imitation.
*   **When**: the user tries to play.
*   **Then**: the "ETA" sound output still works in Roon. ETA Player shows that Roon isn't connected and points to that output.

## Technical Plan (Architecture)

### The parts

```text
 Mac
┌───────────────────────────────────────────────────────────────────────┐
│ Roon Server, or Tune                                                  │
│    │ Squeezebox protocol, inside this Mac only (127.0.0.1, TCP 3483)  │
│    │ + the music itself (HTTP, from the same server)                  │
│    ▼                                                                  │
│ eta-bridge  (new, small program)                                      │
│    │ raw samples + commands, over a private channel                   │
│    ▼                                                                  │
│ etad  (ETA's service)                                                 │
│    queue ──► ring ──► sender                                          │
└──────────────────────────│────────────────────────────────────────────┘
                           │ ETA, unchanged
                           ▼
                     ETA receiver ──► DAC

 Core Audio and ETA's sound output: not in this path
```

| Part | New or changed | Job |
|---|---|---|
| `eta-bridge` | New program | Is the "Squeezebox" Roon talks to. Turns what Roon sends into plain samples. |
| `etad` | Changed | Starts and stops the bridge. Takes its samples through the path `eta play` already uses. |
| ETA Player | Changed | The switch "Show in Roon and Tune", and one line saying whether Roon is connected. |
| Receivers, ETA protocol | Unchanged | |

### Why the existing playback path fits

`eta play` already bypasses Core Audio. Its thread (`mac/Daemon/source_test.c`) fills the same ring that ETA's sound output fills, follows the DAC's clock, and marks the stream as bit-perfect. Today it has two sources: files and a test signal. Roon becomes a third one. The sender, the clock control and the receiver don't change.

One difference matters. A file is loaded into memory before it plays, so it can't run dry. Roon's music arrives while it plays, so it can.

### The bridge is its own program

This was the owner's choice (2026-12-24): a crash in the part that reads Roon's data must not stop the rest of ETA.

*   **Started by `etad`, not by macOS.** `etad` starts it when the switch goes on and ends it when the switch goes off. There is no second background service to install. It runs as ETA's own limited user, never as an administrator.
*   **A private channel.** `etad` creates the connection and hands one end to the bridge. No other program can connect to it, and no new port opens on the network.
*   **If it crashes,** Roon's music stops. `etad` starts the bridge again after 1 second, then waits longer each time, up to 1 minute. Other ETA playback goes on.

### Talking to Roon or Tune

The bridge doesn't choose between them. It talks to whichever one answers on port 3483, and shows its name in ETA Player. It has no code of its own for Roon or for Tune, unless Step 0 finds a difference that needs it.

*   **Connecting.** The bridge connects to the server on this Mac, as one player. If no server is there, it tries again every 10 seconds.
*   **Identity.** A player needs a hardware address. The bridge makes one from the ID of the receiver that sets the clock (the first one turned on). So Roon keeps its settings for each receiver, and recognises it after a restart. The address is marked as made up, so it can't match a real device.
*   **What it says it can play.** The highest rate the receiver's DAC accepts, up to 192 kHz. With several receivers, the highest rate they all accept. `etad` already knows this for the receivers in use.
*   **Fetching the music.** Roon tells the player where to fetch each song. The bridge only fetches from Roon on this Mac, and refuses any other address.
*   **Plain samples or FLAC.** The bridge asks for plain samples (PCM) first, because nothing needs unpacking. If the test shows that Roon can't describe 176.4 and 192 kHz that way, it asks for FLAC, which carries its own rate. ETA already has its own FLAC reader, but that one needs the whole song in memory first, so it would have to learn to read a song as it arrives.
*   **Volume.** Volume commands from Roon are ignored, so the samples stay unchanged. The setup steps tell the user to set Roon's volume to fixed. Otherwise Roon may show a slider that does nothing.

### From the bridge to `etad`

Each message has a type, a length and its content.

| From the bridge | Meaning |
|---|---|
| `START` | Sample format, rate, song name |
| `DATA` | Samples, exactly as Roon sent them |
| `NEXT` | The samples from here on belong to the next song, in the same format |
| `END`, `PAUSE`, `RESUME`, `STOP` | As the names say |

| From `etad` | Meaning |
|---|---|
| `RECEIVER` | What to show in Roon: ID, name, highest rate. Sent at the start and on every change; empty if there is none |
| `POSITION` | How far the DAC has got, 4 times a second |
| `STOPPED` | Playback ended from this side, and why |

*   **The queue.** `etad` holds up to 2 seconds of music. When it is full, `etad` stops reading, the bridge stops reading, and Roon waits. Nothing is thrown away.
*   **Starting.** Playback starts when half a second is in the queue, or the whole song if it is shorter.
*   **Running dry.** If the queue empties in the middle of a song, playback pauses and starts again at the next sample once half a second is there. No samples are lost or repeated. The user hears a pause, and ETA Player counts it.
*   **Jumping and skipping.** The queue is emptied, and a new stream starts.
*   **What Roon's clock shows.** The bridge reports what the DAC has played, not what was sent.
*   **Checking.** `etad` checks every message: known type, sensible length, known format and rate. On a bad one it ends the bridge and starts it anew.

### Which receiver plays, and who wins

*   **ETA Player decides.** Roon's music goes to whatever is turned on there, as with every other source.
*   **Several receivers** show up as one player, called "Beta-OS + 1 more" for example.
*   **Changing the receiver in ETA Player while Roon plays** stops the music. The old player leaves Roon, and the new one appears. The user presses play there.
*   **Roon and ETA Player's own playback.** The newest one wins.
*   **Roon and ETA's sound output.** Roon wins while it plays, as `eta play` does today. A Mac alert sound can't interrupt the music.
*   **A receiver that another computer is playing to.** ETA's existing rules apply unchanged.
*   **"Move to another receiver by itself"** (new in 1.1.8) does nothing while Roon plays. Roon shows that receiver as the one that plays, so the music stops instead of coming out somewhere else.

### When something goes wrong

| What happens | What the user sees |
|---|---|
| Roon Server isn't running | ETA Player: "Waiting for Roon" |
| Squeezebox support is off in Roon | The same, with the place to switch it on |
| A Roon update refuses the bridge | "Roon isn't connected. Use the ETA output in Roon instead." |
| The receiver is unplugged | Playback in Roon stops within a few seconds. The player leaves Roon's list after 60 seconds, and returns under the same name |
| The DAC can't play a rate | Playback stops, and ETA Player says which rate |
| Roon, Tune and Lyrion: two of them run on the same Mac | Only one can have the port. ETA Player shows which one the bridge reached |

### Order of work

**Step 0 decides whether the rest happens.** A throwaway test program pretends to be a Squeezebox and only collects what Roon sends. It needs no receiver and makes no sound. The user switches on Squeezebox support in Roon and plays a few test files to it, in under 5 minutes. Then the same with Tune, with Squeezebox support in Roon off. Tune isn't on the owner's Mac yet: the owner installs it.

| Question | Go on if |
|---|---|
| Does Roon or Tune list and accept it? | At least one does. If neither, the design stops. If only one, it goes on for that one |
| Are the samples exact at 44.1 kHz/16-bit and 96 kHz/24-bit? | Every sample is the same. A server that changes them is left out |
| 88.2, 176.4 and 192 kHz? | Any result. It decides plain samples or FLAC, and the highest rate |
| Does it show the name we give? | Any result. It decides what the setup steps say |

1.  `etad` takes streamed samples, tested with a pretend bridge.
2.  `eta-bridge`, tested with a pretend Roon.
3.  The switch and the status line in ETA Player.
4.  A real test: Roon Server, then Tune, with the Mac, βETA OS on the Pi and the DAC.

## Alternatives Considered

### Alternative A: Keep using the "ETA" sound output

*   **How it works**: Roon plays to ETA's sound output with exclusive mode on. This works today.
*   **Pros**: Nothing to build. Can already be bit-perfect. No 192 kHz limit from the Squeezebox route. Roon supports this kind of output.
*   **Cons**: Core Audio is in the path. Roon shows "ETA", not the receiver.
*   **Reason for Rejection**: It misses the two things the owner asked for: no Core Audio, and the receiver visible by name in Roon. It stays as the way back, and it is what remains if Step 0 fails.

### Alternative B: Roon Ready

*   **How it works**: Roon's own technology is built into ETA, and Roon approves it.
*   **Pros**: Supported by Roon. No fear of the next update. Roon lists rates up to 768 kHz, and DSD.
*   **Cons**: Roon describes it for hardware makers, and doesn't say whether software on a Mac can qualify. It needs an agreement, and devices left with Roon for testing. Their code may not fit ETA's open license.
*   **Reason for Rejection**: On a receiver, Roon's protocol would carry the music instead of ETA. On the Mac, it depends on an answer from Roon that may be no. The owner chose the Squeezebox player (2026-12-24). If Roon ever says yes, the bridge is the only part that would be replaced.

### Alternative C: Roon Bridge on the receiver

*   **How it works**: Roon's own free program runs on the Pi, and Roon sends straight to it. ODE offers this.
*   **Pros**: Made by Roon. Core Audio isn't used.
*   **Cons**: ETA doesn't carry the music. Lyte OS and βETA OS don't have it, and adding a large closed program goes against their one-job design.
*   **Reason for Rejection**: The owner wants Roon Server to send to the receiver through ETA.

### Alternative D: A network speaker (UPnP)

*   **Pros**: An open standard that many other player apps can send to.
*   **Cons**: It isn't on Roon's list of supported outputs.
*   **Reason for Rejection**: It doesn't work with Roon.

### Alternative E: AirPlay or Chromecast

*   **Pros**: Roon supports both.
*   **Cons**: Roon's help page says its AirPlay output is limited to 16-bit/44.1 kHz. ETA would have to imitate a Chromecast, and Google controls which devices count as one.
*   **Reason for Rejection**: AirPlay can't carry hi-res music unchanged. Chromecast depends on another company's approval.

### Alternative F: Use Squeezelite itself

*   **How it works**: Ship the existing open Squeezelite program and read its output, instead of writing our own player.
*   **Pros**: Much less to write. People have used it with Roon for years.
*   **Cons**: It is under the GPL license. Shipping it means publishing its source and keeping it apart from our MIT code. Its output would still need a way into `etad`, and pausing and song changes would be harder to follow from outside.
*   **Reason for Rejection**: The goals ask for our own open code. If writing the player turns out much larger than planned, this is the first alternative to look at again.

### Alternative G: Tune's own protocol (OAAT)

*   **How it works**: ETA poses as a Tune Endpoint.
*   **Pros**: Tune lists rates up to 768 kHz, and DSD512. The protocol is published, and others may write their own versions. It could run beside Roon.
*   **Cons**: A second protocol to build and test. Tune says commercial products need a license.
*   **Reason for Rejection**: The Squeezebox player reaches Tune with almost no extra work. The owner chose it (2026-12-24).

### Alternative H: Put the Roon part inside `etad`

*   **Pros**: Less code, and one program.
*   **Cons**: A crash caused by Roon's data stops all ETA playback until the service restarts.
*   **Reason for Rejection**: The owner chose a separate program (2026-12-24).

--------------------------------------------------------------------------------

## Non-Functional Requirements

*   **Security.** The bridge connects only to `127.0.0.1` and opens no port. It runs as `_eta`, the limited user `etad` already runs as. Another program on this Mac could pose as Roon Server, so everything the bridge reads is checked for size and range before use.
*   **Load.** With the switch off: no process, no timer. With it on and nothing playing: under 1% of one core.
*   **Memory.** Plain samples: under 20 MB. FLAC: the packed song too, at most 1 GB.
*   **Going back.** Switch it off, or choose the "ETA" output in Roon. Installing an older ETA leaves one small unused file, which the uninstaller removes.

### Additional Resources

*   [ETA's design](eta_design.md) and [groups](multi_receiver.md)
*   [SlimProto, the Squeezebox protocol](https://lyrion.org/reference/slimproto-protocol/). The page warns that it is wrong about lengths in places.
*   [Roon: Squeezebox Setup](https://help.roonlabs.com/portal/en/kb/articles/squeezebox-setup)
*   [Roon: supported outputs](https://help.roonlabs.com/portal/en/kb/articles/faq-what-audio-outputs-or-devices-are-supported-by-roon)
*   [Tune: playback zones](https://tune.audio/en/playback-zones), [Tune Endpoint](https://tune.audio/en/docs/tune-endpoint) and [OAAT](https://tune.audio/en/oaat)
*   [Roon Ready](https://help.roonlabs.com/portal/en/kb/articles/roon-ready)

### Future Improvements

*   Roon Server or Tune on another computer. This needs one address setting.
*   Tune's own protocol, for rates above what the Squeezebox player reaches, and DSD.
*   DSD, if Step 0 shows that Roon sends it unchanged.
*   Windows and Linux.

--------------------------------------------------------------------------------

## Detailed Implementation Plan

Nothing below starts before Step 0 has passed. The code goes on branches called `squeezebox-player` in three projects, in this order: eta-protocol, eta-sender, ETA. They build on ETA 1.1.8.

### Step 0: the test with the real Roon and Tune

*   A throwaway Python program in a temporary folder, not in any project. It connects to `127.0.0.1:3483` as a player, and saves what the server sends.
*   Test files: quiet tones (-40 dB) with a changing pattern in the lowest bits, saved as FLAC at 44.1/16, 88.2/24, 96/24, 176.4/24 and 192/24. `eta-mkfile`'s own signal is loud noise, so it isn't used here: the user could play it to real speakers by mistake.
*   It tries plain samples first, then FLAC.
*   The results go into `docs/spikes/squeezebox.md`, also if they are bad.

### Messages between `etad` and the bridge

A stream connection inside the Mac (`socketpair`). Every message: type (1 byte), three zero bytes, length (4 bytes, little-endian), content. No message is longer than 64 KB.

| Type | Name | Content |
|---|---|---|
| 1 | `START` | sample format (4 bytes: ETA's own numbers for 16, 24 or 32 bits), rate (4), frames in the song or 0 (8), name (up to 127 bytes) |
| 2 | `DATA` | whole stereo frames |
| 3 | `NEXT` | frames in the song or 0 (8), name |
| 4 | `END` | none. No more samples; play what is queued |
| 5, 6, 7 | `PAUSE`, `RESUME`, `STOP` | none |
| 8 | `STATE` | state (1 byte: waiting, connected, refused), server name |
| 64 | `RECEIVER` | ID (32 characters), highest rate (4), name length (1), name. No content: no receiver, so leave the server |
| 65 | `POSITION` | song number since `START` (4), frames of it played (8) |
| 66 | `STOPPED` | reason (1 byte: another source, receiver gone, rate refused, user), text |

### Squeezebox side, fixed choices

*   Player type 12 (SqueezePlay), revision 0, with the capability text: model names, `MaxSampleRate`, and `pcm` or `flc` from Step 0.
*   Hardware address: the first 6 bytes of the receiver's ID, with the "locally made" bit set and the "group" bit cleared.
*   Handled commands: `strm` (start, pause, unpause, stop, flush, status), `setd` (name), `vers`, `serv` (ignored), `audg` (ignored), `aude` (ignored). Unknown commands are skipped by their length.
*   Reports: connected, headers received, buffer ready, song started, ready for the next song, ran dry, paused, resumed, and a regular one every second.
*   "Ready for the next song" is sent once the last byte of a song has arrived. "Song started" is sent when the DAC reaches it, from `POSITION`.
*   No data from Roon for 30 seconds: close and connect again.

### Target Files to Create/Modify

#### eta-protocol

| File | Change | Why |
|---|---|---|
| `docs/status-socket.md` | Modify | Describes `squeezebox on`, `squeezebox off` and the `squeezebox` part of `status` |
| `common/eta_flac.c`, `common/eta_flac.h` | Modify, only if Step 0 needs FLAC | Read a song while it is still arriving: one new call that says how much is there, and whether that is all |
| `tests/test_decode.c` | Modify, only with the above | The same song in one piece and in random pieces must give the same samples |

#### eta-sender

| File | Change | Why |
|---|---|---|
| `mac/Bridge/main.c` | Create | Start, the private channel, one loop for everything |
| `mac/Bridge/slim.c`, `mac/Bridge/slim.h` | Create | Reads and writes Squeezebox messages. No network code in it, so it can be tested by itself |
| `mac/Bridge/player.c`, `mac/Bridge/player.h` | Create | One player: fetches songs, turns them into frames, song changes, reports |
| `mac/Bridge/build.mk` | Create | Builds and signs `eta-bridge`, and its tests |
| `mac/Shared/eta_bridge_msg.h` | Create | The message table above, shared by both programs |
| `mac/Daemon/bridge.c` | Create | Starts, watches and restarts the bridge; checks its messages; sends the receiver and the position |
| `mac/Daemon/source_test.c` | Modify | The third source: a 2-second queue, running dry as a pause, song changes without a gap |
| `mac/Daemon/etad.h` | Modify | Declarations for the two files above |
| `mac/Daemon/control.c` | Modify | Saves the switch, adds `squeezebox` to `status`, tells `bridge.c` when the receiver changes and which rate all of them accept, holds "move by itself" while Roon plays |
| `mac/Daemon/status_sock.c` | Modify | The commands `squeezebox on` and `squeezebox off` |
| `mac/Daemon/etad_main.c` | Modify | Starts `bridge.c`; ends the bridge when `etad` ends |
| `mac/Daemon/build.mk` | Modify | Adds the new tests |
| `mac/Makefile` | Modify | Includes `Bridge/build.mk`, adds the targets `bridge` and `test-bridge` |
| `mac/App/EtaPanel.swift` | Modify | The switch and the status line. Shown only if `status` has a `squeezebox` part, so BAE Player, which shares this file, doesn't show it |
| `tests/test_slim.c` | Create | Messages: good, cut short, too long, unknown |
| `tests/test_bridge.c` | Create | The bridge with a pretend Roon: every sample compared, songs without a gap, pause, jump, a server that disappears |
| `tests/test_play_stream.c` | Create | `etad`'s side with a pretend bridge: running dry, bad messages, a crash in the middle of a song |
| `tests/mac.sh` | Modify | Runs `test-bridge` |
| `man/etad.8` | Modify | Describes the bridge |

#### ETA

| File | Change | Why |
|---|---|---|
| `mac/Makefile` | Modify | Passes on the targets `bridge` and `test-bridge` |
| `mac/App/build.mk` | Modify | Puts `eta-bridge` in the app beside `etad` |
| `mac/App/Install.swift` | Modify | Installs it from the app, and notices an old one |
| `mac/Installer/install.sh` | Modify | Installs `eta-bridge` beside `etad` |
| `mac/Installer/uninstall.sh`, `packaging/macos-pkg.sh` | No change | The first removes ETA's whole folder; the second packs the app, which already carries the parts |
| `tests/mac_install_test.sh` | Modify | Checks that it is installed, starts, and is gone after uninstalling |
| `tests/mac.sh` | Modify | Runs `test-bridge` |
| `docs/INSTALL.md` | Modify | How to set it up in Roon and in Tune: Squeezebox support on, fixed volume, sound processing off, only one server at a time |
| `docs/TESTING.md` | Modify | The real test below |
| `docs/spikes/squeezebox.md` | Create | What Step 0 found |
| `PROVENANCE.md` | Modify | It says squeezelite was rejected and nothing reused. Now: written from the public protocol page, no GPL code read or copied |
| `README.md`, `CHANGELOG.md` | Modify | One line each |

### Verification Plan

*   **Build**: `make -C mac` in eta-sender and ETA, for Apple and Intel Macs, with no warnings.
*   **Unit tests**: `sh tests/mac.sh` in both, with the memory checks (`-fsanitize=address,undefined`) already used there.
*   **Broken data**: 1 million changed messages against `slim.c` and against `etad`'s message reader, with no crash.
*   **Every sample**: pretend Roon → bridge → `etad` → pretend receiver, at 44.1/16, 88.2/24, 96/24, 176.4/24 and 192/24. All must be identical.
*   **With the real Roon, the real Tune and the Pi**, on the safe settings, each part under 10 minutes. All of it with Roon; with Tune, the first three rows:

| Test | Passes if |
|---|---|
| Play a CD-quality and a hi-res album | Right rate on the DAC, no gaps counted, ETA's sound output idle |
| Pause, next, previous, jump, 20 times | Music every time |
| Unplug the receiver and plug it in again | Roon stops, and the receiver comes back under its name |
| End the bridge while it plays | ETA goes on, and Roon has its player back within 10 seconds |
| Play from ETA Player during Roon, and the other way round | The newest one plays |
| 1 hour, as six runs of 10 minutes | No gaps, no dropouts |

*   **Release**: first as a pre-release. A full release needs the owner's yes.

--------------------------------------------------------------------------------

*Drafted with EGM*
