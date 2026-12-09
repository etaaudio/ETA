#!/bin/sh
# Install a ETA receiver release (from packaging/linux-tarball.sh): sudo sh install.sh
# Same result as linux/setup-receiver.sh, without building. Needs the ALSA runtime (libasound2).
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo: sudo sh install.sh"; exit 1; }
cd "$(dirname "$0")"

getent group eta >/dev/null || groupadd --system eta
id eta >/dev/null 2>&1 || useradd --system --gid audio --groups eta --no-create-home --shell /usr/sbin/nologin eta

install -D -m 0755 root/usr/bin/eta-rx /usr/bin/eta-rx
install -D -m 0755 root/usr/lib/eta/eta-tune /usr/lib/eta/eta-tune
install -D -m 0755 root/usr/lib/eta/eta-hwstamp /usr/lib/eta/eta-hwstamp
install -D -m 0644 root/etc/systemd/system/eta-rx.service /etc/systemd/system/eta-rx.service
[ -e /etc/eta-rx.conf ] || install -D -m 0644 root/etc/eta-rx.conf /etc/eta-rx.conf   # keep an existing config
[ ! -e root/usr/bin/eta-tui ] || install -D -m 0755 root/usr/bin/eta-tui /usr/bin/eta-tui
systemctl daemon-reload

echo "Installed. Next:"
echo "  1. Edit /etc/eta-rx.conf: interface, alsa_device (aplay -l), mode = sleep to start"
echo "  2. sudo systemctl enable --now eta-rx"
echo "  3. eta-rx --status   (or eta-tui; add yourself to group eta: sudo usermod -aG eta \$USER)"
echo "See INSTALL.md for real-time (busy) mode."
