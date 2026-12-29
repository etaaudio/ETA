---
name: verify-eta
description: Verify user-facing behavior of ETA on macOS (ETA Player.app desktop UI and the eta sender CLI) by launching an isolated verification build, checking health with doctor, driving mapped features, capturing surviving proof artifacts, and tearing down cleanly. Reach for this whenever changing ETA Player, eta-library, eta-radio, or eta-sender on macOS, or before shipping a release.
---

# Verify ETA (macOS)

This skill drives the real macOS build of **ETA** (`ETA Player.app` and the `eta` CLI built from `eta-player/mac`) without touching `/Applications/ETA Player.app`, the installed `etad` launchd service, `ETA.driver`, or the user's `com.etaaudio.player` preferences.

- **Primary surface:** `ETA Player.app` (native SwiftUI desktop app on macOS 14+, Apple Silicon or Intel) paired with the `eta` CLI (`eta-player/mac/build/eta`), both built by `make -C eta-player/mac`.
- **Secondary surfaces (not driven by this macOS harness):**
  - Linux receiver (`eta-rx`) and bit-perfect loopback: verify on Linux with `sh tests/ci_loopback.sh`.
  - `eta-tui` (Rust TUI in `eta-receiver/tools/eta-tui`): build with `cargo build --release` and drive in a PTY/tmux session against a mock or live status socket.
  - Windows player (`eta-player.exe`): build on Windows/MSYS2 (`make -C eta-player/windows`) or verify via `tests/wine.sh` / `tests/wsl.ps1`.
- **Feature map:** read [`features/README.md`](./features/README.md) before driving any feature, then follow the matching file under `features/`.

## Launch

Build the app and CLI into the gitignored `eta-player/mac/build/` directory and start an isolated verification copy under `/tmp/verify-eta-<run_id>/`:

```sh
.claude/skills/verify-eta/scripts/control-eta launch --run-id "<run_id>"
```

Pass `--rebuild` if you have modified source files since the last `make -C eta-player/mac`.

What `launch` does:
1. Refuses to start if `/Applications/ETA Player.app` is currently running (prevents double-driving shared Application Support state).
2. Builds `eta-player/mac/build/ETA Player.app` and `eta-player/mac/build/eta` via `make -C eta-player/mac` if missing or if `--rebuild` is passed.
3. Copies `ETA Player.app` to `/tmp/verify-eta-<run_id>/app/ETA Player Verify.app`, removes `Contents/PlugIns/PlayerWidget.appex` (so LaunchServices never registers a duplicate widget over the installed app), rewrites `CFBundleIdentifier` to `com.etaaudio.player.verify` and `CFBundleName` to `ETA Player Verify`, clears any stale `com.etaaudio.player.verify` defaults, and ad-hoc signs the bundle.
4. Launches the binary directly in the background, records its exact PID in `/tmp/verify-eta-<run_id>/pid`, and waits up to 15 seconds until `ax-ctl windows <pid>` reports an on-screen window (`onscreen: true`, width/height >= 50).
5. Prints `RUN_ID`, `PID`, `BUNDLE_ID`, `APP_PATH`, and `EVIDENCE_DIR=/tmp/verify-eta-<run_id>/evidence`.

### Isolation boundaries

- **Isolated:** `UserDefaults.standard` / `@AppStorage` (`playlist`, `showsLibrary`, `showsRadio`, `albumArt`, `libraryOrder`, `libraryEditions`, `smallPlayerFolded`, `stations`, `output`, `crossfeed`) live in `com.etaaudio.player.verify` and are deleted on cleanup.
- **Shared on macOS (cannot be redirected by `HOME` because Foundation `URL.applicationSupportDirectory`, `URL.cachesDirectory`, and `getpwuid` ignore `HOME`):**
  - `~/Library/Application Support/ETA Library/library.json` and `release-dates.json` — read at launch; **never** add, remove, or rescan library folders during automated verification on a Mac that holds a real user library.
  - `~/Library/Caches/ETA Player Covers` — cover thumbnail cache.
  - `~/Library/Application Support/ETA Player/widget.json` — written by `WidgetFeed` only when playback state changes.
  - `/var/run/eta/etad.sock` and XPC `com.etaaudio.etad.cli` — the live system `etad` daemon. Read-only inspection is safe; **never** start audio playback or `--testsignal` (full-scale noise) against a paired hardware DAC without explicit user approval.
