#!/bin/sh
# tools/eta-mkupdate, with a key made here and thrown away: sh tests/update_tool.sh <folder with eta-mkupdate and test_update>
set -e
BIN=$1; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
no() { if "$@" >"$D/out" 2>"$D/err"; then echo "FAIL: should be refused: $*"; exit 1; fi; }
mk() { "$BIN/eta-mkupdate" --system beta-os --board pi4 --version 1.3.0 --previous 1.2.4 "$@"; }

(umask 077; od -An -N32 -tx1 /dev/urandom | tr -d ' \n' > "$D/key")
head -c 1500000 /dev/urandom > "$D/sys"
pub=$("$BIN/eta-mkupdate" --public --key-fd 3 3<"$D/key")
mk --key-fd 3 "$D/sys" "$D/a.update" 3<"$D/key"
(ETA_UPDATE_KEY=$(cat "$D/key"); export ETA_UPDATE_KEY; mk "$D/sys" "$D/b.update")
cmp "$D/a.update" "$D/b.update"
"$BIN/test_update" "$pub" "$D/a.update" beta-os pi4 >/dev/null
no "$BIN/test_update" "$pub" "$D/a.update" lyte-os pi4

no mk "$D/sys" "$D/c.update"                                      # no key
no mk --key-fd 3 "$D/sys" "$D/a.update" 3<"$D/key"                # already there
cmp "$D/a.update" "$D/b.update"
for v in 1.2.4 1.2.3 1.4.0 2.0.0 999.0.0; do no mk --version $v --key-fd 3 "$D/sys" "$D/c.update" 3<"$D/key"; done   # not newer, or a jump
"$BIN/eta-mkupdate" --system beta-os --board pi4 --version 2.0.0 --any-version --key-fd 3 "$D/sys" "$D/d.update" 3<"$D/key"
no mk --version 1.3 --key-fd 3 "$D/sys" "$D/c.update" 3<"$D/key"
no mk --key-fd 3 /dev/null "$D/c.update" 3<"$D/key"
(cat "$D/key"; echo 0) > "$D/long"
no mk --key-fd 3 "$D/sys" "$D/c.update" 3<"$D/long"
if grep -q -f "$D/key" "$D/err" "$D/out"; then echo "FAIL: the key was printed"; exit 1; fi
test ! -e "$D/c.update"
echo "ok   eta-mkupdate: key by descriptor and environment, refusals, no partial file"
