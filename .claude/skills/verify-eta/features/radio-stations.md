# Internet radio stations

Internet radio stations lets a user switch ETA Player into Radio view, see their saved stations (seeded with Jazz88 on a fresh profile), inspect available stream bitrates, search the Radio Browser directory, and add or remove stations from Your Stations.

## Sub-features

- `radio-enter` opens Radio view in place of the playlist.
- `radio-default-station` shows the seeded default station under `Your Stations` on a fresh isolated profile.
- `radio-streams` exposes the `Streams` picker showing the station's format/bitrate.
- `radio-search-and-star` searches Radio Browser via `Find a station` and toggles `Add to Your Stations` / `Remove from Your Stations`, persisting `stations` in isolated `UserDefaults`.

## How to get to it (user POV)

- Double-click `Playlist` in the top-left segmented `Show` control to switch into Radio view.
- Type a station name in `Find a station`, clear it with `Clear Search`, and click `Add to Your Stations` or `Remove from Your Stations` on a row.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK` and `"accessibility": true`.
- Fresh isolated `com.etaaudio.player.verify` defaults (no pre-existing `stations` key).
- Internet access is available if exercising live Radio Browser search (`radio-browser.info`).

- **Enter Radio view.** Double-click `Playlist` in the `Show` control. Run `control-eta double-click --run-id "$RUN_ID" --label "Playlist" --role AXRadioButton`. `defaults read com.etaaudio.player.verify showsRadio` returns `1`, and `control-eta ax-tree --run-id "$RUN_ID"` shows the `Your Stations` heading and a text field with `placeholder="Find a station by its name"`.
- **Verify seeded station.** Inspect the AX tree for the default station `Jazz 88.3 KSDS` (`San Diego, California`, `MP3 128 kbit/s`) under `Your Stations`.
- **Search directory.** Type a query in the station search field. Run `control-eta type --run-id "$RUN_ID" --label "Find a station by its name" --text "jazz"`. The `Clear Search` button appears and a `Found` heading lists search results.
- **Verify Streams picker.** In the `Found` results, inspect the AX tree for a menu button whose title begins with `Streams,` (for example `Streams, MP3 320 kbit/s`). It appears only on stations that have other streams; the seeded `Jazz 88.3 KSDS` shows plain `MP3 128 kbit/s` text. Do not open or change the `Streams` menu.
- **Star a station without playing audio.** Click `Add to Your Stations` on the first search result. Run `control-eta click --run-id "$RUN_ID" --label "Add to Your Stations"`. That row's button updates to `Remove from Your Stations` and `defaults read com.etaaudio.player.verify stations` contains the seeded station plus the starred one.
- **Unstar it again.** Click `Remove from Your Stations` on that same result row. The header and the seeded station also carry `Remove from Your Stations`, so target the result row by index: run `control-eta click --run-id "$RUN_ID" --label "Remove from Your Stations" --index 2` while the search is showing (index 1 is the header star). The row returns to `Add to Your Stations` and `stations` holds only `Jazz 88.3 KSDS`. Then clear the station search with `control-eta click --run-id "$RUN_ID" --label "Clear Search"`.
- **Proof.** Capture the AX tree and window screenshot. Run `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/radio-stations/tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/radio-stations/window.png"`.

## Gotchas

- Requires macOS Accessibility permission (`"accessibility": true` in `doctor`).
- Do **not** click `Play` on a radio station if a hardware DAC is paired and active without explicit user approval.
- Stations are saved in the `stations` key of the isolated `com.etaaudio.player.verify` defaults, not in shared `~/Library` files; confirm the user's `com.etaaudio.player` `stations` is unchanged after starring.
- Live station search contacts `radio-browser.info` over the network; in an offline environment, verify only `radio-enter`, `radio-default-station`, and `radio-streams`, and report `radio-search-and-star` as skipped due to missing network access.
