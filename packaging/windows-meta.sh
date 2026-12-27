#!/bin/sh
# Puts ETA Meta, the engine of Tidy Up Library, into a folder that becomes the Windows zip and installer:
#   sh packaging/windows-meta.sh <folder with eta-meta.exe and licenses> <the zip's folder>
# ETA Meta isn't open source, so it is built elsewhere and comes here finished. Stops if it isn't exactly the file named
# in packaging/windows/eta-meta.sha256, has the live search (that is not for the installers), or can't talk to this player.
# SPDX-License-Identifier: MIT
set -eu
FROM=$1 OUT=$2 HERE=$(dirname "$0")/windows
stop() { echo "ETA Meta: $1" >&2; exit 1; }
[ -s "$FROM/eta-meta.exe" ] || stop "there is no eta-meta.exe"
is=$(sha256sum < "$FROM/eta-meta.exe" | cut -d' ' -f1)
[ "$is" = "$(tr -d '\r\n' < "$HERE/eta-meta.sha256")" ] || stop "another file than the one in eta-meta.sha256"
! grep -aq options-online "$FROM/eta-meta.exe" || stop "this one has the live search"
for f in ETA-Meta ETA-Meta-from-player-MIT winpthreads MinGW-w64-runtime GCC-COPYING3 GCC-COPYING.RUNTIME; do
    [ -s "$FROM/licenses/$f.txt" ] || stop "licenses/$f.txt is missing"
done
chmod +x "$FROM/eta-meta.exe"
[ "$(printf 'quit\n' | "$FROM/eta-meta.exe" player | head -n 1 | tr -d '\r')" = "$(printf 'eta-meta\t1')" ] || stop "it doesn't start, or is from another version"
mkdir -p "$OUT/licenses"
cp "$FROM/eta-meta.exe" "$OUT/"
cp "$FROM"/licenses/*.txt "$OUT/licenses/"
# The installer shows this text, and it is in the zip.
cat >> "$OUT/LICENSE" <<'X'

----------------------------------------------------------------------------

One program here has a license of its own: ETA Meta (eta-meta.exe), the engine
of Tidy Up Library. It is free to use, but not open source:

X
cat "$FROM/licenses/ETA-Meta.txt" >> "$OUT/LICENSE"
printf '\nThe licenses of the parts in it are in the folder "licenses".\n' >> "$OUT/LICENSE"
echo "ETA Meta is in $OUT"
