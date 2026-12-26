# Songs, sent ahead whole

*   **Author:** ETA Audio
*   **Status:** Approved by the owner on 2026-12-25, first with pieces of 15 seconds, then changed by them to whole songs and all the memory the receiver can spare. Nothing is built; Step 0, the test over Wi-Fi, decides whether it will be
*   **Date:** 2026-12-25

--------------------------------------------------------------------------------

## Overview

When a song starts, ETA Player sends all of it to the receiver, as fast as the network carries it well. The receiver keeps it in memory and plays from there. The next songs follow, until all its memory but 100 MB is full. As music is played, ETA Player keeps filling it up.

```text
Today    ▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪   a small send every 0.5 to 4 ms, all the time

Ahead    ████████························   a song of 5 minutes in about 75 s, then rest
```

Live sound from the Mac (video, games, streaming apps) stays as it is.

## The Problem

On Wi-Fi, the network sometimes stands still for a moment. Today the receiver has at most half a second of music in memory, so a longer pause is heard as a gap. A lost packet is always a gap, because ETA never sends anything twice.

Measured on the owner's Mac over Wi-Fi to a Raspberry Pi 4:

| Setting | Music | Result |
|---|---|---|
| 20 ms, 0.5 ms sends | 44.1 kHz | 2 gaps in 1 minute |
| 500 ms, 1 ms sends (Smooth) | 192 kHz | 20 gaps in 65 seconds, on a busy Mac |
| 500 ms, 4 ms sends | 192 kHz | no gaps in 9 minutes |

**The strongest reason not to build it.** The last row: 500 ms with 4 ms sends already played without a gap. If that holds up, this design only helps when Wi-Fi is worse than the owner's, or drops out for longer than half a second. It also won't sound different when there were no gaps to begin with.

## Goals

In priority order. If two goals conflict, the higher one wins.

1.  **What has arrived plays without a gap, whatever the network does.** Check: play a song, block the network once all of it has arrived, compare every sample at the receiver with the file up to the song's end. Again with the network blocked for 10 s in the middle of sending.
2.  **Bit-perfect.** Every sample that reaches the DAC is the one in the file. The only exception is a fade of 10 ms when the user pauses, stops, skips or jumps, as today.
3.  **Buttons feel the same.** Pause, stop, next, previous and jumping are heard within 0.3 s on a working network. A song starts within 0.5 s.
4.  **The DAC sets the pace.** Nothing is resampled.
5.  **Songs in the same format follow each other without a gap,** as today.
6.  **Old and new work together.** A receiver without this gets songs the way it does today.
7.  **Nothing is written to the card.** The music is in memory only, and the memory is free again when it stops.

## Non-Goals

*   Live sound. It can't be sent before it exists.
*   Any claim that it sounds better.
*   Several receivers playing together, in the first version. They play as they do today.
*   ETA Player on Windows and Linux, in the first version.
*   Copying whole albums to the receiver, or playing on after the Mac is switched off. The song that is stored plays to its end, then the music stops.

--------------------------------------------------------------------------------

## Technical Plan

### How it works

```text
Mac                                       Receiver
song file ─► whole song ──── at once ───► memory for the song ─► DAC
                  ▲                                │
                  ├──── "played up to here" ◄──────┤   10 times a second, as today
                  └──── "these are missing" ◄──────┘   new
```

1.  **The receiver says how much it can store.** A new field in its description (CAPS) gives the memory in bytes. Without that field the Mac never uses this way of sending.
2.  **The Mac asks for it** with a new field when it opens the stream (OPEN).
3.  **Playing starts early.** The DAC starts when 0.5 s has arrived, not after the whole song. So in the first seconds of a song, only a short network pause can be ridden out. With every second of sending, about 3 more are safe.
4.  **The Mac sends until the whole song is gone, and then the next ones, until the memory is full.** Only songs in the same format can follow in one stream. With another format, the next song starts when the current one has been played, with a short pause, as today.
5.  **It keeps the memory full.** Whenever the DAC has played 64 MB, the next 64 MB follow in one go (20 s to 3 min of music). So the network still rests in between. The receiver already reports what it has played 10 times a second, so nothing new is needed for this.
6.  **Lost packets are sent again.** Every packet already carries its exact place in the song. The receiver lists the places it is missing, and the Mac sends those again.

