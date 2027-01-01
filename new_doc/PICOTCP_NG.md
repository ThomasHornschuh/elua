# PicoTCP-NG profiles

## Supported profile and licensing

`board=sim` remains network-free. The opt-in `board=sim_picotcp` profile builds
the native Linux simulator with the eLua `net` module and PicoTCP-NG TCP/UDP
support. The Lua builder fetches the source on demand into the ignored
`picotcp/` directory and checks out VirtualSquare PicoTCP-NG revision
`d2f46200b0768bb1d08aff6ed575abeacf8cb557`. It does not use a submodule,
developer-installed PicoTCP, or the old `build_rv32*` archives.

PicoTCP-NG is licensed `GPL-2.0-only OR GPL-3.0-only`; eLua's own license
remains separate. Every build that enables this integration prints a warning
to consider the applicable GPL terms before distributing binaries that include
PicoTCP-NG. Review the upstream license and obligations for your distribution.

## Build

The build host needs Linux, GCC, GNU make, Git, the Lua 5.1 build-script
runtime, and the same LuaRocks modules used by the regular simulator build.
Building the image does not open or create a TAP interface and does not require
network privileges:

```sh
lua5.1 build_elua.lua board=sim_picotcp lua_version=lua55 \
  build_mode=build_dir_linearized build_dir=.build-sim-picotcp \
  romfs_dir=tests/picotcp_romfs
```

The image is `elua_lua_sim_picotcp.elf`. The first build fetches the pinned
PicoTCP-NG revision; later builds reuse that checkout. To refresh a damaged
checkout, remove the ignored `picotcp/` directory and rebuild. The static
PicoTCP-NG library is built from that source for the native Linux target.

PicoTCP-NG is the only eLua PicoTCP backend; the incompatible legacy wrapper
and legacy EtherLite PicoTCP driver are not selected or retained. The simulator profiles use
static IPv4 and intentionally do not enable DHCP, DNS, mDNS, TFTP, or IPv6.
The Bonfire Arty development profile described below builds DHCP, DNS, and TFTP
support into its separate RV32 archive and enables its EtherLite Ethernet
interface in addition to internal loopback.

The pinned third-party build has a simulator-local diagnostic policy in
`config/picotcp.lua`. It suppresses only known warnings from the unmodified
upstream source (allocator argument ordering, disabled-module unused code, and
upstream alignment/qualification casts); it does not change eLua compiler
flags or any non-simulator target. eLua fixes its own diagnostics in source.
Verify this boundary with:

```sh
bash tests/check_picotcp_sim_warnings.sh
```

The check rebuilds only generated build directories, rejects compiler
`warning:` diagnostics, and verifies that `picotcp/` has no tracked changes.
Synchronous `net.lookup` accepts numeric IPv4 addresses only; asynchronous DNS
lookup is unsupported and `net.nameserver` returns `-1`. `net.recv` supports a
byte count, not line mode. `net.debug` has no logging backend and specifying a
log file returns an unsupported-operation error. The existing TCP socket
options remain available through the Lua `net` constants and methods. Under
Lua 5.5, `net` socket, error, and timeout constants are stored as integer
numbers rather than floats. The eLua `net` socket, TCP, UDP, close,
timer, and socket callback surface remains available.

## Bonfire Arty RV32 loopback build

`board=bonfire_arty_work` is the local Bonfire Arty PicoTCP-NG development
profile. It uses the selected RV32IM compiler and creates
`picotcp/build-elua-bonfire_arty_work/lib/libpicotcp.a`; the target archive is
never shared with the simulator build. It enables IPv4, Ethernet framing,
ICMPv4, TCP, UDP, the internal loopback device, DHCP client, DNS client, and
TFTP support. It does not use Linux headers, syscalls, TAP, or a host-specific
warning policy.

```sh
export PATH=/home/thomas/opt/riscv-gnu-toolchain/bin:$PATH
export TARGET_PREFIX=riscv64-unknown-elf
lua5.1 build_elua.lua board=bonfire_arty_work lua_version=lua55 libc=newlib \
  build_mode=build_dir_linearized build_dir=.build-bonfire-arty-picotcp
```

The profile enables the generic eLua Ethernet device through Bonfire's
`platform_eth_*` interface, backed by the EtherLite platform driver. The
EtherLite RX interrupt is dispatched through eLua's `INT_ETHERNET_RECV` C
handler into the configured `PICOTCP_BUFFERED` software FIFO; PicoTCP-NG frame
delivery occurs only from its normal device poll callback. No TAP code is
selected for this target.

