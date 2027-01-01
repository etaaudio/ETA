#!/usr/bin/env bash
# Checks an ETA repository for what must never be committed, and that its release number keeps up.
#   bash scripts/hygiene-check.sh [--check-version] [--check-changelog] [--check-no-gpl] [--check-status-sha]
# Run it from anywhere inside the repository. It reads only tracked text files (git ls-files, binaries skipped).
#
# Always: personal email addresses, personal home folders (/Users/<name>, /home/<name>), private IPv4 and MAC
# addresses, and, when the PRIVACY_BLOCKLIST environment variable holds terms (comma or newline separated),
# any of those terms. A blocked term is never printed: only where it is.
# --check-version: VERSION is X.Y.Z, and its X.Y is at least that of every linked eta-protocol (ETA's
#   docs/RELEASES.md: one release number for every project); then packaging/check-parts.sh, if there is one.
#   Also on without the flag when VERSION exists and an eta-protocol is linked.
# --check-changelog: CHANGELOG.md has a "## [<VERSION>]" or "## [Unreleased]" heading.
# --check-no-gpl: no tracked file names a GPL licence (lines saying "no GPL" or "GPL-free" are fine).
# --check-status-sha: every workflow step that posts a commit status (the statuses API, or an action with "status"
#   in its name) takes the commit from eta-protocol's report-sha action (steps.report-sha.outputs.sha), and never
#   from git rev-parse HEAD or github.sha: on a pull request those are GitHub's merge commit, not the pull request's.
#
# .hygiene-allowlist, at the top of the repository: one extended regex per line (# starts a comment). A finding
# whose "path:line:match" matches one is fine, e.g. a documentation address: ^README\.md:[0-9]+:192\.168\.1\.40$
set -u

check_version=0 check_changelog=0 check_no_gpl=0 check_status_sha=0
for a in "$@"; do
  case $a in
    --check-version) check_version=1 ;;
    --check-changelog) check_changelog=1 ;;
    --check-no-gpl) check_no_gpl=1 ;;
    --check-status-sha) check_status_sha=1 ;;
    *) echo "usage: $0 [--check-version] [--check-changelog] [--check-no-gpl] [--check-status-sha]" >&2; exit 2 ;;
  esac
done

top=$(git rev-parse --show-toplevel 2>/dev/null) || { echo "hygiene: not inside a git repository" >&2; exit 2; }
cd "$top" || exit 2
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
failed=0
fail() { echo "$1" >&2; failed=1; }

allow=$tmp/allow
[ -f .hygiene-allowlist ] && grep -v -e '^[[:space:]]*#' -e '^[[:space:]]*$' .hygiene-allowlist > "$allow"
[ -s "$allow" ] || : > "$allow"

# Prints "path:line:match" for each match of the regex $1 in tracked text files, minus matches of the regex $2 (on
# the match alone), minus matches next to a character of the bracket expression $3 (so 110.1.2.3 is no private address),
# minus .hygiene-allowlist. Extra arguments are git pathspecs.
find_all() {
  local re=$1 ok=$2 edge=$3; shift 3
  git grep -I -n -E -e "$re" -- . ':(exclude).hygiene-allowlist' "$@" 2>/dev/null |
    RE=$re OK=$ok EDGE=$edge awk '{
      i = index($0, ":"); file = substr($0, 1, i - 1); r = substr($0, i + 1)
      j = index(r, ":"); ln = substr(r, 1, j - 1); s = substr(r, j + 1); prev = ""
      while (match(s, ENVIRON["RE"])) {
        m = substr(s, RSTART, RLENGTH); before = RSTART > 1 ? substr(s, RSTART - 1, 1) : prev
        after = substr(s, RSTART + RLENGTH, 1)
        edge = ENVIRON["EDGE"] != "" && (before ~ ENVIRON["EDGE"] || after ~ ENVIRON["EDGE"])
        if (!edge && (ENVIRON["OK"] == "" || m !~ ENVIRON["OK"])) print file ":" ln ":" m
        prev = substr(s, RSTART + RLENGTH - 1, 1); s = substr(s, RSTART + RLENGTH)
      }
    }' | awk '!seen[$0]++' | { if [ -s "$allow" ]; then grep -v -E -f "$allow"; else cat; fi; }
}

