# Lua 5.5 net API and migration from PicoTCP-NG

This guide covers the [lwIP Lua binding](../src/modules/net_lwip.c) on
`sim_lwip_loopback`, `sim_lwip`, `bonfire_arty_work` and `bonfire_arty`.
The independent uIP binding has a different API. See also the
[platform integration](LWIP_INTEGRATION.md) and [simulator setup](LWIP.md).

The module exposes synchronous IPv4 operations. A blocking call services
lwIP while it waits, but the calling Lua thread keeps control. Other Lua
coroutines run only when the application schedules them. Use bounded waits
or zero-timeout polling in a server with several clients.

## Try a complete TCP exchange

Run this in one Lua session on any of the four profiles. No external server
or DHCP lease is needed. The TCP handshake completes in lwIP before Lua
takes the accepted connection from the listener queue.

```lua
local net = require "net"
local timer, timeout = tmr.SYS_TIMER, 2000000
local listener = assert(net.listen(5050))
local client = assert(net.socket(net.SOCK_STREAM))
local ip = net.packip("127.0.0.1")
assert(net.connect(client, ip, 5050, timer, timeout) == net.ERR_OK)
local server, peer, err = net.accept(listener, timer, timeout)
assert(server and err == net.ERR_OK)
print("Peer", net.unpackip(peer, "*s"))

local sent, status = net.send(client, "hello", timer, timeout)
assert(sent == 5 and status == net.ERR_OK)
local message = ""
while #message < 5 do
  local part, status = net.recv(server, 5 - #message, timer, timeout)
  assert(status == net.ERR_OK)
  message = message .. part
end
assert(message == "hello")
net.close(server)
net.close(client)
net.close(listener)
print("TCP loopback passed")
```

## Calling conventions

In the tables, `[, T]` stands for **two trailing arguments**,
`tmr.SYS_TIMER, timeout_us`. Timeouts are in microseconds. Omitting both
selects `net.INF_TIMEOUT`. An explicit timer must be `tmr.SYS_TIMER`.
Passing `nil` in its place raises a Lua argument error. Passing only the
timer still selects an infinite wait.

`net.NO_TIMEOUT` is zero. For accept and receive this allows one poll.
For TCP send it allows an immediate write attempt. For TCP connect,
expiration aborts the connection. A zero timeout cannot start a background
connect that Lua can later finish. Close a timed-out TCP client and create
a new one before retrying.

Use the integer constants `net.SOCK_STREAM` for TCP and `net.SOCK_DGRAM`
for UDP. Ports range from 1 to 65535. A socket is opaque userdata.
Use the module functions and retain a reference while the socket is needed.
Invalid argument types and out-of-range ports or sizes can raise Lua errors.
Operational failures use the return values below. **Zero is true in Lua**,
so compare a status explicitly with `net.ERR_OK`.

### Sockets and data transfer

| Call | Results | Behavior |
| --- | --- | --- |
| `net.socket(type)` | `socket` or `nil, err` | Allocate an unconnected TCP or UDP socket. |
| `net.listen(port)` | `listener` or `nil, err` | Listen on all local IPv4 addresses. Each listener queues up to four accepted connections. |
| `net.accept(listener [, T])` | `socket, peerIP, err` | Return the oldest pending connection. Failure returns `nil, 0, err`. |
| `net.connect(socket, ip, port [, T])` | `err` | Wait for TCP establishment or set a UDP peer immediately. |
| `net.bind(socket, port)` | `err` | Bind a UDP socket to a local port on all addresses. |
| `net.send(socket, bytes [, T])` | `count, err` | Queue TCP bytes or send one connected UDP datagram. The timeout applies to TCP. |
| `net.sendto(socket, bytes, ip, port)` | `count, err` | Send one UDP datagram to an explicit destination. |
| `net.recv(socket, maxBytes [, T])` | `data, err` or `nil, err` | Read available TCP bytes or one UDP datagram. |
| `net.recvfrom(socket, maxBytes [, T])` | `data, err, peerIP, peerPort` | UDP only. Failure without data returns just `nil, err`. |
| `net.close(socket)` | `net.ERR_OK` | Release the handle. Repeated close is safe. Closing a listener releases queued clients. Already accepted handles remain independent. |

Payloads are binary Lua strings. Receive sizes range from 1 to 65535.
TCP has no message boundaries. A short read can succeed, and a successful
send means lwIP accepted the bytes locally. It does not confirm delivery.
On a partial send, advance by `count` even if `err` is `net.ERR_TIMEOUT`.
Retry only the remaining suffix.

UDP preserves datagram boundaries. Each socket retains one unread datagram.
Further arrivals are dropped while the slot is occupied. A short receive
buffer returns the prefix and `net.ERR_OVERFLOW` and discards the rest.
The IPv4 payload ceiling is 65507 bytes. Available heap can impose a lower
limit. A UDP responder can reply without connecting first:

