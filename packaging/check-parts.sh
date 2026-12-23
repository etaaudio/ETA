#!/bin/sh
# eta-sender and eta-receiver are there, and both carry the same eta-protocol: a program speaking one version of the
# protocol and its other end another would still build. A source tarball has no .git: it was checked when made.
cd "$(dirname "$0")/.." || exit 1
for p in eta-sender eta-receiver; do
    [ -e $p/eta-protocol/common/eta_proto.c ] || { echo "$p is missing. Run: git submodule update --init --recursive" >&2; exit 1; }
done
diff -r -q -x .git -x eta-mkfile -x .DS_Store eta-sender/eta-protocol eta-receiver/eta-protocol >&2 || { echo "eta-sender and eta-receiver carry different versions of eta-protocol" >&2; exit 1; }
