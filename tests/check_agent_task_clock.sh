#!/usr/bin/env bash
# Verify that the compiled agent task uses the eLua timer, not wall-clock time.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
object=${1:-"$root/.build-sim-agent/sim_picotcp/src__agent__task.o"}
[[ -f $object ]] || { echo "Missing task object: $object" >&2; exit 1; }
symbols=$(nm -u "$object")
grep -Eq '[[:space:]]platform_timer_read_sys$' <<<"$symbols" || {
  echo 'Agent task does not reference platform_timer_read_sys' >&2; exit 1;
}
if grep -Eq '[[:space:]](gettimeofday|clock_gettime)$' <<<"$symbols"; then
  echo 'Agent task references a host wall-clock function' >&2
  exit 1
fi
echo 'PASS: agent task uses eLua platform timer'
