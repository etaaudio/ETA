#!/bin/sh
# ETA Player's Mac check: its tests, and that the whole app compiles. ETA builds and tests the installer.
# Needs flac. SPDX-License-Identifier: MIT
set -eux
cd "$(dirname "$0")/.."
sh packaging/passed.sh eta-sender || sh eta-sender/tests/mac.sh
sh tests/install_parts_test.sh
sh tests/wma.sh
make -C mac test-app
sh tests/eta_filter.sh
sh tests/certificates_test.sh
make -C mac check
