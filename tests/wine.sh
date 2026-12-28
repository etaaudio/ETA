#!/bin/sh
# Runs a Windows program on Linux in a Wine of its own: sh tests/wine.sh <program> [arguments]   (needs xvfb; WINE=<another wine64>)
# It ends as the program did. If Wine itself doesn't start, it says so and ends with 99: that is no failed test, and no passed one.
# Without arguments it tests itself, with stand-ins for Wine. SPDX-License-Identifier: MIT
set -u
WINE=${WINE:-$(command -v wine64 || echo /usr/lib/wine/wine64)}

if [ $# = 0 ]; then
    D=$(mktemp -d) || exit 1; trap 'rm -rf "$D"' EXIT
    fails=0
    expect() {   # expect <exit code> <what it must say> <what the stand-in does>
        printf '#!/bin/sh\n%s\n' "$3" > "$D/wine64"; chmod +x "$D/wine64"
        out=$(WINE="$D/wine64" sh "$0" test.exe 2>&1); got=$?
        if [ $got = "$1" ] && echo "$out" | grep -q "$2"; then echo "ok   $2"; else echo "FAIL $2: exit $got"; echo "$out"; fails=1; fi
    }
    # shellcheck disable=SC2016
    asked='[ "$1" = cmd ] && exit 7'
    expect 0 "the test ran" "$asked; echo the test ran"
    expect 3 "the test failed" "$asked; echo the test failed; exit 3"
    expect 99 "Wine itself doesn't start" 'echo "free(): invalid pointer"; kill -ABRT $$'
    expect 99 "Wine itself doesn't start" 'exit 0'   # it says yes to everything, and runs nothing
    # shellcheck disable=SC2016
    expect 0 "a folder of its own" "$asked"'; [ -d /run/user/0 ] && [ -z "$(ls -A /run/user/0)" ] && [ -d "$WINEPREFIX" ] && echo a folder of its own'
    mkdir "$D/tmp"
    left() { [ -n "$(find "$D/tmp" -name 'tmp.*')" ]; }
    if left; then echo "FAIL the search for what is left finds something in an empty folder"; fails=1; fi
    mkdir "$D/tmp/tmp.x"
    if left; then echo "ok   what is left is found, and only that"; else echo "FAIL the search doesn't find what is left"; fails=1; fi
    rmdir "$D/tmp/tmp.x"
    printf '#!/bin/sh\n%s\nsleep 9\n' "$asked" > "$D/wine64"
    TMPDIR="$D/tmp" WINE="$D/wine64" timeout 3 sh "$0" test.exe >/dev/null 2>&1
    if left; then echo "FAIL stopped, it leaves its Wine"; fails=1; else echo "ok   stopped, it leaves nothing"; fi
    exit $fails
fi

if [ -z "${ETA_IN_WINE:-}" ]; then   # Wine keeps its server's files in /run/user/0, and aborts where that is missing
    if [ "$(id -u)" = 0 ]; then ETA_IN_WINE=1 exec unshare -m sh "$0" "$@"; else ETA_IN_WINE=1 exec unshare -rm sh "$0" "$@"; fi
fi
P=$(mktemp -d) || exit 99
export HOME="$P" WINEPREFIX="$P/wine" WINEDEBUG="${WINEDEBUG:--all}" WINEDLLOVERRIDES='mscoree,mshtml='
trap '"$(dirname "$WINE")/wineserver" -k 2>/dev/null; rm -rf "$P"' EXIT
trap 'exit 98' HUP INT TERM   # stopped: its Wine goes too
mkdir "$WINEPREFIX"
{ mkdir -p /run/user && mount -t tmpfs none /run/user && mkdir -m 700 /run/user/0; } || { echo "Wine itself doesn't start: no /run/user/0 for it"; exit 99; }
run() { xvfb-run -a -s '-screen 0 1400x1000x24' "$WINE" "$@"; }
run cmd /c exit 7 > "$P/said" 2>&1   # 7: Wine, and nothing else, says that
got=$?
if [ $got != 7 ]; then echo "Wine itself doesn't start ($WINE ended with $got, not with 7):"; tail -n 5 "$P/said"; exit 99; fi
run "$@"
exit $?
