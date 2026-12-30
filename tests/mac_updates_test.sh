#!/bin/sh
# packaging/mac-updates.sh starts an update of the parts once, and only when one is due. Made-up repositories, a made-up gh.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd); d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
export HUB="$d/hub" WORK="$d/work" GIT_CONFIG_GLOBAL="$d/gitconfig" LOCKED=1 RUNNING="$d/running" ASKED="$d/asked"
git config --global user.name t; git config --global user.email t@example.invalid
git config --global init.defaultBranch main; git config --global protocol.file.allow always; git config --global advice.detachedHead false
mkdir "$d/bin" "$HUB"; echo 0 > "$RUNNING"; : > "$ASKED"; : > "$ASKED.pulls"
cat > "$d/bin/gh" <<'G'
#!/bin/sh
case "$*" in
    *"-q .private") [ -e "$ASKED.public" ] && echo false || echo true ;;
    *"workflow run"*) echo x >> "$ASKED" ;;
    "run list"*) cat "$RUNNING" ;;
    *"/pulls?"*.base.ref*) while read -r h; do b=main; ! grep -qx "$h" "$ASKED.release" 2>/dev/null || b=release/2.7; echo "$h:$b"; done < "$ASKED.pulls" ;;
    *"/pulls?"*) cat "$ASKED.pulls" ;;
    *"/status "*) [ ! -e "$ASKED.new" ] || for w in $(cat "$ASKED.new"); do case "$*" in *"$w"*) ! grep "$w" "$ASKED.said" 2>/dev/null | tail -1 | grep -q together || case "$*" in *'"together'*) exit 0 ;; esac; sed -n "s/.*$w .*state=\([a-z]*\) .*/\1/p" "$ASKED.said" 2>/dev/null | tail -1; exit 0 ;; esac; done; echo success ;;
    *"/statuses/"*) echo "$*" >> "$ASKED.said" ;;
esac
G
chmod +x "$d/bin/gh"
# mac-updates.sh puts its own folders after PATH, except rustup's cargo
export PATH="$d/bin:$PATH"
part() { git -C "$HUB/eta-protocol" commit -q --allow-empty -m "$1"; }
for r in eta-protocol eta-sender; do git init -q "$HUB/$r"; git -C "$HUB/$r" commit -q --allow-empty -m first; done
S=$HUB/eta-sender
git -C "$S" submodule -q add "$HUB/eta-protocol" eta-protocol; git -C "$S" commit -q -m parts
expect() { sh "$here/packaging/mac-updates.sh" eta-sender > "$d/out" 2>&1 || { cat "$d/out"; exit 1; }
    n=$(grep -c x "$ASKED" || true); [ "$n" = "$1" ] || { echo "FAIL: $2: asked $n times, not $1"; cat "$d/out"; exit 1; }; echo "ok: $2"; }
expect 0 "nothing moved"
part second; echo 1 > "$RUNNING"; expect 0 "an update is running"
echo 0 > "$RUNNING"; expect 1 "a part moved"
expect 1 "the same state isn't asked twice"
part third; new=$(git -C "$HUB/eta-protocol" rev-parse HEAD)
git -C "$S" checkout -q -b update-parts; git -C "$S" update-index --cacheinfo "160000,$new,eta-protocol"; git -C "$S" commit -q -m "Update parts"; git -C "$S" checkout -q -f main
expect 1 "this update failed on GitHub"
part fourth; expect 2 "a newer part after a failed one"
git -C "$S" commit -q --allow-empty -m "main moved"; expect 3 "main moved, the part is still behind"
# a merge with the files of a pull request that passed gets its result; one with other files is tested. tests/mac.sh would leave a mark
git -C "$S" submodule -q update --init; mkdir -p "$S/tests"; echo "echo x >> '$d/ran'" > "$S/tests/mac.sh"; git -C "$S" add tests; git -C "$S" commit -q -m tests
merged() { git -C "$S" checkout -q -b "$1"; echo "$1" > "$S/$1"; git -C "$S" add "$1"; git -C "$S" commit -q -m "$1"; git -C "$S" checkout -q main
    [ "$2" = same ] || { echo 1 > "$S/between"; git -C "$S" add between; git -C "$S" commit -q -m between; }
    git -C "$S" merge -q --no-ff "$1" -m "Merge $1"; git -C "$S" rev-parse HEAD > "$ASKED.new"; rm -f "$ASKED.said"; : > "$d/ran"
    sh "$here/packaging/mac-updates.sh" eta-sender > "$d/out" 2>&1 || { cat "$d/out"; exit 1; }
    n=$(grep -c x "$d/ran" || true); grep -q "$(cat "$ASKED.new").*state=success" "$ASKED.said" || n="$n, no result"
    [ "$n" = "$3" ] || { echo "FAIL: $4: tested $n times, not $3"; cat "$d/out"; exit 1; }; echo "ok: $4"; }
