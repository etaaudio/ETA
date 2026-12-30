#!/bin/sh
# ETA's signing key on a Mac, for one job, from this repository's secrets, where eta-player's packaging/mac-sign.sh looks for it.
#   sh packaging/mac-keychain.sh secrets             names every secret that is missing; any computer
#   sh packaging/mac-keychain.sh make                the keychain, from ETA_SIGNING_P12 (base64 of a .p12) and ETA_SIGNING_P12_PASSWORD
#   sh packaging/mac-keychain.sh check <pkg> <arch>  the ETA Player in an installer is signed with ETA's certificate, for this chip, and has ETA's add-ons
#   sh packaging/mac-keychain.sh remove
# make and remove run on a GitHub-hosted Mac, which is thrown away, or with ETA_SIGNING, a folder in the job's own (RUNNER_TEMP). Our own Mac stays: its
# other keychains are neither opened nor changed, and the list of those that are searched keeps every one of them.
# SPDX-License-Identifier: MIT
set -eu
# ETA's certificate, "ETA Audio 2026" (its SHA-1, as codesign's requirements name it), and no other: not the old one, which signs nothing any more.
# ETA Player only takes add-ons signed with a certificate it knows (eta-player's MetaEngine.swift), and macOS keeps its answers to
# "may read your Music folder" by it.
cert=${ETA_CERT:-48a4735c8131177a6f307f8d9c975eee827bbfd6}   # ETA_CERT: tests/mac_keychain_test.sh's throwaway key
k=${ETA_SIGNING:-"$HOME/Library/Application Support/eta-signing"}
kc=$k/eta.keychain-db
fail() { echo "::error::$*" >&2; exit 1; }
ours() {   # the folder is this job's alone
    [ "${RUNNER_ENVIRONMENT:-}" != github-hosted ] || return 0
    case $k in "${RUNNER_TEMP:-/no job}"/?*) ;; *) fail "mac-keychain.sh $1: only on a GitHub-hosted runner, or with ETA_SIGNING in RUNNER_TEMP" ;; esac
}
secrets() {
    missing=0
    [ -n "${ETA_SIGNING_P12:-}" ] || { echo "::error::secret ETA_SIGNING_P12 missing" >&2; missing=1; }
    [ -n "${ETA_SIGNING_P12_PASSWORD:-}" ] || { echo "::error::secret ETA_SIGNING_P12_PASSWORD missing" >&2; missing=1; }
    [ "$missing" = 0 ] || fail "nothing is signed without ETA's key"
}

case ${1:-} in
secrets) secrets ;;
make)
    ours make; secrets
    [ ! -e "$k" ] || fail "$k is there already"
    umask 077
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
    printf %s "$ETA_SIGNING_P12" | base64 --decode > "$tmp/id.p12" || fail "secret ETA_SIGNING_P12 is not base64"
    mkdir -p "$k"
    openssl rand -hex 32 > "$k/password"; pw=$(cat "$k/password")   # of this keychain only, which lives as long as the job
    security create-keychain -p "$pw" "$kc"
    security set-keychain-settings "$kc"   # no locking after a while
    security import "$tmp/id.p12" -k "$kc" -f pkcs12 -P "$ETA_SIGNING_P12_PASSWORD" -T /usr/bin/codesign >/dev/null ||
        fail "secret ETA_SIGNING_P12 can't be opened: not a .p12, or ETA_SIGNING_P12_PASSWORD isn't its password"
    security set-key-partition-list -S apple-tool:,apple: -s -k "$pw" "$kc" >/dev/null   # else codesign waits for a click
    # codesign finds an identity only in a keychain on this list. Last, so that the Mac's own come first for everybody else
    security list-keychains -d user | sed -e 's/^[[:space:]]*"//' -e 's/"[[:space:]]*$//' > "$tmp/searched"   # one a line: a path may have spaces
    set --
    while IFS= read -r one; do [ -z "$one" ] || set -- "$@" "$one"; done < "$tmp/searched"
    security list-keychains -d user -s "$@" "$kc"
    security find-identity -p codesigning "$kc" | grep -i "$cert \"ETA Audio" >/dev/null ||
        fail "secret ETA_SIGNING_P12 holds no key for ETA's certificate ($cert)"
    echo "ETA's key is ready." ;;
check)
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
    pkgutil --expand-full "$2" "$tmp/pkg"
    app=$(find "$tmp/pkg" -name 'ETA Player.app' -prune)
    [ -d "$app" ] || fail "$2: no ETA Player in it"
    # A release signed with a certificate that its own player doesn't know would refuse ETA's next add-ons
    grep -q "^ *\"$cert\"," eta-player/mac/App/MetaEngine.swift || fail "ETA Player doesn't know the certificate $cert: MetaEngine.swift"
    codesign --verify --strict -R="certificate leaf = H\"$cert\"" "$app" || fail "$2: not signed with ETA's key"
    [ "$(lipo -archs "$app/Contents/MacOS/ETA Player")" = "$3" ] || fail "$2: not for $3"
    sh packaging/addons.sh check mac "$app/Contents/Resources/Add-ons" || fail "$2: not with ETA's add-ons, each as it was signed"
    if [ -n "${TIDY:-}" ]; then   # a release without it says nothing by itself
        codesign --verify --strict -R="certificate leaf = H\"$cert\"" "$app/Contents/MacOS/eta-meta" && sh packaging/tidy-check.sh "$app/Contents/MacOS/eta-meta" || fail "$2: without a working Tidy Up"
    fi
    echo "ok: $(basename "$2") is signed with ETA's key, for $3" ;;
remove)
    ours remove
    [ ! -e "$kc" ] || security delete-keychain "$kc"   # off the search list too
    rm -rf "$k" ;;
*) fail "see the top of packaging/mac-keychain.sh" ;;
esac
