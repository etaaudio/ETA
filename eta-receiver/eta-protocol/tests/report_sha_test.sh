#!/usr/bin/env bash
# .github/actions/report-sha picks the right commit for each kind of run, in report-sha.sh and in its Windows twin
# report-sha.ps1 (run with pwsh; PWSH=<path> to use another):   bash tests/report_sha_test.sh
set -u
dir=$(cd "$(dirname "$0")/.." && pwd)/.github/actions/report-sha
pwsh_=${PWSH:-$(command -v pwsh || true)}
r=$(mktemp -d)
cd "$r" && git init -q . && git -c user.name=t -c user.email=t@example.com commit -q --allow-empty -m a
a=$(git rev-parse HEAD)
pr=1111111111111111111111111111111111111111 other=2222222222222222222222222222222222222222
bad=0
out=$(mktemp); trap 'rm -rf "$r" "$out"' EXIT
want() {   # name, expected output ("fail" for a failure), env...
  local name=$1 exp=$2 got; shift 2
  got=$(env -i PATH="$PATH" HOME="$HOME" "$@" bash "$dir/report-sha.sh" 2>/dev/null) || got=fail
  if [ "$got" = "$exp" ]; then echo "ok   sh  $name"; else echo "FAIL sh  $name: got $got, want $exp"; bad=1; fi
  [ -n "$pwsh_" ] || return 0
  : > "$out"
  if env -i PATH="$PATH" HOME="$HOME" GITHUB_OUTPUT="$out" "$@" "$pwsh_" -NoProfile -NonInteractive -File "$dir/report-sha.ps1" 2>/dev/null
  then got=$(cat "$out"); [ "$(wc -l < "$out")" = 1 ] && [ "${got#sha=}" != "$got" ] && got=${got#sha=} || got="bad output: $got"
  else got=fail; fi
  if [ "$got" = "$exp" ]; then echo "ok   ps1 $name"; else echo "FAIL ps1 $name: got $got, want $exp"; bad=1; fi
}
[ -n "$pwsh_" ] || echo "SKIP ps1: no pwsh (CI's ubuntu-latest has it)"
# A pull request run: HEAD is GitHub's merge commit, which is github.sha.
want "pull_request, merge commit checked out" "$pr" EVENT=pull_request GITHUB_SHA="$a" PR_HEAD="$pr"
want "pull_request, another ref checked out" "$a" EVENT=pull_request GITHUB_SHA="$other" PR_HEAD="$pr"
want "pull_request without head.sha" fail EVENT=pull_request GITHUB_SHA="$a"
want "push" "$a" EVENT=push GITHUB_SHA="$a"
want "workflow_dispatch" "$a" EVENT=workflow_dispatch GITHUB_SHA="$a"
# update-parts calls ci.yml with ref: the caller's event, its github.sha, but the checked-out ref is the new parts.
want "workflow_call with ref (from push or schedule)" "$a" EVENT=schedule GITHUB_SHA="$other"
want "workflow_call with ref (from a pull request)" "$a" EVENT=pull_request GITHUB_SHA="$other" PR_HEAD="$pr"
cd / && want "not a git checkout" fail EVENT=push GITHUB_SHA="$a"
[ $bad = 0 ] && echo "report_sha_test: all passed"
exit $bad
