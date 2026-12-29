# Small player & view toggles

Small player & view toggles lets a user shrink ETA Player into its floating compact window, fold it down to only the album cover, and return cleanly to the full window.

## Sub-features

- `small-open-shortcut` opens the floating Small Player via `Cmd+Shift+M` (or the View menu / toolbar `Small Player` button).
- `small-fold` folds the Small Player to `Only the Cover` and persists `smallPlayerFolded`.
- `small-unfold` restores the controls via `Show Player`.
- `small-return` returns to the full ETA Player window via `Cmd+Shift+M`.

## How to get to it (user POV)

- Press `Cmd+Shift+M`, choose `View -> Small Player`, open the `More` menu and choose `Small Player`, or click the album cover (`Small Player`) in the bottom bar.
- In the Small Player, click `Only the Cover` to fold the controls or `Show Player` to expand them.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK` and `"accessibility": true`.
- ETA Player Verify is open in its full window (~1240x760).

- **Open Small Player.** Press `Cmd+Shift+M`. Run `control-eta key --run-id "$RUN_ID" --key m --cmd --shift`. `control-eta doctor --run-id "$RUN_ID"` shows the window bounds shrank to the compact Small Player size (260x392, floating layer 3).
- **Reveal the fold button.** `Only the Cover` is drawn only while the pointer is over the Small Player (or VoiceOver is on). Move the pointer onto the Small Player without clicking: run `control-eta hover --run-id "$RUN_ID"`. `Only the Cover` then appears in `control-eta ax-tree --run-id "$RUN_ID"`. Save `small.tree.txt` and `small.png` under `/tmp/verify-eta-$RUN_ID/evidence/small-player/`.
- **Fold to cover only.** Click `Only the Cover`. Run `control-eta click --run-id "$RUN_ID" --label "Only the Cover"`. The button's label changes to `Show Player` and `defaults read com.etaaudio.player.verify smallPlayerFolded` returns `1`.
- **Proof (folded).** Capture the Small Player state. Run `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/small-player/folded.tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/small-player/folded.png"`.
- **Unfold and return.** Click `Show Player` and press `Cmd+Shift+M`. Run `control-eta click --run-id "$RUN_ID" --label "Show Player"` and `control-eta key --run-id "$RUN_ID" --key m --cmd --shift`. The full window returns and `defaults read com.etaaudio.player.verify smallPlayerFolded` returns `0`.

## Gotchas

- Requires macOS Accessibility permission (`"accessibility": true` in `doctor`).
- The Small Player window shares the title `ETA Player` with the main window; distinguish them by window bounds in `doctor` and by the `Only the Cover` / `Show Player` accessibility label.
- The Small Player is a floating window (CG window layer 3). `doctor` lists it with `"layer" : 3`; observed sizes were 260x392 open and 220x220 folded to `Only the Cover`, versus 1240x760 for the full window.
- `Only the Cover` and `Show Player` exist in the Accessibility tree only while the pointer hovers over the Small Player; if they are missing, run `control-eta hover --run-id "$RUN_ID"` and dump the tree again. The first proof run saw them without an explicit hover only because the pointer already happened to be over the window.
- On fresh isolated `UserDefaults`, `albumArt` defaults to `true`; if `Show Album Art` is turned off, the bottom-bar cover button is hidden and `Cmd+Shift+M` or the View menu must be used.
