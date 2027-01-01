#!/usr/bin/env bash
set -euo pipefail

SKILL_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

JAR="${TLA2TOOLS:-$HOME/.local/share/tla2tools/tla2tools-1.7.4.jar}"
EXPECTED_SHA="936a262061c914694dfd669a543be24573c45d5aa0ff20a8b96b23d01e050e88"

if [ ! -f "$JAR" ]; then
  echo "error: tla2tools.jar v1.7.4 not found at $JAR" >&2
  echo "install user-locally with:" >&2
  echo "  mkdir -p \"$HOME/.local/share/tla2tools\" && curl -fsSL https://github.com/tlaplus/tlaplus/releases/download/v1.7.4/tla2tools.jar -o \"$JAR\"" >&2
  exit 2
fi

if command -v sha256sum >/dev/null 2>&1; then
  ACTUAL_SHA="$(sha256sum "$JAR" | awk '{print $1}')"
elif command -v shasum >/dev/null 2>&1; then
  ACTUAL_SHA="$(shasum -a 256 "$JAR" | awk '{print $1}')"
else
  echo "error: neither sha256sum nor shasum is available" >&2
  exit 2
fi
if [ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]; then
  echo "error: tla2tools.jar sha256 mismatch: got $ACTUAL_SHA, expected $EXPECTED_SHA" >&2
  exit 2
fi

if [ -n "${JAVA:-}" ]; then
  JAVA_BIN="$JAVA"
elif [ -x "/opt/homebrew/opt/openjdk@11/bin/java" ]; then
  JAVA_BIN="/opt/homebrew/opt/openjdk@11/bin/java"
elif command -v java >/dev/null 2>&1; then
  JAVA_BIN="$(command -v java)"
else
  echo "error: Java 11+ not found; set JAVA=/path/to/java" >&2
  exit 2
fi

run_tlc() {
  local spec="$1" cfg="$2"
  cfg="$(cd "$(dirname "$cfg")" && pwd)/$(basename "$cfg")"
  local tmp
  tmp="$(mktemp -d "${TMPDIR:-/tmp}/eta-tlc-meta.XXXXXX")"
  echo "=== $(basename "$spec") ==="
  set +e
  "$JAVA_BIN" -XX:+UseParallelGC -cp "$JAR" tlc2.TLC \
    -workers auto \
    -metadir "$tmp" \
    -config "$cfg" \
    "$spec"
  local rc=$?
  set -e
  rm -rf "$tmp"
  return "$rc"
}

if [ "$#" -ge 1 ]; then
  CFG="$1"
  case "$(basename "$CFG")" in
    MacSenderLifecycle.cfg) SPEC="$SKILL_DIR/MacSenderLifecycle.tla" ;;
    MacLocalDac.cfg) SPEC="$SKILL_DIR/MacLocalDac.tla" ;;
    *) SPEC="$SKILL_DIR/ReceiverLifecycle.tla" ;;
  esac
  run_tlc "$SPEC" "$CFG"
  exit $?
fi

rc=0
run_tlc "$SKILL_DIR/ReceiverLifecycle.tla" "$SKILL_DIR/ReceiverLifecycle.cfg" || rc=$?
run_tlc "$SKILL_DIR/MacSenderLifecycle.tla" "$SKILL_DIR/MacSenderLifecycle.cfg" || rc=$?
run_tlc "$SKILL_DIR/MacLocalDac.tla" "$SKILL_DIR/MacLocalDac.cfg" || rc=$?
exit "$rc"
