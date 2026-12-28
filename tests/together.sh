#!/bin/sh
# Runs tests side by side, and fails unless each one of them said how it ended: one that nobody waited for is no pass.
# sh tests/together.sh 'command' 'another one'...   Without any it tests itself.
# SPDX-License-Identifier: MIT
set -u
D=$(mktemp -d) || exit 1
trap 'rm -rf "$D"' EXIT

if [ $# = 0 ]; then
    fails=0
    expect() {   # expect <exit code> <what it must say> <commands...>
        want=$1 says=$2; shift 2
        out=$(sh "$0" "$@"); got=$?
        if [ $got = "$want" ] && echo "$out" | grep -q "$says"; then echo "ok   $says"; else echo "FAIL $says: exit $got"; echo "$out"; fails=1; fi
    }
    expect 0 "all 2 passed" true "sleep 1"
    expect 1 "FAILED (3): exit 3" true "exit 3"
    # shellcheck disable=SC2016
    expect 1 "NO RESULT: kill" 'kill -9 $PPID; sleep 1' true
    exit $fails
fi

n=0
for c; do
    n=$((n + 1))
    (sh -c "$c" >"$D/$n.log" 2>&1 </dev/null; echo $? >"$D/$n.end") &
done
wait
i=0 bad=0
for c; do
    i=$((i + 1))
    end=$(cat "$D/$i.end" 2>/dev/null)
    if [ "$end" = 0 ]; then echo "ok: $c"; continue; fi
    bad=1
    if [ -z "$end" ]; then echo "NO RESULT: $c"; else echo "FAILED ($end): $c"; fi
    tail -n 40 "$D/$i.log" | sed 's/^/    /'
done
[ $bad = 0 ] && echo "all $n passed"
exit $bad
