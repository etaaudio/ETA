#!/bin/sh
# FEATURES.md has an answer for the Mac and for Windows in every row; and a reminder, no error, when a change is in one app only and the list stays as it was.
# With a commit to compare with: sh tests/features.sh origin/main. SPDX-License-Identifier: MIT
set -e
cd "$(dirname "$0")/.."
awk -F' *[|] *' '/^[|]/ && ++n > 2 { rows++; if (NF != 5 || $2 == "" || $3 !~ /^(yes|no|to do)$/ || $4 !~ /^(yes|no|to do)$/) { print "FEATURES.md, not yes, no or to do: " $0; bad = 1 } } END { if (!rows) { print "FEATURES.md has no table"; bad = 1 } exit bad }' FEATURES.md
echo "ok   features: every row has an answer for both"
[ -n "$1" ] || exit 0
changed=$(git diff --name-only "$1"...HEAD)
has() { echo "$changed" | grep -qE "$1"; }
has '^FEATURES.md$' && exit 0
if has '^mac/App/.*\.swift$' && ! has '^windows/.*\.[ch]$'; then only=Mac; elif has '^windows/.*\.[ch]$' && ! has '^mac/App/.*\.swift$'; then only=Windows; else exit 0; fi
echo "::warning file=FEATURES.md::This changes only the $only app. If it adds or changes a feature, change its row in FEATURES.md."
