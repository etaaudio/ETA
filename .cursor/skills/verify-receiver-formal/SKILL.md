---
name: verify-receiver-formal
description: Formally verify ETA stream and DAC lifecycle with TLA+/TLC. Linux covers eta-rx helper/poll/ALSA. Mac covers ETA Player's receiver session (etad control/sender plus the same eta-rx held-OPEN rules) and the local-output DAC path in Output.c. Use whenever modifying receiver OPEN/CLOSE/TAKEOVER, held OPENs, unpairing, DAC format handoff, Mac etad stream publish, or Mac local hog/format/IO.
---

# Verify ETA Stream & DAC Lifecycle (Formal)

## Target, property, and harm

ETA is one system. The Mac player uses the in-tree folders (`eta-player` → `eta-sender`, and `eta-receiver` for the DAC), not a separate fork. Where Mac and Linux share the receiver, the same properties apply.

- **Linux receiver target:** `eta-receiver`'s two-thread stream ownership, takeover, and DAC format handoff (`helper.c`, `poll.c`, `alsa_out.c`).
- **Mac player receiver-session target:** ETA Player talks to `etad` built from `eta-player/eta-sender` (same pin as `eta-sender`). `etad` opens a stream to the same `eta-rx`. Covered Mac files: `eta-sender/mac/Daemon/control.c`, `sender.c`, `status_sock.c`.
- **Mac player local-DAC target:** when Play To is a Mac output, `eta-player/mac/App/Output.c` hogs the device, sets format, and writes from the Core Audio callback.
- **Property:** While a thread can write audio frames, the DAC or published stream format is the one that thread is writing, and only a currently paired side can stream or hold a pending/held `OPEN`. Unpair clears a held or outstanding `OPEN`.
- **Harm:** Writing frames of one format into a DAC opened for another corrupts playback or crashes. A held `OPEN` or a live Mac stream after unpair lets an unpaired sender keep the receiver, block others, or replay a stale open.

TLA+ is the tool because the question is whether control, sender/poll, and unpair steps can interleave into a bad order.

## Coverage record and sync commit

- **Superproject sync commit:** `075433522bedc6e6bc5879b30d9b41c65b4a6bcc`
- **Submodule `eta-receiver`:** `c5f015f4c82d696522d794c539fe5906c377f794`
- **Submodule `eta-sender` / `eta-player/eta-sender`:** `4fd94c52e856e73798f5d97de79dde2b79c451ce`
- **Submodule `eta-player`:** `dc49f8ad6dd9d0f3d8f2e76ad53efdc3f73341f3`

Linux receiver coverage (`ReceiverLifecycle.tla`):
- `eta-receiver/linux/eta-rx/helper.c`: `set_cfg` (140-154), `song_on` (193-202), `set_active` (425-431), `end_stream_idle` (434-439), `pair` (442-463), `heard_hello` (468-491), `stop_stream` (506-510), `applied`/`settled`/`wait_for`/`let_go` (512-532), `dac_lost` (536-546), `open_wrong` (549-569), `on_open` (584-648), `on_ctrl` (665-832), `release_dacs` (1070-1075), `apply_output` (1081-1111), `handle_cmd` `unpair`/`pair` (1197-1254), `helper_run` main loop (1336-1418).
- `eta-receiver/linux/eta-rx/poll.c`: `apply_cfg` (53-86), playback/drain (281-358), `publish` (361-410).
- `eta-receiver/linux/eta-rx/alsa_out.c`: `close_` (81-87), `open_` (89-125), `enter`/`leave`/`fill` (128-170).

Mac player receiver-session coverage (`MacSenderLifecycle.tla`):
- `eta-sender/mac/Daemon/control.c` (same file in `eta-player/eta-sender`): `stop_stream` (884-916), `leave` (934-939), `start_open` (1017-1044), `begin_streaming` (1057-1095), `on_caps` pair (1226-1233), `tick` OPENING (2663-2669), `unpair_now` (2900-2926), `control_pair_reset` (2928-2944).
- `eta-sender/mac/Daemon/sender.c`: `stream_publish` (30-36), `sender_cycle` live/format read (110-115).
- `eta-sender/mac/Daemon/status_sock.c`: `unpair` (126-127).
- Receiver held OPEN on that Mac session: `eta-receiver/linux/eta-rx/helper.c` `h.hold_n` (63-66, 773-777, 1197-1228, 1384-1390).

Mac local DAC coverage (`MacLocalDac.tla`):
- `eta-player/mac/App/Output.c`: `give_back` (238-244), `take_device` (247-270), `set_format` (280-316), `callback` (318-327), `play` (346-384).

Check whether a change touches covered code since the sync commits:

```sh
git diff -- \
  eta-receiver/linux/eta-rx/helper.c eta-receiver/linux/eta-rx/poll.c eta-receiver/linux/eta-rx/alsa_out.c
git diff -- \
  eta-sender/mac/Daemon/control.c eta-sender/mac/Daemon/sender.c eta-sender/mac/Daemon/status_sock.c
git diff -- \
  eta-player/mac/App/Output.c
git log -1 --oneline -- \
  eta-receiver/linux/eta-rx/helper.c eta-receiver/linux/eta-rx/poll.c eta-receiver/linux/eta-rx/alsa_out.c \
  eta-sender/mac/Daemon/control.c eta-sender/mac/Daemon/sender.c eta-sender/mac/Daemon/status_sock.c \
  eta-player/mac/App/Output.c
```