DHCP starts from `0.0.0.0` and continues in the background. A successful lease
updates the PicoTCP-NG IPv4 link, default route, DNS nameserver, and
`net.local_ip()`; while waiting, loopback remains independently usable at
`127.0.0.1`. The local development LAN has demonstrated a lease for the Arty
and a Lua TCP echo exchange from `/mmc/tcp_echo.lua`. The boot monitor's TFTP
service remains separate from eLua networking.

## Board-configured loopback and TAP devices

`boards/known/sim_picotcp.lua` is the authoritative configuration for every
PicoTCP-NG device and IPv4 value. It enables both the internal PicoTCP loopback
interface (`127.0.0.1/8`) and the Linux TAP interface (`elua0`,
`192.168.254.2/30`, no gateway). The profile prints its stack boot and device
configuration to the simulator console. It intentionally has no
`ELUA_PICO_TAP*` environment overrides and no separate Makefile configuration
path: edit the Lua board definition and rebuild to change topology, addresses,
netmasks, gateway, interface name, enabled devices, or PicoTCP logging.

`board=sim_picotcp_loopback` is a separate board profile with only the internal
loopback device. It neither opens nor requires `/dev/net/tun`, so it is suitable
for unprivileged one-process TCP tests. Build it with:

```sh
lua5.1 build_elua.lua board=sim_picotcp_loopback lua_version=lua55 \
  build_mode=build_dir_linearized build_dir=.build-sim-picotcp-loopback \
  romfs_dir=tests/picotcp_romfs
```

For the TAP-enabled board, create the Linux peer interface with the same name
and matching private address declared by the board; eLua never selects a
physical interface, creates a bridge, changes a default route, or changes DNS:

```sh
sudo ip tuntap add dev elua0 mode tap
sudo ip address add 192.168.254.1/30 dev elua0
sudo ip link set dev elua0 up
sudo ./elua_lua_sim_picotcp.elf
# Remove it when finished:
sudo ip link delete dev elua0
```

A missing `/dev/net/tun`, nonexistent/non-TAP `elua0`, or down interface is
reported before the simulator shell starts. Lua applications own normal
PicoTCP polling and should call `net.tick()` from their event loop, coroutine
dispatcher, or timer callback. Blocking network operations poll while waiting;
the simulator shell also polls while idle so interactive use can receive
traffic. The host timer signal does not call PicoTCP or execute Lua network
callbacks.

## TCP over TAP integration check

Build the profile with `romfs_dir=tests/picotcp_romfs` as shown above. The
privileged helper creates the board-configured TAP interface, configures its
matching private peer address, runs an eLua TCP client against a local Linux
server, and removes the interface with a shell trap:

```sh
sudo env ELUA_SIM="$PWD/elua_lua_sim_picotcp.elf" \
  bash tests/picotcp_sim_tcp.sh
```

The helper needs Linux `iproute2`, Python 3, `/dev/net/tun`, and `CAP_NET_ADMIN`
(or equivalent root privileges). By default it creates and removes `elua0`; to
use an existing test TAP with the required `192.168.254.1/30` address, run it
with `ELUA_TAP_REUSE=1`. It does not change the default route or DNS, and does
not attach to a LAN or physical interface. It uses bounded connection
and process timeouts and prints `PASS:` only after the known TCP request and
response complete and the interface is removed. Ordinary simulator tests and
the unprivileged build do not invoke this helper or require TAP privileges.

To run the same check without `sudo`, start it in private namespaces:

```sh
ELUA_TAP_REUSE=1 bash tests/with_tap_netns.sh bash tests/picotcp_sim_tcp.sh
```

`tests/with_tap_netns.sh` creates `elua0` for any command and discards it
afterwards, leaving the host network unchanged. It requires unprivileged user
namespaces and a `/dev/net/tun` that your user can read and write (usually mode
`0666`).

The check establishes local TCP/IP connectivity only. It does not validate
Internet access, DHCP, DNS, hardware Ethernet, or Bonfire interoperability.

For the board-configured WebSocket agent, Python broker/CLI, and the
end-to-end FAT file transfer test over this TAP, see the
[host tools and simulator instructions](../python/README.md).

## Unprivileged loopback integration check

The loopback-only board runs an eLua TCP listener and an eLua TCP client in the
same PicoTCP-NG stack over `127.0.0.1`. It does not use TAP or require root:

```sh
bash tests/picotcp_sim_loopback.sh
```

