# Receiver status

Receiver status lets a user see whether `eta-rx` is running, which state it is in, and which DAC path it holds, from the CLI or from `eta-tui`.

## Sub-features

- `status-cli` prints one JSON line from `eta-rx --status`.
- `status-unpaired` shows `UNPAIRED` on a fresh isolated receiver.
- `status-tui` shows the same name and state in `eta-tui`.

## How to get to it (user POV)

- Run `eta-rx --status` on the receiver (installed socket `/run/eta-rx/eta-rx.sock`).
- Start `eta-tui` on the receiver; it opens `/run/eta-rx/eta-rx.sock` when no sender socket exists.
- In this harness the same commands use `--status-socket` / `--socket` pointing at the isolated run socket.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` prints `doctor: OK`.
- No sender has been started in this run.

- **CLI status.** Ask the receiver for status. Run `control-eta status --run-id "$RUN_ID"`. Stdout is one JSON object with `"ok": true`, `"role": "receiver"`, `"name": "verify-rx"`, `"state": "UNPAIRED"`, `"interface": "wb"`, `"dac": {"output": "simulated"}`, `"buffer_ms": 50`.
- **TUI status.** Open the receiver view. Run `control-eta tui --run-id "$RUN_ID" --once --wait 1`. The frame title line contains `eta-rx`, `UNPAIRED`, and `verify-rx`. The Link pane contains `none paired` and `wb`. The footer lists `q quit`, `b buffer`, `p pairing`.
- **Proof.** Save both views. Run `control-eta capture --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/status.json"` and `control-eta tui --run-id "$RUN_ID" --once --wait 1 > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/tui.txt"`. Both artifacts name `verify-rx` and `UNPAIRED`.

## Gotchas

- `eta-rx --status` without `--status-socket` talks to `/run/eta-rx/eta-rx.sock`. That is the installed service, not this run.
- A status socket file left from a previous run is not proof the process is alive; `doctor` checks the recorded PID.
- `eta-tui --once` exits 0 even when it cannot connect; the frame then says `not connected`. Require `UNPAIRED` or `STREAMING`, not just a zero exit.
