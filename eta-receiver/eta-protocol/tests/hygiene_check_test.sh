#!/usr/bin/env bash
# Every check of scripts/hygiene-check.sh passes on clean input and fails on a seeded violation:
#   bash tests/hygiene_check_test.sh
# The violations are put together at run time, so that this file passes the check itself.
set -u
check=$(cd "$(dirname "$0")/.." && pwd)/scripts/hygiene-check.sh
root=$(mktemp -d); trap 'rm -rf "$root"' EXIT
bad=0 n=0 at=@

fresh() {   # a new repository holding only a clean README
  repo=$root/r$n; n=$((n + 1)); mkdir -p "$repo" && cd "$repo" && git init -q .
  printf 'ETA\nMail ci%susers.noreply.github.com or someone%sexample.com; files in /home/runner/work.\n' "$at" "$at" > README.md
  git add -A
}
put() { mkdir -p "$(dirname "$1")"; printf '%s\n' "$2" > "$1"; git add -A; }
run() { out=$(bash "$check" "$@" 2>&1); }
pass() { local name=$1; shift; if run "$@"; then echo "ok   $name"; else echo "FAIL $name: should pass"; echo "$out"; bad=1; fi; }
fails() {   # name, text the output must show, check arguments...
  local name=$1 want=$2; shift 2
  if run "$@"; then echo "FAIL $name: should fail"; echo "$out"; bad=1
  elif ! grep -q -F -- "$want" <<< "$out"; then echo "FAIL $name: output lacks '$want'"; echo "$out"; bad=1
  else echo "ok   $name"; fi
}

fresh; pass "clean repository"

fresh; put docs/a.md "Write to jane.doe${at}gmail.com"; fails "email" "docs/a.md:1: personal email address"
fresh; put docs/a.md "Write to jane.doe${at}gmail.com"
put .hygiene-allowlist "# made up
jane\\.doe${at}gmail\\.com"; pass "email in .hygiene-allowlist"
fresh; put a.sh "dmg background bg${at}2x.png"; pass "file name with an @ is no email"

fresh; put a.sh "cd /Users/""jdoe/Music"; fails "home folder (Mac)" "a.sh:1: personal home folder '/Users/""jdoe'"
fresh; put a.sh "cd /home/""jdoe"; fails "home folder (Linux)" "personal home folder '/home/""jdoe'"
fresh; put a.sh "cd /Users/username/x /Users/runner/y /home/user /Users/_eta"; pass "placeholder home folders"

fresh; put README.md "Open http://192.168.""1.40"; fails "private IP 192.168" "README.md:1: private IP address '192.168.""1.40'"
fresh; put a.c "addr = \"10.1.""2.3\";"; fails "private IP 10" "private IP address '10.1.""2.3'"
fresh; put a.c "addr = \"172.20.""2.3\";"; fails "private IP 172.16-31" "private IP address '172.20.""2.3'"
fresh; put a.c "v = \"110.1.""2.3 172.32.""0.1 1.10.""0.0.5 192.0.""2.7\";"; pass "public IPs and version numbers"
fresh; put README.md "Open http://192.168.""1.40"
put .hygiene-allowlist '^README\.md:[0-9]+:192\.168\.1\.40$'; pass "IP in .hygiene-allowlist"

fresh; put a.c "mac = \"3c:22:fb:""12:34:56\";"; fails "MAC address" "a.c:1: MAC address '3c:22:fb:""12:34:56'"
fresh; put a.c "mac = \"00:00:00:""00:00:00 ff:ff:ff:""ff:ff:ff 52:54:00:""12:34:56\"; t = \"12:34:56\";"; pass "placeholder MACs and times"

secret=Moonbeam
fresh; put notes/a.md "about the moon""beam app"
PRIVACY_BLOCKLIST="other, $secret" fails "PRIVACY_BLOCKLIST" "notes/a.md:1: contains a term from PRIVACY_BLOCKLIST"
if grep -q -i "$secret" <<< "$out"; then echo "FAIL PRIVACY_BLOCKLIST: the output shows the term"; bad=1; else echo "ok   PRIVACY_BLOCKLIST never shows the term"; fi
fresh; put "docs/moon""beam.md" "x"
PRIVACY_BLOCKLIST=$'other\n'"$secret" fails "PRIVACY_BLOCKLIST in a path" "1 tracked path(s)"
if grep -q -i "$secret" <<< "$out"; then echo "FAIL PRIVACY_BLOCKLIST (path): the output shows the term"; bad=1; else echo "ok   PRIVACY_BLOCKLIST (path) never shows the term"; fi
fresh; PRIVACY_BLOCKLIST=$secret pass "PRIVACY_BLOCKLIST, clean"
fresh; pass "PRIVACY_BLOCKLIST unset"
if grep -q -F "PRIVACY_BLOCKLIST is not set" <<< "$out"; then echo "ok   PRIVACY_BLOCKLIST unset: notice"; else echo "FAIL no notice"; bad=1; fi
fresh; put a.md "jane.doe${at}gmail.com"; fails "PRIVACY_BLOCKLIST unset: other checks still run" "personal email address"

