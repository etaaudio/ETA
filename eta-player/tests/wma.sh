#!/bin/sh
# Our WMA decoder makes the same sound on every computer, to the last bit: run on Linux, on Windows and by mac.sh. SPDX-License-Identifier: MIT
set -e
cd "$(dirname "$0")/.."
OUT=${TMPDIR:-/tmp}/eta-player-tests; mkdir -p "$OUT"
echo "== WMA"
MF=; case $(uname -s) in MINGW*|MSYS*|UCRT*) MF="-static -lmfplat -lmfreadwrite -lmfuuid -lole32 -luuid" ;; esac
for o in "-O2" "-O0 $WMA_SAN"; do
    ${CC:-cc} -std=c11 -Wall -Wextra -Werror $o wma/check.c eta-sender/mac/Daemon/wma/Wma.c -o "$OUT/wma_check" -lm $MF
    "$OUT/wma_check" 779d6e06fbb98b63=tests/wma/v1-noise.wma e7e312cd6758311f=tests/wma/v1-stereo.wma ba36b31b698da949=tests/wma/v2-noise.wma c4d1f3a3385f23da=tests/wma/v2-short-blocks.wma e73251c621f91df3=tests/wma/v2-short-noise.wma db3bc30be9ab42dc=tests/wma/v2-stereo.wma 5f0cf5b03bac6fc1=tests/tagged.wma
done
# damaged files: refused or played as far as they go, never a crash
for f in tests/wma/*.wma; do for n in 1 29 200 700 1500 2400; do head -c $n "$f" > "$OUT/cut.wma"; "$OUT/wma_check" "$OUT/cut.wma" >/dev/null || [ $? = 1 ]; done; done
echo "ok   cut files"
