#!/bin/sh
# install.sh with an ETA Player that a browser downloaded, into a temporary folder:  sh tests/marked_test.sh "<ETA Player.app>"
# The installed parts carry no download mark, also over marked ones; a changed app installs nothing. No root, nothing is
# started: tests/mac_install_test.sh does that. SPDX-License-Identifier: MIT
set -eu
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
app="$T/ETA Player.app" to="$T/to"
mark() { xattr -wr com.apple.quarantine "0083;00000000;Safari;" "$1"; }
inst() { DESTDIR=$to sh "$app/Contents/Resources/Install/install.sh" "$app/Contents/Resources/Install"; }
die() { echo "FAIL: $1"; exit 1; }
cp -R "$1" "$app"; mark "$app"
L=$to/Library
parts() { for f in "$L/Application Support/ETA/etad" "$L/Application Support/ETA/build" "$L/Application Support/ETA/uninstall.sh" "$L/LaunchDaemons/com.etaaudio.etad.plist" "$L/Audio/Plug-Ins/HAL/ETA.driver" "$to/usr/local/bin/eta" "$to/usr/local/bin/eta-tui"; do "$@" "$f" || return 1; done; }
mkdir -p "$L/Application Support/ETA"; echo keep > "$L/Application Support/ETA/etad.conf"
for how in "new" "over marked parts"; do
    inst || die "$how: install.sh"
    parts test -e || die "$how: a part is missing"
    ! xattr -r "$to" | grep quarantine || die "$how: an installed part carries the mark"
    codesign --verify "$L/Application Support/ETA/etad" "$L/Audio/Plug-Ins/HAL/ETA.driver" || die "$how: signature"
    echo "ok: $how"
    parts mark
done
xattr "$app" | grep -q quarantine || die "ETA Player lost its own mark"
[ "$(cat "$L/Application Support/ETA/etad.conf")" = keep ] || die "settings changed"
echo x >> "$app/Contents/Resources/Install/com.etaaudio.etad.plist"
before=$(find "$to" -type f -exec stat -f '%i %m %N' {} +)
if inst 2>/dev/null; then die "a changed app was installed"; fi
[ "$before" = "$(find "$to" -type f -exec stat -f '%i %m %N' {} +)" ] || die "a changed app touched the installed parts"
echo "marked_test: all passed"
