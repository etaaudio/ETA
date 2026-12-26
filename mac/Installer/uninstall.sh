#!/bin/sh
# Remove ETA from this Mac (installed copy: sudo sh "/Library/Application Support/ETA/uninstall.sh" [app]).
# app: the ETA Player to remove, default /Applications/ETA Player.app (ETA Player passes its own path).
# SPDX-License-Identifier: MIT
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
APP=${1:-/Applications/ETA Player.app}
case $APP in *.app) ;; *) echo "not an app: $APP"; exit 1 ;; esac
launchctl bootout system/com.etaaudio.etad 2>/dev/null || true
rm -rf "/Library/Application Support/ETA" /Library/Audio/Plug-Ins/HAL/ETA.driver /Library/Logs/ETA /var/run/eta "$APP"
rm -f /Library/LaunchDaemons/com.etaaudio.etad.plist /usr/local/bin/eta /usr/local/bin/eta-tui \
    /usr/local/share/man/man1/eta.1 /usr/local/share/man/man1/eta-tui.1 /usr/local/share/man/man8/etad.8
if dscl . -read /Users/_eta >/dev/null 2>&1; then dscl . -delete /Users/_eta; fi
if dscl . -read /Groups/_eta >/dev/null 2>&1; then dscl . -delete /Groups/_eta; fi
pkgutil --forget com.etaaudio.pkg >/dev/null 2>&1 || true
killall coreaudiod PlayerWidget 2>/dev/null || true
echo "removed ETA (daemon, driver, CLI, state, _eta user)"
