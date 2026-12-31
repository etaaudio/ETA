#!/bin/bash
# The sound driver as the audio service has it: the library is built, loaded by a program, and called through Apple's interface, beside 2.8.1's own C. SPDX-License-Identifier: MIT
#
#     oracle/driver/library.sh [seeds]        on Linux x86-64, with blood, Clang and LLVM's tools (18 here: LLVM=-18)
#
# 1. 2.8.1's test_driver.c, random calls to both drivers, an etad that comes, goes and breaks its memory, and three threads at once
# 2. the machine code of the real-time functions, here and for the Mac (cross-linked against names only; it can't run here)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
blood=$(cd "$here/../.." && pwd)
seeds=${1:-400}
llvm=${LLVM--18}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# a workspace of its own: `blood build` reads all of one, and other packages may not be finished
mkdir -p "$work/ws/etad" "$work/cc" "$work/mac" "$work/sdk/usr/lib" "$work/sdk/System/Library/Frameworks/CoreFoundation.framework"
cp -r "$blood/eta" "$blood/driver" "$work/ws/"
cp -r "$blood/etad/shm" "$work/ws/etad/"
rm -rf "$work/ws/eta/"{decode,disk,wma}
echo 'Workspace { members: ["eta", "etad/shm", "driver", "driver/device"], toolchain: "0.0.28" }' > "$work/ws/workspace.blood"
(cd "$work/ws" && blood pkg lock > /dev/null)

# the linker keeps the names for reach.py, and doesn't mind that the Mac's functions come from the program that loads the library
cat > "$work/cc/clang" <<'X'
#!/bin/bash
args=(); so=
for a; do case $a in -shared) so=1; args+=("$a");; -s|-Wl,-s|-Wl,--strip-all) ;; *) args+=("$a");; esac; done
exec clang "${args[@]}" ${so:+-Wl,-z,undefs}
X
cat > "$work/mac/clang" <<X
#!/bin/bash
args=()
for a; do case \$a in -Wl,-x|-Wl,-S) ;; *) args+=("\$a");; esac; done
exec clang -fuse-ld=$(clang -print-prog-name=ld64.lld) -mlinker-version=705 -Wl,-undefined,dynamic_lookup "\${args[@]}"
X
chmod +x "$work/cc/clang" "$work/mac/clang"
names() { printf -- '--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-macos ]\ninstall-name: %s\nexports:\n  - targets: [ arm64-macos ]\n    symbols: [ %s ]\n...\n' "$1" "$2"; }
names /usr/lib/libSystem.B.dylib dyld_stub_binder > "$work/sdk/usr/lib/libSystem.tbd"
names /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation _CFRelease \
    > "$work/sdk/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation.tbd"

(cd "$work/ws" && BLOOD_CC="$work/cc/clang" blood build driver --emit cdylib --release -o "$work/libeta.so")
(cd "$work/ws" && BLOOD_CC="$work/mac/clang" SDKROOT="$work/sdk" blood build driver --emit cdylib --release --target macos-arm64 -o "$work/ETA.dylib" 2>&1) \
    | grep -v "directory not found for option" || true
(cd "$here" && clang -std=gnu11 -O1 -g -D_GNU_SOURCE -fblocks -ffp-contract=off -Ic -Ic/stub -I. -Wall -Wno-unused-function -rdynamic \
    mac.c spec.c rig.c test_281.c c/eta_timeline.c library.c -lm -ldl -lpthread -o "$work/host")

failed=0
jobs=()
for k in 0 1 2 3; do
    "$work/host" "$work/libeta.so" $((k * seeds / 4)) $((seeds / 4)) volumes > "$work/$k.txt" 2>&1 & jobs+=($!)
done
for k in 0 1 2 3; do wait "${jobs[$k]}" || { failed=1; echo "part $k failed:"; tail -60 "$work/$k.txt"; }; done
[ $failed = 1 ] || cat "$work/0.txt"
for f in libeta.so ETA.dylib; do python3 "$here/reach.py" "llvm-objdump$llvm" "llvm-readelf$llvm" "$work/$f" || failed=1; done
# nothing of ours may run when the library is loaded or unloaded
if "llvm-objdump$llvm" --macho --private-headers "$work/ETA.dylib" | grep -E "__mod_init_func|__init_offsets|__mod_term_func"; then echo "the Mac's library runs code when it is loaded"; failed=1; fi
[ $failed = 0 ] && echo "ok"
exit $failed
