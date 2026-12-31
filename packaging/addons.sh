#!/bin/sh
# The add-ons that come with ETA Player (packaging/addons.txt), as ETA signed and released them:
#   sh packaging/addons.sh get mac|windows <folder>      into this folder: <add-on>/<its files>, and licenses/
#   sh packaging/addons.sh check mac|windows <folder>    whether it holds exactly those, whole and signed by ETA
# get ends the same however often it runs and wherever the last one stopped: what is there and right is kept, all else is made anew beside it.
# Anything missing or wrong stops it, and with it the installer. Any computer with openssl (and no cmp or diff: Windows' MSYS2 has none); on a Mac, codesign checks the programs' own signatures too.
# SPDX-License-Identifier: MIT
set -eu
here=$(cd "$(dirname "$0")" && pwd)
# For tests/addons_test.sh: other releases, another table, another signer. ETA's certificate, "ETA Audio 2026", by its SHA-256 and, for codesign, its SHA-1
from=${ADDONS_FROM:-https://github.com/etaaudio/eta-addons/releases/download}
table=${ADDONS_TABLE:-$here/addons.txt}
signer=${ADDONS_SIGNER:-3bf312677969d1552de01a6341ffdbeb2ac89a6821451bf5670aa0bed01bc8eb}
cert=48a4735c8131177a6f307f8d9c975eee827bbfd6
[ $# = 3 ] || { echo "see the top of packaging/addons.sh" >&2; exit 1; }
do=$1 system=$2 out=${3%/}
case $system in mac|windows) ;; *) echo "mac or windows, not $system" >&2; exit 1 ;; esac
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
stop() { echo "add-ons: $*" >&2; exit 1; }
# This system's lines. Windows' git gives them other ends
tr -d '\r' < "$table" | awk -v s="$system" '!/^#/ && NF { if (NF < 6) { print "add-ons: not whole: " $0 > "/dev/stderr"; exit 1 } if ($3 == s) print }' > "$tmp/table" || exit 1
[ -s "$tmp/table" ] || stop "none for $system in $table"

sum() { openssl dgst -sha256 | sed 's/.* //'; }
size() { wc -c < "$1" | tr -d ' '; }
number() { od -An -v -tu1 -j "$2" -N "$3" "$1" | awk '{ for (i = 1; i <= NF; i++) n = n * 256 + $i } END { printf "%.0f", n }'; }   # number <file> <offset> <bytes>: big-endian
part() {   # part <signature> <offset> <magic> <out>: a blob in it
    [ -n "$2" ] && [ $(($2 + 8)) -le "$(size "$1")" ] && [ "$(number "$1" "$2" 4)" = "$3" ] || return 1
    len=$(number "$1" $(($2 + 4)) 4)
    [ "$len" -gt 8 ] && [ $(($2 + len)) -le "$(size "$1")" ] || return 1
    tail -c +$(($2 + 1)) "$1" | head -c "$len" > "$4"
}
# SHA256SUMS.sig is ETA's signature of SHA256SUMS. codesign --detached made it: a table of blobs, among them a CodeDirectory (0) with the SHA-256 of SHA256SUMS,
# and a CMS signature (0x10000) of that CodeDirectory. ETA's certificate is self-signed, so it is known by its fingerprint. ETA Player's addon/addon_check.h does the same.
signed() {   # signed <SHA256SUMS> <SHA256SUMS.sig>
    [ "$(size "$2")" -ge 12 ] && [ "$(number "$2" 0 4)" = 4208856256 ] || return 1   # 0xfade0cc0
    n=$(number "$2" 8 4) i=0 cd='' cms=''
    [ "$n" -le 16 ] || return 1
    while [ "$i" -lt "$n" ]; do
        case $(number "$2" $((12 + 8 * i)) 4) in
            0) cd=$(number "$2" $((16 + 8 * i)) 4) ;;
            65536) cms=$(number "$2" $((16 + 8 * i)) 4) ;;
        esac
        i=$((i + 1))
    done
    part "$2" "$cd" 4208856066 "$tmp/cd" && part "$2" "$cms" 4208855809 "$tmp/cms" || return 1   # 0xfade0c02, 0xfade0b01
    tail -c +9 "$tmp/cms" > "$tmp/der"
    openssl cms -verify -binary -inform DER -in "$tmp/der" -content "$tmp/cd" -noverify -signer "$tmp/who" -out /dev/null 2>/dev/null || return 1
    [ "$(openssl x509 -in "$tmp/who" -outform DER | sum)" = "$signer" ] || return 1
    # SHA-256, all of the file in one page: SHA256SUMS is that short
    [ "$(number "$tmp/cd" 36 1) $(number "$tmp/cd" 37 1) $(number "$tmp/cd" 28 4) $(number "$tmp/cd" 32 4)" = "32 2 1 $(size "$1")" ] || return 1
    at=$(number "$tmp/cd" 16 4)
    [ $((at + 32)) -le "$(size "$tmp/cd")" ] || return 1
    [ "$(od -An -v -tx1 -j "$at" -N 32 "$tmp/cd" | tr -d ' \n')" = "$(sum < "$1")" ]
}
FILES="version SHA256SUMS SHA256SUMS.sig"   # beside the add-on itself: the player reads them

