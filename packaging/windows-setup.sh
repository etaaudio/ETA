#!/bin/sh
# Build the Windows installer. Run on Windows in an MSYS2 UCRT64 shell from the repo root:
#   sh packaging/windows-setup.sh
# Builds the zip first (packaging/windows-zip.sh: needs MSYS2 gcc/make/rust and Visual Studio 2022
# with the Driver Kit), then ETA-<version>-windows-setup.exe from it with Inno Setup 6
# (packaging/windows/eta-setup.iss). The installer runs the zip's install.ps1 and uninstall.ps1.
# The driver is beta and test-signed, so without test signing the installer adds ETA Direct (ASIO) only.
# SPDX-License-Identifier: MIT
set -eu
VERSION=$(cat VERSION)
sh packaging/windows-zip.sh
ISCC=${ISCC:-"/c/Program Files (x86)/Inno Setup 6/ISCC.exe"}
# MSYS2 would rewrite /D... and /O... as Unix paths: pass ISCC its options as they are.
MSYS2_ARG_CONV_EXCL="*" "$ISCC" /Q "/DVersion=$VERSION" "/DPayload=$(cygpath -aw "dist/eta-windows-$VERSION")" "/O$(cygpath -aw dist)" \
    "$(cygpath -w packaging/windows/eta-setup.iss)"
echo "built dist/ETA-$VERSION-windows-setup.exe"
