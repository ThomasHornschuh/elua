#!/usr/bin/env bash
# Rebuild the PicoTCP-NG loopback simulator and reject compiler diagnostics.

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=${1:-.build-sim-picotcp-warnings}
PICO_BUILD_DIR=picotcp/build-elua-sim_picotcp_loopback
LOG=$(mktemp "${TMPDIR:-/tmp}/elua-picotcp-sim-build.XXXXXX.log")
trap 'rm -f "$LOG"' EXIT

cd "$ROOT"
rm -rf "$BUILD_DIR" "$PICO_BUILD_DIR"
if ! lua5.1 build_elua.lua board=sim_picotcp_loopback lua_version=lua55 \
  build_mode=build_dir_linearized build_dir="$BUILD_DIR" \
  romfs_dir=tests/picotcp_romfs >"$LOG" 2>&1; then
  cat "$LOG"
  exit 1
fi

cat "$LOG"
if grep -E '(^|: )warning:' "$LOG"; then
  echo "PicoTCP-NG simulator build emitted warning diagnostics." >&2
  exit 1
fi
if ! git -C picotcp diff --exit-code; then
  echo "PicoTCP-NG checkout was modified by the build." >&2
  exit 1
fi
