#!/bin/sh
# Runs tests side by side, and fails unless each one of them said how it ended: one that nobody waited for is no pass.
# sh tests/together.sh 'command' 'another one'...   or -f <file with a command on each line>   Without any it tests itself.
# -c <folder of a repository>, first: each command runs in a copy of its own (and with a TMPDIR of its own). No test starts unless every copy has everything.
# SPDX-License-Identifier: MIT
set -u
D=$(mktemp -d) || exit 1
trap 'rm -rf "$D"' EXIT
trap 'exit 1' HUP INT TERM   # so the copies go then too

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
    printf 'echo "a  b" | grep -q "a  b"\n\ntrue' > "$D/list"
    expect 0 "all 2 passed" -f "$D/list"
    : > "$D/list"
    expect 1 "no commands in" -f "$D/list"
    mkdir -p "$D/repo/part" "$D/bin"; echo 1 > "$D/repo/a"; git -C "$D/repo" init -q; git -C "$D/repo" add a
    expect 0 "all 2 passed" -c "$D/repo" 'grep 1 a && echo 2 > a' 'sleep 1; grep 1 a'
    printf '#!/bin/sh\nexit 0\n' > "$D/bin/cp"; chmod +x "$D/bin/cp"
    PATH="$D/bin:$PATH" expect 1 "the copy lacks something" -c "$D/repo" true
    git -C "$D/repo" update-index --add --cacheinfo 160000,1234567890123456789012345678901234567890,part
    cp -R "$D/repo" "$D/repo2"; echo x > "$D/repo2/part/x"
    expect 1 "part is empty" -c "$D/repo" true
    expect 1 "no files of git" -c "$D/bin" true
    mkdir "$D/tmp"
    TMPDIR="$D/tmp" timeout 2 sh "$0" -c "$D/repo2" 'sleep 9' >/dev/null
    if [ -z "$(ls -A "$D/tmp")" ]; then echo "ok   stopped, it leaves nothing"; else echo "FAIL stopped, it leaves its copies"; fails=1; fi
    exit $fails
fi

from=
if [ "$1" = -c ]; then from=$2; shift 2; fi
if [ "${1:-}" = -f ]; then
    list=$2; set --
    while IFS= read -r c || [ -n "$c" ]; do [ -z "$c" ] || set -- "$@" "$c"; done < "$list"
    [ $# -gt 0 ] || { echo "no commands in $list"; exit 1; }
fi

parts() {   # parts <repository>: every part of it is there, and theirs
    git -C "$1" ls-files -s | sed -n 's/^160000 [^	]*	//p' | while IFS= read -r p; do
        [ -n "$(ls -A "$1/$p")" ] || { echo "$1/$p is empty"; exit 1; }
        parts "$1/$p" || exit 1
    done || return 1
    for p in eta-sender eta-receiver eta-player; do
        git -C "$1" ls-files -- "$p" | grep -q . || continue
        [ -n "$(ls -A "$1/$p")" ] || { echo "$1/$p is empty"; return 1; }
    done
}
n=0
if [ -n "$from" ]; then
    [ -n "$(git -C "$from" ls-files)" ] || { echo "no files of git in $from"; exit 1; }
    parts "$from" || exit 1
    chmod 711 "$D"   # a test may go on as another user
    for c; do
        n=$((n + 1))
        mkdir "$D/c$n" "$D/t$n" && chmod 1777 "$D/t$n" && cp -Rp "$from/." "$D/c$n/" && diff -r "$from" "$D/c$n" >"$D/diff" 2>&1 && continue
        echo "the copy lacks something of $from, so nothing was run:"; head -n 5 "$D/diff"; exit 1
    done
fi

n=0
for c; do
    n=$((n + 1))
    (if [ -n "$from" ]; then cd "$D/c$n" && export TMPDIR="$D/t$n"; fi && sh -c "$c" >"$D/$n.log" 2>&1 </dev/null; echo $? >"$D/$n.end") &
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
