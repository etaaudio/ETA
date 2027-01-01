---
name: verify-eta
description: Verify ETA's Linux user-facing surfaces (eta-rx receiver, eta-tui, and the eta-send test sender) by launching an isolated loopback instance, checking health with doctor, driving mapped features, capturing surviving proof artifacts, and tearing down cleanly. Reach for this whenever changing the Linux receiver, eta-tui, Linux sender, status socket, pairing, buffer, or bit-perfect playback, or before shipping a Linux receiver build.
---

# Verify ETA (Linux)

This skill drives the real Linux build of **ETA** from this checkout: `eta-rx`, `eta-send`, and `eta-tui`. It does not install packages, start systemd units, open `/run/eta-rx/eta-rx.sock`, or play through a hardware DAC.

- **Primary surface on this Linux checkout:** the receiver `eta-rx` (`eta-receiver/linux/eta-rx/eta-rx`) plus the human view `eta-tui` (`eta-receiver/tools/eta-tui`). A Linux user watches state in `eta-tui` (`q` quit, `b` buffer, `p` pairing, `o` output, `u` unpair) and can read the same JSON with `eta-rx --status`.
- **Paired sender used to drive a stream:** `eta-send` (`eta-sender/linux/eta-send/eta-send`). Its default source is the SPEC test signal. Verification always runs the receiver with `--no-alsa --verify` so that signal never reaches speakers.
- **Other surfaces (not driven by this harness):**
  - macOS `ETA Player.app` and the `eta` CLI: build and drive on a Mac (`make -C eta-player/mac`). The existing macOS map lives in `.claude/skills/verify-eta/`.
  - Windows `ETA Player` / `eta-send.exe`: Windows or `tests/wine.sh`.
  - Installed receiver service (`eta-setup`, `/etc/eta-rx.conf`, hardware DAC): do not double-drive a machine that already runs `eta-rx`.
- **Feature map:** read [`features/README.md`](./features/README.md) before driving any feature, then follow the matching file under `features/`.

A clean clone needs `git submodule update --init --recursive`, `libasound2-dev`, `iproute2` (`ip` on `PATH`, often `/usr/sbin`), `unshare`, and Rust 1.85+ for `eta-tui`.

## Launch

Build from this checkout if needed and start an isolated verification copy under `/tmp/verify-eta-<run_id>/`:

```sh
.cursor/skills/verify-eta/scripts/control-eta launch --run-id "<run_id>"
```

Pass `--rebuild` after source changes.

What `launch` does:
1. Builds `make -C linux` and `cargo build --release --locked` in `eta-receiver/tools/eta-tui` when the binaries are missing or `--rebuild` is passed.
2. Starts a keeper in `unshare -rn` (user + network namespace, no root). Inside it creates veth `wa` (sender) / `wb` (receiver), writes a private `rx.conf` (`mode = sleep`, `dnssd = off`, `name = verify-rx`, `state_dir` under the run dir), and starts `eta-rx --config … --no-alsa --verify --status-socket /tmp/verify-eta-<run_id>/rx.sock`.
3. Waits until that status socket exists and records PIDs in the run dir.
4. Prints `RUN_ID`, `KEEPER_PID`, `RX_PID`, `RX_SOCK`, and `EVIDENCE_DIR=/tmp/verify-eta-<run_id>/evidence`.

Ready means `eta-rx --status --status-socket …` returns JSON with `"ok": true`, `"role": "receiver"`, `"name": "verify-rx"`, `"mode": "sleep"`, `"dac.output": "simulated"`. Fresh launch state is `UNPAIRED`. `mlockall: Cannot allocate memory` in `rx.err` is normal in this environment.

Two verification runs can sit side by side: each keeper has its own network namespace, run dir, and status socket. Do not point this harness at `/run/eta-rx/eta-rx.sock` or a hardware DAC.

## Doctor

Run the read-only health check before driving any feature and whenever anything looks off:

```sh
.cursor/skills/verify-eta/scripts/control-eta doctor --run-id "<run_id>"
```

`doctor` checks:
- The recorded keeper PID and `eta-rx` PID are alive.
- `/proc/<rx_pid>/exe` is this checkout's `eta-receiver/linux/eta-rx/eta-rx`.
- `/tmp/verify-eta-<run_id>/rx.sock` exists and `eta-rx --status` returns the isolated `verify-rx` identity, `mode = sleep`, and simulated DAC.

## Drive

All driving goes through `.cursor/skills/verify-eta/scripts/control-eta` against the recorded run. Prefer status-socket JSON and `eta-tui --once*` text over coordinates.

