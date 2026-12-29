#!/bin/bash
# The pictures of ETA Player for the README: mac.sh <eta-player, built> <eta-receiver, with eta-tui built> <folder for the pictures>
# The real app, with the made-up library of library.py and the pretend etad of etad.py. Nothing plays. It writes into this account's settings
# and library, so it only runs on a Mac of GitHub's: .github/workflows/pictures.yml. SPDX-License-Identifier: MIT
set -euo pipefail
[ "${RUNNER_ENVIRONMENT:-}" = github-hosted ] || { echo "only on a Mac of GitHub's: it replaces the library of this account" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd) player=$(cd "$1" && pwd) tui=$(cd "$2/tools/eta-tui" && pwd) out=$3 work=$(mktemp -d) id=com.etaaudio.player
mkdir -p "$out"; out=$(cd "$out" && pwd)
trap 'jobs -p | xargs kill 2>/dev/null || true' EXIT

swiftc -O "$here/../../.claude/skills/verify-eta/scripts/ax-ctl.swift" -o "$work/ax"
swiftc -O "$here/hand.swift" -o "$work/hand"
clang -fobjc-arc -fmodules -Wno-objc-property-no-attribute -undefined dynamic_lookup "$here/screen.m" -o "$work/screen"
"$work/screen" > "$work/screen.txt" & sleep 6; cat "$work/screen.txt"

front=$(python3 "$here/library.py" "$work/Music")
song="01 North Window.flac"
sudo mkdir -p /var/run/eta; sudo chown "$(id -u)" /var/run/eta
python3 "$here/etad.py" /var/run/eta/etad.sock "$song" "$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$front/$song")" &

app="$work/ETA Player.app"; cp -R "$player/mac/build/ETA Player.app" "$app"; rm -rf "$app/Contents/Resources/Install"   # without its parts it doesn't ask to install them
codesign --force --sign - "$app"
index="$HOME/Library/Application Support/ETA Library"; mkdir -p "$index"
python3 -c 'import json, os, sys; json.dump({"folders": [os.path.realpath(sys.argv[1])], "songs": {}, "looks": {}}, open(sys.argv[2], "w"))' "$work/Music" "$index/index.json"
osascript -e 'tell application "System Events" to tell appearance preferences to set dark mode to true' || defaults write -g AppleInterfaceStyle Dark
defaults write -g AppleShowScrollBars -string WhenScrolling
defaults write $id libraryOrder Tempo; defaults write $id showsLibrary -bool true
defaults write $id playlist -array "$(python3 -c 'import os, sys; print(os.path.realpath(sys.argv[1]))' "$front")"

start() { "$app/Contents/MacOS/ETA Player" > "$work/app.log" 2>&1 & pid=$!; for _ in $(seq 40); do "$work/ax" windows $pid | grep -q '"id"' && break; sleep .5; done; sleep "$1"; }
failed=""
try() { "$@" || { echo "failed: $*"; failed="$failed $1"; }; sleep 2; }   # goes on: a Mac in the cloud is slow to come, so one run tells everything
click() { try "$work/ax" click $pid "$@"; }
tree() { "$work/ax" tree $pid > "$out/tree-$1.txt" || true; }
shot() { tree "$1"; "$work/hand" $pid front; sleep 1; screencapture -x -o -l "$("$work/ax" windows $pid | python3 -c 'import json, sys; print(max(json.load(sys.stdin), key=lambda w: w.get("width", 0))["id"])')" "$out/$1.png"; echo "$1 $(sips -g pixelWidth -g pixelHeight "$out/$1.png" | awk '/pixel/ {print $2}' | xargs)"; }

start 1   # it looks through the folder 15 s after the start
for _ in $(seq 60); do sleep 2; [ "$(python3 -c 'import json, sys; d = json.load(open(sys.argv[1])); print(len(d["lookID"]) if d.get("whole") else 0)' "$index/library.json" 2>/dev/null)" = 20 ] && break; done
screencapture -x "$out/screen.png"
osascript -e 'tell application "System Events" to set visible of (every process whose name is not "ETA Player") to false' || true
kill -TERM $pid; wait $pid 2>/dev/null || true
start 6
shot eta-library
click Search
try "$work/ax" set-value $pid "Songs, artists, colors…" "color:"
try "$work/hand" $pid wheel 88   # blue
shot eta-search
try "$work/ax" key $pid escape
"$work/ax" click $pid "Clear Search" || true
click Playlist
try "$work/hand" $pid receiver
shot eta-player
click "Details for Experts"
shot eta-experts

python3 "$tui/mock_status.py" --role sender "$work/etad.sock" & sleep 1
"$tui/target/release/eta-tui" --socket "$work/etad.sock" --once --wait 32 --svg "$out/tui-sender.svg"
"$tui/target/release/eta-tui" --socket "$work/etad.sock" --once-picker --wait 18 --svg "$out/tui-picker.svg"
[ -z "$failed" ]