right() {   # right <folder>: it holds what the table says, and nothing else. Says what is wrong
    : > "$tmp/want"
    while read -r name version _ file hash licenses; do
        d=$1/$name
        for f in "$file" $FILES; do
            [ -s "$d/$f" ] || { echo "$name $version: no $f"; return 1; }
            echo "./$name/$f" >> "$tmp/want"
        done
        [ "$(sum < "$d/$file")" = "$hash" ] || { echo "$name $version: $file isn't the one in the table"; return 1; }
        signed "$d/SHA256SUMS" "$d/SHA256SUMS.sig" || { echo "$name $version: SHA256SUMS isn't signed by ETA"; return 1; }
        for f in "$file" version; do
            tr -d '\r' < "$d/SHA256SUMS" | grep -qxF "$(sum < "$d/$f")  $f" || { echo "$name $version: $f isn't the one that ETA signed"; return 1; }
        done
        [ "$(tr -d '\r\n' < "$d/version")" = "$version" ] || { echo "$name $version: it says it is $(cat "$d/version")"; return 1; }
        case $file in *.dll|*.exe) ;; *)
            case $file in *.dylib) ;; *) [ -x "$d/$file" ] || { echo "$name $version: $file can't be started"; return 1; } ;; esac
            if [ -z "${ADDONS_SIGNER:-}" ] && command -v codesign >/dev/null; then
                codesign --verify --strict --all-architectures -R="certificate leaf = H\"$cert\"" "$d/$file" || { echo "$name $version: $file has no signature of ETA's in it"; return 1; }
            fi ;;
        esac
        for l in $licenses; do
            [ "$l" != - ] || continue
            [ -s "$1/licenses/LICENSE-$l.txt" ] || { echo "$name $version: no licenses/LICENSE-$l.txt"; return 1; }
            [ "$(sum < "$here/licenses/LICENSE-$l.txt")" = "$(sum < "$1/licenses/LICENSE-$l.txt")" ] || { echo "$name $version: licenses/LICENSE-$l.txt was changed"; return 1; }
            echo "./licenses/LICENSE-$l.txt" >> "$tmp/want"
        done
    done < "$tmp/table"
    (cd "$1" && find . -type f) | sort > "$tmp/is"
    [ "$(sort -u "$tmp/want")" = "$(cat "$tmp/is")" ] || { echo "other files than those in the table: $(sort -u "$tmp/want" | comm -13 - "$tmp/is" | xargs)"; return 1; }
}

case $do in
check) why=$(right "$out") || stop "$out: $why" ;;
get)
    if [ -d "$out" ] && right "$out" >/dev/null; then echo "add-ons for $system: there already"; exit; fi
    rm -rf "$out.new"; mkdir -p "$out.new"
    while read -r name version _ file _ licenses; do
        mkdir -p "$out.new/$name"
        for f in "$file" $FILES; do
            curl -fsSL --retry 3 -o "$out.new/$name/$f" "$from/$name-v$version/$f" || stop "$name $version: couldn't get $f"
        done
        case $file in *.dll|*.dylib) ;; *) chmod 755 "$out.new/$name/$file" ;; esac
        for l in $licenses; do
            [ "$l" != - ] || continue
            mkdir -p "$out.new/licenses"; cp "$here/licenses/LICENSE-$l.txt" "$out.new/licenses/" || stop "$name $version: no packaging/licenses/LICENSE-$l.txt"
        done
    done < "$tmp/table"
    why=$(right "$out.new") || stop "$why"
    rm -rf "$out"; mv "$out.new" "$out" ;;
*) stop "get or check, not $do" ;;
esac
echo "add-ons for $system: $(awk '{ printf "%s%s %s", s, $1, $2; s = ", " }' "$tmp/table"), whole and signed by ETA"