### How fast

A network packet holds about 1,440 bytes, and that can't grow. A whole song is many packets in a row:

| Song of 5 minutes | Size | Packets | Time to send |
|---|---|---|---|
| 44.1 kHz | 106 MB | about 74,000 | 75 s, at 11 Mbit/s |
| 96 kHz | 230 MB | about 162,000 | 75 s, at 25 Mbit/s |
| 192 kHz | 461 MB | about 324,000 | 75 s, at 49 Mbit/s |

*   **Not as fast as the Mac can.** That would overflow the receiver's network queue, and slow down everyone else on the same Wi-Fi. The Mac sends at 4 times playing speed, up to 50 Mbit/s but never below 1.5 times playing speed.
*   **Step 0 measures the right speed.** 4 times is a starting value, not a result.

### Memory on the receiver

The owner's choice (2026-12-25): while ETA Player plays files, the receiver fills all its memory with music, except 100 MB that stay free for the system.

| Raspberry Pi 4 with | Memory for music | 44.1 kHz | 96 kHz | 192 kHz | DSD256 |
|---|---|---|---|---|---|
| 1 GB | about 0.7 GB | 32 min | 15 min | 7 min | 4 min |
| 2 GB | about 1.7 GB | 1 h 20 min | 36 min | 18 min | 10 min |
| 4 GB | about 3.6 GB | 2 h 45 min | 1 h 15 min | 38 min | 21 min |
| 8 GB | about 7.4 GB | 5 h 45 min | 2 h 40 min | 1 h 20 min | 43 min |

*   **Filling it for the first time** takes about a third of the time it then holds, because music is played meanwhile.
*   **The receiver measures its free memory each time songs start,** and takes 100 MB off. If it can't get the memory after all, it offers less instead of failing.
*   These are calculated, not measured. How much each system can really give is part of Step 2.
*   **It is used only while a song plays this way,** and then grows with what has arrived. Otherwise the systems need as little memory as today: about 90 MB in βETA OS.
*   One bit per sample marks what has arrived.
*   **A song that doesn't fit** still plays: it fills the memory, and the rest follows as the DAC makes room.
*   **While it plays, the receiver's memory reading goes up** until only 100 MB are free. That is the music, not a fault.

### Lost packets

*   The receiver looks for holes every 100 ms and lists up to 20 of them in one message (NACK, a type the protocol reserved for this).
*   It lists the hole that will be played first, first. It doesn't ask for sound that would come too late.
*   It can't see that the very end of a song is missing. The Mac notices that: if the receiver's newest place doesn't move for 200 ms, the Mac sends again from there.
*   Packets sent again go before new ones, within the same speed limit.
*   What is still missing when the DAC needs it is silence, and counted as a gap, as today.

### When the network goes away

Two rules today would end the song, so they change for these streams only:

| Rule today | New rule |
|---|---|
| The receiver ends a stream after 2 s without packets | It ends 2 s after its stored music has run out |
| The Mac gives up after 0.5 s without an answer | It keeps the stream as long as the receiver still has music stored, and looks for it meanwhile |

*   **What has arrived plays to its end,** even with the Mac asleep, out of reach or switched off.
*   **The network goes away while sending:** what has arrived plays on. When the network is back, the Mac asks what is missing and goes on.
*   **It doesn't come back in time:** the music stops when the memory is empty. ETA Player then says that the receiver isn't answering, as today. It resumes where the DAC stopped.
*   **From Wi-Fi to the cable in the middle of a song:** the stream starts again at the place that was heard, with a short pause, as today.
*   **A cable straight from the Mac to Lyte OS is pulled out:** the music stops, as today.

### Pause, stop, next and jumping

*   The Mac closes the stream, as today. The new rule: for these streams, the receiver throws away what it stored, after a 10 ms fade.
*   Today the Mac makes that fade. It can't here, as the music has long been sent. The receiver makes it for normal music (PCM). For DSD it goes to DSD silence.
*   Going on means a new stream, from the place the DAC had reached.
*   **Weak point:** if the network is gone at that moment, the receiver doesn't hear about the pause and plays on, up to the end of what is stored: minutes to hours, see the table above. ETA Player shows "Pausing…" and keeps trying until the receiver confirms. The owner accepted this for one song on 2026-12-25; more memory makes it longer.
*   **Next song:** if it is stored already, it still starts as a new stream and is sent again. That is simpler, and wastes some network.
*   **Changing the queue** while later songs are stored: the Mac tells the receiver to forget everything after the current song (FORGET_FROM), waits for its answer, then sends the new songs. The current song plays on without a pause.