- **Concurrency:** run only one verification instance at a time, and never while `/Applications/ETA Player.app` is open.

## Doctor

Run the read-only health check before driving any feature and whenever anything looks off:

```sh
.claude/skills/verify-eta/scripts/control-eta doctor --run-id "<run_id>"
```

`doctor` checks:
- The recorded PID is alive and its executable path matches `/tmp/verify-eta-<run_id>/app/ETA Player Verify.app/Contents/MacOS/ETA Player`.
- `CFBundleShortVersionString` matches the repo's `VERSION` file.
- `CFBundleIdentifier` is the isolated `com.etaaudio.player.verify` domain.
- At least one on-screen window exists for the recorded PID.
- `eta-player/mac/build/eta status` reaches `etad` and prints `ok`, `state`, `receiver`, and `dac`.
- macOS `AXIsProcessTrusted()` (Accessibility) and `CGPreflightScreenCaptureAccess()` (Screen Recording) permissions for the current shell host. If `accessibility` is `false`, GUI click/type/key/ax-tree commands will exit with code 3 until the user grants Accessibility to their terminal in *System Settings -> Privacy & Security -> Accessibility*.

## Drive

All driving goes through `.claude/skills/verify-eta/scripts/control-eta`, targeting only our recorded PID (via `AXUIElementCreateApplication(pid)` and `CGWindowListCopyWindowInfo`) or the repo-built `eta` CLI:

- **Inspect the Accessibility tree (prefer stable `accessibilityLabel` / `title` over coordinates):**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta ax-tree --run-id "<run_id>" --out "/tmp/verify-eta-<run_id>/evidence/<feature>/tree.txt"
  ```
- **Click a control by its SwiftUI `accessibilityLabel` or title:**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Library" --role AXRadioButton
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Search"
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Clear Search"
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Editions as One Album"
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Close Settings"
  ```
- **Type into a text/search field:**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta type --run-id "<run_id>" --label "Songs, artists, colors…" --text "Odalys"   # the search field has no label; match its placeholder
  ```
- **Double-click a control (needed to enter Radio view, which a double-click on `Playlist` opens):**
  ```
  .claude/skills/verify-eta/scripts/control-eta double-click --run-id "<run_id>" --label "Playlist" --role AXRadioButton
  ```
- **Click the nth control with a shared label (`--index`, 1-based, tree order):**
  ```
  .claude/skills/verify-eta/scripts/control-eta click --run-id "<run_id>" --label "Remove from Your Stations" --index 2
  ```
- **Move the pointer onto our window without clicking (reveals hover-only controls):**
  ```
  .claude/skills/verify-eta/scripts/control-eta hover --run-id "<run_id>"
  ```
- **Send a keyboard shortcut to our PID:**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta key --run-id "<run_id>" --key f --cmd          # Open Search (Cmd+F)
  .claude/skills/verify-eta/scripts/control-eta key --run-id "<run_id>" --key m --cmd --shift  # Toggle Small Player (Cmd+Shift+M)
  .claude/skills/verify-eta/scripts/control-eta key --run-id "<run_id>" --key escape           # Close Search / popover
  ```
