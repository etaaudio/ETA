#!/usr/bin/env bash
# parts-look.yml and parts-land.yml, their own steps taken out of the files, against real git repositories and a
# GitHub made of a folder (the `gh` below):   bash tests/parts_flow_test.sh
# Needs jq and python3 with yaml, as on GitHub's ubuntu-latest.
set -u
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
export GIT_CONFIG_GLOBAL=$t/gitconfig GIT_CONFIG_NOSYSTEM=1
git config --global protocol.file.allow always; git config --global init.defaultBranch main
git config --global user.name t; git config --global user.email t@example.com
python3 - "$here" "$t" <<'PY'
import sys, yaml
here, t = sys.argv[1:]
for name, job in ("look", "look"), ("land", "land"):
    steps = yaml.safe_load(open(f"{here}/.github/workflows/parts-{name}.yml"))["jobs"][job]["steps"]
    open(f"{t}/{name}.sh", "w").write([s["run"] for s in steps if "run" in s][-1])
PY

# GitHub: pulls.json, runs.json (ci.yml's), checks.json, statuses.json, protected (required checks), log (every write).
mkdir "$t/bin"; cat > "$t/bin/gh" <<'PY'
#!/usr/bin/env python3
import json, os, subprocess, sys
G = os.environ["FAKE"]; hub = os.environ["HUB"]; app = os.environ["GH_TOKEN"] == "app"
def load(f): return json.load(open(f"{G}/{f}.json"))
def save(f, x): json.dump(x, open(f"{G}/{f}.json", "w"))
def log(x): open(f"{G}/log", "a").write(x + "\n")
def die(x): print("gh: " + x, file=sys.stderr); sys.exit(1)
def git(*a): return subprocess.run(("git", "-C", hub) + a, capture_output=True, text=True).stdout.strip()
def flag(x): return os.path.exists(f"{G}/{x}")
a = sys.argv[1:]
if a[:2] == ["workflow", "run"]: log("run " + " ".join(a[2:])); sys.exit()
assert a.pop(0) == "api"
path = q = None; method = None; f = {}
while a:
    x = a.pop(0)
    if x == "-q": q = a.pop(0)
    elif x == "-X": method = a.pop(0)
    elif x == "-f": k, v = a.pop(0).split("=", 1); f[k] = v
    elif x in ("--silent", "--paginate"): pass
    else: path = x
method = method or ("POST" if f else "GET")
p, _, query = path.partition("?"); query = dict(x.split("=", 1) for x in query.split("&") if x)
p = p.split("/")[3:]; pulls = load("pulls")
if method != "GET" and not app: die("Resource not accessible by integration (HTTP 403)")
head = git("rev-parse", "-q", "--verify", "refs/heads/update-parts")
for x in pulls:   # an open pull request follows its branch, and closes with it
    if x["state"] == "open":
        if head: x["head"]["sha"] = head
        else: x["state"] = "closed"
def start(x):   # CI starts only for what the app does
    if not flag("no-ci"): r = load("runs"); r.append(dict(id=100 + len(r), head_sha=x["head"]["sha"], status="queued", conclusion=None)); save("runs", r)
out = {}
if p == ["pulls"] and method == "GET":
    out = [x for x in pulls[::-1] if query["state"] in ("all", x["state"])]
elif p == ["pulls"]:
    if any(x["state"] == "open" for x in pulls): die("A pull request already exists (HTTP 422)")
    x = dict(number=len(pulls) + 1, state="open", merged=False, head=dict(sha=head), mergeable_state="blocked", body=f["body"]); pulls.append(x)
    log(f"open {x['number']} {f['base']}"); start(x); out = x
elif p[0] == "pulls" and p[-1] == "merge":
    x = pulls[int(p[1]) - 1]; log(f"merge {f['merge_method']}")
    if flag("refuse"): die("Changes must be made through review (HTTP 405)")
    if flag("down"): die("Server Error (HTTP 502)")
    assert f["sha"] == x["head"]["sha"]
    c = git("commit-tree", "-p", "main", "-p", head, "-m", "Merge", head + "^{tree}")
    git("update-ref", "refs/heads/main", c); git("update-ref", "-d", "refs/heads/update-parts"); x.update(state="closed", merged=True)
elif p[0] == "pulls":
    x = pulls[int(p[1]) - 1]
    if method == "PATCH":
        if f.get("state") == "open" and flag("down-once"): os.remove(f"{G}/down-once"); die("Server Error (HTTP 502)")
        if f.get("state") == "open" and x["state"] == "closed": start(x)
        if "state" in f: log(f"{f['state']} {x['number']}")
        x.update(f)
    elif flag("then"):   # what happens on GitHub between two looks
        save("pulls", pulls); s = open(f"{G}/then").read(); os.remove(f"{G}/then"); subprocess.run(["bash", "-c", s], check=True, cwd=G); pulls = load("pulls"); x = pulls[int(p[1]) - 1]
    out = x
