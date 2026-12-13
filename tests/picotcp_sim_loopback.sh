#!/usr/bin/env bash
# Run the PicoTCP-NG one-process loopback TCP regression without TAP privileges.
set -Eeuo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
sim=${ELUA_LOOPBACK_SIM:-"$root/elua_lua_sim_picotcp_loopback.elf"}
tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT

[[ -x $sim ]] || { printf 'FAIL: loopback simulator executable not found: %s\n' "$sim" >&2; exit 1; }
printf 'lua /rom/picotcp_constants.lua\nlua /rom/picotcp_loopback.lua\nexit\n' > "$tmpdir/input"
timeout --signal=TERM --kill-after=2s 45s "$sim" < "$tmpdir/input" > "$tmpdir/sim.log" 2>&1 || {
  cat "$tmpdir/sim.log" >&2
  exit 1
}
grep -Fq 'PicoTCP-NG: loopback 127.0.0.1/255.0.0.0 ready' "$tmpdir/sim.log" || {
  cat "$tmpdir/sim.log" >&2
  exit 1
}
grep -Fq ELUA_PICOTCP_CONSTANTS_INTEGER_PASS "$tmpdir/sim.log" || {
  cat "$tmpdir/sim.log" >&2
  exit 1
}
grep -Fq ELUA_PICOTCP_LOOPBACK_PASS "$tmpdir/sim.log" || {
  cat "$tmpdir/sim.log" >&2
  exit 1
}
printf 'PASS: PicoTCP-NG integer constants and loopback TCP request/response\n'
