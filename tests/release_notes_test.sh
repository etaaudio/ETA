#!/bin/sh
# packaging/release-notes.sh: the commands in a release's text install that release. They are taken from the text and run,
# the Linux one with get-eta.sh --dry-run and, where there is PowerShell, the Windows one with made-up downloads. No network.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0
ok() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1: '$2', not '$3'"; fails=$((fails + 1)); fi; }
mkdir -p "$T/bin" "$T/proc" "$T/dt"; printf 'ID=debian\n' > "$T/os"
printf '#!/bin/sh\ncat packaging/get-eta.sh\n' > "$T/bin/curl"
# sudo sh [-s -- <arguments>]: the same, but it only says what it would do
printf '#!/bin/sh\nshift; [ $# = 0 ] || shift 2\nexec sh -s -- --dry-run --receiver "$@"\n' > "$T/bin/sudo"
chmod +x "$T/bin/"*
linux() {   # <notes>: the file its command would download, if the latest stable release is 1.9.0
    c=$(grep -o 'curl -fsSL [^`]*' "$1" | head -n 1)
    PATH="$T/bin:$PATH" ETA_PROCFS="$T/proc" ETA_DT="$T/dt" ETA_OS_RELEASE="$T/os" ETA_UNAME_M=x86_64 ETA_DPKG_ARCH=amd64 ETA_DESKTOP=0 ETA_VERSION_LATEST=1.9.0 \
        sh -c "$c" 2>&1 < /dev/null | sed -n 's/.*plan: download .*\/download\///p'
}
sh packaging/release-notes.sh 2.0.0-beta.3 > "$T/beta"
sh packaging/release-notes.sh 1.9.0 > "$T/stable"
ok "a beta's Linux command installs the beta" "$(linux "$T/beta")" v2.0.0-beta.3/eta-receiver_2.0.0-beta.3_amd64.deb
ok "a stable release's installs the latest" "$(linux "$T/stable")" v1.9.0/eta-receiver_1.9.0_amd64.deb
if command -v pwsh > /dev/null; then
    windows() {   # <notes>: the version get-eta.ps1 would be given
        c=$(grep -o "\(\$env:ETA_VERSION = '[^']*'; \)\{0,1\}irm [^\`]*" "$1" | head -n 1)
        pwsh -NoProfile -Command "Remove-Item -Force Alias:irm; function irm { 'Write-Output \"\$env:ETA_VERSION.\"' }; $c"
    }
    ok "a beta's Windows command installs the beta" "$(windows "$T/beta")" 2.0.0-beta.3.
    ok "a stable release's installs the latest" "$(windows "$T/stable")" .
else echo "NOT TRIED: the Windows command needs PowerShell; GitHub runs it"; fi
ok "a beta names no file of another version" "$(grep -oE '(ETA-|eta-receiver_)[0-9][^-_]*(-beta\.[0-9]+)?' "$T/beta" | sed 's/^[^0-9]*//' | sort -u)" 2.0.0-beta.3
v=$(sed -n 's/^## \[\([0-9][^]]*-[^]]*\)\].*/\1/p' CHANGELOG.md | head -n 1)
sh packaging/release-notes.sh "$v" > "$T/real"
ok "a beta's text begins with its part of the changelog" "$(head -n 1 "$T/real")" "$(awk -v h="## [$v]" 'f && NF { print; exit } index($0, h) == 1 { f = 1 }' CHANGELOG.md)"
ok "and has no other version's" "$(grep -c '^## \[' "$T/real" || true)" 0
ok "what is missing comes first" "$(sh packaging/release-notes.sh 2.0.0-beta.3 " Mac;" | sed -n 1p)" "MISSING, build and attach before publishing, then sh packaging/release-sums.sh v2.0.0-beta.3: Mac;"
[ "$fails" = 0 ] || { echo "release_notes_test: $fails failed"; exit 1; }
