#!/bin/sh
# Builds and runs the unit tests of the shared code: sh tests/run.sh
# On a Raspberry Pi 4 (39-bit address space) AddressSanitizer can't start: run with SAN=undefined.
set -e
cd "$(dirname "$0")/.."
OUT=${TMPDIR:-/tmp}/eta-protocol-tests; mkdir -p "$OUT"
SAN=${SAN:-address,undefined}
CC="${CC:-cc} -std=c11 -Wall -Wextra -Werror -I common -fsanitize=$SAN -fno-sanitize-recover=all -g"
$CC common/eta_proto.c tests/test_proto.c -o "$OUT/test_proto"
$CC -O2 common/eta_timeline.c tests/test_timeline.c -o "$OUT/test_timeline"
$CC -O2 common/eta_clock.c tests/test_clock.c -o "$OUT/test_clock" -lm
$CC -O2 common/eta_sync.c tests/test_sync.c -o "$OUT/test_sync" -lm
$CC common/eta_proto.c common/eta_format.c tests/test_format.c -o "$OUT/test_format" -lm
$CC common/eta_proto.c common/eta_format.c common/eta_testsignal.c tests/test_testsignal.c -o "$OUT/test_testsignal"
$CC common/eta_proto.c tests/test_ahead.c -o "$OUT/test_ahead"
$CC common/eta_conf.c tests/test_conf.c -o "$OUT/test_conf"
${CC%% *} -std=c11 -Wall -Wextra -Werror -I common -fsanitize=thread -g -O1 common/eta_histo.c tests/test_histo.c -o "$OUT/test_histo" -lpthread
UPD="-I third_party/monocypher -I third_party/sha-2 common/eta_update.c third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c third_party/sha-2/sha-256.c"
$CC -O1 $UPD tests/test_update.c -o "$OUT/test_update"
$CC -O1 $UPD tools/eta-mkupdate.c -o "$OUT/eta-mkupdate"
# The thread checker can't start where Linux puts programs at more random addresses than it knows (vm.mmap_rnd_bits = 32, usual since 2024): fixed ones for that test
fixed=; if setarch "$(uname -m)" -R true 2>/dev/null; then fixed="setarch $(uname -m) -R"; fi
for t in proto ahead timeline clock sync format testsignal histo conf update; do echo "== $t"; if [ $t = histo ]; then $fixed "$OUT/test_$t"; else "$OUT/test_$t"; fi; done
sh tests/update_tool.sh "$OUT"
