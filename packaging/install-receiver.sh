#!/bin/sh
# Install an ETA receiver release tarball (packaging/linux-tarball.sh) on any glibc Linux:
# Raspberry Pi OS, AudioLinux (Arch), GentooPlayer (Gentoo), others. systemd or OpenRC.
#   sudo sh install.sh            install or update (keeps /etc/eta-rx.conf and the pairing)
#   sudo sh install.sh --remove   stop it and remove the programs (keeps config and pairing)
# Needs the ALSA library (alsa-lib / libasound2). For network announcements: Avahi with its
# dns_sd compatibility library (libdns_sd.so.1); without it everything else works. SPDX-License-Identifier: MIT
set -eu
[ "$(id -u)" = 0 ] || { echo "run with sudo: sudo sh install.sh"; exit 1; }
cd "$(dirname "$0")"
if [ -d /run/systemd/system ]; then init=systemd
elif command -v openrc-run >/dev/null 2>&1 || [ -x /sbin/openrc-run ]; then init=openrc
else init=none; fi

if [ "${1:-}" = "--remove" ]; then
    case $init in
        systemd) systemctl disable --now eta-rx 2>/dev/null || true; rm -f /etc/systemd/system/eta-rx.service; systemctl daemon-reload ;;
        openrc) rc-service eta-rx stop 2>/dev/null || true; rc-update del eta-rx default 2>/dev/null || true; rm -f /etc/init.d/eta-rx ;;
    esac
    rm -f /usr/bin/eta-rx /usr/bin/eta-tui
    rm -rf /usr/lib/eta /usr/share/eta
    echo "removed eta-rx (kept /etc/eta-rx.conf and /var/lib/eta-rx)"
    exit 0
fi

ldconfig -p 2>/dev/null | grep -q libasound.so.2 || echo "warning: the ALSA library (libasound.so.2) seems missing: install alsa-lib / libasound2"
case $init in
    systemd) systemctl stop eta-rx 2>/dev/null || true ;;
    openrc) rc-service eta-rx stop 2>/dev/null || true ;;
esac
install -D -m 0755 root/usr/bin/eta-rx /usr/bin/eta-rx
[ ! -e root/usr/bin/eta-tui ] || install -D -m 0755 root/usr/bin/eta-tui /usr/bin/eta-tui
for f in eta-tune eta-hwstamp migrate.sh first-config.sh; do install -D -m 0755 root/usr/lib/eta/$f /usr/lib/eta/$f; done
install -D -m 0644 root/usr/share/eta/eta-rx.conf /usr/share/eta/eta-rx.conf
install -D -m 0755 root/usr/share/eta/eta-rx.openrc /usr/share/eta/eta-rx.openrc
sh /usr/lib/eta/migrate.sh        # the eta user and group; moves a pre-rename install over
sh /usr/lib/eta/first-config.sh   # /etc/eta-rx.conf, if there is none
U=${SUDO_USER:-}
if [ -n "$U" ] && [ "$U" != root ]; then usermod -aG eta "$U" && echo "added $U to group eta (log in again for eta-tui)"; fi

case $init in
    systemd)
        install -D -m 0644 root/etc/systemd/system/eta-rx.service /etc/systemd/system/eta-rx.service
        systemctl daemon-reload
        systemctl enable eta-rx >/dev/null 2>&1
        systemctl restart eta-rx ;;
    openrc)
        install -D -m 0755 /usr/share/eta/eta-rx.openrc /etc/init.d/eta-rx
        rc-update add eta-rx default >/dev/null
        rc-service eta-rx restart ;;
    none)
        echo "no systemd or OpenRC found: start it yourself with: eta-rx --foreground (as root, or with CAP_NET_RAW)" ;;
esac
echo "eta-receiver installed ($init). Watch it with eta-tui, or: eta-rx --status"
