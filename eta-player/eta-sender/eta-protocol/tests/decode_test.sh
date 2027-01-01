#!/bin/sh
# The players' decoder (common/eta_flac.c, eta_decode.c) against the reference encoder. FLAC: every
# bit depth from 8 to 32, compression levels, block sizes from 16 to 65535 frames, LPC orders up to
# 32, independent and mid/side stereo, Rice partitions, seeks, then damaged and truncated files. The
# same audio as WAV and AIFF; DSF and DFF from eta-mkfile, also as DoP; float and mono refused.
# Needs `flac` (1.4 or later, for 32-bit). Runs under ASan and UBSan. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
command -v flac >/dev/null || { echo "decode_test: needs the flac command (apt install flac, brew install flac)"; exit 1; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
CC=${CC:-cc}
# small pieces and no free memory: eta_dec_open_part loads every DSD file while it is read
$CC -std=c11 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I common "-DPIECE=((size_t)16384)" "-DROOM=(mem_room()*0)" -DGIVE_UP=300 \
    common/eta_flac.c common/eta_decode.c common/eta_testsignal.c common/eta_proto.c tests/test_decode.c -lm -lpthread -o "$T/test_decode"
$CC -std=c11 -Wall -Wextra -Werror -O2 -I common tools/eta-mkfile.c common/eta_testsignal.c common/eta_proto.c -lm -o "$T/eta-mkfile"
t="$T/test_decode"
n=0
for bits in 8 12 16 20 24 32; do
    "$t" make $bits 40000 $bits "$T/a.wav" "$T/a.raw"
    for opts in "-0" "-5" "-8" "-8 -b 192" "-5 -b 576" "-5 -b 4608" "-8 -b 16384 --lax" "-8 -b 65535 --lax" "-5 -b 16 --lax" \
                "-8 -l 32 --lax" "-8 -e -p" "--no-mid-side -5" "-8 -r 0" "-8 -r 8 -b 4096" "-8 -A tukey(0.5) -l 12"; do
        # shellcheck disable=SC2086
        flac -s -f $opts -o "$T/a.flac" "$T/a.wav"
        "$t" check "$T/a.flac" "$T/a.raw" || { echo "decode_test: FAILED at $bits-bit, flac $opts"; exit 1; }
        n=$((n + 1))
    done
    "$t" damage "$T/a.flac" $bits || { echo "decode_test: FAILED damaged $bits-bit"; exit 1; }
    flac -s -f -d -o "$T/b.wav" "$T/a.flac"
    flac -s -f -d --force-aiff-format -o "$T/b.aiff" "$T/a.flac"
    for f in a.flac b.wav b.aiff; do "$t" pcm "$T/$f" "$T/a.raw" $bits || { echo "decode_test: FAILED $bits-bit $f"; exit 1; }; done
done
echo "ok   FLAC: $n files bit-exact with seeks; damaged and truncated files survive"
echo "ok   FLAC, WAV and AIFF at 8, 12, 16, 20, 24 and 32 bits come out in ETA's format, exact"
"$t" dsd "$T/eta-mkfile" || { echo "decode_test: FAILED DSD"; exit 1; }
echo "ok   DSF and DFF (DSD64, DSD128): the exact DSD words, and DoP"
"$t" pieces "$T/eta-mkfile" || { echo "decode_test: FAILED DSD piece by piece"; exit 1; }
echo "ok   DSF and DFF piece by piece: as the whole file, native, DoP and PCM, with seeks; silence for what isn't there; a disk that is away for a while, a file that is gone"
"$t" topcm || { echo "decode_test: FAILED DSD to PCM"; exit 1; }
echo "ok   DSD64 and DSD256 as PCM, 24 and 16 bits: levels, nothing folded back, seeks"
# float: a 32-bit extensible WAV whose subformat says float; mono: a one-channel FLAC
"$t" make 32 1000 1 "$T/f.wav" "$T/f.raw"
printf '\003' | dd of="$T/f.wav" bs=1 seek=44 conv=notrunc 2>/dev/null
head -c 4000 "$T/f.raw" > "$T/m.raw"
flac -s -f --force-raw-format --endian=little --sign=signed --channels=1 --bps=16 --sample-rate=44100 -o "$T/m.flac" "$T/m.raw"
"$t" refuse "$T/f.wav" && "$t" refuse "$T/m.flac" && "$t" refuse tests/decode_test.sh || { echo "decode_test: FAILED refusals"; exit 1; }
echo "decode_test: all passed"
