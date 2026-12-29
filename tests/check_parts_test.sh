#!/bin/sh
# packaging/check-parts.sh: a new release number is taken once, with all parts. Made-up parts.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd); d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
mkdir "$d/packaging"; cp "$here/packaging/check-parts.sh" "$d/packaging/"
for p in eta-sender eta-receiver eta-player/eta-sender; do
    mkdir -p "$d/$p/eta-protocol/common" "$d/$p/eta-protocol/docs" "$d/$p/mac/App"
    for f in eta-protocol/common/eta_proto.c eta-protocol/common/eta_proto.h eta-protocol/docs/SPEC.md mac/App/a.c mac/App/a.h mac/App/a.swift; do echo same > "$d/$p/$f"; done
done
# <what> <yes or no> <ETA> <eta-sender> <eta-receiver> <eta-player> [<in the message>]
check() { echo "$3" > "$d/VERSION"; echo "$4" > "$d/eta-sender/VERSION"; echo "$5" > "$d/eta-receiver/VERSION"; echo "$6" > "$d/eta-player/VERSION"
    r=yes; sh "$d/packaging/check-parts.sh" 2> "$d/out" || r=no
    { [ $r = "$2" ] && { [ $r = yes ] || grep -q -- "$7" "$d/out"; }; } || { echo "FAIL: $1: $r"; cat "$d/out"; exit 1; }; echo "ok: $1: $r"; }
check "an ordinary update" yes 2.5.0 2.5.0 2.5.0 2.5.0
check "a fix in one part" yes 2.5.0 2.5.1 2.5.0 2.5.0
check "only the receiver has the new number" no 2.5.0 2.5.0 2.6.0 2.5.0 "eta-receiver 2.6.0"
check "sender and receiver have it, the player not yet" no 2.5.0 2.6.0 2.6.0 2.5.0 "eta-sender 2.6.0, eta-receiver 2.6.0"
check "all parts have it: the release brings them, not the timer" no 2.5.0 2.6.0 2.6.0 2.6.0 "eta-player 2.6.0"
check "ETA's release with a part that is behind" no 2.6.0 2.6.0 2.6.0 2.5.0 "eta-player 2.5.0"
check "ETA's release with all parts" yes 2.6.0 2.6.0 2.6.0 2.6.0
echo other > "$d/eta-receiver/eta-protocol/docs/SPEC.md"
check "another protocol in the receiver" no 2.6.0 2.6.0 2.6.0 2.6.0 "different versions of eta-protocol"
