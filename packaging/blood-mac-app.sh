#!/bin/sh
# Build ETA Player.app from the Blood player, and put the Blood driver, Blood etad and Blood eta
# in Contents/Resources/Install. Prints the app path.
#   sh packaging/blood-mac-app.sh
# ARCH=arm64 (the Mac package Blood 0.0.30 ships). VERSION, TUI, TUIMAN and BUNDLED come from mac-pkg.sh.
# Ad-hoc signed when no ETA certificate is in the keychain. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
[ "$(uname)" = Darwin ] || { echo "build the Blood Mac app on a Mac" >&2; exit 1; }
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
[ "$arch" = arm64 ] || { echo "Blood 0.0.30 ships the Mac package for Apple Silicon (ARCH=arm64)" >&2; exit 1; }
export PATH="$HOME/.blood/bin:$PATH"
command -v blood >/dev/null || { echo "Blood 0.0.30 is not on PATH (see agent.md)" >&2; exit 1; }
blood --version | grep -q '0\.0\.30' || { echo "Blood 0.0.30 is required, not $(blood --version)" >&2; exit 1; }
ver=${VERSION:-$(cat VERSION)}
out="$PWD/build/blood-mac/$arch"
app="$out/ETA Player.app"
inst="$app/Contents/Resources/Install"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$inst"
# This Mac's chip: Blood's default target.
(cd blood && blood build app/main --release -o "$app/Contents/MacOS/ETA Player") >&2
(cd blood && blood build etad/main --release -o "$inst/etad") >&2
(cd blood && blood build etad/cli --release -o "$inst/eta") >&2
ETA_SIGN_DRIVER=1 sh blood/driver/bundle.sh "$inst/ETA.driver" >&2
cp eta-player/mac/App/Info.plist "$app/Contents/Info.plist"
plutil -replace CFBundleShortVersionString -string "$ver" "$app/Contents/Info.plist"
plutil -replace LSMinimumSystemVersion -string "15.0" "$app/Contents/Info.plist"
cp eta-player/mac/App/ETAPlayer.icns eta-player/mac/App/Assets.car "$app/Contents/Resources/"
cp eta-player/mac/Installer/install.sh eta-player/mac/Installer/uninstall.sh eta-player/mac/Installer/com.etaaudio.etad.plist "$inst/"
cp eta-sender/mac/Daemon/etad.conf "$inst/etad.conf"
cp eta-sender/man/eta.1 eta-sender/man/etad.8 "$inst/"
[ -z "${TUIMAN:-}" ] || cp "$TUIMAN" "$inst/eta-tui.1"
[ -z "${TUI:-}" ] || cp "$TUI" "$inst/eta-tui"
date +%s > "$inst/build"
[ -z "${BUNDLED:-}" ] || cp -R "$BUNDLED" "$app/Contents/Resources/Add-ons"
chmod 755 "$app/Contents/MacOS/ETA Player" "$inst/etad" "$inst/eta" "$inst/install.sh" "$inst/uninstall.sh"
[ ! -e "$inst/eta-tui" ] || chmod 755 "$inst/eta-tui"
# Nested programs first, then the app seal. mac-sign.sh is ad hoc when ETA's key is missing.
sh eta-player/packaging/mac-sign.sh "$app/Contents/MacOS/ETA Player" "$inst/etad" "$inst/eta"
[ ! -e "$inst/eta-tui" ] || sh eta-player/packaging/mac-sign.sh "$inst/eta-tui"
sh eta-player/packaging/mac-sign.sh "$inst/ETA.driver"
sh eta-player/packaging/mac-sign.sh "$app"
[ -z "${BUNDLED:-}" ] || { diff -r "$BUNDLED" "$app/Contents/Resources/Add-ons" && codesign --verify --strict "$app"; }
sh eta-player/packaging/no-paths.sh "$app"
echo "$app"