report() {   # $1: what was found; reads find_all's lines
  local file rest
  while IFS=: read -r file rest; do
    fail "$file:${rest%%:*}: $1 '${rest#*:}'. Remove it, or add a regex for it to .hygiene-allowlist if it is a public example."
  done
}

# Emails: GitHub's noreply addresses, the domains kept for examples (RFC 2606), and file names such as bg@2x.png
# are fine.
report 'personal email address' < <(find_all '[A-Za-z0-9._%+-]+@[A-Za-z0-9][A-Za-z0-9-]*(\.[A-Za-z0-9-]+)*\.[A-Za-z][A-Za-z]+' \
  '(@users\.noreply\.github\.com|^noreply@anthropic\.com|^git@github\.com|[@.]example\.(com|org|net)|\.(test|example|invalid|localhost)|\.(png|jpe?g|gif|svg|webp|pdf|dll|exe|dylib|so|img|xz|gz|zip|txt|md|json))$' '')
# Placeholders, the Pi's default user, and macOS service accounts (/Users/_name) are fine.
report 'personal home folder' < <(find_all '/(Users|home)/[A-Za-z0-9._-]+' '^/(Users/(username|runner|Shared|_[A-Za-z0-9_]+)|home/(user|runner|pi))$' '')
o='(25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])'
report 'private IP address' < <(find_all "(10\\.$o|192\\.168|172\\.(1[6-9]|2[0-9]|3[01]))\\.$o\\.$o" '' '[0-9.]')
h='[0-9A-Fa-f][0-9A-Fa-f]'
# The all-zero and broadcast addresses, 00:00:5e:00:53:xx (RFC 7042, kept for documentation) and QEMU's
# 52:54:00:xx:xx:xx are fine.
report 'MAC address' < <(find_all "$h:$h:$h:$h:$h:$h" '^(00:00:00:00:00:00|[fF][fF](:[fF][fF])+|00:00:5[eE]:00:53:..|52:54:00:.*)$' '[0-9A-Fa-f:]')

if [ -n "${PRIVACY_BLOCKLIST:-}" ]; then
  printf '%s\n' "$PRIVACY_BLOCKLIST" | tr ',\r' '\n' | sed 's/^[[:space:]]*//; s/[[:space:]]*$//' | grep -v '^$' > "$tmp/block"
  if [ -s "$tmp/block" ]; then
    # Only path and line number: the line itself would show the term.
    while IFS= read -r line; do fail "$line: contains a term from PRIVACY_BLOCKLIST"; done \
      < <(git grep -I -n -i -F -f "$tmp/block" 2>/dev/null | cut -d: -f1,2)
    n=$(git ls-files | grep -c -i -F -f "$tmp/block")
    [ "$n" = 0 ] || fail "$n tracked path(s) contain a term from PRIVACY_BLOCKLIST (not shown: the path holds the term)."
  fi
else
  echo "hygiene: PRIVACY_BLOCKLIST is not set; the private-names check is skipped."
fi

semver='^[0-9]+\.[0-9]+\.[0-9]+$'
own=
if [ -f VERSION ]; then own=$(cat VERSION); fi
protocols=$(find . -path ./.git -prune -o -path '*/eta-protocol/VERSION' -print)
[ -n "$own" ] && [ -n "$protocols" ] && check_version=1
if [ $check_version = 1 ]; then
  if [ ! -f VERSION ]; then
    fail "VERSION: missing (needed by --check-version; turn check_version off if this repository has no release number)"
  elif ! [[ $own =~ $semver ]]; then
    fail "VERSION: '$own' is not X.Y.Z"
  else
    for p in $protocols; do
      theirs=$(cat "$p")
      if ! [[ $theirs =~ $semver ]]; then fail "$p: '$theirs' is not X.Y.Z"; continue; fi
      IFS=. read -r a b _ <<< "$own"; IFS=. read -r c d _ <<< "$theirs"
      if (( a < c || (a == c && b < d) )); then
        fail "VERSION: $own is behind $p ($theirs). Every ETA release number starts at eta-protocol's: make it at least $c.$d.0."
      fi
    done
  fi
  if [ -f packaging/check-parts.sh ] && ! sh packaging/check-parts.sh; then
    fail "packaging/check-parts.sh: failed: the linked parts are not in step"
  fi
