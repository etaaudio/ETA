#!/bin/sh
# Build ETA Player.app carrying ETA's system parts (driver, etad, eta, eta-tui): prints its path.
# ETA passes in VERSION, TUI (eta-tui), TUIMAN (its manual page) and BUNDLED (the folder of add-ons that come with the player);
# without them: this project's VERSION, no eta-tui and no add-ons.
#   sh packaging/macos-app.sh      for this Mac's chip; ARCH=x86_64 or ARCH=arm64 for the other.
# Used by macos-pkg.sh and macos-dmg.sh, which take the path from here: so the build's own lines go to stderr. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $arch in arm64|x86_64) ;; *) echo "ARCH must be arm64 or x86_64" >&2; exit 1 ;; esac
# -Wl,-S and mac/App/build.mk's LINK: no path of the building computer (its user's name) in the programs, where the debug map names every object file.
# -g0: no debug symbols, so nothing looks for them. -no_adhoc_codesign: they are signed right after.
make -C mac ARCH="$arch" OUT="build/$arch" TUI="${TUI:-}" TUIMAN="${TUIMAN:-}" BUNDLED="${BUNDLED:-}" VERSION="${VERSION:-$(cat VERSION)}" RELEASE="-g0 -Wl,-S,-no_adhoc_codesign" app >&2
app="$PWD/mac/build/$arch/ETA Player.app"
sh packaging/no-paths.sh "$app"
echo "$app"
