#!/bin/sh
# The Mac's HAL plug-in: Info.plist, the library as ETA.driver/Contents/MacOS/ETA, and an ad-hoc signature.
#     driver/bundle.sh [OUT]
# Blood builds a dylib; the bundle names that file ETA, as 2.8.1's Info.plist does.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
blood=$(cd "$here/.." && pwd)
out=${1:-"$here/build/ETA.driver"}
mkdir -p "$out/Contents/MacOS"
cp "$here/Info.plist" "$out/Contents/Info.plist"
(cd "$blood" && blood build driver --emit cdylib --release -o "$out/Contents/MacOS/ETA")
codesign --force -s - "$out"
echo "$out"