merged one same 0 "merged with the same files: not tested again"
merged two other 1 "merged with other files: tested once"
# several that wait: one test for those that don't conflict, and none for main once they are merged
waits() { git -C "$S" checkout -q -b "$1" "$base"; echo "$3" > "$S/$2"; git -C "$S" add "$2"; git -C "$S" commit -q -m "$1"; git -C "$S" rev-parse HEAD >> "$ASKED.pulls"; git -C "$S" checkout -q main; }
check() { cp "${3:-$ASKED.pulls}" "$ASKED.new"; rm -f "$ASKED.said"; : > "$d/ran"
    sh "$here/packaging/mac-updates.sh" eta-sender > "$d/out" 2>&1 || [ -n "${4:-}" ] || { cat "$d/out"; exit 1; }
    n=$(grep -c x "$d/ran" || true); while read -r h; do grep -q "$h.*state=${4:-success}" "$ASKED.said" || n="$n, one without a result"; done < "$ASKED.new"
    [ "$n" = "$1" ] || { echo "FAIL: $2: tested $n times, not $1"; cat "$d/out"; exit 1; }; echo "ok: $2"; }
base=$(git -C "$S" rev-parse HEAD)
waits three three a; waits four four a; check 1 "two that don't conflict: one test"
git -C "$S" merge -q --no-ff three -m "Merge three"; git -C "$S" merge -q --no-ff four -m "Merge four"
git -C "$S" rev-parse HEAD > "$d/main"; : > "$ASKED.pulls"; check 0 "both merged: main isn't tested again" "$d/main"
base=$(git -C "$S" rev-parse HEAD)
waits five five a; waits six six a; waits seven five b; check 2 "a third that conflicts: tested by itself"
: > "$ASKED.pulls"; base=$(git -C "$S" rev-parse HEAD)
waits eight eight a; waits nine tests/mac.sh "echo x >> '$d/ran'; [ ! -e eight ]"
check 4 "broken only together: each by itself, and both pass"   # twice together, once each
# one of those that passed together is merged without the other: nobody has tested that yet
: > "$ASKED.pulls"; base=$(git -C "$S" rev-parse HEAD)
waits twelve twelve a; waits thirteen thirteen a; check 1 "two more: one test"
git -C "$S" merge -q --no-ff twelve -m "Merge twelve"; git -C "$S" rev-parse HEAD >> "$ASKED.new"; git -C "$S" rev-parse thirteen > "$ASKED.pulls"; : > "$d/ran"
sh "$here/packaging/mac-updates.sh" eta-sender > "$d/out" 2>&1 || { cat "$d/out"; exit 1; }
n=$(grep -c x "$d/ran" || true); [ "$n" = 1 ] || { echo "FAIL: only one of the two merged: main tested $n times, not 1"; cat "$d/out"; exit 1; }; echo "ok: only one of the two merged: main is tested"
# a stack: the upper one builds on the lower one
: > "$ASKED.pulls"; base=$(git -C "$S" rev-parse HEAD)
waits ten ten a; base=$(git -C "$S" rev-parse ten); waits eleven eleven a; check 1 "a stack of two: one test"
git -C "$S" merge -q --no-ff eleven -m "Merge the stack"; git -C "$S" rev-parse HEAD > "$d/main"; : > "$ASKED.pulls"; check 0 "the stack merged: main isn't tested again" "$d/main"
# two into main and one into release/2.7, which never goes into main as it is
base=$(git -C "$S" rev-parse HEAD); waits fourteen fourteen a; waits fifteen fifteen a; waits sixteen sixteen a
git -C "$S" rev-parse sixteen > "$ASKED.release"; check 2 "one of three goes into a release branch: tested by itself"
! grep "$(git -C "$S" rev-parse sixteen).*state=success.*together" "$ASKED.said" || { echo "FAIL: the one into a release branch passed together with the others"; exit 1; }
: > "$ASKED.pulls"
# an update of the parts that brings files main already has, and one that brings others
offer() { git -C "$S" checkout -q -f main; git -C "$S" checkout -q -B update-parts-mac; git -C "$S" update-index --cacheinfo "160000,$(git -C "$HUB/eta-protocol" rev-parse HEAD),eta-protocol"
    git -C "$S" commit -q -m "Update parts"; git -C "$S" rev-parse HEAD > "$d/update"; git -C "$S" checkout -q -f --detach; }