### What ETA Player shows

*   **The song and the time** follow what the DAC has played, not what was sent. Otherwise the time would run at 4 times its speed.
*   **The receiver's buffer** under Details for Experts shows how much music is stored, such as "6 min".

### Where the user finds it

**A fourth play mode** (the owner's choice, 2026-12-25). The slider becomes: Quick, Everyday, Smooth, Ahead. "Ahead" is a working name.

*   **Mouse-over text:** "For songs on weak Wi-Fi. Sends whole songs ahead."
*   **Live sound in this mode** uses Everyday's sizes: 20 ms on the cable, 200 ms on Wi-Fi.
*   **The receiver can't do it, or several play together:** the place on the slider is grey, and the mouse-over text says why. If Ahead was already chosen, songs play with Everyday's sizes.
*   **It is a choice of its own,** kept on the Mac. The other three modes are only a buffer and a send size, so ETA can tell them from those two numbers. This one it can't.

Not chosen: making it part of Smooth, or using it for every song without a setting.

### The protocol

Revision 1.19. Old senders and receivers ignore all of it.

| Piece | Where | Content |
|---|---|---|
| AHEAD_BYTES (tag `0x2E`) | CAPS | 8 bytes: the memory for music, in bytes. Over 4 GB is possible |
| AHEAD_FRAMES (tag `0x2F`) | OPEN and OPEN_OK | 4 bytes: how far ahead the sender may send, in frames. The receiver repeats it to agree |
| MISSING (tag `0x30`) | NACK (type `0x21`) | up to 20 times: place (8 bytes), frames (4 bytes) |
| FORGET_FROM (tag `0x31`) | OPEN repeated in the same generation, and its OPEN_OK | 8 bytes: from this place on, nothing is stored any more. Never before the place the DAC has reached |

For a stream with AHEAD_FRAMES:

*   Packets may be up to AHEAD_FRAMES ahead of the play position. Without it the limit stays at 200 ms.
*   The rule of a fixed number of packets in every cycle doesn't apply. The sequence number still counts every packet, also those sent again.
*   The sender doesn't steer its speed to the DAC's clock. It only looks at what has been played.
*   SYNC isn't used.

### Safety

*   Only the paired sender of the running stream can store music, as today.
*   Every place and length is checked against the memory before anything is written.
*   The sender answers at most 10 lists of missing places a second, so a wrong list can't flood the network.
*   **Sound goes first.** In the small receivers, the loop that reads the network also feeds the DAC. A burst must not hold it up, so it reads a limited number of packets, then looks after the DAC again.

--------------------------------------------------------------------------------

## Alternatives Considered

*   **Pieces of 15 seconds, two of them stored.** The first version of this design. It needs only 64 MB and rides out about 15 s. Changed by the owner to whole songs: the longest protection, and the network rests for minutes. It is the way back if the memory turns out not to be there: only the amount stored changes.
*   **One huge send in today's system.** Raise the largest send from 4 ms to a whole song and change nothing else. Rejected: the packets would still leave at once, overflow the receiver, and stay lost.
*   **A larger buffer, filled at normal speed.** It rides out the same dropouts once it is full, and needs most of the same work. Rejected as the main plan, because it takes long to fill or needs a burst anyway, and it isn't what the owner asked for. It is the way back if bursts turn out to disturb the Wi-Fi: only the sending speed changes.
*   **The receiver fetches the file itself.** Ordinary web downloads already repeat lost packets. Rejected: each receiver would need a file server on the Mac, a second network protocol, and programs to unpack FLAC, ALAC and DSD. Lyte OS and βETA OS are made to do one job.
*   **Only the new Wi-Fi default** (200 ms, 4 ms sends). Not an alternative but the first step. It also covers live sound, and is being finished separately.

--------------------------------------------------------------------------------

## Detailed Implementation

In this order. Each step is tested before the next one starts.

### Step 0: is it worth it?

A test program sends 4 minutes of 192 kHz silence without a break from the Mac over Wi-Fi, at 2, 4 and 8 times playing speed, for one minute at most each, and once at normal speed to compare. The receiver counts what arrives while it plays silence beside it. The test counts lost packets and the longest pause. **Stop here** if normal sending with 500 ms and 4 ms sends shows no gaps in the same minutes and there was no pause over 0.4 s: then the simpler setting is enough.

### Step 1: the protocol

| File | Change | Why |
|---|---|---|
| `eta-protocol/docs/SPEC.md` | Revision 1.19: the four tags, NACK, and the exceptions in Sections 4.2, 4.3, 7.3, 8.1, 10.2 and 12 | Others can build it from this |
| `eta-protocol/common/eta_proto.h`, `eta_proto.c` | The tags, and reading and writing NACK | Shared by all senders and receivers |
| `eta-protocol/common/eta_ahead.h` (new) | Pure rules: how much fits, when to send, what to ask for again | One place, testable without a network |
| `eta-protocol/tests` | A test for each rule, and one that loses, swaps and doubles packets at random and compares every sample | The check for goal 2 |

### Step 2: Lyte OS and βETA OS

| File | Change | Why |
|---|---|---|
| `lyte-os/rx/eta.c` | The memory, storing far-ahead packets, NACK, the longer life of a stream, throwing away on close, the fade | βETA OS uses the same file |
| `lyte-os/rx/main.c` | A limit on packets read in one go | Sound goes first |
| `lyte-os` tests | The scenes below, in the emulator | |

### Step 3: ETA on the Mac

| File | Change | Why |
|---|---|---|
| `eta-sender/mac/Daemon/ahead.c` (new) | Unpacks the song ahead, sends it, and sends missing packets again | Today's sending thread paces live sound and stays untouched |
| `eta-sender/mac/Daemon/source_test.c` | Songs go to `ahead.c` when the receiver can and only one is playing. Keeps a list of where each song begins | Song name and time follow the DAC |
| `eta-sender/mac/Daemon/control.c` | The new fields, NACK, and staying in the stream while the receiver has music stored | |
| `eta-sender/mac/App/EtaPanel.swift` | The fourth play mode, and how much has arrived in the buffer row | The slider has three places today |
| `ETA/mac/App/Remote.swift` | The fourth mode, from its own setting | It works out the mode from the two sizes today |
| `eta-sender/mac/Daemon/status_sock.c`, `eta-sender/mac/CLI/eta_main.c`, `eta-protocol/docs/status-socket.md` | A command to switch it on and off | ETA Player and the command line use the same one |
| `eta-sender/tests` | Pause, skip and jumping, with a receiver that loses packets | |
| `ETA/README.md`, `ETA/CHANGELOG.md` | One table row, one question and answer | |

### Step 4: ODE and other Linux receivers

| File | Change | Why |
|---|---|---|
| `eta-receiver/linux/eta-rx/ring.c`, `rx.h`, `poll.c`, `helper.c` | The same as Step 2 | It has its own receiver code |

### Tests

| Scene | Passes when |
|---|---|
| One song at 44.1 kHz and one at 192 kHz | Every sample is the same as in the file |
| 5 packets in 100 lost at random | The same, no gap |
| Network gone for 10 s | The same, no gap |
| Network gone once the whole song has arrived | The same, to the end of the song |
| Network gone early in a song, for longer than what has arrived | The music stops, then resumes where the DAC stopped |
| A song larger than the memory | The same, no gap |
| The queue is changed while the next song is stored | The current song plays on, then the new one. Never a sample of the old one |
| Memory full on a real Pi, for an hour, with a settings change and an update check meanwhile | No gaps, no restart, never under 100 MB free, and the memory is free again after stopping |
| Pause, next, jump, 20 times quickly | Heard within 0.3 s, never the old song again |
| Three songs in one format | No gap between them, the names change on time |
| Old receiver, new Mac, and the other way round | Plays as today |
| Real Pi over Wi-Fi, silence, 10 minutes | No gaps. This is what only the real Pi can prove |
