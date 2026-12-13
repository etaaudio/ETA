#!/bin/sh
# Our FLAC decoder (common/eta_flac.c) against the reference encoder: every bit depth from 8 to 32,
# compression levels, block sizes from 16 to 65535 frames, LPC orders up to 32, independent and
# mid/side stereo, Rice partitions, then damaged and truncated files. Needs `flac` (1.4 or later
# for 32-bit). Run under ASan and UBSan. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
command -v flac >/dev/null || { echo "flac_test: needs the flac command (apt install flac, brew install flac)"; exit 1; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I common \
    common/eta_flac.c tests/test_flac.c -lm -o "$T/test_flac"
n=0
for bits in 8 12 16 20 24 32; do
    "$T/test_flac" make $bits 40000 $bits "$T/a.wav" "$T/a.raw"
    for opts in "-0" "-5" "-8" "-8 -b 192" "-5 -b 576" "-5 -b 4608" "-8 -b 16384 --lax" "-8 -b 65535 --lax" "-5 -b 16 --lax" \
                "-8 -l 32 --lax" "-8 -e -p" "--no-mid-side -5" "-8 -r 0" "-8 -r 8 -b 4096" "-8 -A tukey(0.5) -l 12"; do
        # shellcheck disable=SC2086
        flac -s -f $opts -o "$T/a.flac" "$T/a.wav"
        "$T/test_flac" check "$T/a.flac" "$T/a.raw" || { echo "flac_test: FAILED at $bits-bit, flac $opts"; exit 1; }
        n=$((n + 1))
    done
    "$T/test_flac" damage "$T/a.flac" $bits || { echo "flac_test: FAILED damaged $bits-bit"; exit 1; }
done
echo "flac_test: $n files decoded bit-exact (with seeks), 6 damaged files survived"
