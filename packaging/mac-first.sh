#!/bin/sh
# Some pull requests get their Mac before the others:  R=repos/<owner>/<repository> RUN=<id of a run of ci.yml> sh packaging/mac-first.sh
# mac-first.yml calls it for every run of CI. GitHub serves waiting jobs in turn, and the organization has 5 Mac jobs at a time. So, while the
# Mac job of a pull request that goes first waits, the waiting ones of the repository's pull requests of a lower rank are cancelled, and then started
# again, behind it. A job that has a Mac is never stopped, nor a run with anything else still going.
# SPDX-License-Identifier: MIT
# shellcheck disable=SC2016   # the $ in single quotes are jq's
set -eu

# Pull request $1's rank, and the rule that gives it. The higher one goes first; 0 waits in turn. A new rule is one more line.
rank() {
    gh api "$R/pulls/$1" -q '[.labels[].name] as $l
        | if ($l|any(. == "release-blocker" or . == "2.7")) or (.title|test("^(ETA )?[0-9]+\\.[0-9]+")) then "2 release"
          elif ($l|index("ci-speed")) or (.title|test("^(ci|perf\\(ci\\))[(:!]"; "i")) then "1 ci-speed"
          else "0" end'
}
# "<id> <state>" of run $1's Mac job on GitHub's Macs that isn't done yet: waiting, going (it has a Mac), or alone if it waits and all else is done
mac() {
    gh api "$R/actions/runs/$1/jobs?per_page=100" -q '
        ([.jobs[]|select(.status != "completed" and any(.labels[]; startswith("macos-")))][0]) as $m | if $m == null then "" else
        "\($m.id) \(if ($m.runner_id // 0) != 0 then "going"
            elif all(.jobs[]|select(.id != $m.id); .status == "completed") then "alone" else "waiting" end)" end'
}

pr=$(gh api "$R/actions/runs/$RUN" -q 'select(.event == "pull_request").pull_requests[0].number // ""')
[ -n "$pr" ] || { echo "Not a pull request of this repository."; exit 0; }
why=$(rank "$pr")
[ "$why" != 0 ] || { echo "#$pr waits in turn."; exit 0; }
echo "#$pr goes first: ${why#* }."

back=$(mktemp); trap 'rm -f "$back"' EXIT   # "<run> <job> <branch> <commit>" of what was cancelled
bad=0
again() {
    while read -r run job branch sha; do
        [ "$(gh api "$R/git/ref/heads/$branch" -q .object.sha)" = "$sha" ] || { echo "$branch has moved on, or is gone."; continue; }
        n=0
        until gh api -X POST "$R/actions/jobs/$job/rerun" --silent 2>/dev/null; do   # refused until the run has ended
            n=$((n + 1)); [ $n -lt 20 ] || { echo "::error::$branch: its Mac job was cancelled and could not be started again. Start run $run again."; bad=1; break; }
            sleep "${PAUSE:-15}"
        done
    done < "$back"
    : > "$back"
}

i=0
while [ $i -lt "${TRIES:-400}" ]; do   # until the run ends: its arm64 job comes after its Intel one
    i=$((i + 1))
    case $(mac "$RUN") in
        *" waiting" | *" alone")
            gh api "$R/actions/runs?event=pull_request&per_page=100" -q '.workflow_runs[]|select(.status != "completed")|"\(.id) \(.pull_requests[0].number // "") \(.head_branch) \(.head_sha)"' |
            while read -r run other branch sha; do
                [ "$other" != "$pr" ] && [ -n "$sha" ] && m=$(mac "$run") && [ "${m#* }" = alone ] && r=$(rank "$other") && [ "${r%% *}" -lt "${why%% *}" ] || continue
                gh api -X POST "$R/actions/runs/$run/cancel" --silent && echo "$run ${m% *} $branch $sha" >> "$back" && echo "#$other lets it go first."
            done ;;
        *)
            again
            [ "$(gh api "$R/actions/runs/$RUN" -q .status)" != completed ] || break ;;
    esac
    sleep "${PAUSE:-15}"
done
again
exit $bad
