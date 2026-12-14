# Single-device file agent: simulator milestone

`elua_host` is a standard-library Python 3.11+ broker and CLI. This slice implements
status, directory listing, file read and file write on a real `sim_picotcp`
Lua 5.5 simulator. The agent uses PicoTCP directly, not the Lua callback bridge
or shell output. This is not yet a Bonfire firmware implementation.

## Build and reproduce the round trip

Use the dependencies in [`PICOTCP_NG.md`](../new_doc/PICOTCP_NG.md), plus OpenSSL
libcrypto development headers for the opt-in Linux handshake implementation.
Ordinary builds do not need libcrypto. Run from the repository root:

```sh
lua5.1 build_elua.lua board=sim_picotcp lua_version=lua55 sim_agent=true \
  build_mode=build_dir_linearized build_dir=.build-sim-agent \
  output_dir=.build-sim-agent romfs_dir=tests/picotcp_romfs
python3 python/test_broker.py
unshare -Urmn sh -ec '
  mount -t sysfs sysfs /sys
  ip link set lo up
  ip tuntap add dev elua0 mode tap
  ip addr add 192.168.254.1/30 dev elua0
  ip link set elua0 up
  python3 python/test_sim_tap.py .build-sim-agent/elua_lua_sim_picotcp.elf
'
```

The integration test needs `mformat`, `/dev/net/tun`, `iproute2`, and either
unprivileged user namespaces or a separately provisioned test TAP. Remounting
sysfs **inside the private mount namespace** lets the simulator verify the TAP
in that network namespace. The test uses an ephemeral key and a fresh disposable
16 MiB FAT image, not the checkout's `sdcard.img`. It drives the CLI as a
separate process, verifies a multi-chunk round trip and error handling, then
stops the broker and simulator. In an existing test network namespace with
`elua0` configured, run the Python command directly.

## Manual operation

Run the broker in the simulator's test network namespace, supplying the secret
in `ELUA_AGENT_KEY` (not a command-line option):

```sh
export PYTHONPATH="$PWD/python"
python3 -m elua_host.broker --agent-bind 192.168.254.1
```

Start the simulator in a directory with a disposable `sdcard.img`. At the eLua
console, enter `agent key TOKEN`, `agent configure 192.168.254.1 8765`, then
`agent connect`. The token is not included in agent status or shell history;
the console itself echoes input, so protect terminal access and transcripts.
`agent disconnect` disables retries. From a host terminal:

```sh
python3 -m elua_host status
python3 -m elua_host put ./input.bin /mmc/TEST.BIN
python3 -m elua_host list /mmc
python3 -m elua_host get /mmc/TEST.BIN ./received.bin
cmp ./input.bin ./received.bin
```

The HTTP API is bound to `127.0.0.1:8766`. Only the separate authenticated
agent listener binds the address specified by `--agent-bind`. Do not expose
this plaintext PoC on an untrusted network. The key authenticates the **device
to the broker**; the WebSocket accept digest does not authenticate the broker.

## Implemented protocol slice and limits

- One active device; one operation at a time. Offline returns HTTP 503;
  competing operations return 409. No host requests are queued for later execution.
- `GET /v1/status`, `GET /v1/fs/list?path=...`, and `GET`/`PUT /v1/fs/file?path=...`.
  PUT requires Content-Length. Host downloads replace the destination only on success.
- 2048-byte frames, 512-byte chunks, 16 MiB per file. One request ID per
  stream. `fs.read.begin` / `fs.write.begin` results contain `stream: "begin"`
  and `size`. Reads use `stream.ack` with the next expected byte offset (zero
  for the first chunk); the final ack returns `stream: "end"`. Every binary
  write record returns the next `offset`; `fs.write.end` closes the file before
  returning success. The binary header is network-order `u32 id, u8 kind=1, u32 offset`.
- Initial path profile: ASCII `/mmc` (read/write) and `/rom` (read-only), max
  121 characters. Directory listings must fit one response; oversized lists
  return an error, never a silently truncated result.
- Writes **create or truncate immediately**, not atomically. An aborted upload
  closes the device file and can leave a partial or empty file. Do not overwrite
  valuable files. A transport failure never reports transfer success.
- Not implemented in this slice: remaining filesystem RPCs, persistent remote
  Lua, profiles, Arty entropy/handshake backend and board validation.
