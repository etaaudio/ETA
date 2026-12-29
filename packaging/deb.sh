#!/bin/sh
# Build the receiver .deb for this machine (a Raspberry Pi gives arm64):  sh packaging/deb.sh [outdir]
# Install with:  sudo apt install ./eta-receiver_<version>_<arch>.deb
# Needs: build-essential libasound2-dev libavahi-compat-libdnssd-dev (and cargo, for eta-tui).
set -eu
cd "$(dirname "$0")/.."
ver=$(cat VERSION)   # a beta, 2.7.0-beta.1, is 2.7.0~beta.1 to dpkg: older than 2.7.0
arch=$(dpkg --print-architecture)
out=$(mkdir -p "${1:-dist}" && cd "${1:-dist}" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
r="$stage/eta-receiver"

[ -x eta-receiver/tools/eta-tui/target/release/eta-tui ] || (cd eta-receiver/tools/eta-tui && cargo build --release --locked >/dev/null)
make -C linux clean all >/dev/null
make -C linux install DESTDIR="$r" >/dev/null
# The config is written by postinst (detected port and DAC), never overwritten: ship a template.
mkdir -p "$r/usr/share/doc/eta-receiver" "$r/DEBIAN"
rm "$r/etc/eta-rx.conf"   # the template is in /usr/share/eta
mkdir -p "$r/usr/lib/systemd/system"   # a package's unit; /etc/systemd/system is for local overrides
mv "$r/etc/systemd/system/eta-rx.service" "$r/usr/lib/systemd/system/"
rm -rf "$r/etc"
install -D -m 0644 eta-sender/linux/eta-send/50-eta.alsa.conf "$r/etc/alsa/conf.d/50-eta.conf"   # sender device: "eta" for ALSA apps
cp LICENSE "$r/usr/share/doc/eta-receiver/copyright"
cat > "$r/DEBIAN/control" <<CTRL
Package: eta-receiver
Version: $(echo "$ver" | sed 's/-/~/')
Architecture: $arch
Maintainer: etaaudio
Depends: libasound2t64 | libasound2, libavahi-compat-libdnssd1, avahi-daemon
Section: sound
Priority: optional
Homepage: https://github.com/etaaudio/ETA
Description: ETA (aEther Transport Audio) receiver
 Plays bit-perfect stereo from an ETA sender (Mac or Windows) to a DAC,
 over Ethernet, with the DAC's own clock setting the pace.
CTRL
install -m 0755 packaging/deb/preinst packaging/deb/postinst packaging/deb/prerm packaging/deb/postrm "$r/DEBIAN/"
dpkg-deb --root-owner-group --build "$r" "$out/eta-receiver_${ver}_$arch.deb" >/dev/null
echo "$out/eta-receiver_${ver}_$arch.deb"
