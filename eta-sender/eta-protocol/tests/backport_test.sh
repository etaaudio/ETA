#!/usr/bin/env bash
# backport.yml's own script against real git repositories and a pretend gh:   bash tests/backport_test.sh
# Needs git 2.45 (cherry-pick --empty).
# shellcheck disable=SC2016,SC2034,SC2329  # ok evals its checks
set -u
yml=$(cd "$(dirname "$0")/.." && pwd)/.github/workflows/backport.yml
t=$(mktemp -d) || exit 1
trap 'rm -rf "${t:?}"' EXIT   # not in the cases' subshells
sed -n '/^        run: |$/,$p' "$yml" | sed -e 1d -e 's/^          //' > "$t/script"
[ -s "$t/script" ] || { echo "FAIL: no script in backport.yml"; exit 1; }
export GIT_CONFIG_GLOBAL="$t/gitconfig" GIT_CONFIG_NOSYSTEM=1
git config --global user.name t; git config --global user.email t@example.com
git config --global init.defaultBranch main
mkdir "$t/bin"
cat > "$t/bin/gh" <<'GH'
#!/usr/bin/env bash
# Keeps what was made in $S: prs, issues (and their titles), comments. NO_PR, NO_ISSUE: GitHub refuses.
echo "$GH_TOKEN: $*" >> "$S/calls"
arg() { local want=$1; shift; while [ $# -gt 0 ]; do [ "$1" != "$want" ] || { printf '%s\n' "$2"; return; }; shift; done; }
case "$1 $2" in
  "pr list") [ ! -s "$S/prs" ] || echo https://example.com/pr ;;
  "pr create") [ -z "${NO_PR:-}" ] || exit 1; arg --title "$@" >> "$S/prs" ;;
  "pr view") cat "$S/comments" ;;
  "pr comment") arg --body "$@" >> "$S/comments" ;;
  "issue list") cat "$S/titles" ;;
  "issue create") [ -z "${NO_ISSUE:-}" ] || exit 1; arg --title "$@" >> "$S/titles"; arg --body "$@" >> "$S/issues" ;;
  "api "*) echo "${HAS_ISSUES:-true}" ;;
  *) echo "pretend gh: $*" >&2; exit 9 ;;
esac
GH
chmod +x "$t/bin/gh"

bad=0 jobs=()
ok() { if eval "$2"; then echo "ok   $name: $1"; else echo "FAIL $name: $1"; sed 's/^/     | /' "$S/log"; bad=1; fi; }
line() { sed "s/^$1\$/$2/" f > f.new && mv f.new f; }
new() {   # <case> [<release branch>]: a project whose main moved on after it was cut, and a pull request of two commits for the release
  name=$1 rel=${2:-release/2.7} S=$t/$1; export S; mkdir "$S"; : > "$S/prs"; : > "$S/issues"; : > "$S/titles"; : > "$S/comments"
  git init -q --bare "$S/origin"; git clone -q "$S/origin" "$S/w" 2>/dev/null; cd "$S/w" || exit 1
  seq 20 > f; echo x > g; git add .; git commit -qm start; git push -q origin main "main:$rel"
  echo new > new; git add .; git commit -qm "main moves on"; git push -q origin main
  git fetch -q; git switch -q --no-track -c fix "origin/$rel"
  line 5 five; git commit -qam "fix one" --date 2026-01-01T00:00:00Z
  line 15 fifteen; git commit -qam "fix two" --date 2026-01-02T00:00:00Z
  git push -q origin fix:refs/pull/12/head
  git switch -q --no-track -c rel "origin/$rel"
}
merge() { git merge -q --no-ff -m "Merge pull request #12" fix; merged; }
squash() { git merge -q --squash fix >/dev/null; git commit -qm "A fix (#12)"; merged; }
rebase() { GIT_COMMITTER_NAME=GitHub git cherry-pick fix~1 fix >/dev/null; merged; }   # new commits, as GitHub makes them
merged() { SHA=$(git rev-parse HEAD); git push -q origin "HEAD:$rel"; }
main_changes() { git switch -q main; line "$1" "$2"; git commit -qam "main's own"; git push -q origin main; }
run() {   # NAME=value... : what the workflow does, in a fresh clone of main
  local d; d=$(mktemp -d "$S/run.XXXXXX"); git clone -q "$S/origin" "$d"
  ( cd "$d" && env PATH="$t/bin:$PATH" GH_TOKEN=job APP_TOKEN=app PUSH_URL="$S/origin" GH_REPO=etaaudio/x \
      NUM=12 TITLE="A fix; \$(touch $t/run-title)" BASE="$rel" SHA="$SHA" "$@" \
      "$BASH" --noprofile --norc -eo pipefail "$t/script" ) > "$S/log" 2>&1
  rc=$?
}
port() { git -C "$S/origin" show "backport-12:$1" 2>/dev/null; }
commits() { git -C "$S/origin" rev-list --count main..backport-12; }
names() { local x; for x; do grep -q -F -e "$x" "$S/issues" || { echo "     not in the issue: $x"; return 1; }; done; }
fixed='[ "$(port f)" = "$(seq 20 | sed "s/^5$/five/;s/^15$/fifteen/")" ] && [ "$(port new)" = new ]'
one_pr='[ $rc = 0 ] && [ "$(grep -c "^A fix" "$S/prs")" = 1 ] && [ ! -s "$S/titles" ]'
one_issue='[ $rc = 0 ] && [ ! -s "$S/prs" ] && [ "$(grep -c "^Port #12 to main by hand: A fix" "$S/titles")" = 1 ]'
no_branch='! git -C "$S/origin" rev-parse -q --verify refs/heads/backport-12 >/dev/null'

