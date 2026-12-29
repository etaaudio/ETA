#!/bin/sh
# packaging/mac-first.sh: who goes first, whose Mac job waits behind it, and that each one cancelled is started again. A made-up GitHub.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd); d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
mkdir "$d/bin"; export D="$d" R=repos/x/y RUN=1 PAUSE=0 TRIES=3 PATH="$d/bin:$PATH"
cat > "$d/bin/gh" <<'G'
#!/bin/sh
[ "$2" != -X ] || { echo "$4" >> "$D/did"; exit 0; }
q=; f=$(echo "${2%%\?*}" | tr / _); shift 2
while [ $# -gt 0 ]; do [ "$1" != -q ] || q=$2; shift; done
jq -r "$q" "$D/$f"
G
chmod +x "$d/bin/gh"
pr() { echo "{\"title\":\"$2\",\"labels\":[$3]}" > "$d/repos_x_y_pulls_$1"; }
job() { echo "{\"id\":$1,\"labels\":[\"$2\"],\"status\":\"$3\",\"runner_id\":$4}"; }
run() {   # <run and pull request> <state of its Linux job> <runner of its Mac job, 0: none yet>
    r="{\"id\":$1,\"event\":\"pull_request\",\"status\":\"queued\",\"head_branch\":\"b$1\",\"head_sha\":\"s$1\",\"pull_requests\":[{\"number\":$1}]}"
    echo "$r" > "$d/repos_x_y_actions_runs_$1"; echo "$r" >> "$d/runs"
    echo "{\"object\":{\"sha\":\"${4:-s$1}\"}}" > "$d/repos_x_y_git_ref_heads_b$1"
    m=queued; [ "$3" = 0 ] || m=in_progress
    echo "{\"jobs\":[$(job "${1}1" ubuntu-latest "$2" 5),$(job "${1}2" macos-15-intel $m "$3")]}" > "$d/repos_x_y_actions_runs_$1_jobs"; }
check() { : > "$d/did"; jq -s '{workflow_runs: .}' "$d/runs" > "$d/repos_x_y_actions_runs"
    sh "$here/packaging/mac-first.sh" > "$d/out" || { cat "$d/out"; exit 1; }
    got=$(sort -u "$d/did" | sed 's|repos/x/y/actions/||' | tr '\n' ' '); [ "$got" = "$2" ] || { echo "FAIL: $1: $got"; cat "$d/out"; exit 1; }; echo "ok: $1"; }
yes='jobs/22/rerun runs/2/cancel '
start() { : > "$d/runs"; run 1 completed 0; run 2 completed 0; pr 2 "feat: a thing" ""; }
start; pr 1 "ci(mac): faster" "";                          check "a ci: title goes first" "$yes"
pr 1 "Faster" '{"name":"ci-speed"}';                      check "so does the label ci-speed" "$yes"
pr 1 "Crash" '{"name":"release-blocker"}';                check "and release-blocker" "$yes"
pr 1 "Citrus theme" "";                                   check "any other waits in turn" ""
pr 1 "ci: faster" ""; pr 2 "CI: build once" "";            check "two that go first leave each other alone" ""
pr 1 "ETA 2.7.0-beta.1" "";                               check "a release goes before CI speed" "$yes"
pr 1 "feat: a fix" '{"name":"2.7"}';                      check "so does the label 2.7" "$yes"
pr 1 "ci: faster" ""; pr 2 "2.7.0, with parts" "";        check "CI speed doesn't go before a release" ""
start; pr 1 "ci: faster" ""; run 3 completed 9; pr 3 "x" ""; run 4 in_progress 0; pr 4 "x" ""; check "a job that has a Mac, and a run with others going, are left alone" "$yes"
start; run 2 completed 0 moved;                           check "a branch that moved on isn't started again" 'runs/2/cancel '
start; run 1 completed 9;                                 check "it has a Mac already: nobody is cancelled" ""
start; run 3 completed 0; pr 3 "x" ""
j="$d/repos_x_y_actions_runs_3_jobs"; jq '.jobs += [{"id":30,"labels":["macos-15-intel"],"status":"completed","runner_id":7}]' "$j" > "$j.new"; mv "$j.new" "$j"
check "a job on Apple Silicon that waits after its Intel one gives way too" 'jobs/22/rerun jobs/32/rerun runs/2/cancel runs/3/cancel '
start; j="$d/repos_x_y_actions_runs_1_jobs"; jq '.jobs[1].status = "completed" | .jobs[1].runner_id = 9 | .jobs += [{"id":13,"labels":["macos-26"],"status":"pending","runner_id":0}]' "$j" > "$j.new"; mv "$j.new" "$j"
check "its own Apple Silicon job goes first as well" "$yes"
