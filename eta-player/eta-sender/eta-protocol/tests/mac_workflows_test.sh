#!/usr/bin/env bash
# mac-scope.yml, mac-again.yml and mac-wait.yml, their own steps taken out of the files, with a made-up GitHub:   bash tests/mac_workflows_test.sh
# Needs jq and python3 with yaml, as on GitHub's ubuntu-latest.
set -u
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
python3 - "$here" "$t" <<'PY'
import sys, yaml
here, t = sys.argv[1:]
for name, job in ("scope", "scope"), ("again", "again"), ("wait", "wait"):
    open(f"{t}/{name}.sh", "w").write(yaml.safe_load(open(f"{here}/.github/workflows/mac-{name}.yml"))["jobs"][job]["steps"][0]["run"])
PY
# gh api, with $t/github.json as GitHub: {"o/r": {runs (each with its jobs), pulls, statuses, comments, files, heads}}. What isn't there, GitHub
# doesn't answer, nor any call that matches the regex in $t/down. A write goes to $t/log and changes github.json as GitHub would, so a second
# run of the script finds what the first one left. After a write that matches $t/die, the script is killed.
mkdir "$t/bin"; cat > "$t/bin/gh" <<'SH'
#!/usr/bin/env bash
q=.; how=GET; context=; state=; target_url=; description=; shift
while [ $# -gt 0 ]; do case $1 in
  -q) q=$2; shift ;; -X) how=$2; shift ;; -f) case $2 in context=* | state=* | target_url=* | description=*) declare "$2" ;; esac; shift ;; --*) ;; *) p=${1#repos/} ;;
esac; shift; done
if [ "$p" = rate_limit ]; then jq -n "{resources: {core: {remaining: $(cat "$T/left" 2>/dev/null || echo 1000)}}} | $q"; exit; fi
repo=$(cut -d/ -f1,2 <<< "$p") p=$(cut -d/ -f3- <<< "$p")
echo "$how $repo/$p" >> "$T/calls"
if [ -e "$T/down" ] && grep -qE -f "$T/down" <<< "$how $repo/$p"; then echo "HTTP 502" >&2; exit 1; fi
at=${p%%\?*} status=$(grep -oP '[?&]status=\K[^&]*' <<< "$p") since=$(grep -oP '[?&]created=>=\K[^&]*' <<< "$p")
id=$(cut -d/ -f3 <<< "$at")
db() { jq -c --arg repo "$repo" --arg id "$id" --arg at "$at" --arg s "$status" --arg since "$since" --arg context "$context" --arg state "$state" --arg url "$target_url" --arg description "$description" "$@" "$T/github.json"; }
if [ "$how" != GET ]; then
  w="$how $([ "$repo" = o/r ] || echo "$repo/")$at${context:+ $context: $state}"; echo "$w" >> "$T/log"
  case $at in
    actions/runs/*/cancel) db '(.[$repo].runs[]|select("\(.id)" == $id and .status != "completed")) |=
      (.status = "completed" | .conclusion = "cancelled" | (.jobs[]|select(.status != "completed")) |= (.status = "completed" | .conclusion = "cancelled"))' ;;
    actions/jobs/*/rerun) db -e '.[$repo].runs[]|select(any(.jobs[]; "\(.id)" == $id))|.status == "completed"' > /dev/null || { echo "HTTP 403" >&2; exit 1; }
      db '(.[$repo].runs[]|select(any(.jobs[]; "\(.id)" == $id))) |= (.status = "queued" | .conclusion = null | .run_attempt += 1
        | (.jobs[]|select("\(.id)" == $id)) |= (.status = "queued" | .conclusion = null | .runner_id = 0 | .created_at = (now|todate)))' ;;
    statuses/*) db '.[$repo].statuses |= [{sha: ($at|ltrimstr("statuses/")), $context, $state, target_url: $url, $description, created_at: (now|todate)}] + .' ;;
    *) db . ;;
  esac > "$T/new" && mv "$T/new" "$T/github.json"
  if [ -e "$T/die" ] && grep -qE -f "$T/die" <<< "$w"; then kill -9 "$PPID"; fi
  exit
fi
a=$(db -e '.[$repo]|select(.)|if $at|test("^actions/(workflows/ci.yml/)?runs$") then
    {workflow_runs: [.runs[]|select((.status == $s or .conclusion == $s) and .created_at >= $since and ($at == "actions/runs" or (.path|endswith("/ci.yml"))))|del(.jobs)]}
  elif $at|test("^actions/runs/[0-9]+/jobs$") then .runs[]|select("\(.id)" == $id)|{jobs}
  elif $at|test("^actions/runs/[0-9]+$") then .runs[]|select("\(.id)" == $id)|del(.jobs)
  elif $at == "pulls" then .pulls
  elif $at|test("^pulls/[0-9]+/files$") then .files
  elif $at|test("^pulls/") then .pulls[]|select("pulls/\(.number)" == $at)
  elif $at|test("^git/ref/heads/") then .heads[$at|ltrimstr("git/ref/heads/")]|select(.)|{object: {sha: .}}
  elif $at|test("/comments$") then .comments
  elif $at|test("^commits/.*/statuses$") then ($at|split("/")[1]) as $sha|[.statuses[]|select(.sha == $sha)]
  else empty end|select(.)') || { echo "HTTP 404" >&2; exit 1; }
