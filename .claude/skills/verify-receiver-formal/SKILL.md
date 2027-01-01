---
name: verify-receiver-formal
description: Formally verify eta-receiver's two-thread stream ownership, takeover, and DAC format lifecycle (eta-receiver/linux/eta-rx/helper.c, poll.c, alsa_out.c) with TLA+/TLC. Use whenever modifying receiver state transitions, OPEN/CLOSE/TAKEOVER handling, held OPENs, unpairing, DAC loss/switching, or helper-to-poll synchronization.
---

# Verify ETA Receiver Stream & DAC Lifecycle (Formal)

## Target, property, and harm

- **Target:** `eta-receiver`'s two-thread stream ownership, takeover, and DAC format handoff between the control/helper thread (`eta-receiver/linux/eta-rx/helper.c`), the real-time polling thread (`eta-receiver/linux/eta-rx/poll.c`), and the ALSA sink (`eta-receiver/linux/eta-rx/alsa_out.c`).
- **Property:** Whenever the polling thread can write audio frames to an open DAC, the DAC is configured for the exact format the polling thread is writing, and only a currently paired active sender can stream or hold a pending `OPEN`.
- **Harm:** Reopening a DAC in a different format while the polling thread still writes frames of the previous format corrupts memory or crashes `eta-rx`, and stale stream ownership or held `OPEN` state lets an unpaired sender block other senders, reject firmware updates, or trigger spurious protocol errors.

## Coverage record and sync commit

- **Superproject sync commit:** `f81cbd659e363b37cdf887a39b48e17bd58015f7`
- **Submodule `eta-receiver` sync commit:** `3e995d73cdae362e354f1214365f57b0730ca2ba`
- **Covered files and functions:**
  - `eta-receiver/linux/eta-rx/helper.c`: `set_cfg` (137-151), `song_on` (190-199), `set_active` (422-428), `end_stream_idle` (431-436), `pair` (439-460), `heard_hello` (465-488), `stop_stream` (490-494), `applied`/`settled`/`wait_for`/`let_go` (496-516), `dac_lost` (520-530), `open_wrong` (533-553), `on_open` (568-631), `on_ctrl` (648-799), `release_dacs` (1037-1042), `apply_output` (1048-1078), `handle_cmd` `unpair`/`pair` (1164-1218), `helper_run` main loop (1320-1376).
  - `eta-receiver/linux/eta-rx/poll.c`: `apply_cfg` (51-84), playback/drain start and stop (245-342), `publish` (344-392).
  - `eta-receiver/linux/eta-rx/alsa_out.c`: `close_` (81-87), `open_` (89-125), `enter`/`leave`/`fill` (128-170).

Check whether a change touches covered code since the sync commit:

```sh
git diff -- \
  eta-receiver/linux/eta-rx/helper.c eta-receiver/linux/eta-rx/poll.c eta-receiver/linux/eta-rx/alsa_out.c
git log -1 --oneline -- \
  eta-receiver/linux/eta-rx/helper.c eta-receiver/linux/eta-rx/poll.c eta-receiver/linux/eta-rx/alsa_out.c
```

Also check `git diff` for uncommitted edits to those three files.

## Run the check

Run TLC with the pinned `tla2tools.jar` v1.7.4 (takes ~2 seconds on Apple Silicon):

```sh
.claude/skills/verify-receiver-formal/scripts/check.sh
```

Read every TLA+ result with the pstack `/pstack:statechart` skill, passing `ReceiverLifecycle.tla`, `ReceiverLifecycle.cfg`, and `ReceiverLifecycle.view.mjs` (pointing its output at a scratch folder under `/tmp` so charts stay out of the checkout). `/pstack:statechart` shows each invariant violation as its shortest path in plain words and draws how the system moves between states when the check passes.

## Checked invariants and bounds

- **Bounds:** 2 senders (`Senders = {S1, S2}`), 2 audio formats (`Formats = {F1, F2}`), stream generations `1..2` (`MaxGen = 2`), symmetry reduction over `Senders` and `Formats` (35,116 distinct states).
- **Invariants:**
  1. `DacFormatSafe`: `((pRunning \/ (pOpen /\ pAccepting)) /\ dacHwOpen) => (dacHwFmt = pFmt)` — while `poll.c` can write frames to an open DAC, the DAC is opened for `poll`'s exact format.
  2. `StreamingImpliesPairedActive`: `hSt = "STREAMING" => (hPeer \in paired /\ cfgOpen /\ cfgAccepting /\ cfgPeer = hPeer)` — `STREAMING` always corresponds to a paired active sender with open, accepting config for that sender.
  3. `UnpairedHasNoStream`: `hSt = "UNPAIRED" => (~cfgOpen /\ ~cfgAccepting /\ paired = {})` — `UNPAIRED` has no open or accepting stream and no paired senders.
  4. `HeldOpenBelongsToPaired`: `hHold => (hHoldWho \in paired /\ hHoldWho = hPeer)` — a held `OPEN` (`h.hold_n > 0`) always belongs to the currently paired active sender.
  5. `OpenOkSafe`: `~badOpenOk` — `OPEN_OK` is never sent to an unpaired sender or before `applied()` holds.
  6. `NoDeadlock` (TLC default) — the receiver never reaches a state with no valid next step.

