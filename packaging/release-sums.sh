#!/bin/sh
# Write SHA256SUMS for every file of a release and attach it, replacing an older one. get-eta.sh
# checks its downloads against it. Run after attaching files by hand (the Arch package, tarballs):
#   sh packaging/release-sums.sh v0.2.0
# Needs gh, signed in with write access. SPDX-License-Identifier: MIT
set -eu
tag=${1:?usage: sh packaging/release-sums.sh <tag>}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
gh release download "$tag" --dir "$d" --pattern '*' --skip-existing
rm -f "$d/SHA256SUMS"
(cd "$d" && sha256sum -- * > SHA256SUMS && cat SHA256SUMS)
gh release upload "$tag" "$d/SHA256SUMS" --clobber
echo "attached SHA256SUMS to $tag"