elif p[0] == "issues": log("comment " + f["body"])
elif p[:2] == ["actions", "workflows"]: out = dict(workflow_runs=[r for r in load("runs") if r["head_sha"] == query["head_sha"]])
elif p[:2] == ["actions", "runs"]: out = load("jobs")
elif p[-1] == "check-runs": out = load("checks")
elif p[-1] == "status": out = load("statuses")
elif p[0] == "branches": out = dict(protection=dict(required_status_checks=dict(contexts=load("protected"))))
elif p[0] == "rules": out = [dict(type="deletion"), dict(type="required_status_checks", parameters=dict(required_status_checks=[dict(context=c) for c in load("ruled")]))]
else: die("not here: " + path)
save("pulls", pulls)
if q: sys.exit(subprocess.run(["jq", "-r", q], input=json.dumps(out), text=True).returncode)
PY
chmod +x "$t/bin/gh"

n=0 bad=0
project() {   # a project that links one part, which has moved
  n=$((n + 1)); d=$t/$n; mkdir -p "$d/gh"
  export HUB=$d/hub.git FAKE=$d/gh
  git init -q "$d/part"; echo 2.6.0 > "$d/part/VERSION"; git -C "$d/part" add -A; git -C "$d/part" commit -qm one
  git init -q --bare "$HUB"; git clone -q "$HUB" "$d/work" 2>/dev/null
  git -C "$d/work" submodule -q add "$d/part" eta-protocol; echo 2.6.0 > "$d/work/VERSION"; "$@"
  git -C "$d/work" add -A; git -C "$d/work" commit -qm start; git -C "$d/work" push -q origin main
  part; before=$(main)
  for f in pulls runs checks; do echo '[]' > "$FAKE/$f.json"; done
  echo '{"check_runs":[]}' > "$FAKE/checks.json"; echo '{"statuses":[]}' > "$FAKE/statuses.json"; echo '{"jobs":[]}' > "$FAKE/jobs.json"
  echo '["Linux","Hygiene"]' > "$FAKE/protected.json"; echo '["Ruled"]' > "$FAKE/ruled.json"; : > "$FAKE/log"
}
part() { git -C "$d/part" commit -q --allow-empty -m "Fixes #12"; }
moves() { echo x >> "$d/work/other"; git -C "$d/work" pull -q --no-recurse-submodules origin main; git -C "$d/work" add other; git -C "$d/work" commit -qm other; git -C "$d/work" push -q origin main; }
main() { git -C "$HUB" rev-parse main; }
has() { git -C "$HUB" rev-parse -q --verify "refs/heads/$1" > /dev/null; }
# <conclusion of ci.yml> [<of the required check Hygiene>]: what the tests on the newest pull request commit gave
tests() { cat <<E
jq '.[-1] += {status: "completed", conclusion: "$1"}' runs.json > x && mv x runs.json
echo '{"check_runs":[{"id":1,"name":"Linux","conclusion":"success"},{"id":2,"name":"Ruled","conclusion":"skipped"}${2+,{\"id\":3,\"name\":\"Hygiene\",\"conclusion\":\"$2\"\}}]}' > checks.json
E
}
step() {   # look | land: runs the step in a new checkout, as a runner does
  local ref=main; [ "$1" = look ] || ref=$sha
  rm -rf "${d:?}/run"; git clone -q "$HUB" "$d/run"; git -C "$d/run" checkout -q "$ref"
  [ "$1" = land ] || git -C "$d/run" submodule -q update --init
  : > "$d/out"
  (cd "$d/run" && env PATH="$t/bin:$PATH" GITHUB_OUTPUT="$d/out" GITHUB_REPOSITORY=etaaudio/x GITHUB_REPOSITORY_OWNER=etaaudio \
    GITHUB_SERVER_URL=https://github.com GITHUB_RUN_ID=1 GH_TOKEN=github APP_TOKEN=app BRANCH=main SHA="${sha:-}" \
    AGAIN="${AGAIN:-false}" DRY="${DRY:-false}" MAC="${MAC:-true}" WAIT="${WAIT:-20}" POLL=0.1 bash -e "$t/$1.sh") > "$d/said" 2>&1
  code=$?; [ "$1" = land ] || sha=$(sed -n 's/^sha=//p' "$d/out")
}
is() {   # <what> <test...>
  local what=$1; shift
  if "$@"; then echo "ok   $what"; else echo "FAIL $what (exit $code)"; cat "$d/said" "$FAKE/log"; bad=1; fi
}
logged() { grep -q -- "$1" "$FAKE/log"; }
count() { [ "$(grep -c -- "$1" "$FAKE/log")" = "$2" ]; }
said() { grep -q -- "$1" "$d/said"; }
none() { ! "$@"; }
beta() { mkdir -p "$d/work/.github/workflows"; echo x > "$d/work/.github/workflows/beta.yml"; }
macs() { mkdir -p "$d/work/tests"; echo x > "$d/work/tests/mac.sh"; }