## Known baseline finding (at sync commit `3e995d73`)

- `DacFormatSafe`, `StreamingImpliesPairedActive`, `UnpairedHasNoStream`, `OpenOkSafe`, and `NoDeadlock` **hold** across all 35,116 distinct states.
- `HeldOpenBelongsToPaired` **fails** in 4 steps on `eta-receiver` `3e995d73`:
  1. `S1` pairs via `HELLO` (`helper.c:691`, `pair` -> `set_active` bumps `rx.cfg.seq`, `h.st = IDLE`).
  2. `S1` sends `OPEN` (`helper.c:740`, `on_open` -> `let_go` -> `wait_for(settled)`).
  3. `wait_for(settled)` returns `false` (100 ms timeout or `song_on()` fading out), so `on_ctrl` stores `S1`'s `OPEN` in `h.hold` (`helper.c:741-743`, `h.hold_n > 0`, `h.hold_from = S1`).
  4. Status-socket `unpair <S1>` (`helper.c:1177-1206`) or `unpair` (`helper.c:1164-1176`) removes `S1` without clearing `h.hold_n`. Until `settled()` later replays and drops the stale packet, `h.hold_n > 0` blocks firmware updates (`helper.c:708`), can reject another paired sender's non-`TAKEOVER` `OPEN` with `BUSY` (`helper.c:718`), and emits a spurious `NOT_PAIRED` when replayed (`helper.c:1339-1345`).

Do **not** weaken `HeldOpenBelongsToPaired` to make the check pass. If a product change fixes this (clearing `h.hold_n = 0` in `unpair` and `unpair <id>`), update `HelperUnpairOne` and `HelperUnpairAll` in `ReceiverLifecycle.tla` to match the new C code, rerun `check.sh`, and advance the sync commit.

## Telling a real bug from a modeling error

When TLC reports a counterexample:

1. Read the shortest trace with `/pstack:statechart`.
2. Replay each step against the real C lines cited in `ReceiverLifecycle.tla` (or write a targeted test case in `eta-receiver/tests/test_open.c`).
3. If every step is reachable in `helper.c` / `poll.c` / `alsa_out.c`, it is a **real bug** — fix the C code (or report the finding if you were not asked to edit product code). Never weaken an invariant to hide it.
4. If a step is impossible in the C code (for example, a guard in `helper.c` was omitted in `ReceiverLifecycle.tla`), tighten the TLA+ action with the exact C line citation and rerun `check.sh`.

## Updating the model after an intended change

1. Edit `ReceiverLifecycle.tla` so every modified C transition matches the new `helper.c` / `poll.c` / `alsa_out.c` code one-for-one, with updated line citations.
2. Run `.claude/skills/verify-receiver-formal/scripts/check.sh` and read the result with `/pstack:statechart`.
3. Only **after** confirming that `ReceiverLifecycle.tla` accurately describes the code at the new commit, update the sync commit hashes in this `SKILL.md` and in the header comment of `ReceiverLifecycle.tla`.
4. To bring this verification back in line after changes that did not recheck it, run `/pstack:maintain-formal-verification-skill`.

## What is not covered

- Multi-DAC follower synchronization (`rx.ndev > 1`, `join()`, `followers()`, `alsa_lost(d)` for `d > 0`).
- Direct USB output (`usb_out.c`, `eta-usb`) and ALSA mmap/period arithmetic inside `alsa_out.c`.
- Audio packet framing, ring buffer arithmetic (`ring.c`), clock-drift / group `SYNC` filtering (`eta_sync.c`), and song-ahead NACK/retransmission (`ahead.c`).
- Sender-side state machine (`eta-sender/mac/Daemon/control.c`) and network packet loss/reordering.
- Real-time wall-clock durations (`T_IDLE` = 2 s, `DAC_RELEASE_NS` = 5 s, `wait_for` = 100 ms, `song_end` = 1 s) — modeled nondeterministically as firing whenever their state guards allow.
- Liveness/fairness properties (for example, that a stream eventually starts or drains under fair scheduling).
