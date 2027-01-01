#!/usr/bin/env bash
# Keep stdin and the current directory (including any sdcard.img) intact.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")" && pwd)
image="$root/elua_lua_sim_lwip.elf"
if [[ ! -x "$image" ]]; then
  echo "Missing $image. Build from the repository root with:" >&2
  echo "lua5.1 build_elua.lua board=sim_lwip lua_version=lua55 build_mode=build_dir_linearized build_dir=.build-lwip-sim_lwip" >&2
  exit 1
fi
exec "$root/tests/with_tap_netns.sh" "$image"
