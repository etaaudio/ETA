#!/bin/sh
# Everything eta-protocol's Mac check does. ci.yml runs it on GitHub's Mac. Needs flac.
set -e
cd "$(dirname "$0")/.."
sh tests/run.sh
sh tests/decode_test.sh
