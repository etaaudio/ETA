#!/bin/sh
# Build the two Windows installers. Run on Windows in an MSYS2 UCRT64 shell from the repo root:
#   sh packaging/windows-setup.sh
# Builds the zips first (packaging/windows-zip.sh: needs MSYS2 gcc/make/rust and Visual Studio 2022
# with the Driver Kit), then ETA-<version>-windows-setup.exe and ETA-<version>-windows-setup-tester-driver.exe with Inno Setup 6
# (packaging/windows/eta-setup.iss). The installer runs the zip's install.ps1 and uninstall.ps1.
# The normal one has no driver and works on any PC. The other adds Speakers (ETA), whose driver is beta and test-signed: it needs Windows 11 in test mode.
# SPDX-License-Identifier: MIT
set -eu
VERSION=$(cat VERSION)
sh packaging/windows-zip.sh
ISCC=${ISCC:-"/c/Program Files (x86)/Inno Setup 6/ISCC.exe"}
# MSYS2 would rewrite /D... and /O... as Unix paths: pass ISCC its options as they are.
for s in "" -tester-driver; do
    MSYS2_ARG_CONV_EXCL="*" "$ISCC" /Q "/DVersion=$VERSION" ${s:+/DDriver} "/DPayload=$(cygpath -aw "dist/eta-windows-$VERSION$s")" "/O$(cygpath -aw dist)" \
        "$(cygpath -w packaging/windows/eta-setup.iss)"
    echo "built dist/ETA-$VERSION-windows-setup$s.exe"
done
