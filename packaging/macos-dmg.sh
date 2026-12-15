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
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
name=ETA-$ver-macOS; [ "$arch" = arm64 ] || name=$name-$arch
app=$(ARCH=$arch sh packaging/macos-app.sh)

# ETA Player and a link to Applications, to drag it onto.
mkdir -p "$stage/dmg/.background"
cp -R "$app" "$stage/dmg/"
ln -s /Applications "$stage/dmg/Applications"
# The window: a background (packaging/dmg-background.swift, 1x and 2x in one TIFF), ETA Player and
# Applications on its card with an arrow between them. Finder lays it out and stores it in the image's
# .DS_Store: the first run asks to let Terminal control Finder (System Settings > Privacy & Security >
# Automation). STYLE=0 skips it (a plain window, as in CI where no one is logged in).
vol="ETA $ver"
swiftc -O packaging/dmg-background.swift -o "$stage/bg" 2>/dev/null
"$stage/bg" "$stage/bg.png" 1 "$ver" && "$stage/bg" "$stage/bg@2x.png" 2 "$ver"
tiffutil -cathidpicheck "$stage/bg.png" "$stage/bg@2x.png" -out "$stage/dmg/.background/background.tiff" >/dev/null 2>&1
rm -f "$out/$name.dmg"
hdiutil create -volname "$vol" -srcfolder "$stage/dmg" -fs HFS+ -format UDRW -ov "$stage/rw.dmg" >/dev/null 2>&1
if [ "${STYLE:-1}" != 0 ]; then
    [ ! -d "/Volumes/$vol" ] || hdiutil detach -quiet "/Volumes/$vol"   # an older copy open in Finder
    hdiutil attach -readwrite -noverify -noautoopen "$stage/rw.dmg" >/dev/null 2>&1
    osascript <<OSA
tell application "Finder"
    tell disk "$vol"
        open
        set current view of container window to icon view
        set toolbar visible of container window to false
        set statusbar visible of container window to false
        set the bounds of container window to {200, 120, 840, 548}   -- 640 x 400 of content under the title bar
        set opts to the icon view options of container window
        set arrangement of opts to not arranged
        set icon size of opts to 80
        set text size of opts to 12
        set background picture of opts to file ".background:background.tiff"
        set position of item "ETA Player.app" of container window to {170, 177}
        set position of item "Applications" of container window to {470, 177}
        close
        open
        update without registering applications
        delay 1
        close
    end tell
end tell
OSA
    sync
    rm -rf "/Volumes/$vol/.fseventsd"
    hdiutil detach -quiet "/Volumes/$vol"
fi
hdiutil convert "$stage/rw.dmg" -format UDZO -o "$out/$name.dmg" >/dev/null 2>&1
echo "$out/$name.dmg"
