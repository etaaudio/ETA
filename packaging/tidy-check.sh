#!/bin/sh
# Is this the engine of Tidy Up that may go into an installer?  sh packaging/tidy-check.sh <program>
# It starts, speaks this player's language, has no live search, and its Quick Scan is one: two copies of a made-up song are found by their start and end only.
# For the Mac's and Windows', before they go in and in the finished installer. TIDY_RUN: what starts it, for a test (wine). SPDX-License-Identifier: MIT
set -eu
f=${1:?usage: sh packaging/tidy-check.sh <program>}
stop() { echo "the engine of Tidy Up: $1" >&2; exit 1; }
[ -s "$f" ] || stop "it isn't there"
! LC_ALL=C grep -aq options-online "$f" || stop "this one has the live search, which isn't for the installers"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/Music/One" "$T/Music/Two"
song=$(dirname "$0")/../eta-player/tests/lossy/tone.mp3   # 200 times: large enough that its start and end aren't all of it
i=0; while [ $i -lt 200 ]; do cat "$song"; i=$((i + 1)); done > "$T/Music/One/Lantern.mp3"
cp "$T/Music/One/Lantern.mp3" "$T/Music/Two/Lantern.mp3"
folder=$T/Music; if command -v cygpath >/dev/null; then folder=$(cygpath -w "$folder"); fi
# a \ is written twice in an order
printf 'open\t%s\tquick\ndupes\nquit\n' "$(printf %s "$folder" | sed 's/\\/\\\\/g')" > "$T/orders"
${TIDY_RUN:-} "$f" player < "$T/orders" > "$T/said" 2>/dev/null || stop "it doesn't start, or crashed"
tr -d '\r' < "$T/said" > "$T/lines"
[ "$(head -n 1 "$T/lines")" = "$(printf 'eta-meta\t1')" ] || stop "it is from another version"
grep -q '^twice	' "$T/lines" || { cat "$T/lines" >&2; stop "it didn't find two copies of a song"; }
! grep '^twice	' "$T/lines" | grep -qv '	quick$' || stop "its Quick Scan is a full scan: it is too old"
echo "the engine of Tidy Up: right, and its Quick Scan is quick"
