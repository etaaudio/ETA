#!/bin/sh
# get-eta.sh on fake machines, --dry-run: the suggested role, the package picked, and the stops.
# No root, no network. SPDX-License-Identifier: MIT
set -u
cd "$(dirname "$0")/.." || exit 1
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
mk() {   # mk <machine> <ID> <ID_LIKE>
    mkdir -p "$T/$1/proc/asound" "$T/$1/dt"
    : > "$T/$1/proc/asound/cards"
    printf 'ID=%s\nID_LIKE=%s\nPRETTY_NAME="%s test"\n' "$2" "$3" "$2" > "$T/$1/os"
}
card() {   # card <machine> <n> <id> <"driver - name"> [usb]
    c=$T/$1/proc/asound/card$2
    mkdir -p "$c/pcm0p"
    echo "$3" > "$c/id"
    [ "${5:-}" = usb ] && echo "20b1:3008" > "$c/usbid"
    printf '%2d [%-15s]: %s\n' "$2" "$3" "$4" >> "$T/$1/proc/asound/cards"
}
run() {   # run <machine> <uname -m> <dpkg arch> <desktop 0|1> [args]: output in $OUT
    m=$1 cpu=$2 deb=$3 dsk=$4
    shift 4
    OUT=$(ETA_PROCFS=$T/$m/proc ETA_DT=$T/$m/dt ETA_OS_RELEASE=$T/$m/os ETA_UNAME_M=$cpu ETA_DPKG_ARCH=$deb \
          ETA_DESKTOP=$dsk ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run "$@" < /dev/null 2>&1)
}
setup() {   # setup <machine> <role>: a whole run, with stand-ins in $T/bin for what it calls; what eta-setup is asked, in $OUT
    OUT=$(PATH="$T/bin:$PATH" ON=$T/$1/on ETA_CONF=$T/$1/eta-rx.conf ETA_PROCFS=$T/$1/proc ETA_DT=$T/$1/dt ETA_OS_RELEASE=$T/$1/os \
          ETA_UNAME_M=x86_64 ETA_DPKG_ARCH=amd64 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh "--$2" < /dev/null 2>&1)
}
expect() {
    if echo "$OUT" | grep -Eq "$2"; then echo "ok: $1"
    else echo "FAIL: $1 (wanted /$2/)"; echo "$OUT" | sed 's/^/    /'; fails=$((fails + 1)); fi
}

mk pi debian ""
printf 'Raspberry Pi 3 Model B Rev 1.2\000' > "$T/pi/dt/model"
card pi 0 Headphones "bcm2835_headpho - bcm2835 Headphones"
card pi 1 sndrpihifiberry "RPi-simple - snd_rpi_hifiberry_digi"
run pi aarch64 arm64 0
expect "Pi with a Digi: receiver suggested" "receiver: .*<- suggested"
expect "names the S/PDIF HAT as the reason" "a DAC is connected: snd_rpi_hifiberry_digi \(S/PDIF HAT\)"
expect "arm64 .deb" "eta-receiver_9.9.9_arm64.deb"
expect "then eta-setup receiver" "then: eta-setup receiver"
run pi aarch64 armhf 0
expect "32-bit Pi OS stopped, with the fix" "32-bit Raspberry Pi OS. ETA needs the 64-bit one"
run pi aarch64 arm64 0 --sender
expect "--sender overrides the suggestion" "then: eta-setup sender"

mk desk ubuntu debian
card desk 0 PCH "HDA-Intel - HDA Intel PCH"
run desk x86_64 amd64 1
expect "desktop without a DAC: sender suggested" "sender: .*<- suggested"
expect "amd64 .deb" "eta-receiver_9.9.9_amd64.deb"

mk al arch ""
card al 0 Modi "USB-Audio - Schiit Modi Multibit" usb
run al x86_64 "" 0
expect "USB DAC: receiver" "a DAC is connected: Schiit Modi Multibit \(USB\)"
expect "Arch package" "eta-receiver-9.9.9-1-x86_64.pkg.tar.zst"

mk gp gentoo ""
run gp aarch64 "" 0
expect "Gentoo: tarball" "eta-receiver-9.9.9-linux-aarch64.tar.gz"

run gp aarch64 "" 0 --sender
if [ -d /run/systemd/system ]; then expect "Gentoo with systemd as sender: tarball" "then: eta-setup sender"
else expect "the tarball's sender without systemd: stopped, with the reason" "needs systemd"; fi

