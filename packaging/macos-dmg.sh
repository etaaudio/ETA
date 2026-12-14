#!/bin/sh
# Build the macOS disk image:  sh packaging/macos-dmg.sh [outdir]
# For this Mac's chip; ARCH=x86_64 or ARCH=arm64 as for macos-pkg.sh, which builds the package
# inside it. Inside: "Install ETA.pkg" and a read-me. A second way to the same package for people
# who expect a .dmg; get-eta.sh and the release keep the .pkg as it is.
# Ad-hoc signed, not notarized, like the package: macOS asks to allow it (Open Anyway).
# TODO(release): with an Apple Developer ID, sign and notarize the .dmg too (design item 53).
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
pkg=$(sh packaging/macos-pkg.sh "$stage/pkg")
name=$(basename "$pkg" .pkg)
mkdir -p "$stage/dmg"
cp "$pkg" "$stage/dmg/Install ETA.pkg"
case $name in *x86_64) chip="an Intel Mac (beta: not yet tried on Intel hardware)" ;; *) chip="an Apple Silicon Mac" ;; esac
cat > "$stage/dmg/Read Me.txt" <<TXT
ETA $ver: bit-perfect network audio, the sender for $chip, macOS 13 or later

1. Open "Install ETA.pkg". It isn't notarized yet: if macOS won't open it, go to
   System Settings > Privacy & Security and choose Open Anyway. It asks for your password once,
   and Core Audio restarts (sound stops for a moment).
2. In Sound settings, choose "ETA: <your DAC>" as the output.
3. Check it: eta status, or eta-tui, in Terminal. ETA Player is in Applications.

The receiver (Raspberry Pi or Linux) installs separately: see README.md on GitHub.
To remove ETA: sudo sh "/Library/Application Support/ETA/uninstall.sh"
TXT
rm -f "$out/$name.dmg"
hdiutil create -volname "ETA $ver" -srcfolder "$stage/dmg" -fs HFS+ -format UDZO -ov "$out/$name.dmg" >/dev/null 2>&1
echo "$out/$name.dmg"
