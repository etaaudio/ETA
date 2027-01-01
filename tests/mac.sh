#!/bin/sh
# Everything ETA's Mac check does except installing: GitHub does that afterwards, on a machine of its own.
# Needs flac and Rust's targets x86_64-apple-darwin and aarch64-apple-darwin.
set -eux
cd "$(dirname "$0")/.."
# rustup's cargo before Homebrew's, which can't build for Intel
c=$(rustup which cargo 2>/dev/null) && PATH="$(dirname "$c"):$PATH" && export PATH
sh packaging/passed.sh eta-sender || make -C eta-sender/mac test-driver test-etad test-panel test-host
sh packaging/passed.sh eta-sender/eta-protocol || sh eta-sender/eta-protocol/tests/decode_test.sh
sh packaging/passed.sh eta-player || sh eta-player/tests/mac.sh
make -C linux eta-send-mac
sh tests/run.sh
sh tests/mac_updates_test.sh
# cargo can finish after a crates.io DNS blip and still print "warning: spurious network error".
# no-warnings.sh treats that recovered warning as a failed build. Retry the TUI build once.
tui_warnings=$(mktemp)
if ! (cd eta-receiver/tools/eta-tui && sh ../../../eta-player/tests/no-warnings.sh cargo build --release --locked) >"$tui_warnings" 2>&1; then
    cat "$tui_warnings"
    if grep -q 'spurious network error' "$tui_warnings"; then
        echo "eta-tui: retrying cargo build after a recovered crates.io network warning"
        (cd eta-receiver/tools/eta-tui && sh ../../../eta-player/tests/no-warnings.sh cargo build --release --locked)
    else
        rm -f "$tui_warnings"
        exit 1
    fi
else
    cat "$tui_warnings"
fi
rm -f "$tui_warnings"
# Blood 0.0.30 builds the product package: Blood player, Blood driver, Blood etad. Apple Silicon.
export PATH="$HOME/.blood/bin:$PATH"
if ! command -v blood >/dev/null || ! blood --version | grep -q '0\.0\.30'; then
    curl -fsSL -o /tmp/blood-install.sh "https://raw.githubusercontent.com/anomalyco/blood/c28f09053cb2fdabfd3bd6ee6aa8222ad3614309/tools/install/install.sh"
    echo "aa370ee4ec5204e7c76273840e27af55ca55a72f8171f29de323aae0ad6a2a6e  /tmp/blood-install.sh" | shasum -a 256 -c -
    sh /tmp/blood-install.sh --version 0.0.30
    export PATH="$HOME/.blood/bin:$PATH"
fi
rm -rf dist
sh eta-player/tests/no-warnings.sh sh packaging/mac-pkg.sh dist
sh eta-player/tests/marked_test.sh "build/blood-mac/arm64/ETA Player.app"   # as downloaded with a browser
