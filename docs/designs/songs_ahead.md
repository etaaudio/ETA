# Songs, sent 15 seconds ahead

*   **Author:** ETA Audio
*   **Status:** Approved by the owner on 2026-12-25. Nothing is built; Step 0, the test over Wi-Fi, decides whether it will be
*   **Date:** 2026-12-25

--------------------------------------------------------------------------------

## Overview

ETA Player sends a song in pieces of 15 seconds. The receiver keeps two pieces in memory and plays from there. When one piece has been played, the next one is sent.

```text
Today    ▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪▪   a small send every 0.5 to 4 ms, all the time

Ahead    ████············████············   15 s of music in about 4 s, then about 11 s of rest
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

1.  **No gap when the network is gone for 10 seconds.** Check: play a song, block the network for 10 s once the first piece has arrived, compare every sample at the receiver with the file.
2.  **Bit-perfect.** Every sample that reaches the DAC is the one in the file. The only exception is a fade of 10 ms when the user pauses, stops, skips or jumps, as today.
3.  **Buttons feel the same.** Pause, stop, next, previous and jumping are heard within 0.3 s on a working network. A song starts within 0.5 s.
4.  **The DAC sets the pace.** Nothing is resampled.
5.  **Songs in the same format follow each other without a gap,** as today.
6.  **Old and new work together.** A receiver without this gets songs the way it does today.
7.  **Nothing is written to the card.** The music is in memory only, and is gone when the song stops.

## Non-Goals

*   Live sound. It can't be sent before it exists.
*   Any claim that it sounds better.
*   Several receivers playing together, in the first version. They play as they do today.
*   ETA Player on Windows and Linux, in the first version.
*   Copying whole albums to the receiver, or playing on after the Mac is switched off. What is stored plays to its end, then the music stops.

--------------------------------------------------------------------------------

## Technical Plan

### How it works

```text
Mac                                       Receiver
song file ─► pieces of 15 s ─── burst ──► memory for two pieces ─► DAC
                  ▲                                │
                  ├──── "played up to here" ◄──────┤   10 times a second, as today
                  └──── "these are missing" ◄──────┘   new
