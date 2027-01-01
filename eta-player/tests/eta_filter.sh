#!/bin/sh
# The ETA Filter add-on through the player's own loader and converter, on a Mac and on Windows (MSYS2): which one is loaded and which isn't, with a stand-in for the filter
# and a throwaway certificate in place of ETA's. On a Mac, after `make -C mac test-app`, also the output's test with it. Needs openssl.
# With a real add-on:  sh tests/eta_filter.sh <folder> [the SHA-256 of the certificate that signed it, hex; else ETA's]   SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d "${TMPDIR:-/tmp}/eta-filter.XXXXXX"); trap 'rm -rf "$T"' EXIT
case $(uname) in Darwin) LIB=libeta_filter.dylib LIBS="-framework Security -framework CoreFoundation" ;; *) LIB=eta_filter.dll LIBS="-lbcrypt -lcrypt32 -static" ;; esac
C="${CC:-cc} -std=gnu11 -O1 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0A00"; P=eta-sender/eta-protocol/common
# shellcheck disable=SC2086
$C -I$P tests/test_convert.c $P/eta_format.c $P/eta_proto.c -o "$T/convert" -lm $LIBS
heard() {   # heard <folder> [fingerprint]
    export ETA_FILTER_TEST_ADDON="$1"; if [ -n "${2:-}" ]; then export ETA_FILTER_TEST_SIGNER="$2"; fi
    "$T/convert"
    if [ -x mac/build/mac_output_test ]; then (cd mac && build/mac_output_test); fi
    unset ETA_FILTER_TEST_ADDON ETA_FILTER_TEST_SIGNER
}
if [ $# != 0 ]; then heard "$(cd "$1" && pwd)" "${2:-}"; echo "ok   ETA Filter: this add-on is loaded"; exit; fi

# .dll on a Mac too: without an ending, Windows would make them .exe
$C -DSIGN tests/eta_filter_standin.c -o "$T/sign"
$C -shared tests/eta_filter_standin.c -o "$T/lib.dll"
$C -shared -DAPI=99 tests/eta_filter_standin.c -o "$T/newer.dll"
sum() { openssl dgst -sha256 "$@" | sed 's/.* //'; }
for who in us them; do MSYS2_ARG_CONV_EXCL='*' openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=$who" -keyout "$T/$who.key" -out "$T/$who.crt" 2>/dev/null; done
fp=$(openssl x509 -in "$T/us.crt" -outform DER | sum)
cms() { who=$1; shift; openssl cms -sign -binary "$@" -signer "$T/$who.crt" -inkey "$T/$who.key" -outform DER -md sha256 -out "$T/cms"; }
make() {   # make <who signs it> <library> [its version]
    rm -rf "$T/a"; mkdir "$T/a"; cp "$2" "$T/a/$LIB"
    echo "$(sum < "$T/a/$LIB")  $LIB" > "$T/a/SHA256SUMS"
    if [ -n "${3:-}" ]; then echo "$3" > "$T/a/version"; echo "$(sum < "$T/a/version")  version" >> "$T/a/SHA256SUMS"; fi
    "$T/sign" cd "$T/a/SHA256SUMS" "$(sum < "$T/a/SHA256SUMS")" "$T/cd"
    cms "$1" -in "$T/cd"; "$T/sign" wrap "$T/cd" "$T/cms" "$T/a/SHA256SUMS.sig"
}
no() {   # no <what the loader says>
    if ! ETA_FILTER_TEST_ADDON="$T/a" ETA_FILTER_TEST_BAD="$1" ETA_FILTER_TEST_SIGNER="$fp" "$T/convert" > "$T/said" 2>&1; then cat "$T/said"; echo "FAIL: not refused, or not as: $1"; exit 1; fi
}
make us "$T/lib.dll"; heard "$T/a" "$fp"
echo "ok   ETA Filter: an add-on that the right certificate signed is loaded and heard"
rm "$T/a/$LIB"; no complete
make us "$T/lib.dll"; rm "$T/a/SHA256SUMS.sig"; no complete
make them "$T/lib.dll"; no "signed by ETA"
make us "$T/lib.dll"; echo more >> "$T/a/$LIB"; no damaged
make us "$T/lib.dll"; cp "$T/newer.dll" "$T/a/$LIB"; echo "$(sum < "$T/a/$LIB")  $LIB" > "$T/a/SHA256SUMS"; no "signed by ETA"   # a new sum for another library
make us "$T/lib.dll"; cp "$T/cd" "$T/signed"; make them "$T/newer.dll"   # the right certificate's signature, with what it signed inside, for another library
cms us -nodetach -in "$T/signed"; "$T/sign" wrap "$T/cd" "$T/cms" "$T/a/SHA256SUMS.sig"; no "signed by ETA"
make us "$T/newer.dll"; no "another version"
make us "$T/lib.dll"; if ETA_FILTER_TEST_ADDON="$T/a" ETA_FILTER_TEST_BAD="signed by ETA" "$T/convert" > "$T/said" 2>&1; then :; else cat "$T/said"; echo "FAIL: a certificate that isn't ETA's was taken"; exit 1; fi
echo "ok   ETA Filter: none is loaded that isn't whole, isn't signed by the right certificate, or is for another version"

# The one that comes with the player and the one in the user's folder: a player with both, as each system has them
case $(uname) in
    Darwin) app="$T/ETA Player.app/Contents/MacOS" bundled="$T/ETA Player.app/Contents/Resources/Add-ons/eta-filter" own="$T/person/Library/Application Support/ETA/Add-ons/eta-filter" B=Resources/Add-ons O="Application Support" ;;
    *) app="$T/Program Files/ETA" bundled="$T/Program Files/ETA/Add-ons/eta-filter" own="$T/person/ETA/Add-ons/eta-filter" B="Program Files" O=person ;;
