#!/bin/sh
# The secrets ETA_SIGNING_P12 (base64 of a .p12) and ETA_SIGNING_P12_PASSWORD hold the key of ETA's certificate, and ETA Player
# takes add-ons signed with it. Any computer with openssl 3. Shows the certificate's fingerprint only.  SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
fail() { echo "::error::$*" >&2; exit 1; }
sha1() { openssl x509 -noout -fingerprint -sha1 | sed 's/.*=//' | tr -d : | tr A-F a-f; }
sha256() { openssl x509 -noout -fingerprint -sha256 | sed 's/.*=//' | tr -d : | tr A-F a-f; }
want=48a4735c8131177a6f307f8d9c975eee827bbfd6   # "ETA Audio 2026", made on 29 December 2026, valid for 10 years
want256=3bf312677969d1552de01a6341ffdbeb2ac89a6821451bf5670aa0bed01bc8eb   # what add-ons are checked by outside macOS
grep -q "^ *\"$want\"," mac/App/MetaEngine.swift || fail "ETA Player doesn't know ETA's certificate ($want): MetaEngine.swift"
bad=0
[ -n "${ETA_SIGNING_P12:-}" ] || { echo "::error::secret ETA_SIGNING_P12 missing" >&2; bad=1; }
[ -n "${ETA_SIGNING_P12_PASSWORD:-}" ] || { echo "::error::secret ETA_SIGNING_P12_PASSWORD missing" >&2; bad=1; }
[ $bad = 0 ] || exit 1
umask 077
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
printf %s "$ETA_SIGNING_P12" | base64 --decode >"$d/p12" 2>/dev/null || fail "secret ETA_SIGNING_P12 is not base64"
export ETA_SIGNING_P12_PASSWORD
p12() { openssl pkcs12 -legacy -in "$d/p12" -passin env:ETA_SIGNING_P12_PASSWORD "$@" 2>/dev/null; }   # -legacy: as macOS writes and reads them
p12 -nokeys -clcerts >"$d/cert" || fail "secret ETA_SIGNING_P12 can't be opened: not a .p12, or ETA_SIGNING_P12_PASSWORD isn't its password"
got=$(sha1 <"$d/cert")
[ "$got $(sha256 <"$d/cert")" = "$want $want256" ] || fail "secret ETA_SIGNING_P12 holds another certificate ($got), not ETA's ($want)"
[ "$(p12 -nocerts -nodes | openssl pkey -pubout 2>/dev/null)" = "$(openssl x509 -in "$d/cert" -noout -pubkey)" ] || fail "secret ETA_SIGNING_P12 has no key for its certificate"
echo "ok: the secrets hold the key of $(openssl x509 -in "$d/cert" -noout -subject), SHA-1 $got, and ETA Player knows it"
