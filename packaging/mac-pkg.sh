#!/bin/sh
# Build the Mac installer, ETA-<version>-macOS.pkg:  sh packaging/mac-pkg.sh [outdir]
# For this Mac's chip; ARCH=x86_64 (Intel) or ARCH=arm64 for the other, with -x86_64 in the name for Intel.
# eta-player makes it (its packaging/macos-pkg.sh). From here come ETA's version, which "Check for Updates…" compares, eta-tui, and
# ETA's add-ons (packaging/addons.txt).
# TIDY=<folder with the finished engine of Tidy Up and its licenses>: with Tidy Up, as in releases (packaging/mac-tidy.sh). Without it, it isn't in the menu.
set -eu
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
ARCH=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $ARCH in arm64) rt=aarch64-apple-darwin ;; x86_64) rt=x86_64-apple-darwin ;; *) echo "ARCH must be arm64 or x86_64" >&2; exit 1 ;; esac
TUI=$PWD/eta-receiver/tools/eta-tui/target/$rt/release/eta-tui
# No path of the building computer (its user's name) in the program: neither in messages nor as debug info.
[ -x "$TUI" ] || (cd eta-receiver/tools/eta-tui && RUSTFLAGS="${RUSTFLAGS:-} --remap-path-prefix=$HOME=/build" cargo build --release --locked --target "$rt" >/dev/null \
        && /usr/bin/strip -S -x "$TUI") \
    || { echo "eta-tui didn't build for $ARCH: rustup target add $rt" >&2; exit 1; }
VERSION=$(cat VERSION) TUIMAN=$PWD/eta-receiver/man/eta-tui.1
BUNDLED=$PWD/build/addons-mac
sh packaging/addons.sh get mac "$BUNDLED" >&2
META=; [ -z "${TIDY:-}" ] || META=$(sh packaging/mac-tidy.sh "$TIDY")
export ARCH TUI TUIMAN VERSION BUNDLED META
sh eta-player/packaging/macos-pkg.sh "$out"
# In the app after it was signed, each as it was: an eta-player that doesn't know BUNDLED would leave them out, and say nothing
sh packaging/addons.sh check mac "eta-player/mac/build/$ARCH/ETA Player.app/Contents/Resources/Add-ons" >&2
[ -z "$META" ] || [ -x "eta-player/mac/build/$ARCH/ETA Player.app/Contents/MacOS/eta-meta" ] || { echo "Tidy Up isn't in the app" >&2; exit 1; }
