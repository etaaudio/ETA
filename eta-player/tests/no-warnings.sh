#!/bin/sh
# Runs a build, showing all it says while it says it, and fails at the end if there was a warning:  sh tests/no-warnings.sh <command...>
# SPDX-License-Identifier: MIT
set -u
d=$(mktemp -d) || exit 1
trap 'rm -rf "$d"' EXIT
trap 'exit 1' HUP INT TERM
{ "$@" 2>&1; echo $? > "$d/status"; } | tee "$d/said"
r=$(cat "$d/status" 2>/dev/null) || r=1
[ "$r" = 0 ] || exit "$r"
if grep -e 'warning:' -e 'replacing existing signature' "$d/said" > "$d/warnings"; then echo "FAIL: it was built, but with these warnings:"; cat "$d/warnings"; exit 1; fi