echo "== passes"
project beta; step look; is "a newer part goes to update-parts" test -n "$sha"
tests success success > "$FAKE/then"; step land
is "merged with a merge commit" test "$(git -C "$HUB" rev-parse main^1 main^2 | xargs)" = "$before $sha"
is "it was a pull request to main" logged "^open 1 main"
is "beta.yml gets the pull request's ci.yml run" logged "run beta.yml .* run=100"
is "update-parts is gone" none has update-parts
is "a part's 'Fixes #12' is in a code block" jq -e '.[0].body|test("~~~text\n[^~]*Fixes #12[^~]*~~~")' "$FAKE/pulls.json"
step look; is "then every part is up to date" said "Every part is up to date"

echo "== a test fails"
project; step look; tests failure > "$FAKE/then"; echo '{"jobs":[{"name":"Linux","conclusion":"failure"},{"name":"macOS","conclusion":"cancelled"}]}' > "$FAKE/jobs.json"; step land
is "the run is red" test $code = 1; is "main stays" test "$(main)" = "$before"
is "the pull request says why" logged "comment Not merged. ci.yml: Linux "; is "and is closed" logged "^closed 1"
step look; is "not tried again" test -z "$sha"; is "and it says so" said "failed or was closed before"
AGAIN=true step look; is "by hand it is" test -n "$sha"; tests success success > "$FAKE/then"; step land; is "and lands" test "$(git -C "$HUB" rev-parse main^2)" = "$sha"
project; step look; tests failure > "$FAKE/then"; echo '{"jobs":[{"name":"Linux","conclusion":"failure"}]}' > "$FAKE/jobs.json"; step land
part; step look; is "a newer part is tried" test -n "$sha"

echo "== required checks"
project; step look; tests success failure > "$FAKE/then"; step land
is "a required check outside ci.yml fails" logged 'comment Not merged. The required check "Hygiene": failure'; is "main stays" test "$(main)" = "$before"
project; step look; tests success > "$FAKE/then"; WAIT=2 step land
is "a required check that never starts" logged 'required check "Hygiene" did not start'; is "main stays" test "$(main)" = "$before"
project; step look; touch "$FAKE/no-ci"; WAIT=2 step land; is "ci.yml never starts" logged "ci.yml did not start"
project; step look; tests success success > "$FAKE/then"; touch "$FAKE/refuse"; step land
is "GitHub refuses the merge three times" count "^merge merge" 3; is "then it is closed" logged "^closed 1"; is "the run is red" test $code = 1
project; step look; tests success success > "$FAKE/then"; touch "$FAKE/down"; WAIT=3 step land
is "GitHub is down: no refusal, left open" test "$code $(jq -r '.[0].state' "$FAKE/pulls.json")" = "0 open"
project; step look; tests cancelled > "$FAKE/then"; echo '{"jobs":[{"name":"card","conclusion":"cancelled","runner_id":7}]}' > "$FAKE/jobs.json"; step land
is "a test that hangs is a failure" logged "comment Not merged. ci.yml: card"; step look; is "not tried again" test -z "$sha"

echo "== no result"
project; step look; tests cancelled > "$FAKE/then"; echo '{"jobs":[{"name":"macOS","conclusion":"cancelled","runner_id":0}]}' > "$FAKE/jobs.json"; step land
is "no runner is no failure" test $code = 0; is "update-parts is gone" none has update-parts
step look; is "the next look tries again" test -n "$sha"

echo "== mac-again.yml starts it again between two looks"
again='jq ".[-1] += {status: \"queued\", conclusion: null}" runs.json > x && mv x runs.json'
for c in cancelled failure; do   # cancelled by mac-again.yml, or given up by GitHub
  project; step look; echo '{"jobs":[{"name":"macOS","conclusion":"cancelled","runner_id":0}]}' > "$FAKE/jobs.json"
  { tests $c; echo "cat > then <<'THEN'"; echo "$again"; echo "cat > then <<'LAST'"; tests success success; printf 'LAST\nTHEN\n'; } > "$FAKE/then"; step land
  is "$c: it lands in the same pull request" test "$(git -C "$HUB" rev-parse main^2) $(jq length "$FAKE/pulls.json")" = "$sha 1"
  is "$c: and was never closed" none logged "^closed"
