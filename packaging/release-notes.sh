#!/bin/sh
# The text of a release's draft (release.yml):  sh packaging/release-notes.sh <version> [<what is missing>]
# A beta's commands name its version: without it, get-eta.sh and get-eta.ps1 install the latest stable release.
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")/.."
v=${1:?usage: sh packaging/release-notes.sh <version> [<what is missing>]}
raw=https://raw.githubusercontent.com/etaaudio/ETA/main/packaging
[ -z "${2:-}" ] || printf 'MISSING, build and attach before publishing, then sh packaging/release-sums.sh v%s:%s\n\n' "$v" "$2"
case $v in *-*) ;; *)
cat <<N
Install on each machine, receiver or sender (Linux or Mac): \`curl -fsSL $raw/get-eta.sh | sudo sh\`

**By hand:** Raspberry Pi: \`sudo apt install ./eta-receiver_${v}_arm64.deb\`, then \`sudo eta-setup\`. Mac: open \`ETA-$v-macOS.pkg\` (Apple Silicon) or \`ETA-$v-macOS-x86_64.pkg\` (Intel, beta); macOS 13 or later. The Mac installers aren't notarized: System Settings > Privacy & Security > Open Anyway.

**Windows,** in an administrator PowerShell: \`irm $raw/get-eta.ps1 | iex\`, or open \`ETA-$v-windows-setup.exe\`. For testers: \`ETA-$v-windows-setup-tester-driver.exe\` adds the Speakers (ETA) driver, which needs Windows 11 in test mode.

See CHANGELOG.md, and SECURITY.md: no authentication yet, and receivers pair every sender that asks unless /etc/eta-rx.conf says pair_all = off.
N
exit 0 ;; esac

awk -v h="## [$v]" 'index($0, h) == 1 { on = 1; next } /^## / { on = 0 } on && (n || NF) { n = 1; print }' CHANGELOG.md
cat <<N
## Install

This is a test version. "Check for Updates…" in a stable ETA doesn't offer it, so install it with the steps below. After that, it offers you the next beta and then ${v%%-*}.

**Mac:** open \`ETA-$v-macOS.pkg\` for Apple Silicon, or \`ETA-$v-macOS-x86_64.pkg\` for Intel (beta), then quit ETA Player and open it again. ETA Player needs macOS 14; the rest works on 13. **The Mac installers aren't notarized.** macOS may block them: allow it in System Settings > Privacy & Security > Open Anyway.

**Windows:** open \`ETA-$v-windows-setup.exe\`. Or, in an administrator PowerShell:

\`\`\`powershell
\$env:ETA_VERSION = '$v'; irm $raw/get-eta.ps1 | iex
\`\`\`

**Windows, testers of Speakers (ETA):** open \`ETA-$v-windows-setup-tester-driver.exe\`. It adds the beta driver for the sound of all apps, and needs Windows 11 in test mode.

**Linux, receiver or sender** (a Mac too):

\`\`\`sh
curl -fsSL $raw/get-eta.sh | sudo sh -s -- --version $v
\`\`\`

On a Raspberry Pi you can also install \`eta-receiver_${v}_arm64.deb\` with \`apt\`.

## Before you try it

- The Mac app is built for Apple Silicon too, but the automatic tests run only on a Mac with an Intel chip.
- ETA has no authentication yet, and a receiver pairs every sender that asks, unless /etc/eta-rx.conf says pair_all = off. See SECURITY.md.
- Something looks wrong? Please [open an issue](https://github.com/etaaudio/ETA/issues).
N
