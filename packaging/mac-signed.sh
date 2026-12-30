#!/bin/sh
# Both Mac installers in dist/, signed with ETA's key from this repository's secrets (mac-installers.yml):  sh packaging/mac-signed.sh
# From making the keychain to removing it in one go: on our own Mac under packaging/mac-updates.sh's lock, as tests of other projects change the list of
# searched keychains too. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
trap 'sh packaging/mac-keychain.sh remove' EXIT
trap 'exit 1' HUP INT TERM
sh packaging/mac-keychain.sh make
unset ETA_SIGNING_P12 ETA_SIGNING_P12_PASSWORD   # nothing that is built needs them
for a in x86_64 arm64; do ARCH=$a sh packaging/mac-pkg.sh dist; done
v=$(cat VERSION)
sh packaging/mac-keychain.sh check "dist/ETA-$v-macOS-x86_64.pkg" x86_64
sh packaging/mac-keychain.sh check "dist/ETA-$v-macOS.pkg" arm64
shasum -a 256 dist/*.pkg
