#!/bin/sh
# Build the Mac installer, ETA-<version>-macOS.pkg:  sh packaging/mac-pkg.sh [outdir]
# Apple Silicon. The package carries the Blood player, Blood driver and Blood etad.
# A component package (pkgbuild), so installer(8) does not need Rosetta. Unsigned: no productsign.
# From here come ETA's version, eta-tui, and ETA's add-ons (packaging/addons.txt).
set -eu
cd "$(dirname "$0")/.."
[ "$(uname)" = Darwin ] || { echo "build the Mac package on a Mac" >&2; exit 1; }
sh packaging/check-parts.sh
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
ARCH=${ARCH:-arm64}
[ "$ARCH" = arm64 ] || { echo "Blood 0.0.30 ships the Mac package for Apple Silicon (ARCH=arm64)" >&2; exit 1; }
rt=aarch64-apple-darwin
TUI=$PWD/eta-receiver/tools/eta-tui/target/$rt/release/eta-tui
# No path of the building computer (its user's name) in the program: neither in messages nor as debug info.
[ -x "$TUI" ] || (cd eta-receiver/tools/eta-tui && RUSTFLAGS="${RUSTFLAGS:-} --remap-path-prefix=$HOME=/build" cargo build --release --locked --target "$rt" >/dev/null \
        && /usr/bin/strip -S -x "$TUI") \
    || { echo "eta-tui didn't build for $ARCH: rustup target add $rt" >&2; exit 1; }
VERSION=$(cat VERSION) TUIMAN=$PWD/eta-receiver/man/eta-tui.1
BUNDLED=$PWD/build/addons-mac
sh packaging/addons.sh get mac "$BUNDLED" >&2
export ARCH TUI TUIMAN VERSION BUNDLED
app=$(sh packaging/blood-mac-app.sh)
# In the app after it was signed, each as it was.
sh packaging/addons.sh check mac "$app/Contents/Resources/Add-ons" >&2

# The payload is ETA Player alone; its postinstall installs the parts the app carries.
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
r="$stage/root"
mkdir -p "$r/Applications"
cp -R "$app" "$r/Applications/"
pkgbuild --analyze --root "$r" "$stage/comp.plist" >/dev/null
i=0
while plutil -extract "$i" raw "$stage/comp.plist" >/dev/null 2>&1; do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$stage/comp.plist"
    plutil -replace "$i.BundleIsVersionChecked" -bool NO "$stage/comp.plist"
    i=$((i + 1))
done
name=ETA-$VERSION-macOS.pkg
pkgbuild --root "$r" --component-plist "$stage/comp.plist" --scripts eta-player/mac/Installer/scripts \
    --identifier com.etaaudio.pkg --version "$VERSION" --ownership recommended --install-location / \
    "$out/$name" >/dev/null
# productbuild named the building user in the table of contents. A component package may already say root.
python3 -I eta-player/packaging/pkg-owner.py "$out/$name" 2>/dev/null || true
echo "$out/$name"
