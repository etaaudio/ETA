#!/bin/sh
# The parts are there and in step. eta-sender and eta-receiver carry the same eta-protocol: a program speaking one version
# of the protocol and its other end another would still build. And ETA Player carries the same sender for the Mac as this
# project links to. cksum: Windows' MSYS2 has no diff, a source tarball no .git.
# And all of them have this project's release number, but for the last digit. update-parts.yml asks here before it takes
# newer parts: a new number doesn't come up part by part, but once, with all of them, in this project's release pull request.
cd "$(dirname "$0")/.." || exit 1
for p in eta-sender eta-receiver eta-player/eta-sender; do
    [ -e $p/eta-protocol/common/eta_proto.c ] || { echo "$p is missing. Run: git submodule update --init --recursive" >&2; exit 1; }
done
sum() { (cd "$1/eta-protocol" && cat common/*.[ch] docs/SPEC.md | cksum); }
[ "$(sum eta-sender)" = "$(sum eta-receiver)" ] || { echo "eta-sender and eta-receiver carry different versions of eta-protocol" >&2; exit 1; }
mac() { sum "$1"; (cd "$1/mac" && cat ./*/*.[ch] ./*/*.swift | cksum); }
[ "$(mac eta-sender)" = "$(mac eta-player/eta-sender)" ] || { echo "eta-player carries another version of eta-sender" >&2; exit 1; }
own=$(cut -d. -f1,2 VERSION) other=''
for p in eta-sender eta-receiver eta-player; do
    [ "$(cut -d. -f1,2 $p/VERSION)" = "$own" ] || other="$other $p $(cat $p/VERSION),"
done
[ -z "$other" ] || { echo "ETA is $(cat VERSION), but:${other%,}. A new number and all parts that have it come together, in ETA's release pull request (docs/RELEASES.md)" >&2; exit 1; }
