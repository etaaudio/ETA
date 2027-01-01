#!/bin/sh
# Runs the Mac tests of ETA's projects on our own Mac, before GitHub's:  sh packaging/mac-updates.sh [repository...]
# For main and every open pull request of our own whose newest commit has no Mac test yet: tests/mac.sh, and its result
# on GitHub as the status "Mac" of that commit. An update of the parts that waits on the branch update-parts-mac
# (update-parts.yml) is tested the same way, and Update parts merges its pull request when it passed: nothing here pushes to main.
# When a part of eta-sender, eta-player or ETA has moved, it starts that project's update-parts.yml, which by itself
# looks once an hour. Not for the projects where an update ends in a beta.
# Only private repositories are tested here. A public one's tests run on GitHub's Macs (its ci.yml): of those, only the parts are looked at.
# It installs and releases nothing, and never runs a pull request from someone else's copy of a repository.
# Pull requests that wait at the same time and don't conflict are tested once, merged together, and each gets the result.
# So is a stack, pull requests that build on each other: its top holds them all. Drafts aren't part of that,
# nor pull requests into release/*, as they don't go into main. When it fails, each is tested by itself; so is one that conflicts. When all are merged,
# main holds what was tested, and isn't tested again; when only some are, it is.
# One test for each change: a commit that has a result is left alone, and so is a merge with the files of a pull request
# that passed by itself. A session that tests a change itself takes the same lock, and says so on GitHub once the commit is there:
#   lockf -k ~/Library/Caches/eta-mac-updates/lock sh tests/mac.sh
#   gh api repos/etaaudio/<repository>/statuses/<commit> -f context=Mac -f state=success -f description="tests/mac.sh on our own Mac"
# launchd must start it with ProcessType Interactive: it slows other jobs down, and then the timing tests fail.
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
# as mac, but "" if it passed only together with others
alone() { gh api "repos/etaaudio/$1/commits/$2/status" -q '[.statuses[]|select(.context=="Mac")][0]|select(.description // ""|contains("together")|not).state // ""'; }
say() { gh api "repos/etaaudio/$1/statuses/$2" -f context=Mac -f state="$3" -f description="$4" --silent; }
# <repository> <commit>: 0 if its files passed: those of several pull requests together, or, for a merge, of the one it merged, by itself
same() { grep -qx "$(git rev-parse "$2^{tree}")" "$WORK/$1.together" 2>/dev/null && return 0
    p=$(git rev-parse -q --verify "$2^2") && git diff --quiet "$2" "$p" && [ "$(alone "$1" "$p")" = success ]; }

# <commit>: 0 if it changes nothing that a Mac uses: texts, and the recipes of Arch and Gentoo
texts() { b=$(git merge-base origin/main "$1") && [ "$b" != "$(git rev-parse "$1")" ] \
    && [ -z "$(git diff --name-only "$b" "$1" -- . ':!*.md' ':!docs' ':!packaging/arch' ':!packaging/gentoo')" ]; }

# <repository> <commit> [<commits to say it of, if others>]: 0 if tests/mac.sh passes, and says so on GitHub. Twice, as a busy Mac can fail a timing test.
# 1 if it fails, 2 if it was not tested, as there was no getting its files or it is older than these tests.
files() {   # <commit>: the files of that commit, whether the parts are gitlinks or already in the tree
    if git cat-file -e "$1:.gitmodules" 2>/dev/null; then
        git submodule -q deinit -f --all   # else a commit with other parts, or none, leaves them half there
        git checkout -q -f "$1" && git clean -qffdx && git submodule -q sync --recursive \
            && git submodule -q update --init --recursive --force && git submodule -q foreach --recursive 'git clean -qffdx'
    else
        git checkout -q -f "$1" && git clean -qffdx
    fi
}