jq -rc "$q" <<< "$a"
SH
cat > "$t/bin/sleep" <<'SH'
#!/usr/bin/env bash
# no time passes, but the next line of $t/then happens
[ -s "$T/then" ] || exit 0
jq "$(head -n 1 "$T/then")" "$T/github.json" > "$T/new" && mv "$T/new" "$T/github.json"; sed -i 1d "$T/then"
SH
chmod +x "$t/bin/gh" "$t/bin/sleep"
export T=$t PATH="$t/bin:$PATH" GITHUB_REPOSITORY=o/r GITHUB_OUTPUT=$t/out GITHUB_SERVER_URL=https://x
bad=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: '$2', not '$3'"; bad=1; fi; }
did() { paste -sd' ' "$t/log" 2>/dev/null; }

ago() { date -u -d "-$1 seconds" +%FT%TZ; }
made=$(ago 1200)   # one time for all: two runs of one branch made in different seconds would look like an older and a newer one
job() { echo "{\"id\":$1,\"status\":\"$2\",\"conclusion\":$3,\"runner_id\":$4,\"labels\":[\"${5// /\",\"}\"],\"created_at\":\"$(ago "$6")\"}"; }
run() {   # <id> <commit> <status> <conclusion> <jobs> [<jq: what else is different>]
  jq -nc --argjson id "$1" --arg sha "$2" --arg s "$3" --arg c "$4" --argjson jobs "[$5]" --arg at "$made" --arg end "$(ago 60)" '{$id, path: ".github/workflows/ci.yml", status: $s,
    conclusion: (if $c == "" then null else $c end), run_attempt: 1, event: "pull_request", head_branch: "b", head_sha: $sha, html_url: "https://x/o/r/actions/runs/\($id)",
    created_at: $at, updated_at: $end, head_repository: {full_name: "o/r"}, repository: {full_name: "o/r"}, pull_requests: [], $jobs}|'"${6:-.}"
}
pr() { jq -nc --argjson n "$1" --arg sha "$2" --arg base "$3" --arg label "${4:-}" '{number: $n, state: "open", head: {sha: $sha}, base: {ref: $base}, labels: [$label|select(. != "")|{name: .}]}'; }
github() {   # <pull requests> <runs> [<jq: what else is different>]
  rm -f "$t/log" "$t/calls" "$t/down" "$t/die" "$t/then"
  jq -n --argjson pulls "[$1]" --argjson runs "[$2]" '{"o/r": {$pulls, $runs, statuses: [], comments: [], heads: {}}, "o/ETA": {pulls: [], runs: []}}|'"${3:-.}" > "$t/github.json"
}

scope() {   # <what> <expected> <pull request> <its files>
  : > "$GITHUB_OUTPUT"; github "" ""; [ -z "$4" ] || github "" "" ".[\"o/r\"].files = $4"
  PR=$3 IGNORE='*.md windows/driver/* .github/workflows/[!c]*' bash -e "$t/scope.sh" > /dev/null 2>&1
  check "$1" "$(cat "$GITHUB_OUTPUT")" "mac=$2"
}
scope "only files no Mac uses" false 1 '[{"filename":"README.md"},{"filename":"docs/a b.md"},{"filename":"windows/driver/x/y.c"},{"filename":".github/workflows/hygiene.yml"}]'
scope "one file a Mac uses" true 1 '[{"filename":"README.md"},{"filename":"windows/device.h"}]'
scope "the tests' own workflow" true 1 '[{"filename":".github/workflows/ci.yml"}]'
scope "a file moved out of what a Mac uses" true 1 '[{"filename":"docs/x.md","previous_filename":"common/x.c"}]'
scope "a push" true '' '[{"filename":"README.md"}]'
scope "GitHub doesn't answer" true 1 ''
scope "more files than GitHub lists" true 1 '[range(3000)|{filename: "a\(.).md"}]'

