#!/bin/sh
# Every part's unit tests, and ETA Player's. On a Raspberry Pi 4 (39-bit address space) AddressSanitizer
# can't start: run with SAN=undefined.
set -e
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
sh eta-sender/eta-protocol/tests/run.sh
sh eta-sender/tests/run.sh
sh eta-receiver/tests/run.sh
OUT=${TMPDIR:-/tmp}/eta-tests; mkdir -p "$OUT"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize="${SAN:-address,undefined}" -fno-sanitize-recover=all -g tests/test_buffer_fit.c -o "$OUT/test_buffer_fit"
echo "== buffer_fit"; "$OUT/test_buffer_fit"
