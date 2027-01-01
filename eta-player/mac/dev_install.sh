#!/bin/sh
# SPDX-License-Identifier: MIT
# Development install of the ETA Mac side (design item 48). Run from the repo, after `make -C mac`:
#   sudo sh mac/dev_install.sh            install or update
#   sudo sh mac/dev_install.sh --remove   remove everything it installed (keeps nothing)
# The same steps as ETA Player's Install button and the package: Installer/install.sh, run on the
# parts the built app carries. Builds are ad-hoc signed; macOS loads ad-hoc-signed HAL plug-ins.
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
cd "$(dirname "$0")"
[ "${1:-}" != "--remove" ] || exec sh Installer/uninstall.sh
I="build/ETA Player.app/Contents/Resources/Install"
[ -d "$I" ] || { echo "build first: make -C mac (not under sudo)"; exit 1; }
rm -rf "/Applications/ETA Player.app"
cp -R "build/ETA Player.app" /Applications/
echo "ok: ETA Player in Applications"
exec sh "/Applications/ETA Player.app/Contents/Resources/Install/install.sh" "/Applications/ETA Player.app/Contents/Resources/Install"
