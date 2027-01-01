#!/bin/sh
# Install the Blood Mac app built by packaging/blood-mac-app.sh or packaging/mac-pkg.sh.
#   sudo sh packaging/blood-mac-install.sh [ETA Player.app]
# Default app: build/blood-mac/arm64/ETA Player.app. Core Audio restarts when the driver is new.
# SPDX-License-Identifier: MIT
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
cd "$(dirname "$0")/.."
app=${1:-"$PWD/build/blood-mac/arm64/ETA Player.app"}
[ -d "$app/Contents/Resources/Install" ] || { echo "build first: sh packaging/mac-pkg.sh" >&2; exit 1; }
rm -rf "/Applications/ETA Player.app"
ditto "$app" "/Applications/ETA Player.app"
echo "ok: ETA Player in Applications"
exec sh "/Applications/ETA Player.app/Contents/Resources/Install/install.sh" "/Applications/ETA Player.app/Contents/Resources/Install"
