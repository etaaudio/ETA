#!/bin/sh
# Everything that needs a Mac. Needs ffmpeg and python3.
set -e
cd "$(dirname "$0")/.."
make test
