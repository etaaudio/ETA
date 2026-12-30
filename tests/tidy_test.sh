#!/bin/sh
# packaging/tidy-check.sh and mac-tidy.sh with stand-ins for the engine of Tidy Up: the right one goes in, everything else stops the build. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cp -R packaging "$T/packaging"; mkdir -p "$T/eta-player/tests/lossy" "$T/packaging/mac" "$T/in/licenses"; cp eta-player/tests/lossy/tone.mp3 "$T/eta-player/tests/lossy/"
engine() {   # engine <its version line> <how a double ends> [more in the file]
    # shellcheck disable=SC2016
    printf '#!/bin/sh\nprintf "%s\\n"\nwhile read -r l; do case $l in dupes) printf "twice\\t0\\t1\\t9\\t/B\\t/A%s\\n" ;; quit) exit 0 ;; esac; done\n# %s\n' "$1" "$2" "${3:-}" > "$T/in/eta-meta"
    openssl dgst -sha256 < "$T/in/eta-meta" | sed 's/.* //' > "$T/packaging/mac/eta-meta.sha256"
}
run() { sh "$T/packaging/mac-tidy.sh" "$T/in" > "$T/out" 2> "$T/said"; }
stops() { if run; then echo "FAIL: went on: $2"; exit 1; fi; grep -q "$1" "$T/said" || { cat "$T/said"; echo "FAIL: didn't say \"$1\": $2"; exit 1; }; echo "ok: stops: $2"; }
echo "The engine's own" > "$T/in/licenses/ETA-Meta.txt"; echo "The player's" > "$T/in/licenses/ETA-Meta-from-player-MIT.txt"; echo "A part's" > "$T/in/licenses/part.txt"
engine 'eta-meta\\t1' '\\tquick'
for again in once twice; do run || { cat "$T/said"; echo "FAIL: the right one, $again"; exit 1; }; done
[ -x "$(cat "$T/out")" ] || { echo "FAIL: no program"; exit 1; }
[ "$(grep -c "own\|player's\|part's" "$(cat "$T/out")-LICENSE.txt")" = 3 ] || { echo "FAIL: not all licenses"; exit 1; }
echo "ok: the right one, with all its licenses, twice"
echo more >> "$T/in/eta-meta"; stops "another file" "another file than the one that was named"
engine 'eta-meta\\t1' ''; stops "too old" "a Quick Scan that is a full one"
engine 'eta-meta\\t2' '\\tquick'; stops "another version" "one for another player"
engine 'eta-meta\\t1' '\\tquick' options-online; stops "live search" "the one with the live search"
engine 'eta-meta\\t1' '\\tquick'; rm "$T/in/licenses/ETA-Meta.txt"; stops "ETA-Meta.txt is missing" "no license"
rm "$T/in/eta-meta"; stops "none for the Mac" "nothing there"
