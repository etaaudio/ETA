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
if [ -n "${BLOOD_TARGET:-}" ]; then
    (cd "$blood" && blood build driver --emit cdylib --release --target "$BLOOD_TARGET" -o "$out/Contents/MacOS/ETA")
else
    (cd "$blood" && blood build driver --emit cdylib --release -o "$out/Contents/MacOS/ETA")
fi
# The package signs again with ETA's key when that key is there; otherwise this ad-hoc signature stays.
if [ -n "${ETA_SIGN_DRIVER:-}" ]; then
    sh "$here/../../eta-player/packaging/mac-sign.sh" "$out"
else
    codesign --force -s - "$out"
fi
echo "$out"
