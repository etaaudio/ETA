#!/bin/sh
# A beta's tag, v2.8.0-beta.1, gives its number to everything built from it:  sh packaging/beta-number.sh   (in CI, before building)
# VERSION in git stays the number of the release it leads to. "Check for Updates…" compares the numbers: a beta called 2.8.0 would never be offered 2.8.0.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
case ${GITHUB_REF:-} in refs/tags/v*-*) n=${GITHUB_REF#refs/tags/v} ;; *) exit 0 ;; esac
[ "${n%%-*}" = "$(cat VERSION)" ] || { echo "The tag v$n is a beta of ${n%%-*}, but VERSION is $(cat VERSION)" >&2; exit 1; }
echo "$n" > VERSION
echo "VERSION for this build: $n"