go() {   # mac-again.yml, once; the passes, the Macs' label and the pool can be set before it
  rm -f "$t/log" "$t/calls"
  { R=repos/o/r MAC=${MAC:-^macos-} POOL=${POOL-ETA r} OVERDUE=30 ATTEMPTS=12 GRACE=60 WAIT=600 SPARE=300 PASSES=${PASSES:-1} EVERY=60 POLL=5 bash -e "$t/again.sh" > "$t/said" 2>&1; rc=$?; } 2> /dev/null
}
again() {   # <what> <expected POSTs> <attempt> <event> <head now> <run's status> <its conclusion> <jobs> [<comments>]
  github "$(pr 3 "$5" main)" "$(run 7 s "$6" "$7" "$8" ".run_attempt = $3 | .event = \"$4\" | if .event == \"pull_request\" then .pull_requests = [{number: 3}] else . end")" \
    ".[\"o/r\"] |= (.heads.b = \"$5\" | .comments = [${9:-}])"
  go; check "$1" "$(did)" "$2"
}
none=$(job 5 completed '"cancelled"' 0 macos-26 1200) linux=$(job 4 completed '"success"' 9 ubuntu-latest 1200)
again "GitHub gave up on it" "POST actions/jobs/5/rerun POST issues/3/comments" 1 pull_request s completed failure "$linux,$none"
again "a second time: the same comment" "POST actions/jobs/5/rerun PATCH issues/comments/8" 2 pull_request s completed failure "$none" '{"id":6,"body":"hello"},{"id":8,"body":"<!-- mac-again -->\nx"}'
again "on main: no comment" "POST actions/jobs/5/rerun" 1 push other completed failure "$none"
again "11 minutes without a Mac" "POST actions/runs/7/cancel POST actions/jobs/5/rerun POST issues/3/comments" 1 pull_request s in_progress "" "$linux,$(job 5 queued null 0 macos-26 660)"
again "9 minutes" "" 1 pull_request s in_progress "" "$linux,$(job 5 queued null 0 macos-26 540)"
again "11 minutes, but Linux still runs" "" 1 pull_request s in_progress "" "$(job 4 in_progress null 9 ubuntu-latest 900),$(job 5 queued null 0 macos-26 660)"
again "it waits for its turn in a concurrency group" "" 1 pull_request s in_progress "" "$linux,$(job 5 pending null 0 macos-26 900)"
again "it runs on a Mac since" "" 1 pull_request s in_progress "" "$(job 5 in_progress null 3 macos-26 900)"
again "somebody cancelled the run" "" 1 push s completed cancelled "$none"
again "the tests failed on the Mac" "" 1 push s completed failure "$(job 5 completed '"failure"' 3 macos-26 900)"
check "and that is no error here" "$rc" 0
again "the tests failed on Linux, no Mac job" "" 1 push s completed failure "$(job 4 completed '"failure"' 9 ubuntu-latest 900)"
check "nor is that" "$rc" 0
again "cancelled while on the Mac" "" 1 push s completed failure "$(job 5 completed '"cancelled"' 3 macos-26 900)"
again "our own PC is off" "" 1 push s completed failure "$(job 5 completed '"cancelled"' 0 eta-win 900)"
again "the pull request has a newer commit" "" 1 pull_request other completed failure "$none"
again "no Mac came 12 times" "" 12 push s completed failure "$none"
check "and says so" "$rc $(grep -c '::error::' "$t/said")" "1 1"

# Two runs: one that needs nothing must not end the look before the one that waits. In both orders, as GitHub may list them so.
waits=$(run 7 s in_progress "" "$linux,$(job 5 queued null 0 macos-15-intel 660)" '.event = "push"')
for nothing in "its Linux job runs:in_progress::$(job 14 in_progress null 9 ubuntu-latest 900)" "no Mac job, and Linux failed:completed:failure:$(job 14 completed '"failure"' 9 ubuntu-latest 900)"; do
  IFS=: read -r what s c jobs <<< "$nothing"
  other=$(run 6 other "$s" "$c" "$jobs" '.event = "push" | .head_branch = "c"')
  for both in "$other,$waits" "$waits,$other"; do
    github "" "$both"; go; check "another run needs nothing ($what): the one that waits is started again" "$rc $(did)" "0 POST actions/runs/7/cancel POST actions/jobs/5/rerun"
  done
