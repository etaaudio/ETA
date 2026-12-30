#!/bin/sh
# get-eta.sh: install ETA on Linux or a Mac with one command, as a receiver or a sender.
#
#   curl -fsSL https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.sh | sudo sh
#
# It looks at the machine and suggests a role, with its reasons, which you confirm or change:
#   receiver  the machine with the DAC: a USB DAC, a DAC or S/PDIF HAT, usually a headless Pi
#   sender    where the music plays: a Mac, a Linux desktop, a music server feeding another box
# Then it picks the release package for this system (Mac .pkg; .deb on Raspberry Pi OS, Debian
# and Ubuntu; the Arch package on AudioLinux and Arch; the tarball elsewhere), checks its SHA-256,
# installs it and sets it up (Linux: eta-setup picks the port and DAC, starts it and checks it).
# Running it again updates ETA and keeps the config and pairing. Windows: packaging/get-eta.ps1.
#
# Options (after `sh -s --` when piped):  --receiver | --sender   skip the question
#                                         --version X   a release other than the latest
#                                         --yes         ask nothing, take the suggestions
#                                         --dry-run     say what it would do, change nothing
# Tests fake the machine with ETA_UNAME_S, ETA_UNAME_M, ETA_DPKG_ARCH, ETA_OS_RELEASE, ETA_PROCFS,
# ETA_DT, ETA_DESKTOP (1/0), ETA_VERSION_LATEST, ETA_INSTALLED and ETA_CONF. SPDX-License-Identifier: MIT
set -u

REPO=etaaudio/ETA
URL="https://raw.githubusercontent.com/$REPO/main/packaging/get-eta.sh"
PROC=${ETA_PROCFS:-/proc}
DT=${ETA_DT:-/proc/device-tree}
OS_RELEASE=${ETA_OS_RELEASE:-/etc/os-release}
CONF=${ETA_CONF:-/etc/eta-rx.conf}
FAKE=0
[ -n "${ETA_PROCFS:-}${ETA_UNAME_S:-}" ] && FAKE=1
ROLE="" VERSION="" YES=0 DRY=0 PINNED=0
while [ $# -gt 0 ]; do
    case $1 in
        --receiver|receiver) ROLE=receiver ;;
        --sender|sender) ROLE=sender ;;
        --version) VERSION=${2:-}; PINNED=1; shift ;;
        --version=*) VERSION=${1#*=}; PINNED=1 ;;
        --yes|-y) YES=1 ;;
        --dry-run) DRY=1 ;;
        -h|--help) echo "Install ETA as a receiver or sender. Options: --receiver --sender --version X --yes --dry-run"; echo "Details: $URL"; exit 0 ;;
        *) echo "get-eta: unknown option $1" >&2; exit 2 ;;
    esac
    shift
