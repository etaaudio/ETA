#!/bin/sh
# Build a macOS development-install zip (Apple Silicon):  sh packaging/macos-zip.sh [outdir]
# Contents keep the repo layout that mac/dev_install.sh expects, so after unzipping:
#   xattr -dr com.apple.quarantine <folder> && sudo sh <folder>/mac/dev_install.sh
# Builds are ad-hoc signed: fine for your own Mac, not for distribution.
# TODO(release): a notarized installer needs an Apple Developer ID (design item 53):
#   codesign --force --timestamp --options runtime --sign "$ETA_APP_ID" on the driver bundle, eta, etad
#   (never --deep); pkgbuild --root ... --scripts mac/Installer --identifier com.etaaudio.pkg;
#   productbuild --sign "$ETA_INSTALLER_ID"; xcrun notarytool submit --wait; xcrun stapler staple.
set -eu
cd "$(dirname "$0")/.."
ver=$(cat VERSION)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
name="eta-mac-$ver-arm64"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
d="$stage/$name"

make -C mac >/dev/null
mkdir -p "$d/mac/build" "$d/mac/Installer" "$d/mac/Daemon"
cp -R mac/build/ETA.driver "$d/mac/build/"
cp mac/build/etad mac/build/eta "$d/mac/build/"
cp mac/Installer/com.etaaudio.etad.plist "$d/mac/Installer/"
cp mac/Daemon/etad.conf "$d/mac/Daemon/"
cp mac/dev_install.sh "$d/mac/"
if [ -x tools/eta-tui/target/release/eta-tui ]; then
    mkdir -p "$d/tools/eta-tui/target/release"
    cp tools/eta-tui/target/release/eta-tui "$d/tools/eta-tui/target/release/"
fi
cp LICENSE docs/INSTALL.md "$d/"
cat > "$d/README.txt" <<EOF
ETA $ver for macOS (Apple Silicon), development install.

  xattr -dr com.apple.quarantine "$name"
  sudo sh "$name/mac/dev_install.sh"        (restarts Core Audio)
  eta status

Then choose "ETA: <your DAC>" in System Settings > Sound > Output.
Remove: sudo sh "$name/mac/dev_install.sh" --remove
Ad-hoc signed: for your own Mac only. See INSTALL.md.
EOF
rm -f "$out/$name.zip"
(cd "$stage" && ditto -c -k --keepParent "$name" "$out/$name.zip")   # ditto keeps bundles and signatures intact
echo "$out/$name.zip"