done
project; step look; first=$sha; tests cancelled > "$FAKE/then"; echo '{"jobs":[{"name":"macOS","conclusion":"cancelled","runner_id":0}]}' > "$FAKE/jobs.json"; WAIT=0 step land
is "seen only once when the time is up: left open" test "$code $(jq -r '.[0].state' "$FAKE/pulls.json")" = "0 open"; step look; is "the next look goes on with it" test "$sha" = "$first"

echo "== held for a release (mac-again.yml)"
project; step look; first=$sha; tests cancelled > "$FAKE/then"; echo '{"jobs":[{"name":"macOS","conclusion":"cancelled","runner_id":0}]}' > "$FAKE/jobs.json"
echo '{"statuses":[{"context":"Mac queue","state":"pending"}]}' > "$FAKE/statuses.json"; WAIT=1 step land
is "left open" test "$code $(jq -r '.[0].state' "$FAKE/pulls.json")" = "0 open"; step look; is "the next look goes on with it" test "$sha" = "$first"
echo '{"statuses":[{"context":"Mac queue","state":"success"}]}' > "$FAKE/statuses.json"; (cd "$FAKE" && bash -c "$(tests success success)"); step land
is "and it lands once it was tested" test "$(git -C "$HUB" rev-parse main^2)" = "$first"

echo "== still being tested"
project; step look; first=$sha; WAIT=1 step land; is "left open" test "$code $(jq -r '.[0].state' "$FAKE/pulls.json")" = "0 open"
DRY=true step look; is "a dry run hands on nothing" test -z "$sha"
moves; step look; is "the next look goes on with it, also after main moved in other files" test "$sha" = "$first"
(cd "$FAKE" && bash -c "$(tests success success)"); step land; is "and it lands, in the same pull request" test "$(git -C "$HUB" rev-parse main^2) $(jq length "$FAKE/pulls.json")" = "$first 1"
project; step look; WAIT=1 step land; part; step look; touch "$FAKE/down-once"; WAIT=1 step land
is "a newer part takes the open pull request over and starts its tests" test "$(jq length "$FAKE/pulls.json") $(jq -r '.[-1].head_sha' "$FAKE/runs.json")" = "1 $sha"
project; step look; first=$sha; step look; is "an update that got no pull request is taken up again" test "$sha" = "$first"
project; step look; WAIT=1 step land; part
printf '#!/bin/sh\nwhile read -r old new ref; do [ "${old#0000}" != "$old" ] || [ "${new#0000}" != "$new" ] || exit 1; done\n' > "$HUB/hooks/pre-receive"; chmod +x "$HUB/hooks/pre-receive"
step look; is "update-parts can only be made anew: it is" test "$(git -C "$HUB" rev-parse update-parts)" = "$sha"

echo "== main moved"
for s in dirty behind; do
  project; step look; echo "jq '.[0].mergeable_state = \"$s\"' pulls.json > x && mv x pulls.json" > "$FAKE/then"; step land
  is "$s: nothing merged" none logged "^merge"; is "$s: no failure" test $code = 0; step look; is "$s: the next look makes a new one" test -n "$sha"
done

echo "== a person"
project; step look; echo "jq '.[0].state = \"closed\"' pulls.json > x && mv x pulls.json" > "$FAKE/then"; step land
is "closes it: no failure" test $code = 0; step look; is "and it stays closed" test -z "$sha"

echo "== the Mac"
project macs; step look; first=$sha; tests success success > "$FAKE/then"; step land
is "waits on update-parts-mac" test "$(git -C "$HUB" rev-parse update-parts-mac) $(main)" = "$sha $before"
echo '{"statuses":[{"context":"Mac","state":"success"}]}' > "$FAKE/statuses.json"; step look; step land
is "lands once the Mac passed" test "$(git -C "$HUB" rev-parse main^2)" = "$first"; is "update-parts-mac is gone" none has update-parts-mac
project macs; step look; tests success success > "$FAKE/then"; echo '{"statuses":[{"context":"Mac","state":"failure"}]}' > "$FAKE/statuses.json"; step land
is "fails with the Mac" test "$code $(main)" = "1 $before"
project macs; step look; tests success success > "$FAKE/then"; MAC=false step land; is "wait-for-mac: false doesn't wait" test "$(git -C "$HUB" rev-parse main^2)" = "$sha"

[ $bad = 0 ] && echo "parts_flow_test: all passed"
exit $bad
