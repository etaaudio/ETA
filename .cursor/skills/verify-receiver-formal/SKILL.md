---
name: verify-receiver-formal
description: Formally verify eta-receiver's two-thread stream ownership, takeover, and DAC format lifecycle (eta-receiver/linux/eta-rx/helper.c, poll.c, alsa_out.c) with TLA+/TLC. Use whenever modifying receiver state transitions, OPEN/CLOSE/TAKEOVER handling, held OPENs, unpairing, DAC loss/switching, or helper-to-poll synchronization.
---

# Verify ETA Receiver Stream & DAC Lifecycle (Formal)

## Target, property, and harm

- **Target:** `eta-receiver`'s two-thread stream ownership, takeover, and DAC format handoff between the control/helper thread (`eta-receiver/linux/eta-rx/helper.c`), the real-time polling thread (`eta-receiver/linux/eta-rx/poll.c`), and the ALSA sink (`eta-receiver/linux/eta-rx/alsa_out.c`).
- **Property:** Whenever the polling thread can write audio frames to an open DAC, the DAC is configured for the exact format the polling thread is writing, and only a currently paired active sender can stream or hold a pending `OPEN`.
- **Harm:** Reopening a DAC in a different format while the polling thread still writes frames of the previous format corrupts memory or crashes `eta-rx`, and stale stream ownership or held `OPEN` state lets an unpaired sender block other senders, reject firmware updates, or trigger spurious protocol errors.

TLA+ is the tool because the question is whether helper and poll steps can interleave into a bad order. The model is small enough for TLC to check every interleaving under the bounds below.

## Coverage record and sync commit

- **Superproject sync commit:** `075433522bedc6e6bc5879b30d9b41c65b4a6bcc`
- **Submodule `eta-receiver` sync commit:** `c5f015f4c82d696522d794c539fe5906c377f794`
- **Covered files and functions:**
  - `eta-receiver/linux/eta-rx/helper.c`: `set_cfg` (140-154), `song_on` (193-202), `set_active` (425-431), `end_stream_idle` (434-439), `pair` (442-463), `heard_hello` (468-491), `stop_stream` (506-510), `applied`/`settled`/`wait_for`/`let_go` (512-532), `dac_lost` (536-546), `open_wrong` (549-569), `on_open` (584-648), `on_ctrl` (665-832), `release_dacs` (1070-1075), `apply_output` (1081-1111), `handle_cmd` `unpair`/`pair` (1197-1254), `helper_run` main loop (1336-1418).
  - `eta-receiver/linux/eta-rx/poll.c`: `apply_cfg` (53-86), playback/drain start and stop (281-358), `publish` (361-410).
  - `eta-receiver/linux/eta-rx/alsa_out.c`: `close_` (81-87), `open_` (89-125), `enter`/`leave`/`fill` (128-170).

Check whether a change touches covered code since the sync commit:

```sh
git -C eta-receiver diff c5f015f4c82d696522d794c539fe5906c377f794..HEAD -- \
  linux/eta-rx/helper.c linux/eta-rx/poll.c linux/eta-rx/alsa_out.c
```

Also check `git -C eta-receiver diff` for uncommitted edits to those three files.

## Run the check

Run TLC with the pinned `tla2tools.jar` v1.7.4:

```sh
.cursor/skills/verify-receiver-formal/scripts/check.sh
```

If the jar is missing, install it as `check.sh` prints, then rerun. Java 11+ is required.

`check.sh` model-checks `ReceiverLifecycle.tla`. It does not parse C. When covered `helper.c` / `poll.c` / `alsa_out.c` changed, first update the TLA+ actions so they match the new C, then run the check. A C-only edit with an unchanged model is not a verification of that C.

Read every TLA+ result with the pstack `/statechart` skill, passing `ReceiverLifecycle.tla`, `ReceiverLifecycle.cfg`, and `ReceiverLifecycle.view.mjs` (point its output at a scratch folder under `/tmp` so charts stay out of the checkout). `/statechart` shows each invariant violation as its shortest path in plain words and draws how the system moves between states when the check passes. If `/statechart` cannot find TLC on its own, point it at the same `tla2tools.jar` and Java that `check.sh` uses.

## Checked invariants and bounds

