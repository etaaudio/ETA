#!/bin/sh
# Build the macOS disk image:  sh packaging/macos-dmg.sh [outdir]
# For this Mac's chip; ARCH=x86_64 or ARCH=arm64 for the other (as macos-pkg.sh).
# Drag ETA Player to Applications; on first launch it installs the ETA driver, etad and its launchd
# job and the eta / eta-tui commands itself (mac/Installer/install.sh, with an administrator's
# password). ETA Player needs macOS 14; the .pkg (macos-pkg.sh) installs the same parts on 13.
# Ad-hoc signed, not notarized: macOS asks to allow it (Open Anyway).
# TODO(release): with an Apple Developer ID, sign and notarize the .dmg too (design item 53).
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
export VERSION="${VERSION:-$(cat VERSION)}"; ver=$VERSION
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
name=ETA-$ver-macOS; [ "$arch" = arm64 ] || name=$name-$arch
app=$(ARCH=$arch sh packaging/macos-app.sh)

# The window: a background (packaging/dmg-background.swift, 1x and 2x), ETA Player and Applications on
# its card with an arrow between them. dmgbuild writes Finder's layout (.DS_Store) itself, so this
# needs no Finder and no login session, and CI's images get the same window as a local build.
# Needs dmgbuild: python3 -m pip install dmgbuild==2.0.0 (or set PYTHON to a python that has it).
swiftc -O packaging/dmg-background.swift -o "$stage/bg" 2>/dev/null
"$stage/bg" "$stage/bg.png" 1 "$ver" && "$stage/bg" "$stage/bg@2x.png" 2 "$ver"
rm -f "$out/$name.dmg"
APP="$app" BG="$stage/bg.png" "${PYTHON:-python3}" -I -c '
import os, sys, dmgbuild
app = os.environ["APP"]
dmgbuild.build_dmg(sys.argv[1], sys.argv[2], settings={
    "format": "UDZO", "filesystem": "HFS+",
    "files": [app], "symlinks": {"Applications": "/Applications"},
    "background": os.environ["BG"],   # bg@2x.png beside it: dmgbuild makes the HiDPI TIFF
    "window_rect": ((200, 120), (640, 400)), "show_status_bar": False, "show_toolbar": False,
    "icon_size": 80, "text_size": 12, "arrange_by": None,
    "icon_locations": {os.path.basename(app): (170, 177), "Applications": (470, 177)},
})' "$out/$name.dmg" "ETA $ver"
echo "$out/$name.dmg"
