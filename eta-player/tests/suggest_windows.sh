#!/bin/sh
# The suggestions add-on as ETA Player on Windows finds, checks and runs it, with a stand-in and a throwaway certificate in place of ETA's. On Windows (MSYS2), or elsewhere with
#   CC=x86_64-w64-mingw32-gcc WINE=wine. Needs openssl. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d "${TMPDIR:-/tmp}/eta-suggest.XXXXXX"); trap 'rm -rf "$T"' EXIT
C="${CC:-cc} -std=gnu11 -O1 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0A00"
sum() { openssl dgst -sha256 "$@" | sed 's/.* //'; }
${HOSTCC:-${CC:-cc}} -std=gnu11 -DSIGN tests/eta_filter_standin.c -o "$T/sign"
app="$T/Program Files/ETA" own="$T/person/ETA/Add-ons/eta-suggest" bundled="$T/Program Files/ETA/Add-ons/eta-suggest"
mkdir -p "$app" "$own" "$bundled"
# shellcheck disable=SC2086
$C -Ieta-library tests/suggest_windows_test.c windows/mix.c windows/json.c windows/library.c eta-library/LibraryCore.c -o "$app/test.exe" -lbcrypt -lcrypt32 -static
for n in own bundled; do $C -DSTANDIN -DNAME="\"$n\"" tests/suggest_windows_test.c -o "$T/$n.exe" -static; done
for who in us them; do MSYS2_ARG_CONV_EXCL='*' openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=$who" -keyout "$T/$who.key" -out "$T/$who.crt" 2>/dev/null; done
fp=$(openssl x509 -in "$T/us.crt" -outform DER | sum)
put() {   # put <own or bundled> <who signs it> [its version]
    case $1 in own) at=$own ;; *) at=$bundled ;; esac
    rm -rf "$at"; mkdir -p "$at"; cp "$T/$1.exe" "$at/eta-suggest.exe"
    echo "$(sum < "$at/eta-suggest.exe")  eta-suggest.exe" > "$at/SHA256SUMS"
    if [ -n "${3:-}" ]; then echo "$3" > "$at/version"; echo "$(sum < "$at/version")  version" >> "$at/SHA256SUMS"; fi
    "$T/sign" cd "$at/SHA256SUMS" "$(sum < "$at/SHA256SUMS")" "$T/cd"
    openssl cms -sign -binary -in "$T/cd" -signer "$T/$2.crt" -inkey "$T/$2.key" -outform DER -md sha256 -out "$T/cms"
    "$T/sign" wrap "$T/cd" "$T/cms" "$at/SHA256SUMS.sig"
}
home=$T/person
if [ -n "${WINE:-}" ]; then home="Z:$home"; elif command -v cygpath >/dev/null; then home=$(cygpath -w "$home"); fi
test_() { ETA_TEST_HOME="$home" ${WINE:-} "$app/test.exe" "$fp" "$@"; }
rm -r "$own" "$bundled"; test_ missing "none is there"
put bundled us 0.2.0;                              test_ bundled "the one that came with the player is found"
put own us 0.1.0;                                  test_ bundled "an older one of the user's doesn't hide it"
put own us;                                        test_ bundled "nor one that doesn't say its version"
put own us 0.10.0;                                 test_ own "a newer one of the user's is taken"
put own them 0.10.0;                               test_ bundled "but not one that somebody else signed"
put own us 0.10.0; echo x >> "$own/eta-suggest.exe"; test_ bundled "nor a damaged one"
rm -r "$bundled";                                  test_ unsigned "alone, a damaged one isn't started"
put own them;                                      test_ unsigned "nor one that somebody else signed"
put own us;                                        test_ own "one without a version is, if it is ETA's"
test_ run
