#!/bin/sh
# The number of a beta: packaging/beta-number.sh for each kind of tag, and the version inside the .deb that packaging/deb.sh
# makes of it, by dpkg's own order. In a copy, with a made-up make and cargo: nothing is compiled. The .deb needs dpkg.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0
is() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1: '$2', not '$3'"; fails=$((fails + 1)); fi; }
mkdir -p "$T/eta/eta-sender/linux/eta-send" "$T/eta/eta-receiver/tools/eta-tui" "$T/bin"
cp -R packaging LICENSE "$T/eta/"; cp eta-sender/linux/eta-send/50-eta.alsa.conf "$T/eta/eta-sender/linux/eta-send/"

number() {   # <what> <GITHUB_REF> <what VERSION is then> <0: accepted, 1: refused>
    echo 3.4.0 > "$T/eta/VERSION"
    rc=0; GITHUB_REF=$2 sh "$T/eta/packaging/beta-number.sh" > "$T/out" 2>&1 || rc=$?
    is "$1" "$(cat "$T/eta/VERSION") $rc" "$3 $4"
}
number "a beta's tag gives its number" refs/tags/v3.4.0-beta.2 3.4.0-beta.2 0
number "a beta of another version is refused" refs/tags/v3.5.0-beta.1 3.4.0 1
is "and it says why" "$(cat "$T/out")" "The tag v3.5.0-beta.1 is a beta of 3.5.0, but VERSION is 3.4.0"
number "nor one whose number only begins the same" refs/tags/v3.4-beta.1 3.4.0 1
number "a stable tag changes nothing" refs/tags/v3.4.0 3.4.0 0
number "nor does a branch, even one named like a beta" refs/heads/v3.4.0-beta.2 3.4.0 0
number "nor a build without a tag" "" 3.4.0 0

if command -v dpkg-deb > /dev/null; then
    printf '#!/bin/sh\n' > "$T/bin/cargo"
    cat > "$T/bin/make" <<'M'
#!/bin/sh
for a; do case $a in DESTDIR=*) mkdir -p "${a#*=}/etc/systemd/system"; : > "${a#*=}/etc/eta-rx.conf"; : > "${a#*=}/etc/systemd/system/eta-rx.service" ;; esac; done
M
    chmod +x "$T/bin/"*
    deb() {   # <VERSION>: the version inside its .deb
        echo "$1" > "$T/eta/VERSION"
        f=$(PATH="$T/bin:$PATH" sh "$T/eta/packaging/deb.sh" "$T/dist" | tail -n 1)
        [ "${f##*/}" = "eta-receiver_$1_$(dpkg --print-architecture).deb" ] || { echo "another name: ${f##*/}"; return; }   # get-eta.sh asks for this one
        dpkg-deb -f "$f" Version
    }
    b2=$(deb 3.4.0-beta.2) b10=$(deb 3.4.0-beta.10) s=$(deb 3.4.0) old=$(deb 3.3.9)
    is "the .deb of a beta" "$b2" 3.4.0~beta.2
    is "the .deb of a release" "$s" 3.4.0
    before() { if dpkg --compare-versions "$2" lt "$3"; then r=yes; else r=no; fi; is "$1" "$r" yes; }
    before "dpkg: a beta comes after the release before" "$old" "$b2"
    before "dpkg: beta 10 comes after beta 2" "$b2" "$b10"
    before "dpkg: the release comes after its betas" "$b10" "$s"
else echo "NOT TRIED: the .deb needs dpkg; GitHub's Linux runs it"; fi
[ "$fails" = 0 ] || { echo "beta_number_test: $fails failed"; exit 1; }