```lua
local u = assert(net.socket(net.SOCK_DGRAM))
assert(net.bind(u, 5050) == net.ERR_OK)
local data, err, ip, port = net.recvfrom(u, 1024, tmr.SYS_TIMER, 5000000)
if err == net.ERR_OK then
  local n, status = net.sendto(u, data, ip, port)
  print("UDP reply", n, status)
else
  print("UDP receive error", err)
end
net.close(u)
```

### Addresses, DNS and polling

| Call | Result |
| --- | --- |
| `net.packip("192.0.2.1")` or `net.packip(192, 0, 2, 1)` | Packed IPv4 integer for use with this API. |
| `net.unpackip(ip, "*s")` | Dotted IPv4 string. |
| `net.unpackip(ip, "*n")` | Four separate octets. |
| `net.local_ip()` | Packed address of the default interface. Arty can return zero while DHCP is pending. |
| `net.lookup(name [, T])` | Packed IPv4 address on success, otherwise `nil, err`. Also accepts numeric IPv4 strings. |
| `net.tick()` | Service the stack once. No return values or Lua event dispatch. |

Only one Lua DNS lookup may be outstanding. A timeout ends the Lua wait.
The C context stays reserved until the resolver completes. Keep polling
before retrying. Use the shell command `net status` to inspect DNS servers,
DHCP and interfaces.

### Error constants

| Constant | Interpretation |
| --- | --- |
| `ERR_OK` | Operation succeeded. |
| `ERR_TIMEOUT` | Wait expired or polling found no data or connection. |
| `ERR_CLOSED` | TCP peer sent FIN. Buffered input is delivered first. |
| `ERR_ABORTED` | TCP error such as a reset, failed lookup or other transport failure. |
| `ERR_OVERFLOW` | UDP datagram truncated. |
| `ERR_LIMIT_EXCEEDED` | Resource unavailable, bind/listen failure, oversized UDP send or an outstanding lookup. |
| `ERR_INVALID_SOCKET` | Closed handle or incompatible socket operation. |

All constants are fields of `net`. Several lwIP failures share the same
Lua status. For example, a failed lookup alone cannot identify NXDOMAIN.

## Porting a PicoTCP-NG program

The comparison uses the former binding in `src/modules/net.c` at commit
`9e61a3da`. The current file of that name serves the legacy backend.

| PicoTCP-NG usage | Current lwIP usage |
| --- | --- |
| `net.listen(port, on_event)` | Save `net.listen(port)`. The extra callback argument is silently ignored. |
| `net.accept(port, nil, 0)` | `net.accept(listener, tmr.SYS_TIMER, 0)`. Check `ERR_TIMEOUT` instead of `ERR_WAIT_TIMEDOUT`. |
| `net.unlisten(port)` | The old PicoTCP implementation was a no-op. Use `net.close(listener)`. |
| `s:connect(...)`, `s:send(...)`, `s:recv(...)`, `s:close()` | Use `net.connect(s, ...)`, `net.send(s, ...)`, `net.recv(s, ...)`, `net.close(s)`. The metatable only supplies garbage collection. |
| `net.callback`, `s:callback`, connect/close/FIN events | Poll accept and receive. Check I/O results and close sockets explicitly on completion or error. |
| `net.tick()` as a callback support test | Both backends expose it. Its presence says nothing about callbacks. |
| `net.lookup(name, callback)` or checking for a zero result | Use synchronous lookup with an optional deadline and test for `nil`. |
| `net.timer` and timer cancellation | Schedule deadlines in Lua using `tmr.read()` and `tmr.getdiffnow()`. |
| Socket `getoption` and `setoption`, `net.nameserver`, `net.socket_table`, `net.debug`, optional `net.get_driver_stats` | No equivalent Lua entry points. DNS comes from the board profile or DHCP. |
| Port-specific UDP workarounds | Use `net.bind`, `net.sendto` and `net.recvfrom`. |

Neither TCP binding supports `recv("*l")`. Accumulate bytes and split lines
in Lua. There is no `net.select` in this implementation.

### Example migration: Life on port 5050

The old dispatcher selected its callback branch when `net.tick` existed.
With lwIP a client could complete the handshake and see a blank terminal
because the Lua worker never started. A polling dispatcher should keep the
listener reference, accept with zero timeout, create one coroutine per
client and resume each live coroutine once per pass. Close and remove the
socket when its worker ends, including on errors. Call `net.tick()` during
long computations that otherwise do no network I/O.

For a worker sending a frame, keep the current offset across yields:

```lua
local function send_frame(socket, frame)
  local offset = 1
  while offset <= #frame do
    local n, err = net.send(socket, frame:sub(offset), tmr.SYS_TIMER, 0)
    if err ~= net.ERR_OK and err ~= net.ERR_TIMEOUT then
      return nil, err
    end
    offset = offset + n
    coroutine.yield()
  end
  return true
end
```

Run this helper inside a coroutine. A slow client yields to the dispatcher
instead of holding up other clients. See the [loopback tests](../tests/lwip_romfs/loop.lua)
and the [Arty echo server](../tests/lwip_arty.lua) for additional examples.
