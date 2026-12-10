#!/bin/sh
# Development install of the ETA Mac side (design item 48). Run from the repo, after `make -C mac`:
#   sudo sh mac/dev_install.sh            install or update
#   sudo sh mac/dev_install.sh --remove   remove everything it installed (keeps nothing)
# Same files and steps as the package (packaging/macos-pkg.sh): Installer/scripts/{pre,post}install.
# Builds are ad-hoc signed; macOS loads ad-hoc-signed HAL plug-ins.
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
cd "$(dirname "$0")"
[ "${1:-}" != "--remove" ] || exec sh Installer/uninstall.sh
[ -x build/etad ] && [ -x build/eta ] || { echo "build first: make -C mac"; exit 1; }

SUPPORT="/Library/Application Support/ETA"
sh Installer/scripts/preinstall
install -d -o root -g wheel -m 0755 "$SUPPORT" /usr/local/bin
install -o root -g wheel -m 0755 build/etad "$SUPPORT/etad"
install -o root -g wheel -m 0644 Daemon/etad.conf "$SUPPORT/etad.conf.default"
install -o root -g wheel -m 0755 Installer/uninstall.sh "$SUPPORT/uninstall.sh"
install -o root -g wheel -m 0644 Installer/com.etaaudio.etad.plist /Library/LaunchDaemons/com.etaaudio.etad.plist
install -o root -g wheel -m 0755 build/eta /usr/local/bin/eta
TUI=../tools/eta-tui/target/release/eta-tui
if [ -x "$TUI" ]; then install -o root -g wheel -m 0755 "$TUI" /usr/local/bin/eta-tui; echo "ok: eta-tui installed"; fi
if [ -d "build/ETA Player.app" ]; then rm -rf "/Applications/ETA Player.app"; cp -R "build/ETA Player.app" /Applications/; echo "ok: ETA Player in Applications"; fi
if [ -d build/ETA.driver ]; then rm -rf /Library/Audio/Plug-Ins/HAL/ETA.driver; cp -R build/ETA.driver /Library/Audio/Plug-Ins/HAL/; fi
sh Installer/scripts/postinstall
