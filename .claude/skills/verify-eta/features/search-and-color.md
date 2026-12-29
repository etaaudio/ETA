# Search & cover color wheel

Search & cover color wheel lets a user open the search field from the toolbar or keyboard, filter their library by text or by picking a hue on the cover color wheel, and clear the search to restore the full library.

## Sub-features

- `search-open-button` opens the search bubble from the toolbar `Search` button.
- `search-open-shortcut` opens the search bubble via `Cmd+F`.
- `search-text` filters albums as the user types a song, artist, or album query.
- `search-color-wheel` exposes the `Cover color` wheel and color hue filters.
- `search-clear` clears the query via `Clear Search` or `Escape` and restores the unfiltered view.

## How to get to it (user POV)

- Click the `Search` button in the top-right toolbar.
- Press `Cmd+F` anywhere in the ETA Player window.
- Click `Clear Search` or press `Escape` to leave search.

## Driving it with control-eta

Preconditions:

- `control-eta doctor --run-id "$RUN_ID"` reports `doctor: OK` and `"accessibility": true`.
- ETA Player is in `Library` view with at least one indexed album.

- **Open via keyboard.** Press `Cmd+F`. Run `control-eta key --run-id "$RUN_ID" --key f --cmd`. `control-eta ax-tree --run-id "$RUN_ID"` shows an `AXTextField` with `placeholder="Songs, artists, colors…"` and suggestion buttons `Color, Blue shows blue covers first, then names with blue`, `Cover, ...`, `Genre, ...`, `Year, ...`, `Tempo, ...`, `Artist, ...`. The `Cover color` wheel is not shown yet.
- **Enter text query.** Type a query matching a known artist or title in the library. Run `control-eta type --run-id "$RUN_ID" --label "Songs, artists, colors…" --text "Odalys"`. The field shows `value="Odalys"`, the `Search` button label updates to `Search: Odalys`, the `Clear Search` button appears, and results list matching albums and songs (for example `Ultramarine, Odalys Verne · 6 songs`).
- **Proof (text query).** Dump the AX tree and screenshot. Run `control-eta ax-tree --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/search-and-color/active.tree.txt"` and `control-eta screenshot --run-id "$RUN_ID" --out "/tmp/verify-eta-$RUN_ID/evidence/search-and-color/active.png"`.
- **Clear search.** Choose `Clear Search`. Run `control-eta click --run-id "$RUN_ID" --label "Clear Search"`. The field value empties, the button label returns to `Search`, `Clear Search` disappears, and the `Albums` value again ends in `of <full count>`.
- **Open the color wheel.** With the empty search field still open, type the color filter prefix. Run `control-eta type --run-id "$RUN_ID" --label "Songs, artists, colors…" --text "color:"`. The toolbar shows `Search: color:` and a `Remove color:` box, and the bubble shows `Cover color` plus `White`, `Grey`, `Black` buttons and `Any color`. Save `color-wheel.tree.txt` and `color-wheel.png` in the same folder.
- **Clear the color filter.** Choose `Clear Search`. Run `control-eta click --run-id "$RUN_ID" --label "Clear Search"`. `Cover color` and `Remove color:` disappear.
- **Close with Escape.** Press `Escape`. Run `control-eta key --run-id "$RUN_ID" --key escape`. The search field and bubble close; the toolbar `Search` button remains.
- **Open via toolbar button.** Click `Search`. Run `control-eta click --run-id "$RUN_ID" --label "Search"`. The field with `placeholder="Songs, artists, colors…"` and the suggestion buttons appear again. Close it with `Escape`.

## Gotchas

- Requires macOS Accessibility permission (`"accessibility": true` in `doctor`).
- When a query is active, the search button's accessibility label changes from `Search` to `Search: <shown query>`; target the text field or `Clear Search` when clearing.
- The search text field has no accessibility label or title. Target it by its placeholder `Songs, artists, colors…`. Once `color:` becomes a filter box, the placeholder disappears and the field is empty.
- `type` reports `value_after`; for `color:` the app turns the text into a filter box, so `value_after` is empty even though the query took effect. Confirm in the AX tree (`Search: color:`).
- The `Cover color` wheel appears only when the query ends in `color:` (or `colour:`) with nothing after it, not when search first opens.
- If the library is empty, search opens but returns no matches; record the empty-library precondition instead of claiming a match succeeded.
