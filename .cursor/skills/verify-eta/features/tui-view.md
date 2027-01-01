# eta-tui receiver view

`eta-tui` is the live terminal view of the receiver. A user watches Link and Health, opens pairing with `p`, and opens the buffer picker with `b`.

## Sub-features

- `tui-main` shows the receiver main frame.
- `tui-pairing` shows the pairing popup.
- `tui-buffer` shows the buffer-level picker and the current target.

## How to get to it (user POV)

- Run `eta-tui` on a Linux receiver (socket `/run/eta-rx/eta-rx.sock`).
- Pass `--socket <path>` when the receiver was started with `--status-socket`.
- Press `p` for pairing, `b` for buffer, `o` for outputs, `q` to quit.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` prints `doctor: OK`.
- `eta-tui` was built by launch (`eta-receiver/tools/eta-tui/target/release/eta-tui`).

- **Main frame.** Open the receiver view. Run `control-eta tui --run-id "$RUN_ID" --once --wait 1`. The first content line contains `eta-rx` and `verify-rx`. Health says `no sender paired` until a stream runs.
- **Pairing popup.** Open pairing. Run `control-eta tui --run-id "$RUN_ID" --once-pairing`. The frame includes the pairing popup (title/area for pairing). On a fresh run the paired list is empty.
- **Buffer popup.** Open the buffer picker. Run `control-eta tui --run-id "$RUN_ID" --once-buffer`. The picker marks the current level (`50 ms` after a fresh launch) and shows `Enter set`.
- **Proof.** Save the three frames under `/tmp/verify-eta-$RUN_ID/evidence/tui-view/` as `main.txt`, `pairing.txt`, and `buffer.txt`.

## Gotchas

- On a Linux machine that is also a sender, default `eta-tui` prefers the sender socket. Always pass `--socket` for the isolated receiver.
- `--once` needs a TTY-sized frame; run it with stdout redirected to a file, not through a pager.
- `--once-pairing` / `--once-buffer` open the popup; they do not themselves change pairing or buffer. A mutation needs a status-socket command or live keys.
