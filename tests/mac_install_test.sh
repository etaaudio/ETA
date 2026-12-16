#!/bin/sh
# Install the Mac .pkg for real, check it runs, remove it:  sudo sh tests/mac_install_test.sh <pkg>
# For CI runners (Apple Silicon and Intel): it restarts Core Audio and removes any ETA install.
# Checks: every binary (ETA Player too) is this Mac's chip, etad answers `eta status`, Core Audio loads the
# plug-in (its "Core Audio Driver (ETA.driver)" helper), eta-tui reads etad, a reinstall leaves Core Audio
# running, uninstall leaves nothing.
# SPDX-License-Identifier: MIT
set -u
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
PKG=${1:?usage: sudo sh tests/mac_install_test.sh <pkg>}
SUPPORT="/Library/Application Support/ETA"
DRIVER=/Library/Audio/Plug-Ins/HAL/ETA.driver
fails=0
ok()   { echo "ok: $1"; }
fail() { echo "FAIL: $1"; fails=$((fails + 1)); }
wait_for() {   # wait_for <seconds> <command...>: true once the command succeeds
    n=$1; shift
    while [ "$n" -gt 0 ]; do "$@" >/dev/null 2>&1 && return 0; sleep 1; n=$((n - 1)); done
    return 1
}

CHIP=$(uname -m)
installer -pkg "$PKG" -target / || { echo "FAIL: installer"; exit 1; }
ok "installed $(basename "$PKG")"

APP="/Applications/ETA Player.app"
for f in "$SUPPORT/etad" /usr/local/bin/eta /usr/local/bin/eta-tui "$DRIVER/Contents/MacOS/ETA" "$APP/Contents/MacOS/ETA Player"; do
    a=$(lipo -archs "$f" 2>/dev/null)
    if [ "$a" = "$CHIP" ]; then ok "$f is $CHIP"; else fail "$f is '$a', this Mac is $CHIP"; fi
done

if wait_for 20 /usr/local/bin/eta status; then ok "etad answers eta status"
else fail "etad didn't answer within 20 s"; tail -20 /Library/Logs/ETA/*.log 2>/dev/null; fi

# Something has to open Core Audio before it loads plug-ins.
if wait_for 30 sh -c 'system_profiler SPAudioDataType >/dev/null; pgrep -f "Core Audio Driver \(ETA.driver\)"'; then
    ok "Core Audio loaded the plug-in"
else
    fail "no Core Audio Driver (ETA.driver) process within 30 s"
    log show --last 2m --predicate 'process == "coreaudiod"' 2>/dev/null | grep -i "ETA" | tail -20
fi

if codesign --verify "$APP" 2>/dev/null; then ok "ETA Player is signed intact"; else fail "ETA Player signature broken"; fi
if /usr/local/bin/eta-tui --once >/dev/null 2>&1; then ok "eta-tui reads etad"; else fail "eta-tui --once failed"; fi

# Installing the same package again leaves Core Audio running (same driver), and etad comes back.
ca=$(pgrep -x coreaudiod)
installer -pkg "$PKG" -target / >/dev/null 2>&1 || fail "reinstall"
if [ "$(pgrep -x coreaudiod)" = "$ca" ]; then ok "reinstall left Core Audio running"; else fail "reinstall restarted Core Audio"; fi
if wait_for 20 /usr/local/bin/eta status; then ok "etad answers after the reinstall"; else fail "etad didn't answer after the reinstall"; fi

sh "$SUPPORT/uninstall.sh" >/dev/null
left=""
for f in "$SUPPORT" "$DRIVER" "$APP" /usr/local/bin/eta /usr/local/bin/eta-tui /Library/LaunchDaemons/com.etaaudio.etad.plist; do
    [ ! -e "$f" ] || left="$left $f"
done
if [ -z "$left" ]; then ok "uninstall removed everything"; else fail "uninstall left:$left"; fi
if wait_for 10 sh -c '! pgrep -f "Core Audio Driver \(ETA.driver\)"'; then ok "plug-in unloaded"; else fail "plug-in still loaded after uninstall"; fi

echo
if [ "$fails" = 0 ]; then echo "mac_install_test: all passed"; else echo "mac_install_test: $fails failed"; exit 1; fi
