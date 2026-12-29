# Receiver & path status

Receiver & path status lets a user inspect the live connection between their Mac, the paired ETA receiver, the attached USB DAC, the active network interface, and receiver output/group/USB settings without altering playback or hardware state.

## Sub-features

- `rx-status-json` returns structured JSON with `ok: true`, connection `state`, `receiver`, `dac`, `interface`, `rate`, and `bit_perfect`.
- `rx-peers` lists paired and recently heard receivers on the network.
- `rx-interfaces` lists network interfaces and marks the active wired Ethernet path.
- `rx-outputs` lists the receiver's DAC outputs and marks the current leader (`*L`).
- `rx-group-and-usb` reports single-receiver vs multi-receiver group status and the receiver's USB block size.
- `rx-panel-ui` opens and closes the receiver settings panel inside ETA Player.

## How to get to it (user POV)

- Run `eta status`, `eta peers`, `eta interfaces`, `eta rx output`, `eta group`, and `eta rx usb` in a terminal.
- Click the receiver path pill in the top-right toolbar of ETA Player to open the receiver settings panel, and click `Close Settings` to fold it back.

## Driving it with control-eta

Preconditions:

- `control-eta launch --run-id "$RUN_ID"` has started `ETA Player Verify.app` and `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK`.
- The system `etad` service is running (`etad: ok=True` in `doctor`).
- Evidence directory `/tmp/verify-eta-$RUN_ID/evidence/receiver-status` exists.

- **Status JSON.** Query full sender/receiver status. Run `control-eta cli -- status > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/status.json"`. Exit code `0`, JSON has `"ok": true`, `"role": "sender"`, and a non-empty `"state"` (for example `"READY"` when paired to a live receiver).
- **Peers list.** List paired and discovered receivers. Run `control-eta cli -- peers > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/peers.txt"`. Exit code `0`; if `status.json` has `"paired": true`, `peers.txt` contains the matching `peer_id` and `receiver` name.
- **Network interfaces.** Inspect sender paths. Run `control-eta cli -- interfaces > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/interfaces.txt"`. Exit code `0`; the active interface from `status.json` (`"interface"`) is marked with `*` and `up`.
- **Receiver DAC outputs.** Inspect DACs attached to the receiver. Run `control-eta cli -- rx output > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/rx-output.txt"`. Exit code `0`; when a receiver is paired, the active DAC from `status.json` (`"dac"`) appears with `*L`.
- **Group and USB block.** Inspect multi-receiver group and USB block status. Run `control-eta cli -- group > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/group.txt"` and `control-eta cli -- rx usb > "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/rx-usb.txt"`. Both exit `0` and match `group` / `usb_block_ms` in `status.json`.
- **Safety guard check.** Confirm mutating commands are blocked by default. Run `control-eta cli -- stop`. Exit code is `4` and stderr states the command is refused without `--allow-live-hardware`.
- **Receiver panel in GUI (requires Accessibility permission).** Capture the AX tree and a screenshot before opening. Run `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/before.tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/before.png"`.
- **Open the receiver settings pill.** The pill is the rightmost toolbar button; its label is the status line, for example `Ready, Beta-OS, Schiit Audio Eitr 2, 44.1 kHz` (read the exact label from `before.tree.txt`). Run `control-eta click --run-id "$RUN_ID" --label "<pill label from before.tree.txt>"`. The pill is replaced by a `Close Settings` button, and the panel shows `Ready. Press play`, the Mac, receiver and DAC lines, `Play Mode`, `DSD`, `Dither`, `Details for Experts`, and `Play To`. Save `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/receiver-status/window.png"`.
- **Close the panel.** Run `control-eta click --run-id "$RUN_ID" --label "Close Settings"`. `Close Settings` disappears and the receiver pill returns. Save `after-close.tree.txt` and `after-close.png` in the same folder. Do not click `Play Mode`, `DSD`, `Dither`, or `Play To` controls; they change receiver settings.

## Gotchas

- Never run `eta play --testsignal` against a paired hardware DAC: the test signal is full-scale noise and can damage speakers or hearing.
- If no receiver is powered on or paired, `eta status` still exits `0` with `"paired": false` and `eta rx output` / `eta rx usb` may report no receiver; record that unmet precondition rather than hiding it.
- A repo build newer than the installed ETA parts shows a `Finish updating ETA` banner with an `Update` button in the verification copy. Never press `Update`: it installs system driver and service files with an administrator password. The banner does not block the features below.
- `control-eta cli` invokes the repo-built `eta-player/mac/build/eta` binary, not `/usr/local/bin/eta`, so protocol or CLI changes in the checkout are exercised directly.