```

1.  **The receiver says how much it can store.** A new field in its description (CAPS) gives the memory in bytes. Without that field the Mac never uses this way of sending.
2.  **The Mac asks for it** with a new field when it opens the stream (OPEN).
3.  **Playing starts early.** The first piece goes out at once. The DAC starts when 0.5 s has arrived, not after all 15 s. So in the first few seconds of a song, only a short network pause can be ridden out.
4.  **The next piece goes out when there is room for it:** when the DAC has played 15 s. The receiver already reports what it has played 10 times a second, so nothing new is needed for this.
5.  **Lost packets are sent again.** Every packet already carries its exact place in the song. The receiver lists the places it is missing, and the Mac sends those again.

### What "a send of 15 seconds" means on the network

A network packet holds about 1,440 bytes, and that can't grow. A 15-second piece is many packets in a row:

| Music | One piece | Packets | Time to send at 4 × speed |
|---|---|---|---|
| 44.1 kHz | 5.3 MB | about 3,700 | 3.8 s (11 Mbit/s) |
| 192 kHz | 23 MB | about 16,200 | 3.8 s (49 Mbit/s) |

*   **Not all at once.** Sent as fast as the Mac can, a piece would overflow the receiver's network queue. The Mac sends at 4 times playing speed, up to 50 Mbit/s but never below 1.5 times playing speed.
*   **Step 0 measures the right speed.** 4 times is a starting value, not a result.

### Memory on the receiver

A fixed 64 MB, taken once at the start. That covers the music and one mark per sample to know what has arrived.

| Music | It holds | Piece |
|---|---|---|
| 44.1 kHz | more than 2 minutes, of which 30 s are used | 15 s |
| 192 kHz | 37 s, of which 30 s are used | 15 s |
| DSD256 | 20 s | 10 s |
| 768 kHz | 9 s | 4.6 s |

*   Bigger formats get shorter pieces, so memory never runs out.
*   The smallest Raspberry Pi 4 has 1 GB. βETA OS uses under 90 MB of memory today.

### Lost packets

*   The receiver looks for holes every 100 ms and lists up to 20 of them in one message (NACK, a type the protocol reserved for this).
*   It lists the hole that will be played first, first. It doesn't ask for sound that would come too late.
*   It can't see that the very end of a piece is missing. The Mac notices that: if the receiver's newest place doesn't move for 200 ms, the Mac sends again from there.
*   Packets sent again go before new ones, within the same speed limit.
*   What is still missing when the DAC needs it is silence, and counted as a gap, as today.

### When the network goes away

Two rules today would end the song, so they change for these streams only:

| Rule today | New rule |
|---|---|
| The receiver ends a stream after 2 s without packets | It ends 2 s after its stored music has run out |
| The Mac gives up after 0.5 s without an answer | It keeps the stream as long as the receiver still has music stored, and looks for it meanwhile |

*   **The network is back in time:** the Mac asks what has been played, fills the holes and goes on.
*   **It isn't:** the music stops when the memory is empty. ETA Player then says that the receiver isn't answering, as today. It resumes where the DAC stopped.
*   **From Wi-Fi to the cable in the middle of a song:** the stream starts again at the place that was heard, with a short pause, as today.
*   **A cable straight from the Mac to Lyte OS is pulled out:** the music stops, as today.

### Pause, stop, next and jumping

*   The Mac closes the stream, as today. The new rule: for these streams, the receiver throws away what it stored, after a 10 ms fade.
*   Today the Mac makes that fade. It can't here, as the music has long been sent. The receiver makes it for normal music (PCM). For DSD it goes to DSD silence.
*   Going on means a new stream, from the place the DAC had reached.
*   **Weak point:** if the network is gone at that moment, the receiver doesn't hear about the pause and plays on, for up to 30 s. ETA Player shows "Pausing…" until the receiver confirms.

### What ETA Player shows

*   **The song and the time** follow what the DAC has played, not what was sent. Otherwise the next song would show up to 30 s early.
*   **The receiver's buffer** under Details for Experts shows seconds, such as "24 of 30 s".

### Where the user finds it

**A fourth play mode** (the owner's choice, 2026-12-25). The slider becomes: Quick, Everyday, Smooth, Ahead. "Ahead" is a working name.

*   **Mouse-over text:** "For songs on weak Wi-Fi. Sends 15 seconds at a time."
*   **Live sound in this mode** uses Everyday's sizes: 20 ms on the cable, 200 ms on Wi-Fi.
*   **The receiver can't do it, or several play together:** the place on the slider is grey, and the mouse-over text says why. If Ahead was already chosen, songs play with Everyday's sizes.
*   **It is a choice of its own,** kept on the Mac. The other three modes are only a buffer and a send size, so ETA can tell them from those two numbers. This one it can't.

Not chosen: making it part of Smooth, or using it for every song without a setting.

### The protocol

Revision 1.19. Old senders and receivers ignore all of it.

| Piece | Where | Content |
|---|---|---|
| AHEAD_BYTES (tag `0x2E`) | CAPS | 4 bytes: the memory for music, in bytes |
| AHEAD_FRAMES (tag `0x2F`) | OPEN and OPEN_OK | 4 bytes: how far ahead the sender may send, in frames. The receiver repeats it to agree |
| MISSING (tag `0x30`) | NACK (type `0x21`) | up to 20 times: place (8 bytes), frames (4 bytes) |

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

*   **One huge send in today's system.** Raise the largest send from 4 ms to 15 s and change nothing else. Rejected: the packets would still leave at once, overflow the receiver, and stay lost.
*   **A 30-second buffer, filled at normal speed.** It rides out the same dropouts once it is full, and needs most of the same work. Rejected as the main plan, because it takes long to fill or needs a burst anyway, and it isn't what the owner asked for. It is the way back if bursts turn out to disturb the Wi-Fi: only the sending speed changes.
*   **The receiver fetches the file itself.** Ordinary web downloads already repeat lost packets. Rejected: each receiver would need a file server on the Mac, a second network protocol, and programs to unpack FLAC, ALAC and DSD. Lyte OS and βETA OS are made to do one job.
*   **Only the new Wi-Fi default** (200 ms, 4 ms sends). Not an alternative but the first step. It also covers live sound, and is being finished separately.

--------------------------------------------------------------------------------

## Detailed Implementation

In this order. Each step is tested before the next one starts.

### Step 0: is it worth it?

A test program sends silence in bursts from the Mac over Wi-Fi to a test receiver program, at 2, 4 and 8 times playing speed, one minute each. It counts lost packets and the longest pause. **Stop here** if normal sending with 500 ms and 4 ms sends shows no gaps in the same minutes and there was no pause over 0.4 s: then the simpler setting is enough.

### Step 1: the protocol

| File | Change | Why |
|---|---|---|
| `eta-protocol/docs/SPEC.md` | Revision 1.19: the three tags, NACK, and the exceptions in Sections 4.2, 4.3, 7.3, 8.1, 10.2 and 12 | Others can build it from this |
| `eta-protocol/common/eta_proto.h`, `eta_proto.c` | The tags, and reading and writing NACK | Shared by all senders and receivers |
| `eta-protocol/common/eta_ahead.h` (new) | Pure rules: piece size from the memory, when to send, what to ask for again | One place, testable without a network |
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
| `eta-sender/mac/Daemon/ahead.c` (new) | Unpacks the song ahead, sends pieces, sends missing ones again | Today's sending thread paces live sound and stays untouched |
| `eta-sender/mac/Daemon/source_test.c` | Songs go to `ahead.c` when the receiver can and only one is playing. Keeps a list of where each song begins | Song name and time follow the DAC |
| `eta-sender/mac/Daemon/control.c` | The new fields, NACK, and staying in the stream while the receiver has music stored | |
| `eta-sender/mac/App/EtaPanel.swift` | The fourth play mode, and seconds in the buffer row | The slider has three places today |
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
| Network gone for 40 s | The music stops, then resumes where the DAC stopped |
| Pause, next, jump, 20 times quickly | Heard within 0.3 s, never the old song again |
| Three songs in one format | No gap between them, the names change on time |
| Old receiver, new Mac, and the other way round | Plays as today |
| Real Pi over Wi-Fi, silence, 10 minutes | No gaps. This is what only the real Pi can prove |
