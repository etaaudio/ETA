#!/bin/sh
# Build the macOS installer package (Apple Silicon):  sh packaging/macos-pkg.sh [outdir]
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

make -C mac >/dev/null
[ -x tools/eta-tui/target/release/eta-tui ] || (cd tools/eta-tui && cargo build --release --locked >/dev/null)
S="$r/Library/Application Support/ETA"
mkdir -p "$S" "$r/Library/LaunchDaemons" "$r/Library/Audio/Plug-Ins/HAL" "$r/usr/local/bin"
cp mac/build/etad "$S/"
cp mac/Daemon/etad.conf "$S/etad.conf.default"
cp mac/Installer/uninstall.sh "$S/"
cp mac/Installer/com.etaaudio.etad.plist "$r/Library/LaunchDaemons/"
cp -R mac/build/ETA.driver "$r/Library/Audio/Plug-Ins/HAL/"
cp mac/build/eta tools/eta-tui/target/release/eta-tui "$r/usr/local/bin/"

# The driver bundle must land where it is, not wherever an older copy was moved to.
pkgbuild --analyze --root "$r" "$stage/comp.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$stage/comp.plist"
pkgbuild --root "$r" --component-plist "$stage/comp.plist" --scripts mac/Installer/scripts \
    --identifier com.etaaudio.pkg --version "$ver" --ownership recommended --install-location / \
    "$out/ETA-$ver-macOS.pkg" >/dev/null
echo "$out/ETA-$ver-macOS.pkg"
