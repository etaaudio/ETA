#!/bin/sh
# Ctrl-C in mac/eta-play.sh ends it and doesn't go on to the next song. Made-up eta, eta-send-mac and sudo: no sound, no Mac.
# SPDX-License-Identifier: MIT
set -u
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0
mkdir -p "$T/bin" "$T/mac" "$T/tmp" "$T/songs" "$T/eta-sender/linux/eta-send"; cp mac/eta-play.sh "$T/mac/"
touch "$T/songs/1.wav" "$T/songs/2.wav" "$T/3.wav"
# "kill -INT 0" goes to eta-play and all it started, as Ctrl-C does; it comes in the middle of the song
printf '#!/bin/sh\necho x >> "%s/played"; kill -INT 0; sleep 5\n' "$T" > "$T/eta-sender/linux/eta-send/eta-send-mac"
printf '#!/bin/sh\ncase $* in -*) ;; *) exec "$@" ;; esac\n' > "$T/bin/sudo"
printf '#!/bin/sh\n[ -e "%s/etad" ] || exit 1\ncase $* in status) echo "\\"playing\\": true" ;; *--stop) echo x >> "%s/stopped" ;; *) echo x >> "%s/played"; kill -INT 0 ;; esac\n' "$T" "$T" "$T" > "$T/bin/eta"
chmod +x "$T/bin/"* "$T/eta-sender/linux/eta-send/eta-send-mac"
stops() {   # <what> <what to play...>
    what=$1; shift; rm -f "$T/played"
    PATH="$T/bin:$PATH" TMPDIR="$T/tmp" ETA_IFACE=en0 timeout 20 setsid -w sh "$T/mac/eta-play.sh" "$@" < /dev/null > "$T/out" 2>&1
    n=$(grep -c x "$T/played") left=$(ls "$T/tmp")
    if [ "$n" = 1 ] && [ -z "$left" ]; then echo "ok: $what"; else echo "FAIL: $what: $n songs begun, left behind: $left"; cat "$T/out"; fails=$((fails + 1)); fi
}
stops "without etad, songs" "$T/songs/1.wav" "$T/3.wav"
stops "without etad, a folder and a song" "$T/songs" "$T/3.wav"
touch "$T/etad"
stops "with etad, a folder and a song" "$T/songs" "$T/3.wav"
[ -e "$T/stopped" ] || { echo "FAIL: etad plays on"; fails=$((fails + 1)); }
[ "$fails" = 0 ] || { echo "eta_play_test: $fails failed"; exit 1; }