done
VERSION=${VERSION#v}

say()  { echo "  $*"; }
ok()   { echo "  ok    $*"; }
why()  { echo "        - $*"; }
stop() { echo; echo "get-eta: $*" >&2; exit 1; }

# Questions come from the terminal: piped from curl, stdin is this script.
TTY=""   # in ( ), as where there is none, sh would end here without a word
if [ "$YES" = 0 ] && [ "$FAKE" = 0 ] && ( : < /dev/tty ) 2>/dev/null; then TTY=/dev/tty; fi
ask() {   # ask <question> <default>: REPLY
    REPLY=$2
    [ -n "$TTY" ] || return 0
    printf '  %s [%s]: ' "$1" "$2" > "$TTY"
    read -r REPLY < "$TTY" || REPLY=""
    [ -n "$REPLY" ] || REPLY=$2
}

echo "ETA installer"
echo
[ "$DRY" = 1 ] || [ "$(id -u)" = 0 ] || stop "run it with sudo:
  curl -fsSL $URL | sudo sh"

# ---------------------------------------------------------------- the machine

OS=${ETA_UNAME_S:-$(uname -s)}
CPU=${ETA_UNAME_M:-$(uname -m)}
case $OS in
    Darwin)
        PLATFORM=mac
        if [ "$FAKE" = 1 ]; then v=${ETA_MACOS:-13.0}; else v=$(sw_vers -productVersion); fi
        # A shell under Rosetta says x86_64 on Apple Silicon: ask the kernel.
        [ "$FAKE" = 1 ] || [ "$(sysctl -n sysctl.proc_translated 2>/dev/null)" != 1 ] || CPU=arm64
        ok "Mac, macOS $v ($CPU)"
        # ETA is built for macOS 13 and later: older, it would install but never start
        major=${v%%.*}
        case $major in *[!0-9]*|'') ;; *)
            [ "$major" -ge 13 ] || stop "ETA needs macOS 13 (Ventura) or later, and this Mac has macOS $v.
  Update it in System Preferences > Software Update if it offers macOS 13 or later; Intel Macs from
  before about 2017 can't go past macOS 12, and can't run ETA as a sender." ;;
        esac
        case $CPU in
            arm64) MACPKG="" ;;
            x86_64) MACPKG=-x86_64; say "note  Intel Macs are in beta: tell us how it goes (github.com/$REPO/issues)" ;;
            *) stop "no ETA package for a $CPU Mac (there are Apple Silicon and Intel ones)." ;;
        esac ;;
    Linux) PLATFORM=linux ;;
    *) stop "this installer is for Linux and Macs. Windows: in an administrator PowerShell, irm https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.ps1 | iex" ;;
esac

if [ "$PLATFORM" = linux ]; then
    MODEL=""
    [ -r "$DT/model" ] && MODEL=$(tr -d '\000' < "$DT/model")
    USERLAND=${ETA_DPKG_ARCH:-}
    [ -n "$USERLAND" ] || ! command -v dpkg >/dev/null 2>&1 || USERLAND=$(dpkg --print-architecture)
    ID="" LIKE="" PRETTY=""
    if [ -r "$OS_RELEASE" ]; then
        ID=$(sed -n 's/^ID=//p' "$OS_RELEASE" | tr -d '"')
        LIKE=$(sed -n 's/^ID_LIKE=//p' "$OS_RELEASE" | tr -d '"')
        PRETTY=$(sed -n 's/^PRETTY_NAME=//p' "$OS_RELEASE" | tr -d '"')
    fi
    ok "${MODEL:-$CPU PC}, ${PRETTY:-Linux} ($CPU${USERLAND:+, packages $USERLAND})"

    # Chromebook Linux and WSL can't reach the network ETA runs on.
    if [ "$FAKE" = 0 ] && [ -d /opt/google/cros-containers ]; then
        stop "this is Linux on a Chromebook (Crostini). Its Linux sits on a private network behind ChromeOS,
which ETA's packets don't leave, and it can't load the sender's sound driver, so it can be
neither a receiver nor a sender. See docs/HARDWARE.md."
    fi
    grep -qi microsoft "$PROC/sys/kernel/osrelease" 2>/dev/null && stop "this is WSL: its network is private behind Windows. Use the Windows sender instead."

    # 64-bit only. 32-bit Raspberry Pi OS often runs a 64-bit kernel (uname aarch64) under an armhf
    # userland, so the package architecture decides.
    case $USERLAND in
        armhf|armel|i386)
            case $MODEL in
                *"Pi 3"*|*"Pi 4"*|*"Pi 5"*|*"Zero 2"*|*"Compute Module 3"*|*"Compute Module 4"*|*"Compute Module 5"*)
                    stop "this is 32-bit Raspberry Pi OS. ETA needs the 64-bit one, which this $MODEL runs.
  Reflash the card with Raspberry Pi Imager: Raspberry Pi OS Lite (64-bit), then run this again." ;;
                *"Raspberry Pi"*) stop "ETA needs a 64-bit system, and this $MODEL is 32-bit only. A Pi 3, 4, 5 or Zero 2 W works." ;;
                *) stop "ETA needs a 64-bit system ($USERLAND packages here). Install the 64-bit version of your OS." ;;
            esac ;;
    esac
    case $CPU in
        aarch64|arm64) ARCH=aarch64 DEBARCH=arm64 ;;
        x86_64|amd64) ARCH=x86_64 DEBARCH=amd64 ;;
        *) stop "no ETA package for $CPU (there are 64-bit ARM and x86 ones)." ;;
    esac
    if [ "$FAKE" = 0 ] && ldd --version 2>&1 | grep -qi musl; then stop "this system uses musl (Alpine?): the packages need glibc."; fi
