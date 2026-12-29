# Library covers & sorting

Library covers & sorting lets a user switch ETA Player from the playlist to their album cover flow, reorder albums by Tempo, Color, Key, Genre, Format, Artist, or Decade, and toggle whether multiple editions of an album are grouped as one.

## Sub-features

- `lib-switch` switches the main view from `Playlist` to `Library`.
- `lib-sort` changes the album cover order using the `Sort by` bar (`Tempo`, `Color`, `Key`, `Genre`, `Format`, `Artist`, `Decade`) and persists `libraryOrder`.
- `lib-editions` toggles `Editions as One Album` and persists `libraryEditions`.
- `lib-return` returns to `Playlist` without altering library data.

## How to get to it (user POV)

- Click `Library` in the segmented `Show` control at the top-left of the toolbar.
- Click any order segment in the `Sort by` bar (which also jumps to the covers from Playlist or an open album).
- Click the `Editions as One Album` toggle beside the `Sort by` bar.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK` and `"accessibility": true`.
- At least one album exists in `~/Library/Application Support/ETA Library/library.json` (do not add or remove library folders during automated verification).

- **Switch to Library.** Choose `Library`. Run `control-eta click --run-id "$RUN_ID" --label "Library" --role AXRadioButton`. The AX tree shows an `Albums` element whose value names the centered album and `1 of N`, and `defaults read com.etaaudio.player.verify showsLibrary` returns `1`.
- **Sort by Color.** Choose `Color` in `Sort by`. Run `control-eta click --run-id "$RUN_ID" --label "Color"`. `defaults read com.etaaudio.player.verify libraryOrder` returns `Color` and the `Albums` accessibility value updates its shelf label.
- **Sort by Artist.** Choose `Artist` in `Sort by`. Run `control-eta click --run-id "$RUN_ID" --label "Artist"`. `defaults read com.etaaudio.player.verify libraryOrder` returns `Artist`.
- **Toggle Editions.** Toggle `Editions as One Album`. Run `control-eta click --run-id "$RUN_ID" --label "Editions as One Album"`. Its accessibility value flips between `On` and `Off` and `defaults read com.etaaudio.player.verify libraryEditions` matches.
- **Proof.** Capture the AX tree and window screenshot. Run `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/library-covers/tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/library-covers/window.png"`. Both show the Library cover row and active sort state.

## Gotchas

- Requires macOS Accessibility permission (`"accessibility": true` in `doctor`); otherwise `ax-tree` and `click` exit with code `3`.
- `~/Library/Application Support/ETA Library/library.json` is shared with the user's installed ETA Player. Never trigger `Add Music` folder scanning or remove folders in an automated run.
- The `Date` order is stored as `Date` in `libraryOrder` defaults but displayed to the user as `Decade`.
- In 2.6.0 the `Sort by` bar shows `Color`, `Tempo`, `Genre`, `Format`, `Artist`, and `Decade`; there is no `Key` segment.
- On fresh isolated defaults, `libraryOrder` and `libraryEditions` are unset until first changed; `Editions as One Album` starts `On`.
