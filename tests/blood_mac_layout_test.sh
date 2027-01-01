#!/bin/sh
# The Blood Mac app layout install.sh expects, copied with DESTDIR. No Mac, no Blood build.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
src="$T/parts"
to="$T/to"
bin="$T/bin"
mkdir -p "$src/ETA.driver/Contents/MacOS" "$bin" "$to"
# install.sh clears the download mark; Linux has no xattr.
printf '#!/bin/sh\nexit 0\n' > "$bin/xattr"
chmod 755 "$bin/xattr"
PATH="$bin:$PATH"
export PATH
for f in etad eta etad.conf com.etaaudio.etad.plist uninstall.sh build ETA.driver/Contents/MacOS/ETA; do
    echo part > "$src/$f"
done
cp eta-player/mac/Installer/install.sh eta-player/mac/Installer/uninstall.sh eta-player/mac/Installer/com.etaaudio.etad.plist "$src/"
cp eta-sender/mac/Daemon/etad.conf "$src/etad.conf"
date +%s > "$src/build"
DESTDIR=$to sh eta-player/mac/Installer/install.sh "$src"
for f in \
    "$to/Library/Application Support/ETA/etad" \
    "$to/Library/Application Support/ETA/uninstall.sh" \
    "$to/Library/LaunchDaemons/com.etaaudio.etad.plist" \
    "$to/Library/Audio/Plug-Ins/HAL/ETA.driver/Contents/MacOS/ETA" \
    "$to/usr/local/bin/eta"
do
    [ -e "$f" ] || { echo "missing $f" >&2; exit 1; }
done
grep -q '/Library/Application Support/ETA/etad' "$to/Library/LaunchDaemons/com.etaaudio.etad.plist"
echo "blood_mac_layout_test: all passed"
