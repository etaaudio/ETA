#!/bin/sh
# Every part's unit tests, unless that commit of it passed them already (packaging/passed.sh), and ETA Player's. On a Raspberry Pi 4 (39-bit address space) AddressSanitizer
# can't start: run with SAN=undefined.
set -e
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
for p in eta-sender/eta-protocol eta-sender eta-receiver; do sh packaging/passed.sh $p || sh $p/tests/run.sh; done
OUT=${TMPDIR:-/tmp}/eta-tests; mkdir -p "$OUT"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize="${SAN:-address,undefined}" -fno-sanitize-recover=all -g tests/test_buffer_fit.c -o "$OUT/test_buffer_fit"
echo "== buffer_fit"; "$OUT/test_buffer_fit"
