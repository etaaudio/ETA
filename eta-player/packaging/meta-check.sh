#!/bin/sh
# Is this the ETA Meta that may go to everybody?  sh packaging/meta-check.sh <eta-meta>
# It is closed and built elsewhere, on ETA's own computers; mac/App/build.mk (META=) stops here if anything is wrong. SPDX-License-Identifier: MIT
set -eu
f=${1:?usage: sh packaging/meta-check.sh <eta-meta>}
no() { echo "eta-meta: $1" >&2; exit 1; }
has() { LC_ALL=C grep -aqF -- "$1" "$f"; }
[ -x "$f" ] || no "not there, or not a program"
[ -s "$f-LICENSE.txt" ] || no "its license isn't beside it, as eta-meta-LICENSE.txt"
[ "$(lipo -archs "$f" | tr ' ' '\n' | sort | xargs)" = "arm64 x86_64" ] || no "not for both kinds of Mac"
[ "$(vtool -show-build "$f" | awk '$1 == "minos" { print $2 }' | sort -u)" = 14.0 ] || no "not made for macOS 14 and later, as ETA Player is: CFLAGS needs -mmacosx-version-min=14.0"
! has options-online || no "this is the one with live search, which is an add-on"
for w in /Users/ "$(id -un)"; do ! has "$w" || no "it names the computer that built it"; done
[ "$(printf 'quit\n' | "$f" player | head -1)" = "$(printf 'eta-meta\t1')" ] || no "another version, or it doesn't start"
