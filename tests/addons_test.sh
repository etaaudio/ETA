#!/bin/sh
# packaging/addons.sh on made-up releases, signed with a throwaway key in place of ETA's: the right ones are taken, everything else stops it, and it ends the same
# wherever the run before stopped. Needs openssl and curl. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; cat "$T/said"; exit 1; }
sum() { openssl dgst -sha256 | sed 's/.* //'; }
# shellcheck disable=SC2059   # the bytes are the format
be() { for v; do printf "$(printf '\\%03o\\%03o\\%03o\\%03o' $((v >> 24 & 255)) $((v >> 16 & 255)) $((v >> 8 & 255)) $((v & 255)))"; done; }
for who in us them; do openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=$who" -keyout "$T/$who.key" -out "$T/$who.crt" 2>/dev/null; done
sign() {   # sign <who> <folder>: SHA256SUMS of all in it, and SHA256SUMS.sig as codesign --detached makes it
    (cd "$2"; rm -f SHA256SUMS*; for f in *; do echo "$(sum < "$f")  $f"; done > "$T/sums"; mv "$T/sums" SHA256SUMS)
    { be 4208856066 87 131073 0 55 44 0 1 "$(wc -c < "$2/SHA256SUMS")"; printf '\040\002\000\000'; be 0; printf 'SHA256SUMS\000'; openssl dgst -sha256 -binary < "$2/SHA256SUMS"; } > "$T/cd"
    openssl cms -sign -binary -in "$T/cd" -signer "$T/$1.crt" -inkey "$T/$1.key" -outform DER -md sha256 -out "$T/cms"
    n=$(wc -c < "$T/cms")
    { be 4208856256 $((28 + 87 + 8 + n)) 2 0 28 65536 $((28 + 87)); cat "$T/cd"; be 4208855809 $((8 + n)); cat "$T/cms"; } > "$2/SHA256SUMS.sig"
}
release() {   # release <who signs it> <add-on> <version> <file>...
    who=$1 d=$T/releases/$2-v$3; rm -rf "$d"; mkdir -p "$d"; echo "$3" > "$d/version"
    name=$2 v=$3; shift 3
    for f; do echo "$name $v $f" > "$d/$f"; done
    sign "$who" "$d"
}
line() { echo "$1 $2 $3 $4 $(sum < "$T/releases/$1-v$2/$4") $5"; }   # a line of the table, with the right hash
ADDONS_FROM=file://$T/releases ADDONS_TABLE=$T/table ADDONS_SIGNER=$(openssl x509 -in "$T/us.crt" -outform DER | sum)
export ADDONS_FROM ADDONS_TABLE ADDONS_SIGNER
all() { (cd "$T/out" && find . -type f -exec cksum {} + | sort); }
goes() { sh packaging/addons.sh "$1" "${3:-mac}" "$T/out" > "$T/said" 2>&1 || fail "$2"; echo "ok: $2"; }
stops() {   # stops <get or check> <what it says> <what this is>
    if sh packaging/addons.sh "$1" mac "$T/out" > "$T/said" 2>&1; then fail "went on: $3"; fi
    grep -q "$2" "$T/said" || fail "didn't say \"$2\": $3"
    echo "ok: stops: $3"
}
new() {   # two add-ons, one of them for both systems
    rm -rf "$T/out" "$T/out.new"
    release us sound 1.0.0-beta.1 lib.dylib lib.dll; release us picks 0.2.0 picks
    { echo "# a comment"; line sound 1.0.0-beta.1 mac lib.dylib -; line sound 1.0.0-beta.1 windows lib.dll MinGW-w64-runtime; line picks 0.2.0 mac picks MinGW-w64-runtime; } > "$T/table"
}