mkdir "$T/bin"
echo 'echo 0' > "$T/bin/id"
echo 'case $* in *SHA256SUMS*) cat "$SUMS" > "$5" 2>/dev/null || exit 22 ;; *) : > "$5" ;; esac' > "$T/bin/curl"
echo "$(sha256sum < /dev/null | cut -d' ' -f1)  eta-receiver_9.9.9_amd64.deb" > "$T/sums"; export SUMS="$T/sums"
echo ': > "$ETA_CONF"' > "$T/bin/apt-get"   # the package writes a config, whatever the role
echo '[ "$1" != is-enabled ] || [ -e "$ON" ]' > "$T/bin/systemctl"
echo 'echo "eta-setup $*."' > "$T/bin/eta-setup"
for f in "$T/bin/"*; do { echo '#!/bin/sh'; cat "$f"; } > "$T/x"; cat "$T/x" > "$f"; chmod +x "$f"; done
SUMS=$T/none; setup desk receiver
expect "the release's checksums can't be had: not installed" "can't be checked.*Nothing was installed"
echo "0  another.deb" > "$T/other"; SUMS=$T/other; setup desk receiver
expect "a file without a checksum: not installed" "can't be checked.*Nothing was installed"
[ ! -e "$T/desk/eta-rx.conf" ] || { echo "FAIL: installed all the same"; fails=$((fails + 1)); rm "$T/desk/eta-rx.conf"; }
SUMS=$T/sums; setup desk receiver
expect "first install of a receiver: goes through the choices" "^eta-setup receiver --reconfigure --yes\.$"
: > "$T/desk/on"; setup desk receiver
expect "a receiver again: only checks" "^eta-setup check\.$"
rm "$T/desk/on"; setup desk receiver
expect "a sender that is to be a receiver: turned on, with the config it has" "^eta-setup receiver --yes\.$"
setup desk sender
expect "a sender" "^eta-setup sender --yes\.$"

# this machine itself, or what its message says of it, and no terminal: as from ssh with a command, or a script
OUT=$(ETA_VERSION_LATEST=9.9.9 setsid -w sh packaging/get-eta.sh --dry-run --receiver < /dev/null 2>&1)
expect "without a terminal: goes on with what it suggests" "ETA 9.9.9|^get-eta: "

OUT=$(ETA_INSTALLED=10.0.0 ETA_PROCFS=$T/desk/proc ETA_DT=$T/desk/dt ETA_OS_RELEASE=$T/desk/os ETA_UNAME_M=x86_64 ETA_DPKG_ARCH=amd64 ETA_DESKTOP=1 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run 2>&1)
expect "never downgrades without --version" "ETA 10.0.0 is installed, newer than the latest release \(9.9.9\)"
OUT=$(ETA_INSTALLED=0.1.0 ETA_PROCFS=$T/desk/proc ETA_DT=$T/desk/dt ETA_OS_RELEASE=$T/desk/os ETA_UNAME_M=x86_64 ETA_DPKG_ARCH=amd64 ETA_DESKTOP=1 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run 2>&1)
expect "says it's an update" "updating ETA 0.1.0 to 9.9.9"
# a beta, as each package writes its number (deb, Arch, Mac and tarball), is older than its release and newer than the one before
for v in 9.9.9~beta.2 9.9.9beta.2 9.9.9-beta.2; do
    beta() { OUT=$(ETA_INSTALLED=$v ETA_PROCFS=$T/desk/proc ETA_DT=$T/desk/dt ETA_OS_RELEASE=$T/desk/os ETA_UNAME_M=x86_64 ETA_DPKG_ARCH=amd64 ETA_DESKTOP=1 ETA_VERSION_LATEST=$1 sh packaging/get-eta.sh --dry-run 2>&1); }
    beta 9.9.9; expect "from $v to its release" "updating ETA 9.9.9-beta.2 to 9.9.9"
    beta 9.9.9-beta.10; expect "from $v to a later beta" "updating ETA 9.9.9-beta.2 to 9.9.9-beta.10"
    beta 9.9.8; expect "$v stays when the latest release is older" "ETA 9.9.9-beta.2 is installed, newer than the latest release"
done
run al x86_64 "" 0 --version 9.9.9-beta.2
expect "a beta's Arch package: pacman allows no - in a number" "/v9.9.9-beta.2/eta-receiver-9.9.9beta.2-1-x86_64.pkg.tar.zst"
OUT=$(ETA_UNAME_S=Darwin ETA_UNAME_M=arm64 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run 2>&1)
expect "Mac: sender, .pkg" "ETA-9.9.9-macOS.pkg"
OUT=$(ETA_UNAME_S=Darwin ETA_UNAME_M=arm64 sh packaging/get-eta.sh --dry-run --receiver 2>&1)
expect "Mac as receiver refused" "a Mac is a sender only"
OUT=$(ETA_UNAME_S=Darwin ETA_UNAME_M=x86_64 ETA_MACOS=12.7.6 sh packaging/get-eta.sh --dry-run 2>&1)
expect "macOS 12 refused" "needs macOS 13 \(Ventura\) or later, and this Mac has macOS 12.7.6"
OUT=$(ETA_UNAME_S=Darwin ETA_UNAME_M=x86_64 ETA_MACOS=13.0 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run 2>&1)
expect "macOS 13 accepted" "ETA-9.9.9-macOS-x86_64.pkg"
OUT=$(ETA_UNAME_S=Darwin ETA_UNAME_M=x86_64 ETA_VERSION_LATEST=9.9.9 sh packaging/get-eta.sh --dry-run 2>&1)
expect "Intel Mac: sender, Intel .pkg" "ETA-9.9.9-macOS-x86_64.pkg"

echo
if [ "$fails" = 0 ]; then echo "get_test: all passed"; else echo "get_test: $fails failed"; exit 1; fi
