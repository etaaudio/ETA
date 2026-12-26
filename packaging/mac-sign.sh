#!/bin/sh
# codesign with ETA's own key where this Mac has it, else ad hoc:  sh packaging/mac-sign.sh [codesign's options] <app>
# macOS keeps its answers ("may read your Music folder") by the signature. An ad hoc one is new with every build, so it asked
# again after each update. ETA's key is self-signed: macOS still says it doesn't know the developer.
# The key stays on the Mac that builds the releases, in a keychain of its own. SPDX-License-Identifier: MIT
set -eu
k="$HOME/Library/Application Support/eta-signing"
if [ -e "$k/eta.keychain-db" ]; then
    security unlock-keychain -p "$(cat "$k/password")" "$k/eta.keychain-db"
    exec codesign -s "ETA Audio" --keychain "$k/eta.keychain-db" -f "$@"
fi
exec codesign -s - -f "$@"