- **Capture a window-only screenshot of our PID's window:**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta screenshot --run-id "<run_id>" --out "/tmp/verify-eta-<run_id>/evidence/<feature>/window.png"
  ```
- **Run the built `eta` CLI (read-only allowlist enforced by default):**
  ```sh
  .claude/skills/verify-eta/scripts/control-eta cli -- status
  .claude/skills/verify-eta/scripts/control-eta cli -- peers
  .claude/skills/verify-eta/scripts/control-eta cli -- interfaces
  .claude/skills/verify-eta/scripts/control-eta cli -- rx output
  .claude/skills/verify-eta/scripts/control-eta cli -- group
  .claude/skills/verify-eta/scripts/control-eta cli -- rx usb
  ```
  Mutating or playback commands (`play`, `pause`, `stop`, `pair`, `interface <name>`, `crossfeed ...`, etc.) are refused with exit code 4 unless `--allow-live-hardware` is explicitly passed with user approval.

## Evidence

Store every proof artifact under `/tmp/verify-eta-<run_id>/evidence/<feature-id>/`. Cleanup never deletes `/tmp/verify-eta-<run_id>/evidence/`.

Proof standards:
- **Real user path:** drive the built `ETA Player Verify.app` window or `eta-player/mac/build/eta` CLI, never internal setters or test-only hooks.
- **Action and resulting state:** capture both the command/action performed and the resulting state (not only a final screen).
- **UI proofs:** save an Accessibility tree snapshot (`tree.txt`) and a per-window screenshot (`window.png`) showing the app state before and after the action.
- **CLI proofs:** save the exact command, stdout, stderr, and exit code, and cross-check related views (e.g., `eta status` JSON against `eta peers`, `eta interfaces`, and `eta rx output`).
- **Side effects:** when a UI toggle persists to `UserDefaults`, verify the stored key with `defaults read com.etaaudio.player.verify <key>` alongside what is visible in the AX tree.
- **Honest skips:** if Accessibility or Screen Recording permission is absent, or if a hardware receiver is disconnected, report the exact failing command and unmet precondition; never weaken a journey or claim an unrun path passed.

## Cleanup

Always run cleanup after a run — including after failed runs — so no verification process or defaults domain is left behind:

```sh
.claude/skills/verify-eta/scripts/control-eta cleanup --run-id "<run_id>"
```

What `cleanup` does:
1. Verifies the recorded PID still matches `/tmp/verify-eta-<run_id>/app/ETA Player Verify.app/Contents/MacOS/ETA Player`, then sends `SIGTERM` (waiting up to 5 seconds, then `SIGKILL`). It **never** kills by process name.
2. Deletes the isolated `com.etaaudio.player.verify` UserDefaults domain.
3. Removes `/tmp/verify-eta-<run_id>/app`, `pid`, `exe`, `bundle_id`, and stdout/stderr logs.
4. **Preserves** `/tmp/verify-eta-<run_id>/evidence/` intact. After cleanup, verify the expected proof files still exist there.

## Helpers

All helpers live in `.claude/skills/verify-eta/scripts/`:

- **`scripts/control-eta`** (executable bash CLI): manages the full verification lifecycle.
  - `control-eta launch [--run-id <id>] [--rebuild]`
  - `control-eta doctor [--run-id <id>]`
  - `control-eta ax-tree [--run-id <id>] [--out <path>]`
  - `control-eta click --label <exact-label> [--role <AXRole>] [--index <n>] [--run-id <id>]`
  - `control-eta double-click --label <exact-label> [--role <AXRole>] [--run-id <id>]`
  - `control-eta hover [--label <exact-label>] [--role <AXRole>] [--run-id <id>]`
  - `control-eta type --label <exact-label> --text <value> [--run-id <id>]`
  - `control-eta key --key <name> [--cmd] [--shift] [--run-id <id>]`
  - `control-eta screenshot --out <path> [--run-id <id>]`
  - `control-eta cli [--allow-live-hardware] -- <eta args...>`
  - `control-eta cleanup [--run-id <id>]`
- **`scripts/ax-ctl.swift`**: zero-dependency Swift helper compiled automatically by `control-eta` into `/tmp/verify-eta-bin/ax-ctl` on first use (or when modified). Provides `perms`, `windows <pid>`, `tree <pid>`, `click <pid> <label> [role] [index]`, `double-click <pid> <label> [role]`, `hover <pid> [label] [role]`, `set-value <pid> <label> <value>`, and `key <pid> <key> [cmd] [shift]`. Labels match `accessibilityLabel`, title, or a text field's placeholder; `tree` prints placeholders as `placeholder="..."`; `windows` includes the floating Small Player (window layer 3).

## Maintenance

As ETA Player, `eta-library`, `eta-radio`, or `eta-sender` evolve, keep this skill and `features/` honest by running `/pstack:maintain-verification-skill`.
