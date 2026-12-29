#!/bin/sh
# Every part's unit tests, unless that commit of it passed them already (packaging/passed.sh). On a Raspberry Pi 4 (39-bit address space) AddressSanitizer
# can't start: run with SAN=undefined.
set -e
cd "$(dirname "$0")/.."
sh packaging/check-parts.sh
sh tests/check_parts_test.sh
e=packaging/gentoo/media-sound/eta-receiver/eta-receiver-$(cut -d- -f1 VERSION).ebuild   # else the release's Gentoo build fails, once the tag is there
[ -e "$e" ] || { echo "no $e: copy the last one"; exit 1; }
for p in eta-sender/eta-protocol eta-sender eta-receiver eta-player; do sh packaging/passed.sh $p || sh $p/tests/run.sh; done
