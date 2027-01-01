#!/bin/sh
# An add-on is taken when it is signed with any of the certificates the player knows, and not with another one of the same name: what
# lets ETA change its certificate. With throwaway ones, after make -C mac test-app. It makes keychains, so it only runs
# in CI. The keychains that the Mac has stay on the list of those that are searched. SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
[ -n "${RUNNER_ENVIRONMENT:-}" ] || { echo "not in CI: no keychains made"; exit 0; }
test=mac/build/addon_test d=$(mktemp -d)
security list-keychains -d user | sed -e 's/^[[:space:]]*"//' -e 's/"[[:space:]]*$//' >"$d/searched"   # one a line: a path may have spaces
search() {   # search [keychain]: codesign finds an identity only in a keychain on this list. The Mac's own, then this one
    more=${1:-}; set --
    while IFS= read -r one; do [ -z "$one" ] || set -- "$@" "$one"; done <"$d/searched"
    security list-keychains -d user -s "$@" ${more:+"$more"}
}
trap 'search; for k in old new other; do security delete-keychain "$d/$k.keychain-db" 2>/dev/null || true; done; rm -rf "$d"' EXIT
trap 'exit 1' HUP INT TERM   # a job that is cancelled puts the list back, too
for k in old new other; do   # all of them are called "ETA Audio"
    /usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj "/CN=ETA Audio" \
        -addext keyUsage=critical,digitalSignature -addext extendedKeyUsage=codeSigning -keyout "$d/key" -out "$d/$k.pem" 2>/dev/null
    /usr/bin/openssl pkcs12 -export -inkey "$d/key" -in "$d/$k.pem" -passout pass:throwaway -out "$d/id.p12"
    security create-keychain -p throwaway "$d/$k.keychain-db"
    security import "$d/id.p12" -k "$d/$k.keychain-db" -P throwaway -T /usr/bin/codesign >/dev/null
    security set-key-partition-list -S apple-tool:,apple: -s -k throwaway "$d/$k.keychain-db" >/dev/null
    search "$d/$k.keychain-db"
    cp "$test" "$d/$k"
    codesign -s "ETA Audio" --keychain "$d/$k.keychain-db" -f "$d/$k"
done
sha1() { /usr/bin/openssl x509 -in "$d/$1.pem" -noout -fingerprint -sha1 | sed 's/.*=//' | tr -d :; }
says() {   # says <what is wanted> <signed with> <certificates that count...>
    want=$1 by=$2; shift 2
    got=$("$test" "$d/$by" "$@")
    [ "$got" = "$want" ] || { echo "FAIL: signed with the $by one, of $# known: $got, not $want"; exit 1; }
    echo "ok   signed with the $by one, of $# known: $got"
}
old=$(sha1 old) new=$(sha1 new)
# packaging/mac-sign.sh: with the keychain in ETA's place, it signs with the one certificate it is told, and with no other of the same name
H=$d/home; e="$H/Library/Application Support/eta-signing"; mkdir -p "$e"
cp "$d/old.keychain-db" "$e/eta.keychain-db"; echo throwaway >"$e/password"
cp "$test" "$d/made"; env -u ETA_SIGNING HOME="$H" ETA_CERT="$(sha1 new)" sh packaging/mac-sign.sh "$d/made" 2>/dev/null
says "not taken" made "$old" "$new"
says "taken" old "$old"
says "not taken" new "$old"      # a player from before the change
says "taken" old "$old" "$new"   # the version in between
says "taken" new "$old" "$new"
says "not taken" other "$old" "$new"
says "not taken" old "$new"      # once the old one is gone
says "not taken" new             # ETA's own