- **Bounds:** 2 senders (`Senders = {S1, S2}`), 2 audio formats (`Formats = {F1, F2}`), stream generations `1..2` (`MaxGen = 2`), symmetry reduction over `Senders` and `Formats`.
- **Invariants:**
  1. `DacFormatSafe`: `((pRunning \/ (pOpen /\ pAccepting)) /\ dacHwOpen) => (dacHwFmt = pFmt)` — while `poll.c` can write frames to an open DAC, the DAC is opened for `poll`'s exact format.
  2. `StreamingImpliesPairedActive`: `hSt = "STREAMING" => (hPeer \in paired /\ cfgOpen /\ cfgAccepting /\ cfgPeer = hPeer)` — `STREAMING` always corresponds to a paired active sender with open, accepting config for that sender.
  3. `UnpairedHasNoStream`: `hSt = "UNPAIRED" => (~cfgOpen /\ ~cfgAccepting /\ paired = {})` — `UNPAIRED` has no open or accepting stream and no paired senders.
  4. `HeldOpenBelongsToPaired`: `hHold => (hHoldWho \in paired /\ hHoldWho = hPeer)` — a held `OPEN` (`h.hold_n > 0`) always belongs to the currently paired active sender.
  5. `OpenOkSafe`: `~badOpenOk` — `OPEN_OK` is never sent to an unpaired sender or before `applied()` holds.
  6. `NoDeadlock` (TLC default) — the receiver never reaches a state with no valid next step.

## Baseline at sync commit `c5f015f4`

All six invariants hold. `unpair` and `unpair <id>` in `helper.c` (1197-1240) clear `h.hold_n` when the held OPEN's sender is unpaired (`unpair` always; `unpair <id>` when `was_active`). That is the fix for the older held-OPEN-after-unpair bug.

Do **not** weaken `HeldOpenBelongsToPaired`. If a later change reintroduces a stale hold, report the TLC counterexample in `helper.c` terms.

## Telling a real bug from a modeling error

When TLC reports a counterexample:

1. Read the shortest trace with `/statechart`.
2. Replay each step against the real C lines cited in `ReceiverLifecycle.tla` (or write a targeted test case in `eta-receiver/tests/`).
3. If every step is reachable in `helper.c` / `poll.c` / `alsa_out.c`, it is a **real bug** — fix the C code (or report the finding if you were not asked to edit product code). Never weaken an invariant to hide it.
4. If a step is impossible in the C code (for example, a guard in `helper.c` was omitted in `ReceiverLifecycle.tla`), tighten the TLA+ action with the exact C line citation and rerun `check.sh`.

## Updating the model after an intended change

1. Edit `ReceiverLifecycle.tla` so every modified C transition matches the new `helper.c` / `poll.c` / `alsa_out.c` code one-for-one, with updated line citations.
2. Run `.cursor/skills/verify-receiver-formal/scripts/check.sh` and read the result with `/statechart`.
3. Only **after** confirming that `ReceiverLifecycle.tla` accurately describes the code at the new commit, update the sync commit hashes in this `SKILL.md` and in the header comment of `ReceiverLifecycle.tla`.
4. To bring this verification back in line after changes that did not recheck it, run `/maintain-formal-verification-skill`.

## What is not covered

- Multi-DAC follower synchronization (`rx.ndev > 1`, `join()`, `followers()`, `alsa_lost(d)` for `d > 0`).
- Direct USB output (`usb_out.c`, `eta-usb`) and ALSA mmap/period arithmetic inside `alsa_out.c`.
- Audio packet framing, ring buffer arithmetic (`ring.c`), clock-drift / group `SYNC` filtering (`eta_sync.c`), and song-ahead NACK/retransmission (`ahead.c`).
- Sender-side state machine (`eta-sender/linux/eta-send/main.c`, `eta-sender/mac/Daemon/control.c`) and network packet loss/reordering.
- Real-time wall-clock durations (`T_IDLE` = 2 s, `DAC_RELEASE_NS` = 5 s, `wait_for` = 100 ms, `song_end` = 1 s) — modeled nondeterministically as firing whenever their state guards allow.
- Liveness/fairness properties (for example, that a stream eventually starts or drains under fair scheduling).
- `eta-tui` rendering and status-socket JSON (`status.c`).
