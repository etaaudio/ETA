#!/bin/sh
# Build the Mac installer, ETA-<version>-macOS.pkg:  sh packaging/mac-pkg.sh [outdir]
# For this Mac's chip; ARCH=x86_64 (Intel) or ARCH=arm64 for the other, with -x86_64 in the name for Intel.
# eta-player makes it (its packaging/macos-pkg.sh). From here come ETA's version, which "Check for Updates…" compares, and eta-tui.
set -eu
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
ARCH=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $ARCH in arm64) rt=aarch64-apple-darwin ;; x86_64) rt=x86_64-apple-darwin ;; *) echo "ARCH must be arm64 or x86_64" >&2; exit 1 ;; esac
TUI=$PWD/eta-receiver/tools/eta-tui/target/$rt/release/eta-tui
# No path of the building computer (its user's name) in the program: neither in messages nor as debug info. Apple's strip does that:
# Rust's own (rust-objcopy) isn't complete on every Mac, and then only warns.
[ -x "$TUI" ] || (cd eta-receiver/tools/eta-tui && RUSTFLAGS="${RUSTFLAGS:-} --remap-path-prefix=$HOME=/build" CARGO_PROFILE_RELEASE_STRIP=none cargo build --release --locked --target "$rt" >/dev/null \
        && /usr/bin/strip -S -x "$TUI") \
    || { echo "eta-tui didn't build for $ARCH: rustup target add $rt" >&2; exit 1; }
VERSION=$(cat VERSION) TUIMAN=$PWD/eta-receiver/man/eta-tui.1
export ARCH TUI TUIMAN VERSION
sh eta-player/packaging/macos-pkg.sh "$out"