new; goes get "all of a system's add-ons"
[ "$(cd "$T/out" && find . -type f | sort | xargs)" = "./licenses/LICENSE-MinGW-w64-runtime.txt ./picks/SHA256SUMS ./picks/SHA256SUMS.sig ./picks/picks ./picks/version ./sound/SHA256SUMS ./sound/SHA256SUMS.sig ./sound/lib.dylib ./sound/version" ] || fail "other files than those"
[ -x "$T/out/picks/picks" ] || fail "the program can't be started"
all > "$T/first"; goes check "and they are right"
mv "$T/releases" "$T/away"; goes get "once more: nothing is downloaded"; mv "$T/away" "$T/releases"
all | cmp -s - "$T/first" || fail "the second time it is something else"
echo half > "$T/out/sound/lib.dylib"; mkdir -p "$T/out.new/sound" "$T/out.new/old"; echo half > "$T/out.new/sound/lib.dylib"; : > "$T/out.new/old/x"
stops check "isn't the one in the table" "a half-copied file in it"
goes get "after a run that was cut off"; all | cmp -s - "$T/first" || fail "what the run before left is still there"
[ ! -e "$T/out.new" ] || fail "a folder is left over"
: > "$T/out/sound/more"; stops check "other files" "one file too many"
goes get "which is gone after the next"; all | cmp -s - "$T/first" || fail "it is still there"
release us sound 1.0.0 lib.dylib; { line sound 1.0.0 mac lib.dylib -; } > "$T/table"
goes get "a newer version, and an add-on less"; [ "$(cat "$T/out/sound/version") $(ls "$T/out")" = "1.0.0 sound" ] || fail "the older ones are still there"
new; tr '\n' '\r' < "$T/table" | sed "s/$(printf '\r')/$(printf '\r')\\
/g" > "$T/crlf"; mv "$T/crlf" "$T/table"; goes get "a table with Windows' line ends"
new; goes get "Windows' add-ons" windows; [ "$(cd "$T/out" && echo * sound/lib.*)" = "licenses sound sound/lib.dll" ] || fail "not Windows' own"
release us picks 0.3.0 picks.exe; line picks 0.3.0 windows picks.exe - >> "$T/table"; goes get "a program for Windows, in another version than the Mac's" windows
[ "$(cat "$T/out/picks/version") $(cd "$T/out/picks" && echo picks*)" = "0.3.0 picks.exe" ] || fail "not Windows' own version"
goes get "and the Mac keeps its own"; [ "$(cat "$T/out/picks/version")" = 0.2.0 ] || fail "the Mac's version changed"

new; rm "$T/releases/picks-v0.2.0/picks"; stops get "couldn't get picks" "a file that the release doesn't have"
[ ! -e "$T/out" ] || fail "a part of them is there"
new; rm "$T/releases/sound-v1.0.0-beta.1/SHA256SUMS.sig"; stops get "couldn't get SHA256SUMS.sig" "no signature"
new; echo more >> "$T/releases/picks-v0.2.0/picks"; sign us "$T/releases/picks-v0.2.0"; stops get "isn't the one in the table" "another file than the one in the table, signed"
new; sed 's/ [0-9a-f]\{64\} / 0 /' "$T/table" > "$T/t"; mv "$T/t" "$T/table"; stops get "isn't the one in the table" "a wrong hash in the table"
new; sign them "$T/releases/picks-v0.2.0"; stops get "isn't signed by ETA" "somebody else's signature"
new; echo "0  x" >> "$T/releases/picks-v0.2.0/SHA256SUMS"; stops get "isn't signed by ETA" "SHA256SUMS changed after it was signed"
new; : > "$T/t"; head -c 60 "$T/releases/picks-v0.2.0/SHA256SUMS.sig" > "$T/t"; mv "$T/t" "$T/releases/picks-v0.2.0/SHA256SUMS.sig"; stops get "isn't signed by ETA" "half a signature"
new; echo "picks 0.2.0 other" > "$T/releases/picks-v0.2.0/picks"; sed "s/^picks .*/$(line picks 0.2.0 mac picks -)/" "$T/table" > "$T/t"; mv "$T/t" "$T/table"; stops get "isn't the one that ETA signed" "in the table, but not signed"
new; echo 0.3.0 > "$T/releases/picks-v0.2.0/version"; sign us "$T/releases/picks-v0.2.0"; stops get "it says it is 0.3.0" "another version than the table says"
new; sed 's/MinGW-w64-runtime/No-such/' "$T/table" > "$T/t"; mv "$T/t" "$T/table"; stops get "no packaging/licenses/LICENSE-No-such.txt" "a license text that isn't there"
new; echo "picks 0.2.0 mac picks" >> "$T/table"; stops get "not whole" "a line without its hash"
new; goes get "all of them, before a wrong one"; all > "$T/first"; release them sound 1.0.0 lib.dylib; line sound 1.0.0 mac lib.dylib - > "$T/table"; stops get "isn't signed by ETA" "a wrong newer one"
all | cmp -s - "$T/first" || fail "the ones from before are gone"
: > "$T/table"; stops get "none for mac" "an empty table"

awk '!/^#/ && NF && (NF < 6 || $3 !~ /^(mac|windows)$/ || length($5) != 64) { print; bad = 1 } END { exit bad }' packaging/addons.txt > "$T/said" || fail "packaging/addons.txt"
awk '!/^#/ { for (i = 6; i <= NF; i++) if ($i != "-") print $i }' packaging/addons.txt | while read -r l; do [ -s "packaging/licenses/LICENSE-$l.txt" ] || fail "no packaging/licenses/LICENSE-$l.txt"; done
echo "ok: packaging/addons.txt is whole"
