#!/bin/sh
# Every part's unit tests, unless that commit of it passed them already (packaging/passed.sh), and ETA Player's. On a Raspberry Pi 4 (39-bit address space) AddressSanitizer
# can't start: run with SAN=undefined.
set -e
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
for p in eta-sender/eta-protocol eta-sender eta-receiver; do sh packaging/passed.sh $p || sh $p/tests/run.sh; done
OUT=${TMPDIR:-/tmp}/eta-tests; mkdir -p "$OUT"
C="${CC:-cc} -Wall -Wextra -Werror -fsanitize=${SAN:-address,undefined} -fno-sanitize-recover=all -g"
$C -std=c11 tests/test_modes.c -o "$OUT/test_modes" -lm
echo "== modes"; "$OUT/test_modes"
$C -std=gnu11 -D_GNU_SOURCE -D_Nullable= -D_Nonnull= -Ieta-player/eta-library tests/test_library.c windows/tags.c windows/library.c eta-player/eta-library/LibraryCore.c -o "$OUT/test_library" -lm
echo "== library"; "$OUT/test_library"