Those trees were copied from `eta-receiver` `c5f015f4c82d696522d794c539fe5906c377f794`, `eta-sender` `4fd94c52e856e73798f5d97de79dde2b79c451ce`, and `eta-player` `dc49f8ad6dd9d0f3d8f2e76ad53efdc3f73341f3`. Also check uncommitted edits in those folders. `packaging/check-parts.sh` requires `eta-player/eta-sender` to match `eta-sender`.

## Run the check

Run TLC with the pinned `tla2tools.jar` v1.7.4. With no arguments, `check.sh` runs the Linux receiver model, then the Mac sender-session model, then the Mac local-DAC model:

```sh
.cursor/skills/verify-receiver-formal/scripts/check.sh
```

A single config can still be passed as the first argument. If the jar is missing, install it as `check.sh` prints, then rerun. Java 11+ is required.

`check.sh` model-checks the `.tla` files. It does not parse C. When covered C changed, first update the matching TLA+ actions, then run the check. A C-only edit with an unchanged model is not a verification of that C.

Read every TLA+ result with the pstack `/statechart` skill, once per model (`ReceiverLifecycle`, `MacSenderLifecycle`, `MacLocalDac`), each with its `.cfg` and `.view.mjs`, pointing output at a scratch folder under `/tmp`. `/statechart` shows each invariant violation as its shortest path in plain words and draws how the system moves between states when the check passes. If `/statechart` cannot find TLC on its own, point it at the same `tla2tools.jar` and Java that `check.sh` uses.

## Checked invariants and bounds

**Linux receiver (`ReceiverLifecycle`):** 2 senders, 2 formats, `MaxGen = 2`, symmetry over senders and formats.
1. `DacFormatSafe` — poll writes only to a DAC opened for poll's format.
2. `StreamingImpliesPairedActive`
3. `UnpairedHasNoStream`
4. `HeldOpenBelongsToPaired` — `h.hold_n > 0` belongs to the paired active sender.
5. `OpenOkSafe`
6. `NoDeadlock`

**Mac sender session (`MacSenderLifecycle`):** 2 formats, `MaxGen = 2`. One Mac paired with one receiver (groups are out of scope).
1. `StreamFormatSafe` — a live published stream carries the format etad opened; `sender.c` reads that publish under the seqlock.
2. `StreamingImpliesPaired`
3. `UnpairedHasNoStream` — after unpair, no live stream, no outstanding OPEN, no receiver hold from this Mac.
4. `HeldOpenBelongsToPaired` — etad's outstanding OPEN or the receiver's held OPEN belongs to a paired Mac.
5. `OpenOkSafe`
6. `DacFormatSafe` — the receiver DAC format matches the format the Mac opened.
7. `NoDeadlock`

**Mac local DAC (`MacLocalDac`):** 2 formats.
1. `DacFormatSafe` — while IO runs or the callback writes, the device is hogged and opened for the song format.
2. `IoImpliesHog`
3. `NoDeadlock`

## Baseline at the sync commits

All listed invariants hold. On the receiver, `unpair` / `unpair <id>` clear `h.hold_n` (`helper.c` 1197-1228). On the Mac, `unpair_now` / `control_pair_reset` stop the stream and clear pairing (`control.c` 2900-2943). Do **not** weaken `HeldOpenBelongsToPaired`.

## Telling a real bug from a modeling error

When TLC reports a counterexample:

1. Read the shortest trace with `/statechart`.
2. Replay each step against the C lines cited in the matching `.tla` file.
3. If every step is reachable in that C, it is a **real bug**. Never weaken an invariant to hide it.
4. If a step is impossible in the C, tighten the TLA+ action with the exact line citation and rerun `check.sh`.

## Updating the model after an intended change

1. Edit the `.tla` whose covered C changed so every modified transition matches one-for-one, with updated line citations.
2. Run `.cursor/skills/verify-receiver-formal/scripts/check.sh` and read each result with `/statechart`.
3. Only after confirming the models describe the code at the new commits, update the sync hashes in this `SKILL.md` and in the `.tla` headers.
4. After changes that did not recheck, run `/maintain-formal-verification-skill`.

## What is not covered

- Multi-DAC follower synchronization, USB direct output, packet/ring/clock arithmetic, songs-ahead NACK.
- Group play (`ng > 1`) on the Mac sender.
- Linux/Windows `eta-send` sender state machines, except as the same architecture as Mac `etad`.
- Core Audio driver internals, conversion/DSP in `Output.c`, and format-enumeration details in `set_format`.
- Wall-clock durations, modeled as nondeterministic steps.
- Liveness/fairness.
- `eta-tui` rendering and status JSON.
- A Mac-native `eta-rx`: none exists; the Mac player uses the Linux receiver in `eta-receiver/`.
