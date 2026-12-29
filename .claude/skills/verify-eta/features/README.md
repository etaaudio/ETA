# ETA verification map

This directory is the maintained source for verifying the user-facing behavior of ETA on macOS (`ETA Player.app` and the `eta` CLI). Read this index before driving the app, then follow the matching feature file as the recipe.

## Baseline preconditions

- Quit `/Applications/ETA Player.app` before launching verification so shared `~/Library/Application Support/ETA Library` state is never double-driven.
- Launch an isolated verification build with `.claude/skills/verify-eta/scripts/control-eta launch --run-id "$RUN_ID"`.
- Confirm `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK`, version matching `VERSION`, isolated bundle ID `com.etaaudio.player.verify`, and an on-screen window.
- For GUI features (`library-covers`, `search-and-color`, `small-player`, `radio-stations`), require `"accessibility": true` in `doctor` output (and `"screen_recording": true` for window screenshots).
- Never pass `--allow-live-hardware` or start audio playback / `--testsignal` to a paired hardware DAC during automated verification.
- Never drive an instance that was not started by this verification run.

## Driving conventions

- Start every recipe from a fresh `control-eta launch` unless its preconditions say otherwise.
- Prefer SwiftUI `accessibilityLabel` and `title` handles over coordinates or tab order.
- Treat every command as literal. Keep quoted names and flags unchanged.
- Run GUI actions through `control-eta click`, `control-eta type`, `control-eta key`, `control-eta ax-tree`, and `control-eta screenshot`.
- Run sender CLI actions through `control-eta cli -- <command>`.
- Always run `control-eta cleanup --run-id "$RUN_ID"` afterward, and confirm proof artifacts remain under `/tmp/verify-eta-$RUN_ID/evidence/`.

## Proof and skip reporting

- Capture the user action and the resulting state, not only the final screen.
- UI proof includes an Accessibility tree snapshot (`tree.txt`) and a window screenshot (`window.png`).
- CLI proof includes the exact command, stdout, stderr, and exit code, plus cross-view corroboration where available.
- Settings/toggle proof includes a read-only `defaults read com.etaaudio.player.verify <key>` check alongside the visible UI state.
- Record the feature ID and entry point used with every artifact.
- Report an unreachable path with the attempted command and the unmet precondition (for example, missing macOS Accessibility permission or no paired receiver).
- Do not report a skipped entry point as verified through a different path.

## Feature entry contract

Each feature file starts with an H1 title and one paragraph describing the user-visible behavior. It then uses exactly four H2 sections in this order.

1. `Sub-features` lists short IDs with one line for each behavior.
2. `How to get to it (user POV)` lists every user entry point.
3. `Driving it with control-eta` starts with `Preconditions:` and uses labeled bullets that pair each user action with an exact command and observable result.
4. `Gotchas` lists traps that can waste or invalidate a verification run.

Keep implementation details out of the map. Name only user paths, stable handles, required state, commands, and observable proof.

## Features

- [Receiver & path status](./receiver-status.md) covers read-only receiver, DAC, Ethernet path, peer, output, group, and USB block inspection via `eta` CLI and the ETA Player receiver panel.
- [Library covers & sorting](./library-covers.md) covers switching to the Library cover flow, sorting by order (`Tempo`, `Color`, `Key`, `Genre`, `Format`, `Artist`, `Decade`), toggling `Editions as One Album`, and verifying persisted preferences.
- [Search & cover color wheel](./search-and-color.md) covers toolbar and `Cmd+F` search entry, text queries, `Cover color` wheel filtering, and clearing search.
- [Small player & view toggles](./small-player.md) covers opening `Small Player` from the toolbar/menu/`Cmd+Shift+M`, folding to `Only the Cover`, and returning to the full window.
- [Internet radio stations](./radio-stations.md) covers entering Radio view, searching stations, inspecting `Streams`, and starring/unstarring a station in `Your Stations`.