fi

# ---------------------------------------------------------------- the role

# Linux: score the evidence for each role and say why.
suggest_role() {
    rx=0 tx=0 RX_WHY="" TX_WHY=""
    add_rx() { rx=$((rx + $1)); RX_WHY="$RX_WHY|$2"; }
    add_tx() { tx=$((tx + $1)); TX_WHY="$TX_WHY|$2"; }
    dac=""
    for c in "$PROC"/asound/card[0-9]*; do
        [ -d "$c" ] || continue
        ls -d "$c"/pcm*p >/dev/null 2>&1 || continue      # plays
        cid=$(cat "$c/id" 2>/dev/null)
        line=$(sed -n "s/^ *${c##*card} \[[^]]*\]: *//p" "$PROC/asound/cards" 2>/dev/null | head -n 1)
        all=$(printf '%s %s' "$cid" "$line" | tr '[:upper:]' '[:lower:]')
        case $all in *loopback*) continue ;; esac
        if [ -e "$c/usbid" ]; then dac="${line#* - } (USB)"; break; fi
        case $all in
            *digi*|*spdif*|*wm8804*) dac="${line#* - } (S/PDIF HAT)"; break ;;
            *hifiberry*|*iqaudio*|*allo*|*justboom*|*innomaker*|*snd_rpi*|*i2s*) dac="${line#* - } (DAC HAT)"; break ;;
        esac
    done
    [ -n "$dac" ] && add_rx 3 "a DAC is connected: $dac"
    [ -r "$DT/hat/product" ] && [ -z "$dac" ] && add_rx 2 "a HAT is fitted ($(tr -d '\000' < "$DT/hat/product"))"
    case $MODEL in *"Raspberry Pi"*) add_rx 1 "it's a Raspberry Pi, the usual receiver" ;; esac
    if [ "$FAKE" = 0 ]; then
        command -v systemctl >/dev/null 2>&1 && systemctl is-enabled --quiet eta-rx 2>/dev/null && add_rx 5 "the receiver is already set up here"
        command -v systemctl >/dev/null 2>&1 && systemctl is-enabled --quiet eta-send 2>/dev/null && add_tx 5 "the sender is already set up here"
    fi
    desktop=${ETA_DESKTOP:-}
    if [ -z "$desktop" ]; then
        desktop=0
        if command -v systemctl >/dev/null 2>&1 && [ "$(systemctl get-default 2>/dev/null)" = graphical.target ]; then desktop=1; fi
        pgrep -x pipewire >/dev/null 2>&1 || pgrep -x pulseaudio >/dev/null 2>&1 && desktop=1
    fi
    if [ "$desktop" = 1 ]; then add_tx 2 "it has a desktop, where apps play"
    else add_rx 1 "it runs headless (no desktop)"; fi
    for s in mpd squeezelite roonbridge RoonBridge hqplayerd navidrome; do
        if [ "$FAKE" = 0 ] && command -v "$s" >/dev/null 2>&1 && [ -z "$dac" ]; then add_tx 2 "music software ($s) and no DAC of its own"; break; fi
    done
    [ -z "$dac" ] && add_tx 1 "no DAC connected (only built-in or HDMI sound)"
    if [ "$rx" -ge "$tx" ]; then SUGGEST=receiver; else SUGGEST=sender; fi
}

