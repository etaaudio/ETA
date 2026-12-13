#!/bin/sh
# Build the macOS installer package:  sh packaging/macos-pkg.sh [outdir]
# For this Mac's chip; for the other one: ARCH=x86_64 (Intel) or ARCH=arm64 (Apple Silicon).
# Double-click to install. It is ad-hoc signed, not notarized: macOS asks you to allow it
# (System Settings > Privacy & Security > Open Anyway). Same steps as mac/dev_install.sh.
# TODO(release): with an Apple Developer ID, sign with productsign/--sign and notarize (design item 53).
set -eu
cd "$(dirname "$0")/.."
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
r="$stage/root"

arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $arch in arm64) rt=aarch64-apple-darwin ;; x86_64) rt=x86_64-apple-darwin ;; *) echo "ARCH must be arm64 or x86_64"; exit 1 ;; esac
b=build/$arch
name=ETA-$ver-macOS; [ "$arch" = arm64 ] || name=$name-$arch   # get-eta.sh fetches the arm64 name as is
make -C mac ARCH="$arch" OUT="$b" >/dev/null
b=mac/$b
tui=tools/eta-tui/target/$rt/release/eta-tui
[ -x "$tui" ] || (cd tools/eta-tui && cargo build --release --locked --target "$rt" >/dev/null) \
    || { echo "eta-tui didn't build for $arch: rustup target add $rt" >&2; exit 1; }
S="$r/Library/Application Support/ETA"
mkdir -p "$S" "$r/Library/LaunchDaemons" "$r/Library/Audio/Plug-Ins/HAL" "$r/usr/local/bin" "$r/Applications"
cp "$b/etad" "$S/"
cp mac/Daemon/etad.conf "$S/etad.conf.default"
cp mac/Installer/uninstall.sh "$S/"
cp mac/Installer/com.etaaudio.etad.plist "$r/Library/LaunchDaemons/"
cp -R "$b/ETA.driver" "$r/Library/Audio/Plug-Ins/HAL/"
cp "$b/eta" "$tui" "$r/usr/local/bin/"
cp -R "$b/ETA Player.app" "$r/Applications/"

# The bundles (plug-in, ETA Player) must land where they are, not wherever an older copy was
# moved to, so uninstall.sh finds them.
pkgbuild --analyze --root "$r" "$stage/comp.plist" >/dev/null
i=0
while plutil -extract "$i" raw "$stage/comp.plist" >/dev/null 2>&1; do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$stage/comp.plist"; i=$((i + 1))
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
echo "$out/$name.pkg"