done

# A release goes first. Run 7 (job 5) is an ordinary pull request's, commit feat; run 8 (job 6) one that a release waits for, commit fix.
feat() { run 7 feat "${1:-in_progress}" "${2:-}" "$linux,${3:-$(job 5 queued null 0 macos-26 300)}" "${4:-}"; }
fix() { run 8 fix queued "" "$linux,$(job 6 queued null 0 macos-26 "${1:-90}")" "${2:-}"; }
prs="$(pr 3 feat main),$(pr 4 fix main release-blocker)"
status() { echo "{\"sha\":\"$1\",\"context\":\"$2\",\"state\":\"$3\",\"target_url\":\"https://x/o/r/actions/runs/$4\",\"created_at\":\"$(ago "${5:-120}")\"}"; }
change() { jq "$1" "$t/github.json" > "$t/new" && mv "$t/new" "$t/github.json"; }
before() { change ".[\"o/r\"].statuses |= [$1] + ."; }   # the statuses there are already, the newest first
now() { change ".[\"o/r\"] |= ($1)"; }   # what happens then
eta() { change ".[\"o/ETA\"] = {pulls: [$1], runs: [$2]}"; }
mac() { echo "(.runs[]|select(.id == $1)) |= (.status = \"in_progress\" | (.jobs[]|select(.id != 4)) |= (.status = \"in_progress\" | .runner_id = 3))"; }   # the run gets a Mac
first="POST statuses/fix Release blocker: pending" ended="POST statuses/fix Release blocker: success"
hold="POST statuses/feat Mac queue: pending POST actions/runs/7/cancel" restart="POST actions/jobs/5/rerun POST statuses/feat Mac queue: success"

github "$prs" "$(feat),$(fix)"; go
check "a labelled pull request waits: the ordinary one is held" "$(did)" "$hold $first"
check "and its status names who goes first" "$(jq -r '.["o/r"].statuses[1].description' "$t/github.json")" "#4 goes first for a Mac. This run starts again by itself."
go; check "not started again while that waits" "$(did)" ""
now "$(mac 8)"; go; check "started again once that has a Mac" "$(did)" "$restart $ended"
go; check "once" "$(did)" ""
now '(.runs[]|select(.id == 7)) |= (.status = "completed" | .conclusion = "cancelled" | .jobs[1] |= (.status = "completed" | .conclusion = "cancelled"))'
go; check "then somebody cancels it: it stays cancelled" "$(did)" ""

github "$(pr 3 feat main),$(pr 4 fix release/2.7)" "$(feat),$(fix)"; go; check "a pull request into release/* goes first" "$(did)" "$hold $first"
fork() { pr "$@" | jq -c '.head.repo.full_name = "x/r" | .base.repo.full_name = "o/r"'; }
github "$(pr 3 feat main),$(fork 4 fix release/2.7)" "$(feat),$(fix)"; go; check "but not from somebody's copy" "$(did)" ""
github "$(pr 3 feat main),$(fork 4 fix main release-blocker)" "$(feat),$(fix)"; go; check "unless we gave it the label" "$(did)" "$hold $first"
github "$(pr 3 feat main)" "$(feat),$(fix 90 '.event = "push" | .head_branch = "release/2.7"')"; go; check "a push to release/* goes first" "$(did)" "$hold"
github "$(pr 3 feat main)" "$(feat),$(fix 90 '.event = "push" | .head_branch = "v2.7.0" | .path = ".github/workflows/release.yml"')"; go; check "release.yml goes first" "$(did)" "$hold"
github "$(pr 3 feat main)" "$(feat),$(fix 90 '.path = ".github/workflows/release.yml" | .head_repository.full_name = "x/r"')"; go; check "but not a release.yml from somebody's copy" "$(did)" ""
github "$prs" "$(feat "" "" "" '.event = "push" | .head_branch = "v2.7.0" | .path = ".github/workflows/release.yml"'),$(fix)"; go; check "and is never held" "$(did)" "$first"
github "$prs" "$(feat),$(fix 30)"; go; check "it waits for less than a minute: nobody is held yet" "$(did)" "$first"
github "$prs" "$(feat "" "" "$(job 5 in_progress null 3 macos-26 300)"),$(fix)"; go; check "an ordinary job on a Mac is left alone" "$(did)" "$first"
github "$prs" "$(feat "" "" "$(job 4 in_progress null 9 ubuntu-latest 300),$(job 5 queued null 0 macos-26 300)"),$(fix)"; go; check "so is a run whose Linux job still runs" "$(did)" "$first"
github "$prs" "$(feat "" "" "$(job 5 pending null 0 macos-26 300)"),$(fix)"; go; check "and one that waits its turn in a concurrency group" "$(did)" "$first"
github "$prs" "$(feat "" "" "$(job 5 queued null 0 macos-26 660)"),$(fix)" '.["o/r"].heads.b = "feat"'; go; check "11 minutes without a Mac behind a release: held, not started again" "$(did)" "$hold $first"