fresh; put VERSION 2.6.1; put eta-protocol/VERSION 2.6.0; pass "VERSION ahead of eta-protocol"
fresh; put VERSION 2.6.0; put eta-protocol/VERSION 2.6.0; pass "VERSION equal to eta-protocol"
fresh; put VERSION 3.0.0; put eta-sender/eta-protocol/VERSION 2.9.0; pass "VERSION ahead of a nested eta-protocol"
fresh; put VERSION 2.5.9; put eta-protocol/VERSION 2.6.0; fails "VERSION behind eta-protocol (no flag)" "VERSION: 2.5.9 is behind ./eta-protocol/VERSION (2.6.0)"
fresh; put VERSION 1.9.0; put eta-sender/eta-protocol/VERSION 2.0.0; fails "VERSION behind a nested eta-protocol" "is behind" --check-version
fresh; put VERSION 2.6; fails "bad semver" "VERSION: '2.6' is not X.Y.Z" --check-version
fresh; put VERSION "2.6.0-rc1"; fails "bad semver (suffix)" "is not X.Y.Z" --check-version
fresh; pass "no VERSION, no flag"
fresh; fails "no VERSION with --check-version" "VERSION: missing" --check-version
fresh; put VERSION 2.6.0; put packaging/check-parts.sh "exit 1"; fails "packaging/check-parts.sh fails" "packaging/check-parts.sh: failed" --check-version
fresh; put VERSION 2.6.0; put packaging/check-parts.sh "exit 0"; pass "packaging/check-parts.sh passes" --check-version

fresh; put VERSION 2.6.0; put CHANGELOG.md $'# Changes\n\n## [2.6.0] - 2026-12-01\n- x'; pass "CHANGELOG has VERSION" --check-changelog
fresh; put VERSION 2.6.0; put CHANGELOG.md $'## [Unreleased]\n- x'; pass "CHANGELOG has Unreleased" --check-changelog
fresh; put VERSION 2.6.0; put CHANGELOG.md $'## [2.5.0]\n## [2.6.01]\n2.6.0'; fails "CHANGELOG lacks VERSION" "no '## [2.6.0]'" --check-changelog
fresh; put VERSION 2.6.0; fails "CHANGELOG missing" "CHANGELOG.md: missing" --check-changelog

fresh; put src/a.c "/* SPDX-License-Identifier: GPL-""2.0 */"; fails "GPL-2.0 header" "src/a.c:1: names a GPL licence" --check-no-gpl
fresh; put src/a.c " * under the GNU General Public ""License"; fails "GNU GPL text" "names a GPL licence" --check-no-gpl
fresh; put src/a.c "/* SPDX-License-Identifier: GPL-""2.0 */"; pass "GPL without --check-no-gpl"
fresh; put README.md "This system has no GPL code: no GPL-""3.0 parts."; pass "a line saying no GPL" --check-no-gpl
fresh; cp "$check" hygiene-check.sh; git add -A; pass "the check script itself" --check-no-gpl

# --check-status-sha: each way a commit status can land on GitHub's merge commit fails; the report-sha form passes.
wf() {   # the steps of a pull_request workflow's job
  put .github/workflows/ci.yml "on: [push, pull_request]
jobs:
  mac:
    runs-on: macos-latest
    permissions: { contents: read, statuses: write }
    steps:
      - uses: actions/checkout@v5
$1"
}
helper='      - id: report-sha   # the pull request'"'"'s own commit
        uses: etaaudio/eta-protocol/.github/actions/report-sha@0123456789abcdef0123456789abcdef01234567'
post='      - name: Record it
        env: { GH_TOKEN: x }
        run: gh api "repos/$GITHUB_REPOSITORY/statuses/'
