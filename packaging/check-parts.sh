#!/bin/sh
# eta-sender and eta-receiver are there, and both carry the same eta-protocol: a program speaking one version of the
# protocol and its other end another would still build. cksum: Windows' MSYS2 has no diff, a source tarball no .git.
cd "$(dirname "$0")/.." || exit 1
for p in eta-sender eta-receiver; do
    [ -e $p/eta-protocol/common/eta_proto.c ] || { echo "$p is missing. Run: git submodule update --init --recursive" >&2; exit 1; }
done
sum() { (cd "$1/eta-protocol" && cat common/*.[ch] docs/SPEC.md | cksum); }
[ "$(sum eta-sender)" = "$(sum eta-receiver)" ] || { echo "eta-sender and eta-receiver carry different versions of eta-protocol" >&2; exit 1; }
