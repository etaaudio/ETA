#!/bin/sh
# Everything ETA's Mac check does except installing: GitHub does that afterwards, on a machine of its own.
# Also run on the owner's Mac by packaging/mac-updates.sh. Needs flac and Rust's x86_64-apple-darwin target.
set -eux
cd "$(dirname "$0")/.."
# rustup's cargo before Homebrew's, which can't build for Intel
c=$(rustup which cargo 2>/dev/null) && PATH="$(dirname "$c"):$PATH" && export PATH
sh packaging/passed.sh eta-sender || make -C eta-sender/mac ARCH=arm64 test-driver test-etad test-panel test-host
sh packaging/passed.sh eta-sender/eta-protocol || sh eta-sender/eta-protocol/tests/decode_test.sh
sh packaging/passed.sh eta-player || sh eta-player/tests/mac.sh
make -C linux eta-send-mac
sh tests/run.sh
sh tests/mac_updates_test.sh
(cd eta-receiver/tools/eta-tui && sh ../../../eta-player/tests/no-warnings.sh cargo build --release --locked)   # Rust 1.99 to 1.100.1 cannot strip on a Mac and warn: rustup update stable
rm -rf dist
ARCH=x86_64 sh eta-player/tests/no-warnings.sh sh packaging/mac-pkg.sh dist   # cross-compiled, not run
ARCH=arm64 sh eta-player/tests/no-warnings.sh sh packaging/mac-pkg.sh dist   # the one build of ETA Player for this chip: the tests above make their own programs
sh eta-player/tests/marked_test.sh "eta-player/mac/build/arm64/ETA Player.app"   # as downloaded with a browser
