#!/bin/sh
# Everything that needs a Mac: the app and the tests. Needs ffmpeg.
set -e
cd "$(dirname "$0")/.."
make app
make test
make clean
make app ARCH=arm64   # for Apple Silicon: cross-compiled, not run
lipo -archs "build/ETA Library.app/Contents/MacOS/ETA Library" | grep -qx arm64
