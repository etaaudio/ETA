#!/bin/sh
# Build a macOS development-install zip:  sh packaging/macos-zip.sh [outdir]
# For this Mac's chip; for the other one: ARCH=x86_64 (Intel) or ARCH=arm64 (Apple Silicon).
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
arch=${ARCH:-$( [ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] && echo arm64 || echo x86_64 )}
case $arch in arm64) rt=aarch64-apple-darwin ;; x86_64) rt=x86_64-apple-darwin ;; *) echo "ARCH must be arm64 or x86_64"; exit 1 ;; esac
name="eta-mac-$ver-$arch"
b=build/$arch
tui=tools/eta-tui/target/$rt/release/eta-tui
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
d="$stage/$name"

make -C mac ARCH="$arch" OUT="$b" >/dev/null
mkdir -p "$d/mac/build" "$d/mac/Installer" "$d/mac/Daemon"
cp -R "mac/$b/ETA.driver" "$d/mac/build/"
cp "mac/$b/etad" "mac/$b/eta" "$d/mac/build/"
cp -R "mac/$b/ETA Player.app" "$d/mac/build/"   # dev_install.sh puts it in Applications
cp mac/Installer/com.etaaudio.etad.plist "$d/mac/Installer/"
cp mac/Daemon/etad.conf "$d/mac/Daemon/"
cp mac/dev_install.sh "$d/mac/"
if [ -x "$tui" ]; then
    mkdir -p "$d/tools/eta-tui/target/release"   # where dev_install.sh looks
    cp "$tui" "$d/tools/eta-tui/target/release/"
fi
cp LICENSE docs/INSTALL.md "$d/"
cat > "$d/README.txt" <<EOF
ETA $ver for macOS ($( [ "$arch" = arm64 ] && echo "Apple Silicon" || echo Intel )), development install.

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
