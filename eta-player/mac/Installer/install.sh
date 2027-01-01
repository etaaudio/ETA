#!/bin/sh
# Install or update ETA's system parts from a folder that holds them: the ETA driver, etad and its
# launchd job, the eta and eta-tui commands, etad.conf's default and uninstall.sh. ETA Player carries
# that folder (Contents/Resources/Install) and runs this with an administrator's password on first
# launch or after an update; the .pkg's postinstall and mac/dev_install.sh run it too.
#   sudo sh install.sh "<folder>"          DESTDIR=<dir> only puts the files there: no root, nothing started (tests)
# SPDX-License-Identifier: MIT
set -eu
src=${1:?usage: sudo sh install.sh <folder with ETA.driver, etad, eta, etad.conf, com.etaaudio.etad.plist, uninstall.sh, build>}
D=${DESTDIR:-}
own="-o root -g wheel"
[ -z "$D" ] || own=""
[ -n "$D" ] || [ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
SUPPORT="$D/Library/Application Support/ETA"
PLIST=$D/Library/LaunchDaemons/com.etaaudio.etad.plist
DRIVER=$D/Library/Audio/Plug-Ins/HAL/ETA.driver
BIN=$D/usr/local/bin
MAN=$D/usr/local/share/man
LOGS=/Library/Logs/ETA
for f in ETA.driver etad eta etad.conf com.etaaudio.etad.plist uninstall.sh build; do [ -e "$src/$f" ] || { echo "missing $src/$f"; exit 1; }; done

# The parts must be the ones ETA Player was sealed with. Checked before the old service is stopped.
app=${src%/Contents/Resources/Install}
[ "$app" = "$src" ] || codesign --verify "$app" 2>/dev/null || { echo "ETA Player is damaged or was changed, so nothing was installed. Download ETA again." >&2; exit 1; }

if [ -z "$D" ]; then
# 1. The _eta user and group: a free system id below 500. Its real name is what it gets last: without that it isn't complete.
if ! dscl . -read /Users/_eta RealName 2>/dev/null | grep -q "ETA daemon"; then
    id=300
    while dscl . -search /Users UniqueID "$id" | grep -q . || dscl . -search /Groups PrimaryGroupID "$id" | grep -q .; do
        id=$((id + 1))
        [ "$id" -lt 500 ] || { echo "no free system id below 500"; exit 1; }
    done
    dscl . -create /Groups/_eta PrimaryGroupID "$id"
    dscl . -create /Groups/_eta RealName "ETA daemon"
    dscl . -create /Users/_eta UniqueID "$id"
    dscl . -create /Users/_eta PrimaryGroupID "$id"
    dscl . -create /Users/_eta UserShell /usr/bin/false
    dscl . -create /Users/_eta NFSHomeDirectory /var/empty
    dscl . -create /Users/_eta RealName "ETA daemon"
    echo "ok: created _eta ($id)"
fi
fi

# 2. The parts. Config and state (pairing, DEVICE_ID) stay: kept across updates. The old etad still runs, and goes on if this fails.
install -d $own -m 0755 "$SUPPORT"
mkdir -p "$BIN" "${PLIST%/*}" "${DRIVER%/*}"   # ponytail: mkdir, not install -d: Homebrew on Intel owns /usr/local/bin
install $own -m 0755 "$src/etad" "$SUPPORT/etad"
install $own -m 0755 "$src/uninstall.sh" "$SUPPORT/uninstall.sh"
install $own -m 0644 "$src/etad.conf" "$SUPPORT/etad.conf.default"
install $own -m 0644 "$src/build" "$SUPPORT/build"
install $own -m 0644 "$src/com.etaaudio.etad.plist" "$PLIST"
install $own -m 0755 "$src/eta" "$BIN/eta"
[ ! -e "$src/eta-tui" ] || install $own -m 0755 "$src/eta-tui" "$BIN/eta-tui"
for m in eta.1 eta-tui.1 etad.8; do   # man eta: /usr/local/share/man is on macOS's default man path
    [ ! -e "$src/$m" ] || { mkdir -p "$MAN/man${m##*.}"; install $own -m 0644 "$src/$m" "$MAN/man${m##*.}/$m"; }
done
# Core Audio only loads the driver, so it restarts only when the driver changed: every restart makes apps
# that use sound stall while they reconnect (seen at 64% CPU for over 2 minutes on macOS 27), and
# macOS allows no gentler restart than killing it (launchctl kickstart is refused under SIP).
restart=1
[ ! -e "$SUPPORT/restart" ] && [ -d "$DRIVER" ] && diff -rq "$src/ETA.driver" "$DRIVER" >/dev/null 2>&1 && restart=0
[ -n "$D" ] || [ "$restart" = 0 ] || : > "$SUPPORT/restart"   # there until Core Audio has restarted: a run that breaks off before leaves it to the next one
rm -rf "$DRIVER"
cp -R "$src/ETA.driver" "$DRIVER"
[ -n "$D" ] || chown -R root:wheel "$DRIVER"
find "$DRIVER" -type d -exec chmod 755 {} +
find "$DRIVER" -type f -exec chmod 644 {} +
find "$DRIVER/Contents/MacOS" -type f -exec chmod 755 {} +
# macOS marks what a browser downloads (com.apple.quarantine), install and cp copy the mark, and launchd refuses a
# marked job. By now macOS has had the user allow ETA Player, an administrator has agreed to this, and the seal is
# checked: so the mark comes off these installed copies, and only these. ETA Player keeps its own.
for f in "$SUPPORT/etad" "$SUPPORT/uninstall.sh" "$SUPPORT/etad.conf.default" "$SUPPORT/build" "$PLIST" "$DRIVER" \
         "$BIN/eta" "$BIN/eta-tui" "$MAN/man1/eta.1" "$MAN/man1/eta-tui.1" "$MAN/man8/etad.8"; do
    [ ! -e "$f" ] || xattr -dr com.apple.quarantine "$f"
done
[ -z "$D" ] || exit 0

# 3. Stop etad (and the old name's), and wait: bootout returns before the job is gone. If what follows breaks off, etad starts all the same.
trap 'launchctl bootstrap system "$PLIST" 2>/dev/null || true' EXIT
trap 'exit 1' HUP INT TERM
launchctl bootout system/com.etaaudio.etad 2>/dev/null || true
launchctl bootout system/com.wavefield.wftd 2>/dev/null || true
for i in 1 2 3 4 5 6 7 8 9 10; do launchctl print system/com.etaaudio.etad >/dev/null 2>&1 || break; sleep 0.5; done

# 4. From before the rename (WaveField / wftd): keep its state (pairing, device ID), remove the rest.
OLD_SUPPORT="/Library/Application Support/WaveField"
if [ -e /Library/LaunchDaemons/com.wavefield.wftd.plist ] || [ -d "$OLD_SUPPORT" ]; then
    rm -f /Library/LaunchDaemons/com.wavefield.wftd.plist
    if [ -d "$OLD_SUPPORT/state" ] && [ ! -d "$SUPPORT/state" ]; then mv "$OLD_SUPPORT/state" "$SUPPORT/state"; fi
    if [ -e "$OLD_SUPPORT/wftd.conf" ] && [ ! -e "$SUPPORT/etad.conf" ]; then cp "$OLD_SUPPORT/wftd.conf" "$SUPPORT/etad.conf"; fi
    rm -rf "$OLD_SUPPORT" /Library/Audio/Plug-Ins/HAL/WaveField.driver /Library/Logs/WaveField /var/run/wavefield
    rm -f /usr/local/bin/wft /usr/local/bin/wft-tui
    dscl . -delete /Users/_wft 2>/dev/null || true
    dscl . -delete /Groups/_wft 2>/dev/null || true
    echo "ok: moved from WaveField to ETA (pairing and device ID kept)"
fi

# 5. Config (kept across updates), state owned by _eta, logs.
[ -e "$SUPPORT/etad.conf" ] || cp "$SUPPORT/etad.conf.default" "$SUPPORT/etad.conf"
install -d -o root -g wheel -m 0755 "$LOGS"
install -d -o _eta -g wheel -m 0700 "$SUPPORT/state"
chown -R _eta "$SUPPORT/state"

# 6. A new driver: restart Core Audio first, so no plug-in instance from before can attach to the
#    new daemon and leave stale state when it dies; the new instance attaches within 1 s.
#    The same driver: the running one reattaches to the new etad, as after any etad restart.
if [ "$restart" = 1 ]; then
    killall coreaudiod 2>/dev/null || true
    rm -f "$SUPPORT/restart"
    echo "ok: new ETA driver: Core Audio restarted, so sound cut out for a moment"
else
    echo "ok: ETA driver unchanged: Core Audio not restarted"
fi
trap - EXIT
launchctl bootstrap system "$PLIST" || {
    echo "ETA's files are in place, but macOS didn't start its background service. Restart the Mac. If ETA Player still doesn't find it, install the .pkg from github.com/etaaudio/ETA/releases." >&2; exit 1; }
echo "ok: ETA installed. Choose \"ETA\" in Sound settings; status: eta status or eta-tui"
