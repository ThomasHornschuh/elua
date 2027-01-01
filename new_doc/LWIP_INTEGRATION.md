# lwIP integration on Linux sim and Bonfire Arty

This document follows a packet from the platform driver to the Lua 5.5
application. For application code see the [net API and PicoTCP migration
guide](LWIP_NET_API.md). For commands and operator checks see the
[simulator guide](LWIP.md) and [Arty hardware workflow](BONFIRE_ARTY_HARDWARE.md).

## Build and configuration

| Board | Default interface | Address configuration | Services |
| --- | --- | --- | --- |
| `sim` | None | Offline | No lwIP |
| `sim_lwip_loopback` | `lo0` | 127.0.0.1/8 | Internal IPv4 tests |
| `sim_lwip` | Ethernet over Linux TAP | Static 192.168.254.2/30 | Loopback, TAP, DNS at 192.168.254.1 |
| `bonfire_arty_work`, `bonfire_arty` | EtherLite | DHCP | Loopback, DNS, optional shell TFTP |
| `bonfire_arty_minimal` | None | Offline | No lwIP |

The board selects `tcpip.stack = "lwip"` and the generic `net` module.
[Component generation](../config/components.lua) emits `BUILD_TCPIP`,
`BUILD_LWIP` and the board address and TAP settings. The
[builder](../build_elua.lua) checks the platform and firmware runtime,
sets `comp.lwip` for platform source selection and loads
[config/lwip.lua](../config/lwip.lua). Lua 5.1 runs the builder and
`lua_version=lua55` selects the firmware interpreter. The management
agent is disabled. uIP has its own source selection and Lua binding.

