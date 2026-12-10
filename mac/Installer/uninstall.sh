#!/bin/sh
# Remove ETA from this Mac (installed copy: sudo sh "/Library/Application Support/ETA/uninstall.sh").
# SPDX-License-Identifier: MIT
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
launchctl bootout system/com.etaaudio.etad 2>/dev/null || true
rm -rf "/Library/Application Support/ETA" /Library/Audio/Plug-Ins/HAL/ETA.driver /Library/Logs/ETA /var/run/eta "/Applications/ETA Player.app"
rm -f /Library/LaunchDaemons/com.etaaudio.etad.plist /usr/local/bin/eta /usr/local/bin/eta-tui
if dscl . -read /Users/_eta >/dev/null 2>&1; then dscl . -delete /Users/_eta; fi
if dscl . -read /Groups/_eta >/dev/null 2>&1; then dscl . -delete /Groups/_eta; fi
pkgutil --forget com.etaaudio.pkg >/dev/null 2>&1 || true
killall coreaudiod 2>/dev/null || true
echo "removed ETA (daemon, driver, CLI, state, _eta user)"
