#!/usr/bin/env bash
# Build and test Lua 5.5 loopback, optionally also the private TAP network.
set -euo pipefail
cd "$(dirname "$0")/.."
build() {
  lua5.1 build_elua.lua board="$1" lua_version=lua55 \
    build_mode=build_dir_linearized build_dir=".build-lwip-$1" \
    romfs_dir=tests/lwip_romfs
}
build sim_lwip_loopback
printf 'net status\nping -c 1 127.0.0.1\nlua /rom/loop.lua\nexit\n' | timeout 30 ./elua_lua_sim_lwip_loopback.elf |
  awk '{print} /IPv4 +127[.]0[.]0[.]1/ {ip=1}
       /1 packet transmitted, 1 received, 0% packet loss/ {ping=1}
       /LWIP_LOOP_PASS/ {ok=1} END {exit !(ip && ping && ok)}'
if [[ ${1:-} == --tap ]]; then
  build sim_lwip
  tests/with_tap_netns.sh python3 tests/lwip_tap.py
fi