cancelled=$(job 5 completed '"cancelled"' 0 macos-26 900) held=$(status feat "Mac queue" pending 7)
github "$prs" "$(feat completed cancelled "$cancelled")"; go; check "a run somebody cancelled is never started again" "$(did)" ""
github "$prs" "$(feat completed cancelled "$(job 5 completed '"cancelled"' 3 macos-26 900)")"; before "$held"; go; check "a held one is, though it just got a Mac" "$(did)" "$restart"
github "$(pr 3 newer main)" "$(feat completed cancelled "$cancelled")"; before "$held"; go; check "not a held pull request's older commit" "$(did)" ""
github "" "$(feat completed cancelled "$cancelled" '.event = "push" | .head_branch = "main"')"; before "$held"; go; check "a held push has no pull request" "$(did)" "$restart"
github "" "$(feat completed cancelled "$cancelled" '.event = "push" | .head_branch = "main"'),$(run 9 next in_progress "" "" '.event = "push" | .head_branch = "main" | .created_at = (now|todate)')"; before "$held"
go; check "but it waits for a newer run of its branch, which it could cancel" "$(did)" ""
github "$prs" "$(feat completed cancelled "$cancelled" ".created_at = \"$(ago 300000)\"")"; before "$held"; go; check "nor one from more than 3 days ago" "$(did)" ""
github "$(pr 3 feat main release-blocker),$(pr 4 fix main release-blocker)" "$(feat completed cancelled "$cancelled"),$(fix)"
before "$held,$(status feat "Release blocker" pending 7),$(status fix "Release blocker" pending 8)"; go; check "a held one gets the label: started again at once" "$(did)" "$restart"
github "$prs" "$(feat completed cancelled "$cancelled"),$(run 9 feat completed cancelled "$(job 15 completed '"cancelled"' 0 macos-26 900)" '.event = "workflow_dispatch"')"
before "$(status feat "Mac queue" pending 9),$held"; go; check "two held runs of one commit" "$(did)" "$restart POST actions/jobs/15/rerun POST statuses/feat Mac queue: success"
github "$prs" "$(feat completed cancelled "$cancelled")"; before "$(status feat "Mac queue" pending 9)"; go; check "a cancelled one, and another of its commit is held" "$(did)" ""

github "$prs" "$(feat),$(fix)"; echo "Mac queue: pending" > "$t/die"; go; check "it stops between the status and the cancel" "$(did)" "POST statuses/feat Mac queue: pending"
rm "$t/die"; cp "$t/github.json" "$t/half"; go; check "the next one cancels" "$(did)" "$hold $first"
cp "$t/half" "$t/github.json"; now "$(mac 8)"; go; check "or takes the status back" "$(did)" "POST statuses/feat Mac queue: success"
github "$prs" "$(feat completed cancelled "$cancelled")"; before "$held"; echo "jobs/5/rerun" > "$t/die"; go; check "it stops between the new start and the status" "$(did)" "POST actions/jobs/5/rerun"
rm "$t/die"; go; check "the next one says so, and starts nothing twice" "$(did)" "POST statuses/feat Mac queue: success"