# Each case in its own project, all at the same time.
(new merge
merge; run
ok "a pull request" "$one_pr"
ok "both changes, on top of main" "$fixed"
ok "one commit" '[ "$(commits)" = 1 ]'
ok "the App opened it" 'grep -q "^app: pr create" "$S/calls"'
ok "the title isn't run" '[ ! -e "$t/run-title" ]'
run; ok "run again: still one" "$one_pr"
: > "$S/prs"; before=$(git -C "$S/origin" rev-parse backport-12); run
ok "branch there, pull request missing: opened" "$one_pr"
ok "and the branch untouched" '[ "$(git -C "$S/origin" rev-parse backport-12)" = "$before" ]'
exit $bad) > "$t/merge.out" 2>&1 & jobs+=($!)

(new other-branch-name release-2.4.1
merge; run
ok "a pull request that names the branch" "$one_pr && grep -q 'from release-2.4.1)' \"\$S/prs\""
ok "both changes, on top of main" "$fixed"
exit $bad) > "$t/other-branch-name.out" 2>&1 & jobs+=($!)

(new squash
squash; run
ok "a pull request" "$one_pr"
ok "both changes, on top of main" "$fixed"
ok "one commit" '[ "$(commits)" = 1 ]'
exit $bad) > "$t/squash.out" 2>&1 & jobs+=($!)

(new rebase
echo r > g; git commit -qam "another fix, before it"; rebase; run
ok "a pull request" "$one_pr"
ok "both changes, on top of main" "$fixed"
ok "its two commits, not the one before" '[ "$(commits)" = 2 ] && [ "$(port g)" = x ]'
exit $bad) > "$t/rebase.out" 2>&1 & jobs+=($!)

(new conflict
merge; main_changes 5 FIVE; run
ok "an issue, no pull request, no branch" "$one_issue && $no_branch"
ok "it names the pull request, the merge, its commits and the file" \
  'names "#12 was merged into" "Merged as $SHA" "$(git rev-parse fix~1) fix one" "$(git rev-parse fix) fix two" "conflicts in f." "cherry-pick -x -m 1 $SHA"'
run; ok "run again: still one" "$one_issue"
exit $bad) > "$t/conflict.out" 2>&1 & jobs+=($!)

(new conflict-no-issues
merge; main_changes 5 FIVE; run HAS_ISSUES=false; run HAS_ISSUES=false
ok "one comment instead" '[ $rc = 0 ] && [ ! -s "$S/titles" ] && [ "$(grep -c "^Port #12 to main by hand: " "$S/comments")" = 1 ]'
exit $bad) > "$t/conflict-no-issues.out" 2>&1 & jobs+=($!)

(new conflict-issue-refused
merge; main_changes 5 FIVE; run NO_ISSUE=1
ok "the run fails" '[ $rc != 0 ]'
exit $bad) > "$t/conflict-issue-refused.out" 2>&1 & jobs+=($!)

(new rebase-conflict
rebase; main_changes 15 FIFTEEN; run
ok "the second commit conflicts: an issue, no branch" "$one_issue && $no_branch"
ok "it names both commits" 'names "$(git rev-parse rel~1) fix one" "$(git rev-parse rel) fix two" "cherry-pick -x $SHA~2..$SHA"'
exit $bad) > "$t/rebase-conflict.out" 2>&1 & jobs+=($!)

(new there-already
merge; git switch -q main; git cherry-pick fix~1 fix >/dev/null; git push -q origin main; run
ok "nothing opened" '[ $rc = 0 ] && [ ! -s "$S/prs" ] && [ ! -s "$S/titles" ]'" && $no_branch"
exit $bad) > "$t/there-already.out" 2>&1 & jobs+=($!)

(new no-app
squash; run APP_TOKEN=
ok "an issue, no branch" "$one_issue && $no_branch"
exit $bad) > "$t/no-app.out" 2>&1 & jobs+=($!)

(new push-refused
squash; run PUSH_URL="$S/nowhere"
ok "an issue" "$one_issue"
exit $bad) > "$t/push-refused.out" 2>&1 & jobs+=($!)

(new pr-refused
squash; run NO_PR=1
ok "an issue" "$one_issue"
exit $bad) > "$t/pr-refused.out" 2>&1 & jobs+=($!)

for j in "${jobs[@]}"; do wait "$j" || bad=1; done
cat "$t"/*.out
[ $bad = 0 ] && echo "backport_test: all passed"
exit $bad