fi

if [ $check_changelog = 1 ]; then
  if [ ! -f CHANGELOG.md ]; then
    fail "CHANGELOG.md: missing (needed by --check-changelog)"
  elif ! [[ $own =~ $semver ]]; then
    fail "CHANGELOG.md: can't check it without a VERSION of the form X.Y.Z"
  elif ! grep -q -E "^## \\[(${own//./\\.}|Unreleased)\\]" CHANGELOG.md; then
    fail "CHANGELOG.md: no '## [$own]' or '## [Unreleased]' heading for VERSION $own"
  fi
fi

if [ $check_no_gpl = 1 ]; then
  # Written so that this file doesn't match itself.
  while IFS=: read -r file rest; do
    ln=${rest%%:*}; text=$(sed -n "${ln}p" "$file")
    grep -q -i -E 'no GPL|GPL-free|without GPL' <<< "$text" ||
      fail "$file:$ln: names a GPL licence ('${rest#*:}'); this repository must stay GPL-free"
  done < <(find_all 'GPL-[23]\.0|GPLv[23]|GNU General Public Licen[s]e' '' '')
fi

if [ $check_status_sha = 1 ]; then
  # A step starts at "- key:"; full-line comments are skipped. ponytail: reads text, not YAML, so a step that takes
  # the commit from a variable set elsewhere (job env, a script file) is not seen.
  wf=(); while IFS= read -r x; do wf+=("$x"); done < <(git ls-files -- '.github/workflows/*.yml' '.github/workflows/*.yaml')
  [ ${#wf[@]} = 0 ] || while IFS= read -r line; do fail "$line"; done < <(awk '
    function end_step() {
      if (posts && blk !~ /steps\.report-sha\.outputs\.sha/)
        print f ":" at ": posts a commit status without the commit from eta-protocol'\''s report-sha action (steps.report-sha.outputs.sha)"
      if (posts && blk ~ /rev-parse[ \t]+HEAD|github\.sha|GITHUB_SHA/)
        print f ":" at ": posts a commit status with git rev-parse HEAD or github.sha, which on a pull request is GitHub'\''s merge commit; use steps.report-sha.outputs.sha alone"
      if (id && !helper) print f ":" at ": the step with \"id: report-sha\" does not use the report-sha action"
      if (id && helper) good = 1
      posts = helper = id = 0; blk = ""
    }
    function end_file() {
      end_step()
      if (used && !good) print f ": uses steps.report-sha.outputs.sha without a step with \"id: report-sha\" that uses the report-sha action"
      used = good = 0
    }
    FNR == 1 { if (NR > 1) end_file(); f = FILENAME; at = 1 }
    /^[ \t]*#/ { next }
    /^[ \t]*- [A-Za-z_-]+:/ { end_step(); at = FNR }
    {
      blk = blk "\n" $0
      if ($0 ~ /statuses\// || ($0 ~ /^[ \t]*(- )?uses:/ && $0 ~ /[Ss]tatus/)) posts = 1
      if ($0 ~ /steps\.report-sha\.outputs\.sha/) used = 1
      if ($0 ~ /^[ \t]*(- )?uses:.*\/report-sha(@|[ \t]*(#.*)?$)/) helper = 1
      if ($0 ~ /^[ \t]*(- )?id:[ \t]*report-sha[ \t]*(#.*)?$/) id = 1
    }
    END { end_file() }' "${wf[@]}" || echo "hygiene: the commit status check could not run")
fi

if [ $failed = 0 ]; then echo "hygiene: ok"; else echo "hygiene: failed (see above)" >&2; fi
exit $failed