if [ "$PLATFORM" = mac ]; then
    [ "$ROLE" != receiver ] || stop "a Mac is a sender only; the receiver runs on Linux (a Raspberry Pi, for example)."
    ROLE=sender
    ok "role: sender (a Mac sends; the receiver is the Linux box with the DAC)"
elif [ -z "$ROLE" ]; then
    suggest_role
    echo
    echo "  Which is this machine?"
    echo "    receiver: has the DAC, plays what a sender sends$( [ "$SUGGEST" = receiver ] && echo "   <- suggested")"
    echo "$RX_WHY" | tr '|' '\n' | sed '/^$/d' | while read -r w; do why "$w"; done
    echo "    sender:   apps play here, the sound goes to a receiver$( [ "$SUGGEST" = sender ] && echo "   <- suggested")"
    echo "$TX_WHY" | tr '|' '\n' | sed '/^$/d' | while read -r w; do why "$w"; done
    ask "receiver or sender?" "$SUGGEST"
    case $REPLY in r*|R*) ROLE=receiver ;; s*|S*) ROLE=sender ;; *) stop "answer receiver or sender" ;; esac
    ok "role: $ROLE"
else
    ok "role: $ROLE"
fi

# ---------------------------------------------------------------- the package

if [ "$PLATFORM" = mac ]; then KIND=pkg
else
    case " $ID $LIKE " in
        *" debian "*|*" ubuntu "*|*" raspbian "*) KIND=deb ;;
        *" arch "*|*" archarm "*) KIND=arch ;;
        *) if command -v apt-get >/dev/null 2>&1; then KIND=deb
           elif command -v pacman >/dev/null 2>&1; then KIND=arch
           else KIND=tarball; fi ;;
    esac
    [ "$ID" = gentoo ] && KIND=tarball   # the ebuild compiles; the tarball doesn't have to
    [ "$KIND:$ROLE" != tarball:sender ] || [ -d /run/systemd/system ] || stop "ETA's Linux sender needs systemd, which this system doesn't run. It can be a receiver (--receiver)."
fi

fetch() {   # fetch <url> <file>
    if command -v curl >/dev/null 2>&1; then curl -fsSL --retry 3 -o "$2" "$1"
    elif command -v wget >/dev/null 2>&1; then wget -q -O "$2" "$1"
    else stop "needs curl or wget"; fi
}

if [ -z "$VERSION" ]; then
    if [ -n "${ETA_VERSION_LATEST:-}" ]; then VERSION=$ETA_VERSION_LATEST
    else
        j=$(mktemp)
        fetch "https://api.github.com/repos/$REPO/releases/latest" "$j" || stop "couldn't reach GitHub to find the latest release. Is this machine online?"
        VERSION=$(sed -n 's/.*"tag_name": *"v\{0,1\}\([^"]*\)".*/\1/p' "$j" | head -n 1)
        rm -f "$j"
        [ -n "$VERSION" ] || stop "couldn't read the latest release from GitHub; try --version <x.y.z>"
    fi
fi
case $KIND in
    pkg) ASSET="ETA-$VERSION-macOS$MACPKG.pkg" ;;
    deb) ASSET="eta-receiver_${VERSION}_$DEBARCH.deb" ;;
    arch) ASSET="eta-receiver-$(echo "$VERSION" | tr -d -)-1-$ARCH.pkg.tar.$( [ "$ARCH" = aarch64 ] && echo xz || echo zst )" ;;
    tarball) ASSET="eta-receiver-${VERSION}-linux-$ARCH.tar.gz" ;;
esac
BASE="https://github.com/$REPO/releases/download/v$VERSION"
case $KIND in
    pkg) what="the Mac package (plug-in, daemon, eta command, ETA Player)" ;;
    *) what="the Linux package ($KIND; it holds the receiver and the sender)" ;;