The first lwIP build clones the [official mirror](https://github.com/lwip-tcpip/lwip/tree/77dcd25a72509eb83f72b033d219b1d40cd8eb95)
at `STABLE-2_2_1_RELEASE` into the ignored `lwip/` directory. The builder
checks HEAD against `77dcd25a72509eb83f72b033d219b1d40cd8eb95` and stops on a
mismatch. It does not reset local changes or verify a clean checkout.
Retain the [lwIP license](../LICENSE.lwip) when distributing the firmware.

The target compiler builds the selected upstream sources alongside eLua.
The common list includes core, IPv4, ARP, ICMP, DNS, TCP, UDP, raw IP,
timers and Ethernet. Arty adds DHCP, address conflict detection and TFTP.
Project configuration lives in [lwipopts.h](../inc/lwip_port/lwipopts.h)
and [arch/cc.h](../inc/lwip_port/arch/cc.h). When changing the port options
or compiler, use separate fresh build directories for each profile so all
translation units agree on lwIP structure layouts.

## Source boundaries

| Area | Responsibility |
| --- | --- |
| [Lua binding](../src/modules/net_lwip.c) | Validate arguments, manage userdata and convert C results to Lua values. |
| [Socket interface](../inc/elua_lwip.h) | Opaque handles, IPv4 endpoints, timeouts, byte counts and [shared status codes](../inc/elua_net_types.h). |
| [Socket implementation](../src/elua_lwip.c) | Own PCBs, callbacks, pending connections, receive buffers, flow control and DNS requests. |
| [Network interface](../src/elua_lwip_netif.c) | Initialize lwIP, service timers, poll interfaces and move Ethernet frames. |
| [Ethernet layer](../src/elua_eth.c) | Provide borrowed frames and optional interrupt-driven buffering. |
| Platform drivers | Own TAP descriptors or access the EtherLite ping/pong buffers directly. |

The network interface uses `BUILD_ELUA_ETH` and `LWIP_DHCP`.
The simulator derives Ethernet support from the TAP setting. The Bonfire
platform selects Ethernet, DHCP and TFTP during build configuration.
The target include path supplies `lwip_platform.h` for platform randomness.

### ALTCP and TLS

`LWIP_ALTCP=1` enables lwIP's Application Layered TCP API. Both outgoing
connections and listeners use `altcp_new(NULL)`, which selects the built-in
plain TCP allocator. The application uses the same socket API as before.
**These connections are unencrypted.**

A future TLS adapter would supply a different allocator and own the TLS
configuration. It would also require a TLS backend, certificate and peer
identity verification, secure entropy and tests for handshake and shutdown
errors. Budget additional ALTCP wrappers and TLS buffers for each layered
connection. Enabling ALTCP alone supplies none of those TLS policies.

## Execution model

```text
Lua net functions        Shell ping / TFTP       Console wait
        |                         |                    |
        +-------------------------+--------------------+
                                  |
                           elua_lwip_poll()
                                  |
            +---------------------+---------------------+
            |                     |                     |
      Ethernet RX           netif_poll_all()      sys_check_timeouts()
            |                 loopback             TCP, DNS, DHCP ...
      ethernet_input()
            |
      lwIP raw callbacks in C -> socket state -> Lua return values
```

`NO_SYS=1`, `SYS_LIGHTWEIGHT_PROT=0`, `LWIP_SOCKET=0` and `LWIP_NETCONN=0`
select cooperative operation. The socket layer uses ALTCP for streams and
the raw UDP API for datagrams. `LWIP_RAW=1` also enables the raw IP PCB
used by ping. There is no network thread.

1. [Startup](../src/main.c) calls `elua_lwip_init()` before autorun and
   the shell. `lwip_init()` creates the loopback interface. The port makes
   it the default until it attaches Ethernet. Failure to initialize a
   required interface prevents normal shell startup.
2. [The port](../src/elua_lwip_netif.c) installs the Ethernet callbacks with
   `netif_add`, selects Ethernet as default and marks it up. Arty starts DHCP
   asynchronously. A pending lease leaves loopback usable.
3. Each poll handles at most 16 Ethernet frames, then loopback and due
   timers. The `ready` and `busy` guards suppress early and recursive polls.
   No interrupt handler should call this routine.
4. The [UART wait loop](../src/common_uart.c), [Linux console idle path](../src/platform/sim/hostif_linux.c),
   synchronous network waits, shell ping and Lua `net.tick()` drive polling.
   A long computation without polls delays RX, retransmissions and lease
   handling. A blocking call also holds up the Lua coroutine scheduler.

`sys_now()` accumulates differences of the monotonic microsecond counter
from `platform_timer_read_sys()`, accounting for its configured wrap.
It divides the accumulated value by 1000 and returns lwIP's wrapping
32-bit millisecond clock. Lua deadlines use microseconds directly.
`LWIP_RAND()` uses Linux `getrandom()` on sim and a cycle-counter-mixed
generator on Arty. The Arty generator is unsuitable for cryptographic use.

## Ethernet data path

The common Ethernet `netif` has MTU 1500, a six-byte MAC, `etharp_output`
for IPv4 output and `ethernet_input` for RX. Its name prefix is `en`.
The driver boundary consists of `platform_eth_init()`,
`platform_eth_send_packet()` and `platform_eth_get_packet_nb()`.

**Transmit.** lwIP may supply a chain of packet buffers (pbufs).
`transmit()` checks the 1518-byte limit and flattens the chain into a
word-aligned array of 381 32-bit words. Its 1524 bytes leave room for the
EtherLite driver's rounded final word read. Only the original frame length
is transmitted. The platform send function returns void, so a successful
handoff does not guarantee delivery.

**Receive.** The [Ethernet API](../inc/elua_eth.h) allows one outstanding
frame at a time. `elua_eth_rx_acquire()` reads into a single aligned buffer
on TAP or borrows the oldest occupied ring slot on Arty. The caller must
call `elua_eth_rx_release()` even if pbuf allocation fails. Release follows
`pbuf_take()` immediately, before invoking the stack. On Arty this leaves
two payload copies, from the MAC to the ring and from the ring to the pbuf.
Zero-copy would require supporting multiple outstanding frames and
out-of-order releases.

The adapter
accepts lengths from 14 through 1518 bytes, allocates a `PBUF_POOL` chain
and copies the frame into it. Successful input transfers ownership to lwIP.
The adapter releases the chain on copy or input error. A failed allocation
drops that frame.

### Linux simulator

[The TAP driver](../src/platform/sim/tap.c) checks the configured interface,
opens `/dev/net/tun`, attaches to the existing TAP without a packet-info
header and checks link state. It derives the simulated MAC by incrementing
the final octet of the Linux TAP MAC. Nonblocking reads return zero when
there is no pending frame. The loopback-only profile skips this path.

The [namespace wrapper](../tests/with_tap_netns.sh) creates an isolated
user, mount, network and PID environment, mounts private sysfs and enables
loopback and `elua0`. Linux owns 192.168.254.1/30. The wrapper cleans up
with the namespace. There is no bridge or default Internet route.
[Interactive startup](../run_elua_sim_tap.sh) leaves stdin attached.
Only the [test peer](../tests/lwip_tap.py) supplies the DNS fixture and
TCP/UDP services. An address shown under DNS in `net status` says where
queries go, not whether a resolver is running.

### Bonfire Arty

The [Bonfire platform build](../src/platform/bonfire/conf.lua) selects
[EtherLite](../src/platform/bonfire/xil_etherlite.c) for lwIP. The Arty
build uses RV32IM with Zicsr and Zifencei, ILP32 ABI and `libc=auto`.
The tested Debian toolchain uses Picolibc. The MAC is fixed in the driver.
Assign distinct MACs before using multiple boards on one LAN.

The [external interrupt handler](../src/platform/bonfire/platform_int.c)
acknowledges the interrupt and dispatches `INT_ETHERNET_RECV`. The generic
Ethernet layer registers `rx_irq` during initialization. Bonfire selects
`ELUA_ETH_RX_SLOTS=8` and `ELUA_ETH_IRQ_BUDGET=2` to drain at most two
hardware buffers per interrupt. The IRQ publishes a
completed slot by moving the head index. The poller advances the tail only
after copying the frame. One slot stays unused to distinguish full from
empty, so the eight-slot ring holds seven frames. Full queues and invalid
lengths increment a private drop counter. The IRQ does no lwIP, Lua or SD
file processing. This single-producer, single-consumer design assumes the
current single-core target.

The interface starts at 0.0.0.0. DHCP supplies the address, mask, gateway
and DNS servers. `net.local_ip()` follows the default interface, including
the pre-lease zero address. Check `net status` for an active lease. The
link flag reflects driver initialization rather than a physical PHY reading.

## Socket lifetime and memory

The socket layer keeps callbacks independent of a Lua state. A Lua userdata points to a slot in a static table. An
incoming TCP connection occupies a slot before Lua accepts it. The listener
owns pending slots until `net.accept` hands one to a Lua handle.

- TCP receive callbacks append pbufs. Reads release the consumed prefix
  and call `altcp_recved` for those bytes while the PCB exists. FIN records
  a closed state. The error callback clears the PCB pointer because lwIP
  has already freed it. Queued bytes can still be read.
- TCP writes use `TCP_WRITE_FLAG_COPY`. The send loop polls for space and
  calls `altcp_output`. On timeout Lua receives the accepted byte count.
- UDP retains one datagram and its source per slot. Additional arrivals
  are discarded until Lua consumes it. Sending uses a temporary RAM pbuf.
- Close and garbage collection share the release path. It frees pending
  clients and RX data, removes UDP PCBs and detaches TCP callbacks before
  closing. If `altcp_close` fails, the port aborts the connection.
- A Lua DNS timeout leaves the resolver context alive until completion.
  Shell ping has a separate persistent lookup context.

| Resource | Configured limit |
| --- | ---: |
| Lua socket slots including listeners and pending clients | 24 |
| ALTCP wrappers (plain TCP) | 24 |
| Pending clients per listener | 4 |
| TCP PCBs / TCP segments | 16 / 64 |
| UDP PCBs shared with services | 10 |
| lwIP heap | 65536 bytes |
| Pool pbufs / loopback pbuf limit | 48 / 64 |
| Arty RX ring storage | 8 × 1528 bytes |
| Arty timeout pool | lwIP internal count + 2 |

These limits interact. For example, TCP TIME_WAIT can retain PCBs after
Lua has released its handles. The heap size excludes the static pools,
driver buffers and Lua heap. Use the target size tool on the actual ELF
when tuning the port.

## Services and verification

[Shell networking](../src/shell/shell_net.c) provides `net status` and
`ping [-c count] host`. Ping uses ICMP echo with a raw PCB and processes
replies during polling. On Arty, [shell TFTP](../src/shell/shell_tftp.c)
starts explicitly with `tftp` after DHCP and stops with `tftp stop`.
It uses UDP 69 and accepts one octet-mode transfer at a time under
`/mmc/tftp/`. Use simple basenames of up to 20 bytes. Uploads can overwrite
files and interrupted writes can leave partial content. Restrict use to
a trusted test LAN.

The boot monitor has its own TFTP implementation. The
[load script](../build_reset_load_bonfire_arty_work.sh) resets the FPGA
and uploads the binary to the monitor for execution in RAM. Setting
`ARTY_SSH_HOST` to a local SSH alias moves reset and upload to the hardware
host. Keep connection details in the local SSH configuration.

| Check | Expected evidence |
| --- | --- |
| `bash tests/lwip_sim.sh` | Loopback address, ICMP reply and `LWIP_LOOP_PASS` |
| `bash tests/lwip_sim.sh --tap` | DNS success and failure, TCP reply and reset, UDP reply, ping and `LWIP_TAP_PASS` |
| Arty serial console at 500000 baud | eLua prompt, active DHCP lease, Lua address matching Ethernet, successful local DNS and ping |
| [Arty server](../tests/lwip_arty.lua) and [LAN client](../tests/lwip_arty.py) | `ARTY_TEST_READY`, 1000 verified TCP and UDP round trips, `ARTY_TEST_PASS` |
| Firmware TFTP | Byte-identical round trips for 0, 512 and larger files. Invalid paths and concurrent requests rejected. |

Follow the [hardware workflow](BONFIRE_ARTY_HARDWARE.md) for the upload
and serial commands. A successful monitor transfer alone only verifies the
loader path.
