#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the macOS installer package:  sh packaging/macos-pkg.sh [outdir]
# For this Mac's chip; for the other one: ARCH=x86_64 (Intel) or ARCH=arm64 (Apple Silicon).
# Double-click to install: ETA Player in Applications, then the driver, etad and the commands.
# Signed with a key of our own (mac-sign.sh), not notarized: macOS asks you to allow it (System Settings > Privacy & Security > Open Anyway).
# TODO(release): with an Apple Developer ID, sign with productsign/--sign and notarize (design item 53).
set -eu
cd "$(dirname "$0")/.."
export VERSION="${VERSION:-$(cat VERSION)}"; ver=$VERSION
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
r="$stage/root"

arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
name=ETA-$ver-macOS; [ "$arch" = arm64 ] || name=$name-$arch   # get-eta.sh fetches the arm64 name as is
app=$(ARCH=$arch sh packaging/macos-app.sh)
# The payload is ETA Player alone; its postinstall installs the parts the app carries
# (mac/Installer/install.sh), as the app's own Install button does.
mkdir -p "$r/Applications"
cp -R "$app" "$r/Applications/"

# ETA Player must land in Applications, not wherever an older copy was moved to: postinstall runs it from there.
# And whatever version is there: Installer would keep a newer one, and going back would change nothing.
pkgbuild --analyze --root "$r" "$stage/comp.plist" >/dev/null
i=0
while plutil -extract "$i" raw "$stage/comp.plist" >/dev/null 2>&1; do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$stage/comp.plist"
    plutil -replace "$i.BundleIsVersionChecked" -bool NO "$stage/comp.plist"; i=$((i + 1))
done
pkgbuild --root "$r" --component-plist "$stage/comp.plist" --scripts mac/Installer/scripts \
    --identifier com.etaaudio.pkg --version "$ver" --ownership recommended --install-location / \
    "$stage/eta.pkg" >/dev/null

# A product archive around it, so Installer (and installer(8)) refuse macOS before 13 with their own
# message: everything is built for 13 and later, and on 12 it would install but never start.
cat > "$stage/dist.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>ETA $ver</title>
    <allowed-os-versions><os-version min="13.0"/></allowed-os-versions>
    <options customize="never"/>
    <choices-outline><line choice="eta"/></choices-outline>
    <choice id="eta" visible="false"><pkg-ref id="com.etaaudio.pkg"/></choice>
    <pkg-ref id="com.etaaudio.pkg" version="$ver" onConclusion="none">eta.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$stage/dist.xml" --package-path "$stage" "$out/$name.pkg" >/dev/null
python3 -I packaging/pkg-owner.py "$out/$name.pkg"   # its table of contents names the building user as the files' owner
echo "$out/$name.pkg"
