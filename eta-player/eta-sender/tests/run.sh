#!/bin/sh
# Unit tests that need no Mac: sh tests/run.sh   (on a Mac also: make -C mac test-driver test-etad)
# Sending to a real receiver is tested in ETA (tests/ci_loopback.sh), which has both ends.
set -e
cd "$(dirname "$0")/.."
sh tests/again_test.sh   # what the Mac's tests in real time are run by
OUT=${TMPDIR:-/tmp}/eta-sender-tests; mkdir -p "$OUT"
SAN=${SAN:-address,undefined}
CC="${CC:-cc} -std=c11 -Wall -Wextra -Werror -I eta-protocol/common -fsanitize=$SAN -fno-sanitize-recover=all -g"
$CC tests/test_drv_point.c -o "$OUT/test_drv_point"
$CC -O2 tests/test_drv_clock.c -o "$OUT/test_drv_clock" -lm
P=eta-protocol/common
$CC -Wno-unused-function -I linux/eta-send -I windows tests/test_switch_send.c $P/eta_proto.c $P/eta_timeline.c $P/eta_clock.c $P/eta_testsignal.c $P/eta_format.c $P/eta_conf.c -lm -o "$OUT/test_switch_send"
if [ "$(uname)" = Linux ]; then   # songs sent ahead, receiver updates, network interfaces: the real player
    X=eta-protocol/third_party
    $CC -Wno-unused-function -DETA_SEND_UPDATES -D_GNU_SOURCE -I linux/eta-send -I windows -I mac/Daemon -I $X/monocypher -I $X/sha-2 "-DPIECE=((size_t)16384)" "-DROOM=(mem_room()*0)" -DGIVE_UP=300 tests/test_ahead_send.c \
        linux/eta-send/player.c linux/eta-send/updates.c mac/Daemon/update.c $P/eta_update.c $X/monocypher/monocypher.c $X/monocypher/monocypher-ed25519.c $X/sha-2/sha-256.c \
        $P/eta_decode.c $P/eta_flac.c $P/eta_proto.c $P/eta_timeline.c $P/eta_clock.c $P/eta_testsignal.c $P/eta_format.c $P/eta_conf.c -lm -lpthread -o "$OUT/test_ahead_send"
    W="$OUT/win"; mkdir -p "$W"   # ETA Direct and the ETA tab of Windows: tests/win_stub.h is every Windows header they include
    for h in windows winsock2 afunix commctrl prsht shlobj setupapi newdev initguid mmdeviceapi audioclient functiondiscoverykeys_devpkey ksmedia; do echo '#include "win_stub.h"' > "$W/$h.h"; done
    $CC -D_GNU_SOURCE -I "$W" -I tests -I windows tests/test_direct.c windows/source_drv.c $P/eta_format.c $P/eta_proto.c -lm -o "$OUT/test_direct"
    $CC -D_GNU_SOURCE -I "$W" -I tests -I windows tests/test_drv_lost.c $P/eta_format.c $P/eta_proto.c -lm -o "$OUT/test_drv_lost"
    $CC -D_GNU_SOURCE -I "$W" -I tests -I windows tests/test_proppage.c -o "$OUT/test_proppage"
    $CC -D_GNU_SOURCE -I "$W" -I tests -I windows tests/test_eta_driver.c -o "$OUT/test_eta_driver"
    $CC -D_GNU_SOURCE -I "$W" -I tests -I windows tests/test_loopback.c $P/eta_format.c $P/eta_proto.c -lm -o "$OUT/test_loopback"
    $CC -D_GNU_SOURCE -I linux/eta-send tests/test_up.c linux/eta-send/player.c $P/eta_decode.c $P/eta_flac.c $P/eta_format.c $P/eta_proto.c -lm -lpthread -o "$OUT/test_up"
    M="$OUT/mac"   # etad with its player, a group and pretend receivers: tests/mac_stub.h is every Mac header they include. clang: it has blocks. No overflow check: on ARM a 128-bit one needs clang's own library
    for h in dispatch/dispatch mach/mach mach/mach_time mach/thread_policy SystemConfiguration/SystemConfiguration; do mkdir -p "$M/${h%/*}"; echo '#include "mac_stub.h"' > "$M/$h.h"; done
    D=mac/Daemon
    clang -std=c11 -Wall -Wextra -Werror -Wno-unused-function -fblocks -fsanitize=undefined -fsanitize-trap=undefined -fno-sanitize=signed-integer-overflow -g -D_GNU_SOURCE -I "$M" -I tests -I $P -I mac/Shared -I $D -I $X/monocypher -I $X/sha-2 \
        tests/test_group_mac.c $D/sender.c $D/ahead.c $D/source_test.c $D/caps.c $D/json.c $D/pairing.c $D/peers.c $D/update.c \
        $P/eta_update.c $X/monocypher/monocypher.c $X/monocypher/monocypher-ed25519.c $X/sha-2/sha-256.c \
        $P/eta_proto.c $P/eta_timeline.c $P/eta_clock.c $P/eta_format.c $P/eta_histo.c $P/eta_conf.c $P/eta_testsignal.c -lm -lpthread -o "$OUT/test_group_mac"
    more="up ahead_send direct drv_lost proppage eta_driver loopback group_mac"
fi
$CC -O2 tests/test_wma.c mac/Daemon/wma/Wma.c -lm -o "$OUT/test_wma"
for t in drv_point drv_clock switch_send wma ${more:-}; do echo "== $t"; "$OUT/test_$t"; done