github "$prs" "$(feat)"; eta "$(pr 9 there main release-blocker)" "$(run 70 there queued "" "$(job 71 queued null 0 macos-15-intel 90)"),$(run 72 other queued "" "$(job 73 queued null 0 macos-26 90)")"
PASSES=3 go; check "another project's release: held here, nothing done there" "$(did)" "$hold"
check "its name is in the status" "$(jq -r '.["o/r"].statuses[0].description' "$t/github.json" | cut -d' ' -f1-4)" "ETA #9 goes first"
check "and nobody waits here for it" "$(grep -c 'o/r/actions/runs?status=queued' "$t/calls")" 1
change '.["o/ETA"].runs[0].jobs[0].created_at = (now|todate)'; go; check "not started again while that one waits" "$(did)" ""
change '.["o/ETA"].runs[0].jobs[0].status = "in_progress"'; go; check "and then it is" "$(did)" "$restart"
for what in 'runs[?]status=queued' 'runs[?]status=in_progress' pulls runs/70/jobs; do
  eta "$(pr 9 there main release-blocker)" "$(run 70 there queued "" "$(job 71 queued null 0 macos-15-intel 90)")"
  github "$prs" "$(feat)" ".[\"o/ETA\"] = $(jq -c '.["o/ETA"]' "$t/github.json")"; echo "o/ETA/.*$what" > "$t/down"; go; a=$(did)
  now '.runs[0] |= (.status = "completed" | .conclusion = "cancelled" | .jobs[1] |= (.status = "completed" | .conclusion = "cancelled"))'; before "$held"; change '.["o/ODE"] = {pulls: [], runs: []}'
  POOL='ETA ODE r' go
  check "GitHub doesn't say of the other project ($what): neither held nor started again, and a warning" "$a$(did)$(grep '^::warning::' "$t/said" | grep -c ' in ETA') $(grep -c '^::warning::' "$t/said")" "1 1"
done
github "$prs" "$(fix)"; go; check "nothing to hold here: the others aren't asked" "$(grep -c o/ETA "$t/calls")" 0
for what in 'o/r/pulls' 'runs[?]status=queued' 'runs[?]status=in_progress'; do
  github "$prs" "$(feat),$(fix)"; echo "$what" > "$t/down"; go; check "GitHub doesn't say ($what): nobody is held" "$(did)" ""
done
for what in nothing 'o/r/pulls' 'runs/8/jobs' 'commits/feat/statuses' 'runs/7/jobs' 'runs[?]status=cancelled'; do
  github "$prs" "$(feat completed cancelled "$cancelled" '.event = "push" | .head_branch = "main"'),$(fix)"; before "$held"; now "$(mac 8)"; echo "$what" > "$t/down"; go
  n=0; [ "$what" != nothing ] || n=1
  check "GitHub doesn't say ($what): started again only if that is certain" "$(did | grep -c rerun)" $n
done

own="self-hosted macOS ARM64 eta-mac"
github "$prs" "$(feat "" "" "$(job 5 queued null 0 "$own" 300)"),$(run 8 fix queued "" "$(job 6 queued null 0 "$own" 90)")"
MAC='^eta-mac$' POOL='' go; check "our own Macs, by their label" "$(did)" "$hold $first"
check "no other project is asked" "$(grep -vc ' o/r/' "$t/calls")" 0
github "$prs" "$(feat "" "" "$(job 5 queued null 0 "$own" 300)"),$(fix)"; go; check "GitHub's Macs are not for those" "$(did)" "$first"
github "$prs" "$(feat "" "" "$(job 5 queued null 0 "$own" 900)")" '.["o/r"].heads.b = "feat"'; MAC='^eta-mac$' POOL='' go; check "they come when they come: no other kind after 10 minutes" "$(did)" ""

waits() { status fix "Release blocker" "$1" 8 "$2"; }
github "$prs" "$(fix 600),$(feat "" "" "$(job 5 in_progress null 3 macos-26 300)")" '.["o/r"].heads.b = "fix"'; before "$(waits pending 1740)"
go; check "a release waits 29 minutes" "$rc $(did | grep -c Release)" "0 0"
github "$prs" "$(fix 300),$(feat "" "" "$(job 5 in_progress null 3 macos-26 300)")" ".[\"o/r\"].statuses = [$(waits pending 1860),$(waits success 9000),$(waits failure 9900)]"
go; check "31 minutes: an error" "$rc $(did) $(grep -c '^::error::' "$t/said")" "1 POST statuses/fix Release blocker: failure 1"
check "with the minutes and the others" "$(jq -r '.["o/r"].statuses[0].description' "$t/github.json")" "No Mac for 31 minutes. 1 other Mac jobs of this project wait or run."
go; check "said once" "$rc $(did)" "0 "
now "$(mac 8)"; go; check "it got a Mac" "$rc $(did)" "0 $ended"
now '.runs[0] |= (.status = "queued" | .jobs[1] |= (.status = "queued" | .runner_id = 0))'; go; check "it waits again: a new count" "$rc $(did)" "0 $first"
now '.runs = []'; go; check "its run ended in the meantime" "$(did)" "$ended"
github "$prs" "$(fix)" ".[\"o/r\"].statuses = [$(waits pending 1860)]"; echo runs/8/jobs > "$t/down"; go; check "GitHub doesn't say whether it waits" "$rc $(did)" "0 "
github "$(pr 4 fix main)" "$(fix 300)" ".[\"o/r\"].statuses = [$(waits failure 60)]"; go; check "it lost the label" "$rc $(did)" "0 $ended"

