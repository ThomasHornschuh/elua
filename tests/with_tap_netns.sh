#!/usr/bin/env bash
# Run a command without sudo in private user/mount/network/PID namespaces that
# contain the simulator's TAP interface (elua0, host side 192.168.254.1/30).
# The host network is not changed; the TAP and all child processes disappear
# when the command exits.
set -Eeuo pipefail

# Must match ELUA_PICOTCP_TAP_NAME in boards/known/sim_picotcp.lua.
tap_name=elua0

fail() {
  printf 'FAIL: %s\n' "$*" >&2
  exit 1
}

if [[ ${1:-} == --inside ]]; then
  shift
  # A private sysfs makes the new TAP visible under /sys/class/net.
  mount -t sysfs sysfs /sys
  ip link set dev lo up
  ip tuntap add dev "$tap_name" mode tap
  ip address add 192.168.254.1/30 dev "$tap_name"
  ip link set dev "$tap_name" up
  # Stay as PID 1 so that leftover background processes are killed on exit.
  "$@"
  exit
fi

(( $# )) || fail "usage: $0 command [argument...]"
for command in unshare ip mount; do
  command -v "$command" >/dev/null || fail "required command '$command' is unavailable"
done
[[ -r /dev/net/tun && -w /dev/net/tun ]] ||
  fail "/dev/net/tun is not readable and writable for this user (usual mode is 0666)"
unshare -Urmnpf --mount-proc true 2>/dev/null ||
  fail "unprivileged user namespaces are unavailable (check kernel/AppArmor/container policy)"

exec unshare -Urmnpf --mount-proc --kill-child "$BASH" "${BASH_SOURCE[0]}" --inside "$@"
