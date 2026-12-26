#!/bin/sh
# The parts are there and in step. eta-sender and eta-receiver carry the same eta-protocol: a program speaking one version
# of the protocol and its other end another would still build. And ETA Player carries the same sender for the Mac as this
# project links to. cksum: Windows' MSYS2 has no diff, a source tarball no .git.
cd "$(dirname "$0")/.." || exit 1
for p in eta-sender eta-receiver eta-player/eta-sender; do
    [ -e $p/eta-protocol/common/eta_proto.c ] || { echo "$p is missing. Run: git submodule update --init --recursive" >&2; exit 1; }
done
sum() { (cd "$1/eta-protocol" && cat common/*.[ch] docs/SPEC.md | cksum); }
[ "$(sum eta-sender)" = "$(sum eta-receiver)" ] || { echo "eta-sender and eta-receiver carry different versions of eta-protocol" >&2; exit 1; }
mac() { sum "$1"; (cd "$1/mac" && cat ./*/*.[ch] ./*/*.swift | cksum); }
[ "$(mac eta-sender)" = "$(mac eta-player/eta-sender)" ] || { echo "eta-player carries another version of eta-sender" >&2; exit 1; }