The test expects `elua_lua_sim_picotcp_loopback.elf` built with
`romfs_dir=tests/picotcp_romfs`. Its Lua fixture runs for about 30 seconds,
uses a Lua dispatcher plus sender/receiver coroutines, queues `net.callback`
events before acting on them, prints timestamped progress logs, and emits
`PASS:` after deterministic request/response exchanges. This validates
PicoTCP-NG's internal loop device; run the privileged TAP check as well when
validating the Linux device adapter.

## SD-card network examples

`sim_picotcp` enables the same MMC/FAT component as `sim`, so it mounts a FAT
image named `sdcard.img` in its working directory at `/mmc`. Generated images
are ignored and must not be committed. Create a curated image from a checkout
of `elua_examples` with `mtools`:

```sh
ELUA_EXAMPLES_DIR=/path/to/elua_examples \
  tests/create_picotcp_examples_sd_image.sh /tmp/picotcp-sdcard.img
mkdir -p /tmp/picotcp-run
cp /tmp/picotcp-sdcard.img /tmp/picotcp-run/sdcard.img
cd /tmp/picotcp-run
sudo /path/to/elua/elua_lua_sim_picotcp.elf
```

The generator requires `truncate`, `mformat`, `mmd`, and `mcopy`; it refuses to
overwrite an image. It was checked with `elua_examples` revision
`06478dfde218897b0be38df3cf6e8eb2e2c55ffa`. The image includes
`/mmc/net/tcp_echo.lua`, `/mmc/net/http_get_text.lua`, and their local `util`
and `debugger` dependencies. `tcp_echo.lua` is the selected TCP-server example;
point a local TAP peer at port 7. `http_get_text.lua` is the selected
HTTP-style client; give it a numeric address and a local HTTP server on the
TAP subnet, for example `192.168.254.1:8080/`. Numeric addresses avoid the
intentionally unsupported DNS client.

### Compatibility matrix (`elua_examples/net` at the revision above)

| Script | Classification | Notes |
| --- | --- | --- |
| `tcp_echo.lua` | Runnable unchanged | Selected TAP TCP-server example; byte-count receive is used. |
| `http_get_text.lua` | Runnable with setup | Included on the SD image with `util.lua` and `debugger.lua`; use a numeric local HTTP URL. |
| `http_get_file.lua` | Runnable with setup | Needs `util.lua`, a numeric local HTTP endpoint, and writable `/mmc`; not included in the curated image. |
| `http_client.lua` | Runnable with adjustment | Use numeric local URLs; its `net.tick` calls are harmless because polling is automatic. |
| `http_get_text_old.lua` | Runnable with setup | Needs `util.lua` and `debugger.lua`, plus a numeric local HTTP endpoint. |
| `net_timer.lua` | Runnable with setup | Needs `debugger.lua`; timer callbacks and `net.tick` are supported. |
| `life_server.lua` | Runnable with adjustment | Use a local TAP peer; it uses line-oriented UI/protocol assumptions outside the TCP transport. |
| `ftpserver.lua` | Intentionally unsupported | Requires `net.get_driver_stats`, unavailable PicoTCP-NG buffered-driver statistics, and FTP peer setup. |
| `ftp.lua` | Intentionally unsupported | Depends on `ftpserver.lua` and unavailable driver statistics/debug logging. |
| `lookup.lua` | Intentionally unsupported | Requires DNS and debug/statistics helpers; this isolated profile has no DNS client. |
| `linkstat.lua` | Intentionally unsupported | Requires `util.lua` and legacy driver-link statistics with no PicoTCP-NG equivalent. |

`net.tick` remains exported for legacy programs. It explicitly services the
stack, but normal simulator operation also services PicoTCP while Lua executes
and while the shell is idle; applications do not need polling loops solely for
transport progress. The simulator profile intentionally has no DNS client, so
hostname callbacks and `net.nameserver` remain unsupported there; numeric IPv4
lookup continues to work. This limitation does not apply to the Arty profile.

## Portability boundary

The common wrapper owns PicoTCP stack lifetime, socket APIs, and scheduling.
It calls the reusable loopback initializer and an optional platform device
initializer. The generic `src/picotcp_driver.c` implements configured physical
Ethernet using only eLua's `platform_eth_*` and interrupt APIs; it contains no
EtherLite register access. `src/platform/bonfire/xil_etherlite.c` remains the
hardware-only implementation of that platform contract.

`src/platform/sim/picotcp_device.c` is the only source that opens
`/dev/net/tun`, and it compiles that code only when the simulator TAP device is
selected. The Arty profile never compiles simulator TAP code or Linux host
headers.
