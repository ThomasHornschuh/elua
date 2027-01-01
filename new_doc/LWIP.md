# Lua 5.5 simulator networking

See the [Lua net API and migration guide](LWIP_NET_API.md) and the
[technical integration guide](LWIP_INTEGRATION.md) for both Linux and Arty.

The default sim board stays offline. The two optional Linux profiles use
[lwIP 2.2.1](https://github.com/lwip-tcpip/lwip/tree/77dcd25a72509eb83f72b033d219b1d40cd8eb95)
under the terms in [LICENSE.lwip](../LICENSE.lwip). Include this notice when
redistributing binaries. Git fetches the pinned tag into ignored lwip/ on
first build. A different HEAD fails the build without resetting the checkout.
Lua 5.1 runs the builder. The network firmware requires Lua 5.5.

## Build and run from the repository root

```sh
bash tests/lwip_sim.sh
bash tests/lwip_sim.sh --tap
```

The second command includes the first test. Equivalent builds:

```sh
for board in sim_lwip_loopback sim_lwip; do
  lua5.1 build_elua.lua board="$board" lua_version=lua55 \
    build_mode=build_dir_linearized build_dir=".build-lwip-$board" \
    romfs_dir=tests/lwip_romfs
done
./elua_lua_sim_lwip_loopback.elf
tests/with_tap_netns.sh ./elua_lua_sim_lwip.elf
```

Run the interactive commands separately. Both profiles have 127.0.0.1.
TAP adds elua0 with static 192.168.254.2/30 and peer 192.168.254.1
as the DNS server. The Python fixture supplies DNS, TCP and UDP peers.
The wrapper requires Linux user, mount, PID and network namespaces,
unshare, mount, iproute2 and read/write access to /dev/net/tun.
It creates the interface only inside the private namespace. No sudo,
bridge, external DNS or default route is needed.

## Synchronous net API

See [loopback](../tests/lwip_romfs/loop.lua) and [TAP](../tests/lwip_romfs/tap.lua).
Use module functions. Optional trailing arguments T mean
`tmr.SYS_TIMER, timeout_us`. Omit both for an infinite wait, or pass zero
microseconds for one poll. A connect timeout aborts the connection.
Call net.tick() periodically in long computations. Network waits and
console idle time also service the raw stack. No interrupt enters lwIP.

- net.socket(net.SOCK_STREAM or net.SOCK_DGRAM) returns a handle or nil,error.
- net.listen(port) returns a listener. net.accept(listener[,T]) returns
  socket,peerIP,error. Use net.close(handle) for listeners and sockets.
- net.connect(socket,ip,port[,T]) and UDP net.bind(socket,port) return an error code.
- net.send(socket,bytes[,T]) and UDP net.sendto(socket,bytes,ip,port)
  return count,error. Retry only the unsent suffix after a partial TCP write.
- net.recv(socket,maxBytes[,T]) returns data,error or nil,error. TCP reads can
  be short. UDP truncation reports ERR_OVERFLOW and discards the remainder.
  net.recvfrom adds sender IP and port on success.
- net.packip accepts dotted IPv4 or four octets. net.unpackip(ip,format)
  accepts "*s" or "*n". net.local_ip() returns the default interface IP.
  net.lookup(name[,T]) returns packed IPv4 or nil,error. Only one DNS request
  may be outstanding. A timeout leaves its slot reserved until lwIP completes.
- ERR_OK is zero. ERR_TIMEOUT, ERR_CLOSED, ERR_ABORTED, ERR_INVALID_SOCKET,
  ERR_LIMIT_EXCEEDED and ERR_OVERFLOW distinguish failure modes.

PicoTCP profiles, callbacks, callback timers, socket methods and options
are removed. Accept takes the listener handle instead of a port number.
The management agent is disabled. See [Bonfire Arty](BONFIRE_ARTY_HARDWARE.md) for EtherLite, DHCP and shell TFTP. The independent uIP API is unchanged.

## Resources

The port uses NO_SYS, IPv4 and fixed pools. The 24 socket slots include pending
accepts (four per listener). UDP keeps one unread datagram per socket and
drops later arrivals while occupied. The stack has 16 active TCP PCBs, 24 plain ALTCP wrappers,
10 UDP PCBs shared with DNS, 64 TCP segments, 48 pool buffers and 64 KiB
of heap. TIME_WAIT and internal services can reduce available capacity.

Measured native Linux ELF sections in bytes (GCC, -O0, test ROMFS on
network profiles). These are static sizes, not runtime peaks or RV32 estimates.

| Profile | text | data | bss |
| --- | ---: | ---: | ---: |
| sim | 432409 | 1772 | 2176 |
| sim_lwip_loopback | 549935 | 1816 | 112384 |
| sim_lwip | 559389 | 1860 | 115608 |

## Interactive TAP shell

Start the built sim_lwip image from Linux with `./run_elua_sim_tap.sh`.
This runs the simulator in a private network and keeps the terminal attached.
At the eLua prompt try:

```text
net status
ping 192.168.254.1
ping -c 2 127.0.0.1
help ping
exit
```

The wrapper uses the current directory for sdcard.img. The TAP interface
disappears on exit. The Linux peer answers ICMP without a Python process.
The interactive wrapper does not run the test DNS server or route traffic
to the Internet. The DNS address shown by net status is configuration only.
Hostnames require a working DNS server in the namespace.

Ping sends four ICMPv4 requests by default, with a one-second interval
and timeout. Use -c 1 through -c 100 to change the count. The status command
lists the default interface, link state, MTU where set, MAC, IPv4 address,
netmask, gateway, DHCP state and configured DNS servers.
