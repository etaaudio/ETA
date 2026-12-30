#!/bin/sh
# packaging/mac-keychain.sh: a missing or wrong secret stops it and is named, and with a throwaway key eta-player's mac-sign.sh signs with that.
# The Mac half makes a keychain in a folder of its own, so it only runs in CI. The list of keychains that are searched is the same afterwards.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
stops() {   # <what it must say> <command...>
    want=$1; shift
    if "$@" >"$t/out" 2>&1; then echo "FAIL: went on, instead of: $want"; exit 1; fi
    grep -qF "$want" "$t/out" || { echo "FAIL: didn't say: $want"; cat "$t/out"; exit 1; }
    echo "ok: $want"
}
s=packaging/mac-keychain.sh
unset ETA_SIGNING_P12 ETA_SIGNING_P12_PASSWORD ETA_CERT ETA_SIGNING
stops "secret ETA_SIGNING_P12 missing" sh $s secrets
stops "secret ETA_SIGNING_P12_PASSWORD missing" sh $s secrets
stops "secret ETA_SIGNING_P12_PASSWORD missing" env ETA_SIGNING_P12=x sh $s secrets
ETA_SIGNING_P12=x ETA_SIGNING_P12_PASSWORD=x sh $s secrets
stops "only on a GitHub-hosted runner" env RUNNER_ENVIRONMENT=self-hosted ETA_SIGNING_P12=x ETA_SIGNING_P12_PASSWORD=x sh $s make
stops "only on a GitHub-hosted runner" env RUNNER_ENVIRONMENT=self-hosted sh $s remove
stops "only on a GitHub-hosted runner" env RUNNER_ENVIRONMENT=self-hosted RUNNER_TEMP="$t" ETA_SIGNING="$HOME/x" sh $s remove

if [ "$(uname)" != Darwin ] || [ -z "${RUNNER_TEMP:-}" ]; then echo "not a Mac in CI: no keychain made"; exit 0; fi
export ETA_SIGNING="$RUNNER_TEMP/eta-signing-test"
security list-keychains -d user > "$t/searched"
trap 'sh $s remove; rm -rf "$t"' EXIT
trap 'exit 1' HUP INT TERM
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj "/CN=ETA Audio" \
    -addext keyUsage=critical,digitalSignature -addext extendedKeyUsage=codeSigning -keyout "$t/key" -out "$t/cert" 2>/dev/null
/usr/bin/openssl pkcs12 -export -inkey "$t/key" -in "$t/cert" -passout pass:throwaway -out "$t/id.p12"
ETA_SIGNING_P12=$(base64 -i "$t/id.p12"); export ETA_SIGNING_P12
mine=$(/usr/bin/openssl x509 -in "$t/cert" -noout -fingerprint -sha1 | sed 's/.*=//' | tr -d :)
stops "secret ETA_SIGNING_P12 can't be opened" env ETA_SIGNING_P12_PASSWORD=wrong sh $s make; sh $s remove
stops "holds no key for ETA's certificate" env ETA_SIGNING_P12_PASSWORD=throwaway sh $s make; sh $s remove   # same name, another key
export ETA_CERT="$mine"
ETA_SIGNING_P12_PASSWORD=throwaway sh $s make
cp /usr/bin/true "$t/program"
sh eta-player/packaging/mac-sign.sh "$t/program"
codesign --verify --strict -R="certificate leaf = H\"$mine\"" "$t/program" && echo "ok: mac-sign.sh signs with the key from the secrets"
sh $s remove
[ ! -e "$ETA_SIGNING" ] || { echo "FAIL: the key is still there"; exit 1; }
security list-keychains -d user | cmp - "$t/searched" || { echo "FAIL: the search list isn't what it was"; exit 1; }
sh eta-player/packaging/mac-sign.sh "$t/program"
if codesign --verify -R="certificate leaf = H\"$mine\"" "$t/program" 2>/dev/null; then echo "FAIL: signed without the key"; exit 1; fi
echo "ok: removed"
