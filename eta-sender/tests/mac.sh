#!/bin/sh
# Everything eta-sender's Mac check does.
# It installs nothing.
set -eux
cd "$(dirname "$0")/.."
sh tests/run.sh
make -C mac
make -C mac test-driver test-etad test-panel test-host
other=x86_64; [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] || other=arm64
make -C mac ARCH=$other OUT=build/$other   # for the other chip: cross-compiled, not run
make -C linux eta-send-mac
