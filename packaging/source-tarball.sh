#!/bin/sh
# The complete source of this commit, parts included:  sh packaging/source-tarball.sh [outdir]   (Linux: GNU tar)
# GitHub's own "Source code" downloads leave the parts out. The Arch and Gentoo packages and ODE build from this one.
set -eu
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
# same commit, same file: names sorted, one date and owner, no gzip timestamp
git ls-files -z --recurse-submodules | LC_ALL=C sort -z |
    tar --null --no-recursion -T - --transform "s,^,ETA-$ver/,S" --mtime="@$(git log -1 --format=%ct)" --owner=0 --group=0 --numeric-owner -cf - | gzip -n > "$out/ETA-$ver-source.tar.gz"
echo "$out/ETA-$ver-source.tar.gz"
