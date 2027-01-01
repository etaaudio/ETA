#!/bin/sh
# Did this exact commit of a part already pass its own tests, in its own repository, on this kind of machine?
#   sh packaging/passed.sh eta-sender || sh eta-sender/tests/run.sh
# 0 only with a record of it on GitHub; no record, no network, changed files or no git: 1, and the tests run.
# The parts live in this repository, so the "own repository" check fails and the tests run.
# ALL_TESTS=1 runs them anyway. The records: the status "Mac" (packaging/mac-updates.sh) and ci.yml's Linux jobs.
PART=$1
[ -z "${ALL_TESTS:-}" ] && cd "$(dirname "$0")/../$1" 2>/dev/null || exit 1
[ "$(git rev-parse --show-toplevel 2>/dev/null)" = "$(pwd -P)" ] || exit 1   # not the commit of a repository around it
s=$(git status --porcelain 2>/dev/null) && [ -z "$s" ] && sha=$(git rev-parse HEAD) || exit 1
case "$(uname -sm)" in
    Darwin*) what=status name=Mac ;;
    "Linux x86_64") what=check-runs name="Linux (ubuntu-latest)" ;;
    "Linux aarch64") what=check-runs name="Linux (ubuntu-24.04-arm)" ;;
    *) exit 1 ;;
esac
get() { curl -fsS -m 15 ${GH_TOKEN:+-H "Authorization: Bearer $GH_TOKEN"} "https://api.github.com/repos/etaaudio/$(basename "$PART")/commits/$1" 2>/dev/null; }
passed() { get "$1/$what?per_page=100" | python3 -c '
import json, sys
d, sha, name = json.load(sys.stdin), sys.argv[1], sys.argv[2]
if "statuses" in d: ok = d["sha"] == sha and [s["state"] for s in d["statuses"] if s["context"] == name and "together" not in (s["description"] or "")] == ["success"]   # together with others: not itself
else: r = [c for c in d["check_runs"] if c["name"] == name and c["head_sha"] == sha]; ok = bool(r) and max(r, key=lambda c: c["id"])["conclusion"] == "success"
sys.exit(not ok)' "$1" "$name" 2>/dev/null; }
# a merge isn't tested again when it holds the files of a pull request that passed (tested.yml): then that one has the record
tree() { get "$1" | python3 -c 'import json, sys; d = json.load(sys.stdin); print(d["commit"]["tree"]["sha"], *[p["sha"] for p in d["parents"]][1:])' 2>/dev/null; }
merged() { t=$(tree "$sha") && p=${t#* } && [ "$p" != "$t" ] && u=$(tree "$p") && [ "${t%% *}" = "${u%% *}" ] && passed "$p"; }
passed "$sha" || merged || exit 1
echo "$1: this commit passed \"$name\" in its own repository; not tested again"
