#!/bin/sh
# What an install, an update and a removal do to a receiver and a sender: the scripts of the .deb in the order dpkg calls
# them, and those of the Arch package, with a made-up systemctl that keeps what is on and what runs. No root, no network.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export T PATH="$T/bin:$PATH"
unset SUDO_USER
fails=0
mkdir -p "$T/bin" "$T/lib" "$T/run" "$T/on" "$T/up" "$T/etc/default" "$T/var/lib"
: > "$T/lib/migrate.sh"; : > "$T/lib/first-config.sh"; : > "$T/restarted"
printf '#!/bin/sh\n[ -e "%s/chroot" ]\n' "$T" > "$T/bin/ischroot"
for c in userdel groupdel; do printf '#!/bin/sh\n' > "$T/bin/$c"; done
cat > "$T/bin/systemctl" <<'S'
#!/bin/sh
now='' cmd=''
for a; do
    case $a in --now) now=1; continue ;; -*) continue ;; esac
    [ -n "$cmd" ] || { cmd=$a; continue; }
    u=${a%.service}
    case $cmd in
        enable) : > "$T/on/$u"; [ -z "$now" ] || : > "$T/up/$u" ;;
        disable) rm -f "$T/on/$u"; [ -z "$now" ] || rm -f "$T/up/$u" ;;
        restart) echo "$u" >> "$T/restarted"; : > "$T/up/$u" ;;
        try-restart) [ ! -e "$T/up/$u" ] || echo "$u" >> "$T/restarted" ;;
        is-enabled) [ -e "$T/on/$u" ] ;;
        *) echo "systemctl $*: not made up" >&2; exit 1 ;;
    esac || exit 1
done
S
chmod +x "$T/bin/"*
for f in packaging/deb/* packaging/arch/eta-receiver.install; do sed -e "s#/usr/lib/eta/#$T/lib/#g" -e "s#/run/#$T/run/#g" -e "s#/etc/#$T/etc/#g" -e "s#/var/lib/#$T/var/lib/#g" "$f" > "$T/${f##*/}"; done

script() { s=$1; shift; [ ! -e "$T/$s" ] || sh "$T/$s" "$@" > "$T/out" 2>&1 || { echo "FAIL: $s $*"; cat "$T/out"; exit 1; }; }
install() { script preinst install "$@"; script postinst configure "$@"; }   # [<version removed before, not purged>]
update() { script prerm upgrade 9.9.9; script preinst upgrade "$1" 9.9.9; script postrm upgrade 9.9.9; script postinst configure "$1"; }   # <from>
remove() { script prerm remove; script postrm remove; }
# shellcheck source=/dev/null
arch() { (. "$T/eta-receiver.install"; "$@") > "$T/out" 2>&1; }
sender() { systemctl disable --now eta-rx; systemctl enable --now eta-send; }   # what eta-setup sender does
none() { rm -f "$T/on/"* "$T/up/"*; }
# shellcheck disable=SC2011   # the services' names have no spaces
is() {   # <what> <services that are on> / <that run> / <that were restarted>
    have="$(ls "$T/on" | xargs) / $(ls "$T/up" | xargs) / $(xargs < "$T/restarted")"; : > "$T/restarted"
    if [ "$have" = "$2" ]; then echo "ok: $1"; else echo "FAIL: $1: on / running / restarted: $have (wanted $2)"; fails=$((fails + 1)); fi
}

install; is "first install: the receiver is on and runs" "eta-rx / eta-rx / eta-rx"
for v in 0.1.0 0.4.5 2.3.0; do update $v; is "update from $v: the receiver runs again" "eta-rx / eta-rx / eta-rx"; done
rm "$T/up/eta-rx"; update 2.3.0; is "update of a receiver that is on but stopped: it runs again" "eta-rx / eta-rx / eta-rx"
rm "$T/on/eta-rx"; update 2.3.0; is "update of a receiver started by hand: it runs again, but isn't turned on" " / eta-rx / eta-rx"
for v in 0.1.0 0.4.5 2.3.0; do sender; update $v; is "update from $v on a sender: the sender runs again, the receiver stays off" "eta-send / eta-send / eta-send"; done
sender; remove; is "removed from a sender: nothing stays on" " /  / "; none
install 2.3.0; is "installed again after a removal: like a first install" "eta-rx / eta-rx / eta-rx"
remove; is "removed from a receiver: nothing stays on" " /  / "
: > "$T/chroot"; install; is "in a chroot: on, not started" "eta-rx /  / "; rm "$T/chroot"
arch post_install; is "Arch, first install" "eta-rx / eta-rx / "
arch post_upgrade; is "Arch, update of a receiver" "eta-rx / eta-rx / eta-rx"
sender; arch post_upgrade; is "Arch, update on a sender" "eta-send / eta-send / eta-send"
arch pre_remove; is "Arch, removed from a sender: nothing stays on" " /  / "
mkdir "$T/var/lib/eta-rx" "$T/var/lib/eta-send"; touch "$T/etc/eta-rx.conf" "$T/etc/default/eta-send" "$T/etc/default/other"
# shellcheck disable=SC2038   # nor have these files
left() { have=$(cd "$T" && find etc var -name 'eta-*' -o -type f | sort | xargs)   # <what> <the settings and state that are left>
    if [ "$have" = "$2" ]; then echo "ok: $1"; else echo "FAIL: $1: left: $have (wanted $2)"; fails=$((fails + 1)); fi; }
remove; left "removed: settings and pairing are kept" "etc/default/eta-send etc/default/other etc/eta-rx.conf var/lib/eta-rx var/lib/eta-send"
script postrm purge; left "purged: nothing of the receiver or the sender is left" etc/default/other
[ "$fails" = 0 ] || { echo "deb_test: $fails failed"; exit 1; }
