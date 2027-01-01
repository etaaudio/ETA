#!/bin/sh
# The Windows player's tests that need no Windows: play modes, the formats of this PC's outputs and the converter for them, tags, library, search and update check. The Mac's are in
# mac.sh; its installer's needs no Mac either. On a Raspberry Pi 4 (39-bit address space) AddressSanitizer can't start: run with SAN=undefined. SPDX-License-Identifier: MIT
set -e
cd "$(dirname "$0")/.."
OUT=${TMPDIR:-/tmp}/eta-player-tests; mkdir -p "$OUT"
C="${CC:-cc} -Wall -Wextra -Werror -fsanitize=${SAN:-address,undefined} -fno-sanitize-recover=all -g"
# The Mac reads the same files when ETA is built, and its compiler refuses sprintf: so does this one.
if [ "$(uname)" != Darwin ]; then echo 'extern int sprintf(char *, const char *, ...) __attribute__((deprecated("a Mac refuses it: snprintf")));' > "$OUT/as_a_mac.h"; C="$C -include $OUT/as_a_mac.h"; fi
$C -std=c11 tests/test_modes.c -o "$OUT/test_modes" -lm
echo "== modes"; "$OUT/test_modes"
$C -std=c11 -Ieta-sender/eta-protocol/common tests/test_device.c eta-sender/eta-protocol/common/eta_format.c eta-sender/eta-protocol/common/eta_proto.c -o "$OUT/test_device"
echo "== device"; "$OUT/test_device"
$C -O1 -std=gnu11 -D_GNU_SOURCE -Ieta-library tests/test_library.c windows/library.c windows/json.c eta-library/LibraryCore.c -o "$OUT/test_library" -lm
$C -std=gnu11 -D_GNU_SOURCE -Ieta-library tests/test_listening.c windows/listening.c windows/json.c windows/library.c eta-library/LibraryCore.c -o "$OUT/test_listening" -lm
$C -O1 -std=gnu11 -D_GNU_SOURCE -Ieta-library tests/test_mix.c windows/mix.c windows/insights.c windows/listening.c windows/json.c windows/library.c eta-library/LibraryCore.c -o "$OUT/test_mix" -lm
$C -O1 -std=c11 -Ieta-sender/eta-protocol/common tests/test_convert.c eta-sender/eta-protocol/common/eta_format.c eta-sender/eta-protocol/common/eta_proto.c -o "$OUT/test_convert" -lm $([ "$(uname)" != Darwin ] || echo "-framework Security -framework CoreFoundation")
echo "== convert"; "$OUT/test_convert"
echo "== lossy songs in a queue"
if [ "$(uname)" = Darwin ]; then echo "NOT TRIED: needs Linux (eta-send's player.c); GitHub runs it"; else
L=$(mktemp -d "$OUT/lossy.XXXXXX"); P=eta-sender/eta-protocol/common
$C -std=gnu11 -D_GNU_SOURCE -I$P -Ieta-sender/linux/eta-send tests/lossy_test.c windows/lossy.c eta-sender/linux/eta-send/player.c $P/eta_decode.c $P/eta_flac.c $P/eta_format.c $P/eta_proto.c \
    -Wl,--wrap=eta_dec_open,--wrap=eta_dec_read,--wrap=eta_dec_close -o "$OUT/lossy_test" -lm -lpthread
"$OUT/lossy_test" "$L"; rm -rf "$L"
fi
echo "== library"; "$OUT/test_library"
echo "== listening log"; L=$(mktemp -d "$OUT/log.XXXXXX"); "$OUT/test_listening" "$L"; rm -rf "$L"
echo "== Mix"; "$OUT/test_mix"
$C -std=c11 mac/App/art_query.c tests/test_art_query.c -o "$OUT/test_art_query"
echo "== what Album Art searches for"; "$OUT/test_art_query"
WMA_SAN="-fsanitize=${SAN:-address,undefined} -fno-sanitize-recover=all" sh tests/wma.sh
echo "== the Mac's installer"; sh tests/install_parts_test.sh
echo "== an app that names the computer that built it is refused, and a build that warns"
A=$(mktemp -d "$OUT/app.XXXXXX")
refused() { if "$@" > "$OUT/refused" 2>&1; then echo "FAIL: not refused: $*"; exit 1; fi; }
printf 'a\0/usr/lib/x\0' > "$A/program"; sh packaging/no-paths.sh "$A"
for p in "$PWD/mac/build/output.a(Output.o)" "$HOME/x"; do printf 'a\0%s\0' "$p" > "$A/a program"; refused sh packaging/no-paths.sh "$A"; grep -q "a program" "$OUT/refused"; done
refused sh packaging/no-paths.sh "$A/none"
rm -rf "$A"
sh tests/no-warnings.sh echo "no warnings" > /dev/null
refused sh tests/no-warnings.sh sh -c 'echo "a.swift:1:1: warning: x" >&2'; refused sh tests/no-warnings.sh echo "etad: replacing existing signature"
refused sh tests/no-warnings.sh sh -c 'exit 3'
# what a build says is seen while it still runs
rm -f "$OUT/built"
sh tests/no-warnings.sh sh -c 'echo compiling; sleep 2; : > "$0"' "$OUT/built" | { read -r l && [ "$l" = compiling ] && [ ! -e "$OUT/built" ]; } || { echo "FAIL: a build's lines are only seen at its end"; exit 1; }
echo "ok   refused"
# The tests that do need Windows, as GitHub's compiler there reads them: with _UCRT it also refuses text that may be cut off. First one it has to refuse.
echo "== the tests for Windows compile"
if command -v x86_64-w64-mingw32-gcc >/dev/null; then
    w() { x86_64-w64-mingw32-gcc -std=gnu11 -Wall -Wextra -Werror -D_UCRT -c "$1" -o "$OUT/w.o"; }
    printf '#include <stdio.h>\nvoid f(const char *);\nvoid f(const char *a) { char s[9], t[9]; snprintf(s, 9, "%%s", a); snprintf(t, 9, "x%%s", s); puts(t); }\n' > "$OUT/cut.c"
    if w "$OUT/cut.c" 2>/dev/null; then echo "this compiler doesn't see text that may be cut off"; exit 1; fi
    for t in tests/player_test.c tests/tidy_windows_test.c; do w $t; echo "ok   $t"; done
else echo "NOT TRIED: x86_64-w64-mingw32-gcc isn't installed (mingw-w64)"; fi