- **Receiver status JSON** (`eta-rx --status`):
  ```sh
  .cursor/skills/verify-eta/scripts/control-eta status --run-id "<run_id>"
  ```
- **Read-only status-socket commands** (`status`, `peers`, `outputs`):
  ```sh
  .cursor/skills/verify-eta/scripts/control-eta sock --run-id "<run_id>" -- peers
  ```
  Mutating commands (`buffer 80`, `unpair`, `pair <id>`, `output …`) need `--allow-mutate`.
- **eta-tui frames** (the shipped `--once*` flags; same view a user sees):
  ```sh
  .cursor/skills/verify-eta/scripts/control-eta tui --run-id "<run_id>" --once --wait 1
  .cursor/skills/verify-eta/scripts/control-eta tui --run-id "<run_id>" --once-pairing
  .cursor/skills/verify-eta/scripts/control-eta tui --run-id "<run_id>" --once-buffer
  ```
- **Bit-perfect loopback stream** (pairs automatically, plays the test signal into the simulated DAC, waits until `eta-send --seconds` ends):
  ```sh
  .cursor/skills/verify-eta/scripts/control-eta stream --run-id "<run_id>" --seconds 3 --format S16_LE --rate 44100
  ```
  Capture mid-stream status by starting a longer stream only if you add a wait; the default `stream` command waits for the sender to finish, then prints `eta-send` stderr and `eta-rx` stdout (`verify: PASS: …`).
- **Save the current status JSON:**
  ```sh
  .cursor/skills/verify-eta/scripts/control-eta capture --run-id "<run_id>" --out "/tmp/verify-eta-<run_id>/evidence/<feature>/status.json"
  ```

Interactive `eta-tui --socket /tmp/verify-eta-<run_id>/rx.sock` in tmux is valid when a journey needs live keys (`b`, `p`, `q`). `--once*` is the scriptable form of that same TUI.

## Evidence

Store every proof artifact under `/tmp/verify-eta-<run_id>/evidence/<feature-id>/`. Cleanup never deletes that directory.

Proof standards:
- Drive the built `eta-rx`, `eta-send`, and `eta-tui` from this checkout, on the isolated socket. Do not use `mock_status.py` as proof of receiver behaviour.
- Capture the action and the resulting state, not only the final screen.
- Status proofs save the exact command, JSON, and a matching `eta-tui --once` frame.
- Stream proofs save sender stderr (`paired with`, `STREAMING`), receiver `verify: PASS`, and status JSON (`state`, `stream.format`, `verify.mismatches`).
- Buffer proofs save the `buffer <ms>` reply, a second `status` read of `buffer_ms`, and `eta-tui --once-buffer`.
- `--no-alsa` is the production simulated-DAC path (`eta-receiver/linux/eta-rx/sim_sink.c`). Confirm `dac.output` is `simulated` before calling a stream safe.
- Never play the test signal through ALSA, PipeWire, or a hardware DAC. It is full-scale noise.

## Cleanup

Always run cleanup after a run, including failed runs:

```sh
.cursor/skills/verify-eta/scripts/control-eta cleanup --run-id "<run_id>"
```

What `cleanup` does:
1. Touches the run's `stop` file, then `SIGTERM`s the recorded `eta-rx` PID only if its executable is this checkout's `eta-rx`, then the recorded keeper PID. It never kills by process name.
2. Removes run scratch (`rx.sock`, conf, logs, pid files, state dir).
3. **Preserves** `/tmp/verify-eta-<run_id>/evidence/`. After cleanup, confirm the expected proof files still exist there.

## Helpers

- **`scripts/control-eta`** (executable bash):
  - `control-eta launch [--run-id <id>] [--rebuild]`
  - `control-eta doctor [--run-id <id>]`
  - `control-eta status [--run-id <id>]`
  - `control-eta sock [--run-id <id>] [--allow-mutate] -- <command>`
  - `control-eta tui [--run-id <id>] [--once|--once-pairing|--once-buffer|--once-outputs] [--wait <s>]`
  - `control-eta stream [--run-id <id>] [--seconds <n>] [--format <fmt>] [--rate <hz>]`
  - `control-eta capture --out <path> [--run-id <id>]`
  - `control-eta cleanup [--run-id <id>]`

## Maintenance

As `eta-rx`, `eta-send`, `eta-tui`, or the status socket evolve, keep this skill and `features/` honest with `/maintain-verification-skill`.
