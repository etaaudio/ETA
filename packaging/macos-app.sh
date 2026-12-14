#!/bin/sh
# Build ETA Player.app carrying ETA's system parts (driver, etad, eta, eta-tui): prints its path.
#   sh packaging/macos-app.sh      for this Mac's chip; ARCH=x86_64 or ARCH=arm64 for the other.
# Used by macos-pkg.sh and macos-dmg.sh. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $arch in arm64) rt=aarch64-apple-darwin ;; x86_64) rt=x86_64-apple-darwin ;; *) echo "ARCH must be arm64 or x86_64" >&2; exit 1 ;; esac
tui=$PWD/tools/eta-tui/target/$rt/release/eta-tui
[ -x "$tui" ] || (cd tools/eta-tui && cargo build --release --locked --target "$rt" >/dev/null) \
    || { echo "eta-tui didn't build for $arch: rustup target add $rt" >&2; exit 1; }
make -C mac ARCH="$arch" OUT="build/$arch" TUI="$tui" app >/dev/null
echo "$PWD/mac/build/$arch/ETA Player.app"
