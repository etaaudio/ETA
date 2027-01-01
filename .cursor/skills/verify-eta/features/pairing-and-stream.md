# Pairing and bit-perfect stream

A receiver pairs with the first sender it hears. When that sender plays, status becomes `STREAMING` and a `--verify` receiver reports whether every sample arrived bit-perfect.

## Sub-features

- `pair-hello` pairs the isolated `eta-send` on first HELLO (`pair_all = on`).
- `stream-play` moves status to `STREAMING` with the sender's format and rate.
- `stream-verify` finishes with `verify: PASS` and zero mismatches.

## How to get to it (user POV)

- Start the receiver, then start a sender on the same cable. The first HELLO pairs.
- Watch `eta-tui`: sender name appears, state `STREAMING`, Health `playing, no dropouts`.
- After a `--verify` run, `eta-rx` prints `verify: PASS` on stdout.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` prints `doctor: OK` and status `state` is `UNPAIRED`.
- `control-eta sock --run-id "$RUN_ID" -- peers` returns empty `paired_all`.

- **Stream.** Play 3 seconds of S16_LE at 44100 Hz. Run `control-eta stream --run-id "$RUN_ID" --seconds 3 --format S16_LE --rate 44100`. `eta-send` stderr contains `paired with` and `STREAMING`. `eta-rx` stdout contains `verify: PASS` and `0 mismatched samples`.
- **Paired status.** Read status after the stream. Run `control-eta status --run-id "$RUN_ID"`. JSON has `"peer"` non-null and `"senders"` non-empty. State is `IDLE` after CLOSE (or `STREAMING` only if captured mid-stream).
- **TUI after pair.** Run `control-eta tui --run-id "$RUN_ID" --once --wait 1`. The Link pane names the sender (`cursor` on this host) rather than `none paired`.
- **Proof.** Save stream stdout/stderr excerpts, post-stream `status.json`, and `tui.txt` under `/tmp/verify-eta-$RUN_ID/evidence/pairing-and-stream/`.

## Gotchas

- The test signal is full-scale noise. This journey is valid only while `doctor` reports a simulated DAC.
- `control-eta stream` waits until `eta-send --seconds` exits. It does not leave the sender running.
- After CLOSE, `verify: PASS` is printed by `eta-rx` when `--verify` is set; capture `rx.out` via the stream command output.
- Pairing is stored under the run `state_dir`. Cleanup deletes that dir; it does not touch `/var/lib/eta-rx`.