try() {
    files "$2" || return 2
    [ -e tests/mac.sh ] || return 2   # older than these tests
    echo "$1: testing $(git log -1 --format='%h %s')"
    state=failure
    for _ in 1 2; do nice -n 15 sh tests/mac.sh > "$WORK/$1.log" 2>&1 && { state=success; break; }; done
    echo "$1: $state"
    if [ $# = 2 ]; then say "$1" "$2" $state "tests/mac.sh on our own Mac"
    elif [ $state = success ]; then
        git rev-parse "$2^{tree}" >> "$WORK/$1.together"
        for h in $3; do say "$1" "$h" success "tests/mac.sh on our own Mac, together with the others that waited"; done
    fi
    [ $state = success ] || { echo "See $WORK/$1.log"; tail -5 "$WORK/$1.log"; return 1; }
}

update() {   # repository: 0 when there was nothing to do or it passed, 1 when the update failed
    git cat-file -e origin/main:.gitmodules 2>/dev/null || return 0   # parts already in the tree
    sha=$(git rev-parse -q --verify origin/update-parts-mac) || return 0
    main=$(git rev-parse origin/main)
    [ "$(git rev-parse "$sha^")" = "$main" ] || { echo "$1: main moved since; GitHub makes a new update"; return 0; }
    # only links to parts, and the release number that comes with them, may differ from main
    [ -z "$(git diff --raw "$main" "$sha" | grep -v -e '^:160000 160000 ' -e '[[:blank:]]VERSION$')" ] || { echo "$1: the update changes more than links; left alone"; return 1; }
    files "$sha" || return 1
    new=0
    for p in $(git config -f .gitmodules --get-regexp '\.path$' | cut -d' ' -f2); do
        git -C "$p" diff --quiet "$(git rev-parse "$main:$p")" HEAD 2>/dev/null || new=1
        git -C "$p" fetch -q origin main && git -C "$p" merge-base --is-ancestor HEAD FETCH_HEAD \
            || { echo "$1: $p isn't on its own main; left alone"; return 1; }
    done
    # only merged since: main was tested with the very same files
    [ $new = 1 ] || ! git diff --quiet "$main" "$sha" -- VERSION || [ "$(mac "$1" "$main")" != success ] || say "$1" "$sha" success "The same files as before"
    [ "$(mac "$1" "$sha")" = success ] || try "$1" "$sha" || {
        [ $? = 1 ] || { echo "$1: the update was not tested; next time again"; return 1; }
        # on update-parts, GitHub knows it as one that failed and doesn't offer it again. A newer one may have come to update-parts-mac meanwhile: that stays
        git push -q -f origin "$sha:refs/heads/update-parts" && git push -q --force-with-lease="update-parts-mac:$sha" origin :refs/heads/update-parts-mac
        echo "$1: the update failed; main stays"; return 1
    }
    echo "$1: the update passed; Update parts merges its pull request"
}

ask() {   # repository: start its update-parts.yml if a part moved, once for each state of main and the parts
    case $1 in eta-sender|eta-player|ETA) ;; *) return 0 ;; esac
    git cat-file -e origin/main:.gitmodules 2>/dev/null || return 0   # parts already in the tree
    old='' new=''
    for p in $(git config --blob origin/main:.gitmodules --get-regexp '\.path$' | cut -d' ' -f2); do
        n=$(git ls-remote "$HUB/$p" refs/heads/main | cut -f1); [ -n "$n" ] || return 1
        old="$old $(git rev-parse "origin/main:$p")" new="$new $n"
    done
    [ "$old" != "$new" ] || return 0
    key="$(git rev-parse origin/main)$new"
    [ "$key" != "$(cat "$WORK/$1.asked" 2>/dev/null)" ] || return 0
    for b in update-parts update-parts-mac; do   # already there: failed, being tested, or waiting for this Mac
        tried=$(git rev-parse -q --verify "origin/$b^") || continue
        for p in $(git config --blob origin/main:.gitmodules --get-regexp '\.path$' | cut -d' ' -f2); do tried="$tried $(git rev-parse "origin/$b:$p")"; done
        [ "$tried" != "$key" ] || return 0
    done
    running=$(gh run list -R "etaaudio/$1" --workflow update-parts.yml -L 5 --json status -q '[.[]|select(.status!="completed")]|length') || return 1
    [ "$running" = 0 ] || return 0
    gh workflow run update-parts.yml -R "etaaudio/$1" > /dev/null && echo "$key" > "$WORK/$1.asked" && echo "$1: a part moved; asked GitHub for the update"
}

together() {   # repository: one test for all pull requests that wait and don't conflict; the rest is left to one()
    heads='' n=0
    git checkout -q -f origin/main && git clean -qffdx || return 0
    for sha in $(gh api "repos/etaaudio/$1/pulls?state=open&per_page=100" -q '.[]|select(.head.repo.full_name==.base.repo.full_name and (.draft|not))|"\(.head.sha):\(.base.ref)"'); do
        case $sha in *:release/*) continue ;; esac
        sha=${sha%%:*}
        [ -n "$(git branch -r --contains "$sha" 2>/dev/null)" ] || continue
        s=$(mac "$1" "$sha") && [ -z "$s" ] || continue
        if git -c user.name=mac-updates -c user.email=mac-updates@localhost merge -q --no-ff -m "Together" "$sha" > /dev/null 2>&1; then heads="$heads $sha" n=$((n + 1))
        else git merge --abort 2>/dev/null || git reset -q --hard; echo "$1: $(git log -1 --format=%h "$sha") conflicts with the others: tested by itself"; fi
    done
    [ $n -gt 1 ] || return 0
    echo "$1: $n pull requests together"
    try "$1" "$(git rev-parse HEAD)" "$heads" || echo "$1: not together; each by itself now"
}

one() {
    d=$WORK/$1 bad=0
    private=$(gh api "repos/etaaudio/$1" -q .private) || return 1   # GitHub doesn't say: no tests, next time again
    [ -d "$d/.git" ] || git clone -q "$HUB/$1" "$d" || return 1
    cd "$d" && git fetch -q --no-recurse-submodules --prune origin || return 1
    [ "$private" = true ] || { ask "$1"; return; }
    together "$1"
    # pull requests first, newest on top: they wait for this
    for sha in $(gh api "repos/etaaudio/$1/pulls?state=open&per_page=100" -q '.[]|select(.head.repo.full_name==.base.repo.full_name)|.head.sha'
        git rev-parse origin/main); do
        [ -n "$(git branch -r --contains "$sha" 2>/dev/null)" ] || continue   # not on a branch of ours
        s=$(mac "$1" "$sha") && [ -z "$s" ] || continue
        if same "$1" "$sha"; then say "$1" "$sha" success "Passed before it was merged"; continue; fi
        if texts "$sha" && [ "$(mac "$1" "$(git merge-base origin/main "$sha")")" = success ]; then say "$1" "$sha" success "Nothing changed that a Mac uses"; continue; fi
        try "$1" "$sha"; [ $? != 1 ] || bad=1
    done
    git fetch -q --no-recurse-submodules --prune origin
    update "$1" || bad=1   # after them: a newer part may need one of them
    git fetch -q --no-recurse-submodules --prune origin
    ask "$1" || bad=1
    return $bad
}

bad=0
for r in ${*:-eta-library eta-protocol eta-sender eta-player ETA}; do (one "$r") || bad=1; done
exit $bad