esac
ok "ETA $VERSION: $what"

# What's installed now, so an older release never replaces a newer one by accident.
installed_version() {
    [ "$FAKE" = 0 ] || { echo "${ETA_INSTALLED:-}"; return; }
    case $KIND in
        pkg) pkgutil --pkg-info com.etaaudio.pkg 2>/dev/null | sed -n 's/^version: //p' ;;
        deb) dpkg-query -W -f '${Version}' eta-receiver 2>/dev/null ;;
        arch) pacman -Q eta-receiver 2>/dev/null | awk '{ sub(/-[0-9]+$/, "", $2); print $2 }' ;;
        tarball) cat /usr/share/eta/VERSION 2>/dev/null || { [ -x /usr/bin/eta-rx ] && echo unknown; } ;;   # unknown: up to 2.3.0
    esac
}
older() {   # older <a> <b>: true when version a is lower than b
    [ "$1" != "$2" ] && [ "$(printf '%s\n%s\n' "$1" "$2" | sed 's/-/~/' | sort -V | head -n 1)" = "$(echo "$1" | sed 's/-/~/')" ]   # ~: a beta before its release
}
HAVE=$(installed_version | sed 's/[-~]\{0,1\}beta/-beta/')   # a beta: 2.8.0~beta.1 in a .deb, 2.8.0beta.1 on Arch
if [ -n "$HAVE" ] && [ "$HAVE" != unknown ]; then
    if [ "$HAVE" = "$VERSION" ]; then ok "ETA $HAVE is installed already: installing it again"
    elif older "$VERSION" "$HAVE"; then
        # Mac packages before 1.1.0 leave a newer ETA Player in place, and with it the newer parts.
        if [ "$PINNED" = 1 ] && [ "$KIND" = pkg ] && [ "$FAKE" = 0 ] && [ -e "/Applications/ETA Player.app" ]; then
            stop "to go back to $VERSION, first move ETA Player from Applications to the Trash, then run this again.
  Pairing and settings stay."
        elif [ "$PINNED" = 1 ]; then say "note  going from ETA $HAVE back to $VERSION, as asked"
        else stop "ETA $HAVE is installed, newer than the latest release ($VERSION). Nothing changed.
  To go back to $VERSION anyway: add --version $VERSION"; fi
    else ok "updating ETA $HAVE to $VERSION"; fi
fi

