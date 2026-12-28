#!/bin/sh
# Build a Linux receiver release tarball for this machine's architecture:
#   sh packaging/linux-tarball.sh [outdir]      (default outdir: dist)
# Contents: prebuilt eta-rx, eta-tune, eta-hwstamp, unit and config (and eta-tui if it was built),
# plus install.sh, which installs them without a compiler.
set -eu
cd "$(dirname "$0")/.."
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
name="eta-receiver-$ver-linux-$(uname -m)"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

make -C linux >/dev/null
make -C linux install DESTDIR="$stage/$name/root" >/dev/null   # DESTDIR: no systemctl calls
cp packaging/install-receiver.sh "$stage/$name/install.sh"
cp LICENSE docs/INSTALL.md VERSION "$stage/$name/"
tar -C "$stage" -czf "$out/$name.tar.gz" "$name"
echo "$out/$name.tar.gz"
