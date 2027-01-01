#!/bin/sh
# mac/Installer/install.sh when it breaks off: what it stopped starts again, and the next run makes up for the rest. With stand-ins for macOS's own
# commands, in a folder of its own: no root, no Mac, nothing is installed. mac_install_test.sh installs for real. SPDX-License-Identifier: MIT
set -u
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d) || exit 1
trap 'rm -rf "$T"' EXIT
fails=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: $2, not $3"; fails=$((fails + 1)); fi; }

mkdir -p "$T/bin" "$T/new/ETA.driver/Contents/MacOS" "$T/ds/Users" "$T/ds/Groups"
for f in etad eta etad.conf com.etaaudio.etad.plist uninstall.sh build ETA.driver/Contents/MacOS/ETA; do echo one > "$T/new/$f"; done
sed "s|/Library/|$T/Library/|g; s|/usr/local|$T/usr/local|g; s|/var/run|$T/var/run|g" mac/Installer/install.sh > "$T/install.sh"
S="$T/Library/Application Support/ETA"
export T S
# $T/break holds a word: the first command with that word in it fails, once.
stub() { { echo '#!/bin/sh'; echo 'if [ -s "$T/break" ] && case "${0##*/} $*" in *"$(cat "$T/break")"*) true;; *) false;; esac; then rm "$T/break"; exit 1; fi'; cat; } > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
echo 'echo 0' | stub id
for c in codesign xattr chown; do echo 'exit 0' | stub $c; done
echo 'case "$*" in *coreaudiod*) echo restarted >> "$T/log";; esac' | stub killall
stub launchctl <<'E2'
case "$1 $2" in
"print system/com.etaaudio.etad") [ -e "$T/runs" ];;
"bootout system/com.etaaudio.etad") echo stopped >> "$T/log"; [ -e "$T/runs" ] && rm "$T/runs";;
"bootstrap system") [ -s "$S/etad" ] && [ ! -e "$T/runs" ] && touch "$T/runs";;
*) false;;
esac
E2
stub dscl <<'E2'
case $2 in
-create) mkdir -p "$T/ds$3"; echo "$5" > "$T/ds$3/$4";;
-read) if [ -n "${4:-}" ]; then [ ! -e "$T/ds$3/$4" ] || echo "$4: $(cat "$T/ds$3/$4")"; else [ -d "$T/ds$3" ]; fi;;
-search) grep -lx "$5" "$T/ds$3"/*/"$4" 2>/dev/null || true;;
*) false;;
esac
E2
stub install <<E2
n=\$#
while [ \$n -gt 0 ]; do a=\$1; shift; n=\$((n - 1)); case \$a in -o|-g) shift; n=\$((n - 1));; *) set -- "\$@" "\$a";; esac; done
exec $(command -v install) "\$@"
E2
run() { : > "$T/log"; echo "${1:-}" > "$T/break"; [ -n "${1:-}" ] || rm "$T/break"; PATH="$T/bin:$PATH" sh "$T/install.sh" "$T/new" > "$T/out" 2>&1; echo $?; }
runs() { [ -e "$T/runs" ] && echo yes || echo no; }
count() { grep -c "$1" "$T/log" 2>/dev/null || true; }

check "breaks off while the user is made" "$(run 'UserShell')" 1
check "the next run installs" "$(run)" 0
check "and completes the user" "$(cat "$T/ds/Users/_eta/UserShell" "$T/ds/Users/_eta/NFSHomeDirectory" "$T/ds/Users/_eta/RealName" 2>&1 | tr '\n' ' ')" "/usr/bin/false /var/empty ETA daemon "
check "its number is the group's" "$(cat "$T/ds/Users/_eta/UniqueID")" "$(cat "$T/ds/Groups/_eta/PrimaryGroupID")"
check "a new driver restarts Core Audio" "$(count restarted)" 1
check "it runs" "$(runs)" yes

was=$(cat "$T/ds/Users/_eta/UniqueID")
check "the same again" "$(run)" 0
check "leaves Core Audio alone" "$(count restarted)" 0
check "and the user" "$(cat "$T/ds/Users/_eta/UniqueID")" "$was"

echo two > "$T/new/ETA.driver/Contents/MacOS/ETA"; echo two > "$T/new/etad"
check "breaks off once the new driver is there" "$(run 'chown -R root:wheel')" 1
check "Core Audio has the old one" "$(cat "$T/Library/Audio/Plug-Ins/HAL/ETA.driver/Contents/MacOS/ETA") $(count restarted)" "two 0"
check "the next run finds the same files" "$(run)" 0
check "but restarts Core Audio" "$(count restarted)" 1
check "a third" "$(run)" 0
check "doesn't" "$(count restarted)" 0

check "a part can't be written" "$(run 'uninstall.sh')" 1
check "the service goes on, never stopped" "$(runs) $(count stopped)" "yes 0"
check "breaks off after the service was stopped" "$(run '/Logs/ETA')" 1
check "it runs again" "$(runs)" yes
check "macOS doesn't start it" "$(run 'bootstrap')" 1
check "says so" "$(grep -c 'Restart the Mac' "$T/out")" 1
check "the next run does" "$(run) $(runs)" "0 yes"
[ "$fails" = 0 ] || exit 1