esac
mkdir -p "$app" "$T/person"; cp "$T"/convert* "$app/"
home=$T/person; if command -v cygpath >/dev/null; then home=$(cygpath -w "$home"); fi
put() { at=$1; shift; make "$@"; rm -rf "$at"; mkdir -p "$at"; cp "$T/a"/* "$at/"; }   # put <folder> <what make takes>
player() {   # player <a part of the path of the one it has to load, or nothing> <what the loader says to it, if none> <what this is>
    HOME="$home" LOCALAPPDATA="$home" ETA_FILTER_TEST_FROM="$1" ETA_FILTER_TEST_BAD="$2" ETA_FILTER_TEST_SIGNER="$fp" "$app/convert" > "$T/said" 2>&1 || { cat "$T/said"; echo "FAIL: $3"; exit 1; }
    echo "ok   ETA Filter: $3"
}
loads() { player "$1" '' "$2"; }
none() { player '' "$1" "$2"; }
none complete "none anywhere"
put "$bundled" us "$T/lib.dll" 0.2.0;   loads "$B" "the one that came with the player is found"
put "$own" us "$T/lib.dll" 0.2.0-beta.3; loads "$B" "an older one of the user's doesn't hide it"
put "$own" us "$T/lib.dll" 0.2.0;       loads "$B" "nor does the same version"
put "$own" us "$T/lib.dll";             loads "$B" "nor one that doesn't say its version"
echo 0.3.0 > "$own/version";            loads "$B" "nor one with a version that ETA didn't sign"
put "$own" us "$T/lib.dll" 0.10.0;      loads "$O" "a newer one of the user's is taken"
before=$(find "$own" -type f -exec cksum {} +)   # not cmp: MSYS2 has none
put "$bundled" us "$T/lib.dll" 0.11.0;  loads "$B" "after an update with a newer one, that is"; loads "$B" "and the next time too"
[ "$(find "$own" -type f -exec cksum {} +)" = "$before" ] || { echo "FAIL: the user's folder was changed"; exit 1; }
put "$own" them "$T/lib.dll" 0.12.0;    loads "$B" "a newer one that somebody else signed isn't taken"
put "$own" us "$T/newer.dll" 0.12.0;    loads "$B" "nor a newer one for another version of the player"
put "$own" us "$T/lib.dll" 0.12.0; head -c 900 "$T/lib.dll" > "$own/$LIB"; loads "$B" "nor a half-copied one"
put "$own" us "$T/lib.dll" 0.12.0; rm "$own/SHA256SUMS.sig"; loads "$B" "nor one whose signature isn't there yet"
put "$own" us "$T/lib.dll" 0.1.0; head -c 900 "$T/lib.dll" > "$bundled/$LIB"; loads "$O" "if the player's own one is damaged, the user's is taken"
put "$own" them "$T/lib.dll" 0.12.0;    none "signed by ETA" "neither is right: none"
rm -r "$own"; put "$bundled" them "$T/lib.dll" 0.2.0; none "signed by ETA" "the player's own one is checked too"
