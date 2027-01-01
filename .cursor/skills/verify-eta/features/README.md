# ETA Linux verification map

This directory is the maintained source for verifying the Linux user-facing behavior of ETA (`eta-rx`, `eta-tui`, and `eta-send` on an isolated veth loopback). Read this index before driving the app, then follow the matching feature file as the recipe.

## Baseline preconditions

- The product folders `eta-receiver/`, `eta-sender/`, and `eta-player/` are in the clone.
- Launch with `.cursor/skills/verify-eta/scripts/control-eta launch --run-id "$RUN_ID"`.
- Confirm `control-eta doctor --run-id "$RUN_ID"` prints `doctor: OK`, `name` identity `verify-rx` (via status), simulated DAC, and sleep mode.
- Never drive `/run/eta-rx/eta-rx.sock`, an installed `eta-rx` service, or a hardware DAC.
- Never play the test signal except through `--no-alsa --verify`.
- Never drive an instance that was not started by this verification run.

## Driving conventions

- Start every recipe from a fresh `control-eta launch` unless its preconditions say otherwise.
- Prefer status JSON fields (`state`, `buffer_ms`, `peer`, `stream.format`) and `eta-tui --once*` text over terminal coordinates.
- Treat every command as literal. Keep quoted names and flags unchanged.
- Run receiver reads through `control-eta status`, `control-eta sock -- …`, and `control-eta tui --once…`.
- Run a stream through `control-eta stream`.
- Always run `control-eta cleanup --run-id "$RUN_ID"` afterward, and confirm proof artifacts remain under `/tmp/verify-eta-$RUN_ID/evidence/`.

## Proof and skip reporting

- Capture the user action and the resulting state, not only the final screen.
- TUI proof includes the `--once` text frame. Status proof includes the JSON line.
- Stream proof includes `verify: PASS` from `eta-rx` stdout and pairing/STREAMING lines from `eta-send` stderr.
- Mutation proof includes a read-only second view of the stored value (`status` after `buffer`).
- Record the feature ID and entry point used with every artifact.
- Report an unreachable path with the attempted command and the unmet precondition.
- Do not report a skipped entry point as verified through a different path.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph describing the user-visible behavior. It then uses exactly four H2 sections in this order.

1. `Sub-features` lists short IDs with one line for each behavior.
2. `How to get to it (user POV)` lists every user entry point.
3. `Driving it with control-eta` starts with `Preconditions:` and uses labeled bullets that pair each user action with an exact command and observable result.
4. `Gotchas` lists traps that can waste or invalidate a verification run.

Keep implementation details out of the map. Name only user paths, stable handles, required state, commands, and observable proof.

## Features

- [Receiver status](./receiver-status.md) covers `eta-rx --status` and the idle `eta-tui` receiver view.
- [eta-tui receiver view](./tui-view.md) covers the live TUI frame, pairing popup, and buffer popup.
- [Pairing and bit-perfect stream](./pairing-and-stream.md) covers first-sender pairing, STREAMING status, and `verify: PASS`.
- [Buffer level](./buffer-level.md) covers changing the receiver buffer and reading it back from status and the TUI picker.
