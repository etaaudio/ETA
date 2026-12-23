#!/bin/sh
# Runs the Mac tests of waiting updates on this Mac, for when GitHub has no free one: sh packaging/mac-updates.sh
# update-parts.yml leaves an update on the branch update-parts-mac once every test but the Mac's has passed. If
# tests/mac.sh passes here too, this moves main to it; if not, main stays. It installs and releases nothing.
# It pushes with this computer's own GitHub sign-in, and runs only code that is on the main of ETA's own repositories.
# ponytail: doesn't start beta.yml: no project with a Mac test has one.
set -u
HUB=${HUB:-https://github.com/etaaudio}
WORK=${WORK:-$HOME/Library/Caches/eta-mac-updates}
# rustup's cargo before Homebrew's, which can't build for Intel; launchd's PATH has neither
PATH="$PATH:/opt/homebrew/bin:$HOME/.cargo/bin"
c=$(rustup which cargo 2>/dev/null) && PATH="$(dirname "$c"):$PATH"
export PATH
mkdir -p "$WORK" || exit 1

one() {   # repository: 0 when there was nothing to do or main moved, 1 when the update failed
    d=$WORK/$1
    [ -d "$d/.git" ] || git clone -q "$HUB/$1" "$d" || return 1
    cd "$d" && git fetch -q --prune origin || return 1
    sha=$(git rev-parse -q --verify origin/update-parts-mac) || { echo "$1: no update is waiting"; return 0; }
    main=$(git rev-parse origin/main)
    [ "$(git rev-parse "$sha^")" = "$main" ] || { echo "$1: main moved since; GitHub makes a new update"; return 0; }
    # only links to parts may differ from main
    [ -z "$(git diff --raw "$main" "$sha" | grep -v '^:160000 160000 ')" ] || { echo "$1: the update changes more than links; left alone"; return 1; }
    git checkout -q -f "$sha" && git clean -qffdx && git submodule -q sync --recursive \
        && git submodule -q update --init --recursive --force && git submodule -q foreach --recursive 'git clean -qffdx' || return 1
    for p in $(git config -f .gitmodules --get-regexp '\.path$' | cut -d' ' -f2); do
        git -C "$p" fetch -q origin main && git -C "$p" merge-base --is-ancestor HEAD FETCH_HEAD \
            || { echo "$1: $p isn't on its own main; left alone"; return 1; }
    done
    echo "$1: testing $(git log -1 --format='%h %b' | head -1)"
    if nice sh tests/mac.sh > "$WORK/$1.log" 2>&1; then
        git push -q origin "$sha:refs/heads/main" || { echo "$1: passed, but main could not be moved"; return 1; }
        git push -q origin :refs/heads/update-parts-mac
        echo "$1: passed; main is now $(git rev-parse --short "$sha")"
    else
        # on update-parts, GitHub knows it as one that failed and doesn't offer it again
        git push -q -f origin "$sha:refs/heads/update-parts" && git push -q origin :refs/heads/update-parts-mac
        echo "$1: failed; main stays. See $WORK/$1.log"; tail -5 "$WORK/$1.log"
        return 1
    fi
}

bad=0
for r in ${*:-eta-sender ETA bae-sender}; do (one "$r") || bad=1; done
exit $bad
