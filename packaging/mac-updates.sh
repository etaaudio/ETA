#!/bin/sh
# Runs the Mac tests of ETA's projects on our own Mac, before GitHub's:  sh packaging/mac-updates.sh [repository...]
# For main and every open pull request of our own whose newest commit has no Mac test yet: tests/mac.sh, and its result
# on GitHub as the status "Mac" of that commit. An update of the parts that waits on the branch update-parts-mac
# (update-parts.yml) is tested the same way, and main moves to it when it passed.
# GitHub's Macs only when asked (ci.yml with mac): since 22 December 2026 they hardly ever come.
# It installs and releases nothing, and never runs a pull request from someone else's copy of a repository.
# One test at a time, at low priority. It uses this computer's own GitHub sign-in (git and gh), and tells GitHub
# nothing about this computer.
# shellcheck disable=SC2015,SC2048,SC2143   # names here have no spaces, and each "a && b || c" means just that
set -u
HUB=${HUB:-https://github.com/etaaudio}
WORK=${WORK:-$HOME/Library/Caches/eta-mac-updates}
# rustup's cargo before Homebrew's, which can't build for Intel; launchd's PATH has neither
PATH="$PATH:/opt/homebrew/bin:$HOME/.cargo/bin"
c=$(rustup which cargo 2>/dev/null) && PATH="$(dirname "$c"):$PATH"
export PATH
mkdir -p "$WORK" || exit 1
[ -n "${LOCKED:-}" ] || LOCKED=1 exec lockf -kt 0 "$WORK/lock" sh "$0" "$@"   # another one is running: leave

mac() { gh api "repos/etaaudio/$1/commits/$2/status" -q '[.statuses[]|select(.context=="Mac")][0].state // ""'; }

# <repository> <commit>: 0 if tests/mac.sh passes, and says so on GitHub. Twice, as a busy Mac can fail a timing test.
try() {
    git submodule -q deinit -f --all   # else a commit with other parts, or none, leaves them half there
    git checkout -q -f "$2" && git clean -qffdx && git submodule -q sync --recursive \
        && git submodule -q update --init --recursive --force && git submodule -q foreach --recursive 'git clean -qffdx' || return 2
    [ -e tests/mac.sh ] || return 2   # older than these tests
    echo "$1: testing $(git log -1 --format='%h %s')"
    state=failure
    for _ in 1 2; do nice -n 15 sh tests/mac.sh > "$WORK/$1.log" 2>&1 && { state=success; break; }; done
    gh api "repos/etaaudio/$1/statuses/$2" -f context=Mac -f state=$state -f description="tests/mac.sh on our own Mac" --silent
    echo "$1: $state"
    [ $state = success ] || { echo "See $WORK/$1.log"; tail -5 "$WORK/$1.log"; return 1; }
}

update() {   # repository: 0 when there was nothing to do or main moved, 1 when the update failed
    sha=$(git rev-parse -q --verify origin/update-parts-mac) || return 0
    main=$(git rev-parse origin/main)
    [ "$(git rev-parse "$sha^")" = "$main" ] || { echo "$1: main moved since; GitHub makes a new update"; return 0; }
    # only links to parts, and the release number that comes with them, may differ from main
    [ -z "$(git diff --raw "$main" "$sha" | grep -v -e '^:160000 160000 ' -e '[[:blank:]]VERSION$')" ] || { echo "$1: the update changes more than links; left alone"; return 1; }
    git checkout -q -f "$sha" && git submodule -q sync && git submodule -q update --init --force || return 1
    for p in $(git config -f .gitmodules --get-regexp '\.path$' | cut -d' ' -f2); do
        git -C "$p" fetch -q origin main && git -C "$p" merge-base --is-ancestor HEAD FETCH_HEAD \
            || { echo "$1: $p isn't on its own main; left alone"; return 1; }
    done
    [ "$(mac "$1" "$sha")" = success ] || try "$1" "$sha" || {
        # on update-parts, GitHub knows it as one that failed and doesn't offer it again
        git push -q -f origin "$sha:refs/heads/update-parts" && git push -q origin :refs/heads/update-parts-mac
        echo "$1: the update failed; main stays"; return 1
    }
    git push -q origin "$sha:refs/heads/main" || { echo "$1: passed, but main could not be moved"; return 1; }
    git push -q origin :refs/heads/update-parts-mac
    echo "$1: main is now $(git rev-parse --short "$sha")"
}

one() {
    d=$WORK/$1 bad=0
    [ -d "$d/.git" ] || git clone -q "$HUB/$1" "$d" || return 1
    cd "$d" && git fetch -q --no-recurse-submodules --prune origin || return 1
    update "$1" || bad=1
    git fetch -q --no-recurse-submodules --prune origin
    # pull requests first, newest on top: they wait for this
    for sha in $(gh api "repos/etaaudio/$1/pulls?state=open&per_page=100" -q '.[]|select(.head.repo.full_name==.base.repo.full_name)|.head.sha'
        git rev-parse origin/main); do
        [ -n "$(git branch -r --contains "$sha" 2>/dev/null)" ] || continue   # not on a branch of ours
        s=$(mac "$1" "$sha") && [ -z "$s" ] || continue
        try "$1" "$sha"; [ $? != 1 ] || bad=1
    done
    return $bad
}

bad=0
for r in ${*:-eta-protocol eta-sender ETA bae-sender}; do (one "$r") || bad=1; done
exit $bad
