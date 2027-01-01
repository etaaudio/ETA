#!/bin/sh
# codesign with ETA's own key where its keychain holds it, else ad hoc:  sh packaging/mac-sign.sh [codesign's options] <app>
# macOS keeps its answers ("may read your Music folder") by the signature. An ad hoc one is new with every build, so it asked
# again after each update. ETA's key is self-signed: macOS still says it doesn't know the developer.
# The key is only in GitHub's secrets: ETA's packaging/mac-keychain.sh makes a keychain of it for one job. SPDX-License-Identifier: MIT
set -eu
# "ETA Audio 2026", by its SHA-1 and not its name: a keychain that holds the old "ETA Audio" signs nothing
cert=${ETA_CERT:-48a4735c8131177a6f307f8d9c975eee827bbfd6}   # ETA_CERT: a test's throwaway key
k=${ETA_SIGNING:-"$HOME/Library/Application Support/eta-signing"}   # ETA_SIGNING: a job's own folder, on a Mac that stays
if [ -e "$k/eta.keychain-db" ] && security find-identity -p codesigning "$k/eta.keychain-db" | grep -qi "$cert"; then
    security unlock-keychain -p "$(cat "$k/password")" "$k/eta.keychain-db"
    exec codesign -s "$cert" --keychain "$k/eta.keychain-db" -f "$@"
fi
exec codesign -s - -f "$@"