# one that passes: main stays, and update-parts-mac too, until its pull request is merged
passes() { before=$(git -C "$S" rev-parse main); check "$1" "$2" "$d/update"
    have=$(git -C "$S" rev-parse main update-parts-mac | xargs)
    [ "$have" = "$before $(cat "$d/update")" ] || { echo "FAIL: $2: main, update-parts-mac: $have, not $before $(cat "$d/update")"; cat "$d/out"; exit 1; }; }
part fifth; offer; passes 0 "newer parts with the same files: passed without a test, main stays"
echo 2 > "$HUB/eta-protocol/two"; git -C "$HUB/eta-protocol" add two; git -C "$HUB/eta-protocol" commit -q -m two; offer; passes 1 "newer parts with other files: tested once, main stays"
# an update that isn't taken: <times tested> <what> <the commits on update-parts-mac> <and on update-parts>
stays() { cp "$d/update" "$ASKED.new"; rm -f "$ASKED.said"; : > "$d/ran"
    sh "$here/packaging/mac-updates.sh" eta-sender > "$d/out" 2>&1 && { echo "FAIL: $2: counts as good"; cat "$d/out"; exit 1; }
    have="$(grep -c x "$d/ran" || true) $(git -C "$S" rev-parse update-parts-mac update-parts | xargs)"
    [ "$have" = "$1 $3 $4" ] || { echo "FAIL: $2: tested, update-parts-mac, update-parts: $have, not $1 $3 $4"; cat "$d/out"; exit 1; }; echo "ok: $2"; }
git init -q "$HUB/eta-usb"; git -C "$HUB/eta-usb" commit -q --allow-empty -m first
git -C "$HUB/eta-protocol" submodule -q add "$HUB/eta-usb" eta-usb; git -C "$HUB/eta-protocol" commit -q -m usb; mv "$HUB/eta-usb" "$d/away"
offer; git -C "$S" branch -f update-parts main; stays 0 "its download failed: not tested, still offered" "$(cat "$d/update")" "$(git -C "$S" rev-parse main)"
mv "$d/away" "$HUB/eta-usb"; passes 1 "the download works again: tested once"
# one that fails, while GitHub offers a newer one
git -C "$S" checkout -q -f main; echo "echo x >> '$d/ran'; git -C '$S' branch -f update-parts-mac \$(cat '$d/newer'); exit 1" > "$S/tests/mac.sh"; git -C "$S" commit -q -a -m "a test that fails"
part sixth; offer; git -C "$S" commit-tree -p main -m "Update parts, newer" "update-parts-mac^{tree}" > "$d/newer"
stays 2 "it failed, and a newer one came meanwhile: that one is still offered" "$(cat "$d/newer")" "$(cat "$d/update")"
# a public one: nothing is tested here, but a part that moved still starts its update
git -C "$S" rev-parse main > "$ASKED.new"; rm -f "$ASKED.said"; : > "$d/ran"; : > "$ASKED"; : > "$ASKED.public"
part seventh; expect 1 "public: a part moved"
if [ -s "$d/ran" ] || [ -e "$ASKED.said" ]; then echo "FAIL: public: it was tested"; cat "$d/out"; exit 1; fi; echo "ok: public: not tested"
# packaging/passed.sh on a Mac, asked of a commit with this result
mkdir -p "$d/eta/packaging"; cp "$here/packaging/passed.sh" "$d/eta/packaging/"; git clone -q "$S" "$d/eta/eta-sender"
printf '#!/bin/sh\necho Darwin arm64\n' > "$d/bin/uname"; chmod +x "$d/bin/uname"
passed() { printf '#!/bin/sh\necho '"'"'{"sha": "%s", "statuses": [{"context": "Mac", "state": "success", "description": "%s"}]}'"'"'\n' "$(git -C "$d/eta/eta-sender" rev-parse HEAD)" "$1" > "$d/bin/curl"; chmod +x "$d/bin/curl"
    r=no; ALL_TESTS='' sh "$d/eta/packaging/passed.sh" eta-sender > /dev/null && r=yes; [ $r = "$2" ] || { echo "FAIL: passed.sh, $1: $r"; exit 1; }; echo "ok: passed.sh, $1: $r"; }
passed "tests/mac.sh on our own Mac" yes
passed "tests/mac.sh on our own Mac, together with the others that waited" no
