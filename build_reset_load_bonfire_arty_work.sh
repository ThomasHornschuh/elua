#!/usr/bin/env bash
# Incrementally build, reset, and RAM-and-run the local Bonfire Arty target.

set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$ROOT"

BOARD=${BOARD:-bonfire_arty_work}
HOST=${BONFIRE_HOST:-192.168.26.127}
TARGET_PREFIX=${TARGET_PREFIX:-riscv64-unknown-elf}
TOOLCHAIN_BIN=${TOOLCHAIN_BIN:-/home/thomas/opt/riscv-gnu-toolchain/bin}
ELF="elua_lua_${BOARD}.elf"
BIN="elua_lua_${BOARD}.bin"

export PATH="$TOOLCHAIN_BIN:$PATH"
export TARGET_PREFIX

require_command() {
  command -v "$1" >/dev/null 2>&1 || {
    printf 'Required command not found: %s\n' "$1" >&2
    exit 127
  }
}

require_command lua5.1
require_command "${TARGET_PREFIX}-objcopy"
require_command openFPGALoader
require_command ping
require_command curl

test -f "boards/known/${BOARD}.lua" || {
  printf 'Unknown board profile: %s\n' "$BOARD" >&2
  exit 2
}

printf '%s\n' "==> Incremental build: ${BOARD}"
lua5.1 build_elua.lua board="$BOARD" lua_version=lua55 libc=auto debug=true agent="${ELUA_AGENT:-false}"

test -f "$ELF" || {
  printf 'Expected ELF was not produced: %s\n' "$ELF" >&2
  exit 1
}

printf '%s\n' "==> Generating raw binary: ${BIN}"
"${TARGET_PREFIX}-objcopy" -O binary "$ELF" "$BIN"

printf '%s\n' '==> Resetting FPGA'
openFPGALoader -r --board arty

printf '==> Waiting for Bonfire boot monitor at %s' "$HOST"
for attempt in $(seq 1 30); do
  if ping -c 1 -W 1 "$HOST" >/dev/null 2>&1; then
    printf '\n'
    break
  fi
  printf '.'
  if [ "$attempt" -eq 30 ]; then
    printf '\nBoard did not answer ping at %s after 30 seconds.\n' "$HOST" >&2
    exit 1
  fi
  sleep 1
done

printf '%s\n' '==> Uploading raw image to !10000 (RAM-and-run)'
curl --fail --upload-file "$BIN" "tftp://${HOST}/%2110000"
printf '%s\n' 'Upload complete; verify the eLua prompt on /dev/ttyUSB1 at 500000 baud.'
