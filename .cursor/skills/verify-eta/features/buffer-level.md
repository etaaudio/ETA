# Buffer level

A user changes the receiver buffer so a stall has more or less room. The TUI key is `b`; the same setting is the status-socket command `buffer <ms>`.

## Sub-features

- `buffer-read` shows the current `buffer_ms` in status and the TUI.
- `buffer-set` changes the level and persists it for this receiver process.
- `buffer-tui` shows the picker with the new level marked.

## How to get to it (user POV)

- Press `b` in `eta-tui` on the receiver, move to a level, Enter.
- From a paired sender, ETA Player or `eta-tui` can send `rx buffer <ms>` (SPEC 7.4).
- Status JSON field `buffer_ms` is the level in use.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` prints `doctor: OK`.
- Fresh launch status has `"buffer_ms": 50`.

- **Read default.** Run `control-eta status --run-id "$RUN_ID"` and `control-eta tui --run-id "$RUN_ID" --once-buffer`. Status `buffer_ms` is `50`. The picker marks `50 ms`.
- **Set 80 ms.** Run `control-eta sock --run-id "$RUN_ID" --allow-mutate -- buffer 80`. Reply is `{"ok":true}`.
- **Confirm.** Run `control-eta status --run-id "$RUN_ID"`. `"buffer_ms"` is `80`. Run `control-eta tui --run-id "$RUN_ID" --once-buffer`. The picker marks `80 ms`.
- **Proof.** Save the `buffer 80` reply, follow-up `status.json`, and `buffer.txt` under `/tmp/verify-eta-$RUN_ID/evidence/buffer-level/`.

## Gotchas

- `buffer` without `--allow-mutate` is refused by `control-eta sock`.
- `--no-alsa` allows levels below 10 ms (`buffer_min_ms` 0.35). This journey uses 80 ms so the picker row is unambiguous.
- Changing the buffer while STREAMING ends the stream (`end_stream_idle`). Drive this journey while unpaired/idle unless the map later adds a mid-stream case.
- The isolated `state_dir` stores `buffer_ms`; do not write `/var/lib/eta-rx`.