BEFORE=0
[ -e "$CONF" ] && BEFORE=1
# The packages write the receiver's config on a sender too: it doesn't say that the receiver is on.
receiver_on() { ! command -v systemctl >/dev/null 2>&1 || systemctl is-enabled --quiet eta-rx 2>/dev/null; }
if [ "$DRY" = 1 ]; then
    echo
    say "plan: download $BASE/$ASSET"
    case $PLATFORM:$ROLE in
        mac:*) say "plan: install it with installer(8) (Core Audio restarts if the ETA driver changed), then: eta status" ;;
        *:receiver) say "plan: install it, then: eta-setup receiver$( [ "$BEFORE" = 1 ] && { receiver_on && echo " (config kept: check only)" || echo " (config kept)"; })" ;;
        *:sender) say "plan: install it, then: eta-setup sender" ;;
    esac
    exit 0
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
echo
say "downloading $ASSET ..."
fetch "$BASE/$ASSET" "$TMP/$ASSET" || stop "download failed: $BASE/$ASSET
  (does release v$VERSION have a package for this machine? https://github.com/$REPO/releases)"
SHA="sha256sum"
command -v sha256sum >/dev/null 2>&1 || SHA="shasum -a 256"
fetch "$BASE/SHA256SUMS" "$TMP/SHA256SUMS" || stop "couldn't get the SHA256SUMS of release v$VERSION, so the download can't be checked. Nothing was installed."
want=$(grep " \*\{0,1\}$ASSET\$" "$TMP/SHA256SUMS" | cut -d' ' -f1)
[ -n "$want" ] || stop "the SHA256SUMS of release v$VERSION has no line for $ASSET, so it can't be checked. Nothing was installed."
have=$($SHA "$TMP/$ASSET" | cut -d' ' -f1)
[ "$want" = "$have" ] || stop "the download's SHA-256 doesn't match the release's SHA256SUMS: not installing it."
ok "SHA-256 matches the release's SHA256SUMS"

# ---------------------------------------------------------------- install and set up

echo
say "installing ..."
case $KIND in
    pkg)
        installer -pkg "$TMP/$ASSET" -target / > "$TMP/install.log" 2>&1 || { tail -n 20 "$TMP/install.log"; stop "the Mac installer failed (above)."; }
        ok "installed (if the ETA driver changed, Core Audio restarted and sound cut out for a moment)"
        echo
        sleep 3
        /usr/local/bin/eta status 2>&1 | sed 's/^/  /' || true
        echo
        say "Next: System Settings > Sound > Output > \"ETA\" (it appears once the receiver"
        say "answers), and play. Watch it with: eta-tui. Remove: sudo sh \"/Library/Application Support/ETA/uninstall.sh\""
        exit 0 ;;
    deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq >/dev/null 2>&1 || say "note  apt-get update failed; trying with the package lists it has"
        apt-get install -y -qq --allow-downgrades "$TMP/$ASSET" > "$TMP/install.log" 2>&1 || { tail -n 20 "$TMP/install.log"; stop "apt couldn't install $ASSET (above)."; } ;;
    arch)
        pacman -U --noconfirm "$TMP/$ASSET" > "$TMP/install.log" 2>&1 || { tail -n 20 "$TMP/install.log"; stop "pacman couldn't install $ASSET (above)."; } ;;
    tarball)
        { mkdir "$TMP/x" && tar -xzf "$TMP/$ASSET" -C "$TMP/x"; } || stop "couldn't unpack $ASSET"
        sh "$TMP"/x/*/install.sh < /dev/null > "$TMP/install.log" 2>&1 || { tail -n 20 "$TMP/install.log"; stop "the installer in $ASSET failed (above)."; } ;;
esac
ok "installed"
echo
if ! command -v eta-setup >/dev/null 2>&1; then
    # Releases before eta-setup: the package wrote a config and started the receiver.
    if [ "$ROLE" = sender ]; then
        say "this release has no eta-setup yet. To send: sudo cp /usr/share/eta/eta-send.default /etc/default/eta-send,"
        say "set ETA_IFACE there, then: sudo systemctl disable --now eta-rx && sudo systemctl enable --now eta-send"
    else
        say "this release has no eta-setup yet: the receiver was set up from the wired port and first USB DAC."
        say "Check it with: eta-rx --status   Change it in /etc/eta-rx.conf, then: sudo systemctl restart eta-rx"
    fi
    exit 0
fi
IN=${TTY:-/dev/null}
ARGS=""
[ -n "$TTY" ] || ARGS="--yes"
if [ "$ROLE" = sender ]; then
    # shellcheck disable=SC2086
    eta-setup sender $ARGS < "$IN"
elif [ "$BEFORE" = 1 ] && ! receiver_on; then
    # shellcheck disable=SC2086
    eta-setup receiver $ARGS < "$IN"   # keeps the config, unless told otherwise, and turns the receiver on
elif [ "$BEFORE" = 1 ]; then
    say "kept /etc/eta-rx.conf and the pairing from before. To redo the port and DAC: sudo eta-setup --reconfigure"
    echo
    eta-setup check
else
    # The package wrote a first config without asking; go through the choices now (same defaults).
    # shellcheck disable=SC2086
    eta-setup receiver --reconfigure $ARGS < "$IN"
fi
