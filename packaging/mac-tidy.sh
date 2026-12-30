#!/bin/sh
# The engine of Tidy Up for the Mac installers:  sh packaging/mac-tidy.sh <folder with eta-meta and licenses>
# It isn't open source, so it is built elsewhere and comes here finished, as for Windows (packaging/windows-meta.sh). Stops if it isn't exactly the file named in
# packaging/mac/eta-meta.sha256, lacks a license, or packaging/tidy-check.sh finds something. Prints what eta-player's build takes as META: the program, with all
# licenses beside it in one file. SPDX-License-Identifier: MIT
set -eu
FROM=$1 HERE=$(cd "$(dirname "$0")" && pwd)
stop() { echo "the engine of Tidy Up: $1" >&2; exit 1; }
[ -s "$FROM/eta-meta" ] || stop "there is none for the Mac"
[ -s "$HERE/mac/eta-meta.sha256" ] || stop "packaging/mac/eta-meta.sha256 is missing"
[ "$(openssl dgst -sha256 < "$FROM/eta-meta" | sed 's/.* //')" = "$(tr -d '\r\n' < "$HERE/mac/eta-meta.sha256")" ] || stop "another file than the one in eta-meta.sha256"
for l in ETA-Meta ETA-Meta-from-player-MIT; do [ -s "$FROM/licenses/$l.txt" ] || stop "licenses/$l.txt is missing"; done
out=$HERE/../build/tidy-mac
rm -rf "$out"; mkdir -p "$out"
cp "$FROM/eta-meta" "$out/"; chmod 755 "$out/eta-meta"
sh "$HERE/tidy-check.sh" "$out/eta-meta" >&2
cat "$FROM/licenses/ETA-Meta.txt" > "$out/eta-meta-LICENSE.txt"
for l in "$FROM"/licenses/*.txt; do
    [ "$l" = "$FROM/licenses/ETA-Meta.txt" ] || { printf '\n----------------------------------------------------------------------------\n\n'; cat "$l"; } >> "$out/eta-meta-LICENSE.txt"
done
echo "$(cd "$out" && pwd)/eta-meta"