fresh; wf "$helper
$post"'${{ steps.report-sha.outputs.sha }}" -f context=Mac -f state=success
      - name: Read it back
        run: gh api "repos/$GITHUB_REPOSITORY/commits/$HEAD_SHA/statuses" -q .[].id
      # gh api repos/x/statuses/$(git rev-parse HEAD) in a comment is fine'; pass "status on report-sha's commit" --check-status-sha
fresh; wf "      - uses: ./.github/actions/report-sha
        id: report-sha
      - env: { SHA: '\${{ steps.report-sha.outputs.sha }}' }
        run: gh api \"repos/\$GITHUB_REPOSITORY/statuses/\$SHA\" -f state=success"; pass "report-sha's commit through env, local action" --check-status-sha
fresh; wf "$post"'$(git rev-parse HEAD)" -f state=success'; fails "status on git rev-parse HEAD" "ci.yml:8: posts a commit status without the commit from" --check-status-sha
fresh; wf "$post"'${{ github.sha }}" -f state=success'; fails "status on github.sha" "posts a commit status with git rev-parse HEAD or github.sha" --check-status-sha
fresh; wf "$post"'$GITHUB_SHA" -f state=success'; fails "status on GITHUB_SHA" "posts a commit status with git rev-parse HEAD or github.sha" --check-status-sha
fresh; wf "$post"'${SHA:-$(git rev-parse HEAD)}" -f state=success
        env: { SHA: "${{ github.event.pull_request.head.sha }}" }'; fails "the inline form of Phase A" "without the commit from eta-protocol's report-sha" --check-status-sha
fresh; wf "$helper
$post"'${{ steps.report-sha.outputs.sha || github.sha }}" -f state=success'; fails "report-sha with a github.sha fallback" "with git rev-parse HEAD or github.sha" --check-status-sha
fresh; wf "$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; fails "report-sha's output without its step" 'without a step with "id: report-sha"' --check-status-sha
fresh; wf '      - uses: myrotvorets/set-commit-status-action@v2
        with: { sha: "${{ github.event.pull_request.head.sha }}", status: success }'; fails "a commit status action without report-sha" "ci.yml:8: posts a commit status without" --check-status-sha
fresh; wf "$helper
$post"'\${SHA:-\$(git rev-parse HEAD)}" -f state=success
        env: { SHA: "\${{ steps.report-sha.outputs.sha }}" }'; fails "report-sha with a rev-parse HEAD fallback" "with git rev-parse HEAD or github.sha" --check-status-sha
fresh; wf "${helper/id: report-sha/id: sha}
$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; fails "the report-sha action under another id" 'without a step with "id: report-sha"' --check-status-sha
fresh; wf '      - id: report-sha
        uses: actions/github-script@v7
        with: { script: "core.setOutput(\"sha\", context.sha)" }
'"$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; fails "id report-sha on another action" 'ci.yml:8: the step with "id: report-sha" does not use' --check-status-sha
fresh; wf "$helper
      - run: echo \"\${{ steps.report-sha.outputs.sha }}\"
$post"'$SHA" -f state=success'; fails "report-sha's commit in another step only" "ci.yml:11: posts a commit status without the commit from" --check-status-sha
fresh; wf "${helper/id: report-sha/id: sha}
      - id: report-sha
        uses: actions/github-script@v7
$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; fails "id report-sha after a report-sha step" 'ci.yml:10: the step with "id: report-sha" does not use' --check-status-sha
fresh; wf "${helper/report-sha@/report-sha-old@}
$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; fails "an action named like report-sha" 'ci.yml:8: the step with "id: report-sha" does not use' --check-status-sha
fresh; wf "$helper
$post"'${{ steps.report-sha.outputs.sha }}" -f state=success'; put .github/workflows/z.yml "jobs:
  a:
    steps:
      - run: echo \"\${{ steps.report-sha.outputs.sha }}\""; fails "report-sha's output in a second workflow without its step" 'z.yml: uses steps.report-sha.outputs.sha without' --check-status-sha
fresh; wf "$post"'$(git rev-parse HEAD)" -f state=success'; pass "status on HEAD without --check-status-sha" 
fresh; put .github/workflows/a.yaml "jobs:
  a:
    steps:
      - run: curl -X POST https://api.github.com/repos/o/r/statuses/\$(git rev-parse HEAD)"; put .github/workflows/b.yml "jobs: {}"
fails "a .yaml workflow, curl" ".github/workflows/a.yaml:4: posts a commit status" --check-status-sha

[ $bad = 0 ] && echo "hygiene_check_test: all passed"
exit $bad
