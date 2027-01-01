#!/bin/sh
# Tests on a real Windows, in MSYS2's UCRT64 after make -C windows: sh tests/windows.sh
# They need no sound device and no receiver. All of them run, whatever fails, each with a time limit.
# On Linux: CC=x86_64-w64-mingw32-gcc RUN=wine64 (the ETA tab needs a Wine with AF_UNIX).
cd "$(dirname "$0")/../windows" || exit 1
OUT=${TMPDIR:-/tmp}/eta-windows-tests; mkdir -p "$OUT"
CC="${CC:-gcc} -O2 -std=c11 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0A00 -I . -I ../tests"
failed=0
try() {   # try <exit code> <words it says> <command>...
    want=$1; says=$2; shift 2
    echo "== $*"
    timeout 150 ${RUN:-} "$@" > "$OUT/said" 2>&1
    got=$?
    cat "$OUT/said"
    if [ $got -ne "$want" ] || ! grep -q "$says" "$OUT/said"; then
        failed=$((failed + 1))
        echo "FAIL  it ended with $got$([ $got -eq 124 ] && echo ' (still running after 150 s)'), not with $want and \"$says\""
    fi
}

try 0 'frames checked, 0 wrong' ./direct-check.exe
try 0 'several programs: ok' ./direct-check.exe --programs
$CC ../tests/tab_check.c -o "$OUT/tab-check.exe" -lws2_32 -lcomctl32 -lole32 -luuid || exit 1
try 0 'tab-check: ok' "$OUT/tab-check.exe" eta-proppage.dll

if [ "${GITHUB_ACTIONS:-}" = true ]; then   # only on a machine that is thrown away: this adds and removes the device of Speakers (ETA)
    $CC ../tests/as_user.c -o "$OUT/as-user.exe" || exit 1
    cp eta-driver.exe "$OUT/"   # as-user finds it beside itself
    cat > "$OUT/unsigned.inf" <<'INF'
[Version]
Signature="$WINDOWS NT$"
Class=MEDIA
ClassGuid={4d36e96c-e325-11ce-bfc1-08002be10318}
Provider="ETA"
DriverVer=01/01/2026,1.0.0.0
[Manufacturer]
"ETA"=ETA,NTamd64
[ETA.NTamd64]
"ETA test"=None,ROOT\ETA
[None.NT]
[None.NT.Services]
AddService=,2
INF
    try 0 'removed 0 device' ./eta-driver.exe remove
    try 1 "can't read" ./eta-driver.exe install missing.inf
    try 1 'driver install failed' ./eta-driver.exe install "$OUT/unsigned.inf"   # Windows refuses it; the device is there
    try 1 'still installed' "$OUT/as-user.exe" eta-driver.exe remove      # refused: not an administrator
    try 0 'removed 1 device' ./eta-driver.exe remove
    try 0 'removed 0 device' ./eta-driver.exe remove
fi
[ $failed -eq 0 ] && echo "tests on Windows: ok" || { echo "tests on Windows: $failed failed"; exit 1; }
