#!/bin/sh
# Build the two Windows zips. Run on Windows in an MSYS2 UCRT64 shell from the repo root:
#   sh packaging/windows-zip.sh
# Needs MSYS2 gcc/make/rust and Visual Studio 2022 with the Driver Kit (for the driver).
# Output, each with install.ps1 / uninstall.ps1:
#   dist/eta-windows-<version>.zip                 the normal one, without the Speakers (ETA) driver
#   dist/eta-windows-<version>-tester-driver.zip   with it: test-signed, for PCs in Windows' test mode
# Both have ETA's add-ons (packaging/addons.txt), which need openssl to check and a network to get.
# META=<folder with the finished eta-meta.exe and its licenses>: with Tidy Up Library, as in releases (packaging/windows-meta.sh).
# Without it everything else is built as well, and ETA Player doesn't show Tidy Up.
set -eu
VERSION=$(cat VERSION)
TX=eta-sender/windows
# Any Visual Studio 2022 edition (Community here, Enterprise on GitHub's runners): vswhere finds it.
VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
# The 64-bit MSBuild: the Driver Kit loads the InfVerif.dll matching MSBuild's own bitness, and WDK
# 10.0.26100 ships only x64 and arm64 ones (the 32-bit MSBuild fails: "Unable to load DLL x86\InfVerif.dll").
MSBUILD=$(cygpath -u "$("$VSWHERE" -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | head -n 1 | tr -d '\r')")
OUT=dist/eta-windows-$VERSION
TESTER=$OUT-tester-driver

make -C windows
(cd eta-receiver/tools/eta-tui && cargo build --release)
(cd $TX/driver && "$MSBUILD" SimpleAudioSample.sln -p:Configuration=Release -p:Platform=x64 -m -v:minimal -nologo)

rm -rf "$OUT" "$OUT.zip" "$TESTER" "$TESTER.zip"
mkdir -p "$OUT"
cp $TX/eta-send.exe eta-player/windows/eta-player.exe $TX/direct-check.exe $TX/eta-driver.exe $TX/eta-proppage.dll $TX/eta-direct.dll eta-receiver/tools/eta-tui/target/release/eta-tui.exe "$OUT/"
cp packaging/windows/install.ps1 packaging/windows/uninstall.ps1 LICENSE "$OUT/"
[ -z "${META:-}" ] || sh packaging/windows-meta.sh "$META" "$OUT"
sh packaging/addons.sh get windows "$OUT/Add-ons"   # beside ETA Player, which finds them there
# The installer shows this text, and it is in the zip.
cat >> "$OUT/LICENSE" <<'X'

----------------------------------------------------------------------------

ETA's add-ons have licenses of their own too: the ETA Filter (Add-ons\eta-filter)
and the suggestions for Mix (Add-ons\eta-suggest). They are free to use, but not
open source:

X
for l in eta-filter eta-suggest; do cat "packaging/licenses/LICENSE-$l.txt"; echo; done >> "$OUT/LICENSE"
printf 'The licenses of the add-ons and the parts in them are in the folder "Add-ons\\licenses".\n' >> "$OUT/LICENSE"
cp -r "$OUT" "$TESTER"
mkdir "$TESTER/driver"
cp $TX/driver/x64/Release/package/* $TX/driver/x64/Release/package.cer $TX/driver/LICENSE-MS-PL "$TESTER/driver/"
cp $TX/drv-check.exe "$TESTER/"
cp $TX/driver/README.md "$TESTER/README-driver.md"
[ ! -e "$OUT/driver" ] && [ -s "$TESTER/driver/package.cer" ] || { echo "the driver is in the wrong zip"; exit 1; }
for d in "$OUT" "$TESTER"; do
    powershell -NoProfile -Command "Compress-Archive -Path '$(cygpath -w "$d")\\*' -DestinationPath '$(cygpath -w "$d").zip'"
    echo "built $d.zip"
done
