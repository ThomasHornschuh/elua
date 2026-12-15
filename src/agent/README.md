# Outbound management agent

The board profile selects `ELUA_MANAGEMENT_AGENT`. The stack calls
`elua_agent_tick()` cooperatively from the PicoTCP poll path; callbacks do not
enter Lua. Only one connection and one filesystem operation are active.

- `task.c`: socket lifecycle, reconnect/backoff, task polling, transmit queue
  and frame dispatch. It owns the fixed RX/TX buffers.
- `shell.c`: shell command frontend, using the task's configuration interface.
- `handshake.c`: bounded HTTP WebSocket upgrade request/response; it does not
  own a socket or retain buffers.
- `websocket.c`: bounded RFC 6455 frame encoding/decoding.
- `json.c`: bounded JSON request parsing; it does not modify input or perform IO.
- `rpc.c`: message validation and operation dispatch.
- `filesystem.c`: eLua file/directory handles and bounded acknowledged streams;
  disconnect closes the currently owned handle.
- `random.c` and `nonce.c`: platform entropy policy and handshake/mask primitives.

The current directory/file protocol restrictions and manual seed policy are
specified in `python/README.md`. These modules retain the existing protocol and
are not a new task scheduler; individual callbacks run on the PicoTCP polling
thread. `new_doc/ELUA_AGENT_PROTOCOL.md`, when present, describes the broader
planned protocol.