github "$prs" "$(feat),$(fix)"; printf '%s\n' . ".[\"o/r\"] |= ($(mac 8))" . . > "$t/then"
PASSES=10 go; check "it looks again every minute until the release has its Mac" "$(did) $(wc -l < "$t/then")" "$hold $first $restart $ended 2"
github "$prs" "$(feat),$(fix)"; PASSES=10 go; check "10 times at most" "$(did) $(grep -c 'o/r/actions/runs?status=queued' "$t/calls")" "$hold $first 10"
github "$prs" "$(feat completed cancelled "$cancelled"),$(run 8 fix in_progress "" "$(job 4 in_progress null 9 ubuntu-latest 5)")"; before "$held"; go; check "the release's Mac job is still to come: nobody is started again" "$(did)" ""
github "$prs" "$(feat),$(run 8 fix in_progress "" "$(job 4 in_progress null 9 ubuntu-latest 5)")"; echo ".[\"o/r\"].runs[1].jobs += [$(job 6 queued null 0 macos-26 90)]" > "$t/then"
PASSES=2 go; check "and it is waited for" "$(did)" "$hold $first"
github "$prs" "$(feat),$(fix)"; echo 299 > "$t/left"; go; check "GitHub answers only 299 more times: those are for CI" "$rc $(did)$(cat "$t/calls" 2>/dev/null)" "0 "
echo 300 > "$t/left"; go; check "300: enough" "$(did)" "$hold $first"; rm "$t/left"
github "$prs" "$(feat completed cancelled "$cancelled"),$(run 8 fix completed failure "$linux,$(job 6 completed '"cancelled"' 0 macos-26 900)")" '.["o/r"].heads.b = "fix"'
before "$held"; go; check "GitHub gave up on the release's Mac job: started again, still first" "$(did)" "$first POST actions/jobs/6/rerun"
github "$prs" "$(feat completed failure "$cancelled" ".updated_at = \"$(ago 2000)\"")" '.["o/r"].heads.b = "feat"'; go; check "GitHub gave up on it more than half an hour ago" "$(did)" ""

wait_() {   # <what> <expected POSTs> <pull request> <its state and head now> <jobs>
  github "$([ -z "$4" ] || pr 3 "${4#* }" main | jq -c ".state = \"${4% *}\"")" "$(run 7 s in_progress "" "$5")"
  R=repos/o/r GITHUB_RUN_ID=7 PR=$3 SHA=s TRIES=3 POLL=0 bash -e "$t/wait.sh" > /dev/null 2>&1; rc=$?
  check "wait: $1" "$rc $(did)" "0 $2"
}
stop="POST actions/runs/7/cancel"
wait_ "no Mac came" "$stop" 3 "open s" "$linux,$(job 5 queued null 0 macos-26 600)"
wait_ "no Mac came, on main" "$stop" "" "" "$linux,$(job 5 queued null 0 macos-26 600)"
wait_ "a Mac came" "" 3 "open s" "$linux,$(job 5 in_progress null 3 macos-26 60)"
wait_ "it is done already" "" 3 "open s" "$(job 5 completed '"success"' 3 macos-26 60)"
wait_ "a newer commit" "$stop" 3 "open other" "$(job 5 queued null 0 macos-26 5)"
wait_ "the pull request is closed" "$stop" 3 "closed s" "$(job 5 queued null 0 macos-26 5)"
wait_ "GitHub doesn't answer about the pull request" "" 3 "" "$(job 5 in_progress null 3 macos-26 60)"
exit $bad
