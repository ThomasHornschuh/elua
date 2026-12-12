#!/usr/bin/env bash
# Build the native eLua simulator with one selected Lua runtime.

set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$ROOT"

LUA_VERSION=${1:-lua55}
case "$LUA_VERSION" in
  lua51|lua55) ;;
  *)
    printf 'Usage: %s [lua51|lua55]\n' "$0" >&2
    exit 2
    ;;
esac

BUILD_DIR=${BUILD_DIR:-.build-sim-${LUA_VERSION}}
args=(board=sim "lua_version=${LUA_VERSION}" build_mode=build_dir_linearized "build_dir=${BUILD_DIR}")

# The native sim target enables POSIX pipes, which Lua 5.1 LTR mode rejects.
if [ "$LUA_VERSION" = lua51 ]; then
  args+=(optram=false)
fi

exec lua5.1 build_elua.lua "${args[@]}"
