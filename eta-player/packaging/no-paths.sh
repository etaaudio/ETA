#!/bin/sh
# Fails if a file in the app names a folder of the computer that built it, and with it its user:  sh packaging/no-paths.sh <app>
# Called by macos-app.sh, so no installer is made of such an app. SPDX-License-Identifier: MIT
set -eu
app=${1:?usage: sh packaging/no-paths.sh <app>}
[ -d "$app" ] || { echo "no such app: $app" >&2; exit 1; }
here=$(cd "$(dirname "$0")/.." && pwd)
f=$(LC_ALL=C grep -rlaF -e "$here/" -e "$(cd "$here" && pwd -P)/" -e "${HOME:-$here}/" "$app") || [ $? = 1 ] || { echo "couldn't read all of $app" >&2; exit 1; }
[ -z "$f" ] || { echo "names a folder of this computer, so this isn't fit for others:" >&2; echo "$f" >&2; exit 1; }
