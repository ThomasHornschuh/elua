# eLua management-agent protocol (PoC v1)

## Purpose and boundary

The eLua device does not listen for management connections.  A shell-started
agent makes one outbound WebSocket connection to a Linux-host broker.  The
broker is the sole endpoint for the host CLI and future MCP server.

This document specifies the proof of concept: one active device connection,
no TLS, and no broker multi-tenancy.  Network isolation and access control to
the Linux host are infrastructure responsibilities.  Future TLS changes the
transport from `ws` to `wss`; it must not change application messages.

The agent runs alongside the eLua shell and other PicoTCP services.  It must
not use the Lua `net` callback bridge.  Only Lua interpreter ownership is
exclusive: normal non-Lua shell commands remain available while a remote REPL
exists.  This protocol makes no scheduling or `net.tick()` guarantee for
non-yielding Lua code.

## Roles and lifecycle

- **Agent:** eLua firmware component.  It owns the outbound TCP/WebSocket
  connection and executes broker requests.
- **Broker:** Linux-host service.  It accepts exactly one agent at a time,
  exposes a host-local management API, and proxies requests/events.
- **Host client:** the CLI or MCP server.  It talks only to the broker.

Initial shell commands are:

```text
agent key <secret>
agent configure <ipv4-address> <port>
agent connect
agent disconnect
agent status
```

The secret is RAM-only in the PoC and must not be printed by `agent status`.
The agent uses a bounded reconnect backoff after an unexpected disconnect.
`agent disconnect` disables reconnecting.  A lost tunnel closes any active
remote Lua session and fails unfinished file transfers.

## Agent tunnel transport

The agent opens TCP to its configured IPv4 address and sends an RFC 6455,
version-13 client handshake:

```http
GET /v1/agent/connect HTTP/1.1
Host: <configured-address>:<port>
Upgrade: websocket
Connection: Upgrade
Sec-WebSocket-Version: 13
Sec-WebSocket-Key: <random-base64>
Authorization: Bearer <secret>
X-ELua-Agent-Protocol: 1
```

The broker validates the Bearer key and accepts only one active agent.  A
second connection receives a non-101 rejection.  After a `101` response, the
agent validates `Sec-WebSocket-Accept` as RFC 6455 requires.

Client-to-broker frames are masked; broker-to-agent frames are unmasked.
Both peers support text and binary data frames, Ping, Pong, and Close.  Control
frames follow RFC 6455 limits.  PoC application messages must fit in one
unfragmented frame; fragmented data frames are rejected with a protocol close.
Each implementation defines and documents fixed limits for message size,
file chunk size, concurrent transfers (one), and JSON nesting/field lengths.

`ws` has no confidentiality or replay protection.  A later `wss` deployment
must validate the broker hostname/certificate or use an explicitly documented
pinning scheme.  A later HMAC challenge-response may replace the static
Bearer authentication without changing RPC messages.

## Application envelope

Control messages are UTF-8 JSON text frames:

```json
{"v":1,"id":7,"op":"fs.list","args":{"path":"/mmc"}}
```

Required fields:

- `v`: integer protocol version, initially `1`.
- `id`: positive request identifier.  Responses and events caused by a request
  use the same ID.
- `op`: operation name for requests.
- `args`: operation object, if required.

Successful responses:

```json
{"v":1,"id":7,"type":"result","result":{}}
```

Failures:

```json
{"v":1,"id":7,"type":"error","code":"not_found","message":"path does not exist"}
```

Unsolicited broker/agent state notifications use `id: 0` and `type: "event"`.
Unknown versions, duplicate active IDs, malformed JSON, unknown operations, or
oversized input are protocol errors.  Implementations must not allocate from
untrusted length fields.

## Agent operations

The broker may issue:

```text
agent.status
fs.list       fs.stat       fs.read.begin
fs.write.begin fs.write.end fs.delete
fs.mkdir      fs.rmdir
lua.open      lua.eval      lua.close
```

All filesystem paths are absolute eLua virtual-filesystem paths.  There is no
`/mmc/tftp` sandbox.  Filesystem permissions and unsupported operations remain
filesystem-defined.  `rmdir` removes only an empty directory in v1.

`fs.list` returns entries with `name`, `type`, and `size` where available.
`fs.stat` returns available object metadata.  `fs.read.begin` returns stream
metadata before binary chunks.  `fs.write.begin` includes absolute path and
expected byte length; success is returned only after all chunks are written
and the file is closed.

## Binary stream records

File content uses binary WebSocket frames, never Base64.  The payload begins:

```text
u32 request_id, network byte order
u8  kind             # 1 = data
u32 offset, network byte order
bytes payload
```

A control `stream.begin` result declares direction and total size.  A control
`stream.end` completes a read.  The receiver acknowledges each chunk in the
PoC before the sender sends the next one.  A disconnect, bad offset, unexpected
chunk, length mismatch, or local I/O error fails the stream.  Partial-file
cleanup is best effort and must be reported accurately.

## Lua session operations

`lua.open` reserves the sole Lua-session owner and creates a persistent Lua
state.  If local shell Lua or another remote session owns it, the response is
`busy`.  This reservation does not block ordinary shell commands.

`lua.eval` has one evaluation in flight and carries `code`.  The agent emits:

```json
{"v":1,"id":21,"type":"event","event":"lua.stdout","data":"hello\n"}
{"v":1,"id":21,"type":"result","result":{"values":["5"]}}
```

Lua syntax/runtime failures use `type: "error"`.  Input, output, and result
serialization are bounded.  `lua.close`, WebSocket Close, transport failure,
or agent shutdown invokes normal Lua-state teardown, including the existing
network callback detachment before the Lua state is freed.

Lua is deliberately not sandboxed: configured modules and hardware remain
available.  A non-yielding evaluation may delay network processing; this PoC
does not alter `net.tick()` or add pre-emption.

## Broker host-local API

For the single-device PoC, the broker exposes a loopback-only HTTP/WebSocket
API.  It has no device identifier because exactly one agent can be online.
Infrastructure controls access to the host.  The CLI and MCP implementation
must not connect directly to the device.

```text
GET    /v1/status
GET    /v1/fs/list?path=<absolute-path>
GET    /v1/fs/stat?path=<absolute-path>
GET    /v1/fs/file?path=<absolute-path>
PUT    /v1/fs/file?path=<absolute-path>
DELETE /v1/fs/file?path=<absolute-path>
POST   /v1/fs/directory
DELETE /v1/fs/directory?path=<absolute-path>
GET    /v1/repl                 # WebSocket upgrade
```

File reads/writes proxy the binary stream protocol.  `/v1/repl` proxies the
Lua protocol as WebSocket JSON messages.  When no agent is connected, requests
return `agent_offline`; the broker must not queue arbitrary requests.  A later
multi-device design will add device identity without changing agent RPC names.
