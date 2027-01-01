#!/bin/sh
# Does parts-wake.yml's list say who links whom, as the projects' .gitmodules do? Only projects with an
# update-parts.yml count: a wake starts that. Needs gh, signed in or not (the projects are public).
set -eu
cd "$(dirname "$0")/.."
org=${ORG:-etaaudio}
want=$(mktemp) have=$(mktemp)
trap 'rm -f "$want" "$have"' EXIT
for r in $(gh repo list "$org" --visibility public --no-archived --limit 200 --json name -q '.[].name'); do
  gh api "repos/$org/$r/contents/.github/workflows/update-parts.yml" --silent 2>/dev/null || continue
  gh api "repos/$org/$r/contents/.gitmodules" -H 'Accept: application/vnd.github.raw' 2>/dev/null \
    | sed -n 's|.*url *= *.*/\([^/]*\)$|\1|p' | sed 's/\.git$//' | while read -r part; do echo "$part $r"; done
done | sort -u > "$want"
# the case lines: `  eta-library|eta-radio) to="eta-player" ;;`
sed -n 's/^ *\([a-zA-Z0-9|-]*\)) *to="\([^"]*\)".*/\1 \2/p' .github/workflows/parts-wake.yml \
  | while read -r parts to; do
      for p in $(echo "$parts" | tr '|' ' '); do for t in $to; do echo "$p $t"; done; done
    done | sort -u > "$have"
if diff "$want" "$have"; then echo "parts-wake.yml: every link is there ($(wc -l < "$want" | tr -d ' '))."; else
  echo "parts-wake.yml's list differs from the projects' .gitmodules (< .gitmodules, > the list)."; exit 1; fi
