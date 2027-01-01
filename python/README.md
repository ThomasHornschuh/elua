> Historical agent instructions. The management agent is disabled pending a separate lwIP port. See [current simulator networking](../new_doc/LWIP.md).

# Single-device eLua management agent

`elua_host` is a standard-library Python 3.11+ broker and CLI. This slice implements
status, directory listing, file read and file write on a real `sim_picotcp`
Lua 5.5 simulator. The same agent runs on the Bonfire Arty; its tunnel, status,
reconnect and serial shell have a separate hardware check. The agent uses
PicoTCP directly, not the Lua callback bridge or shell output.

## Everyday Arty use: list

With agent-enabled firmware running at `eLua#`, close miniterm and run:

```sh
./elua-agent list /mmc
# JSON for scripts, or more detailed connection/serial progress:
./elua-agent list /mmc --json
./elua-agent list /mmc --verbose
```

Remote listings resemble `ls -lh`: sizes use binary K/M/G units and directories
have a trailing `/`. Permissions (`drwxr-xr-x` / `-rw-r--r--`), link count,
owner, group and date are **placeholders**, not device metadata; the current
filesystem protocol does not provide them. Names are printed as-is and may
contain spaces, so use `--json` rather than splitting columns in scripts.
An empty directory prints no entries. Startup progress and errors go to stderr;
directory results stay on stdout.
The diagnostic output shows operation names, not raw serial data, because the
board echoes its temporary key and seed to its console.

On the first invocation the CLI starts a broker in the background and uses
`/dev/ttyUSB1` at 500000 baud to provision temporary credentials and connect
the board. Subsequent list commands reuse the running broker. The initial
connection requires pyserial, the serial port, and a route to the board; no
key copying, terminal session or reset is needed. The background broker owns
the serial port until it exits; use `./elua-agent stop` to stop an auto-started
broker. This is a temporary bootstrap mechanism, not a serial-free
device-discovery solution. For a simulator or other wiring use
`./elua-agent list /mmc --serial DEVICE --bind HOST_LAN_IP`.

`get`, `put`, and `shell` use the same automatic startup. File transfer
examples (paths after `/mmc` are device paths):

```sh
./elua-agent put ./local.bin /mmc/TEST.BIN
./elua-agent get /mmc/TEST.BIN ./download.bin
./elua-agent shell
```

The interactive shell starts in `/mmc`; `pwd`, `cd`, `list` (or `ls`),
`get`, `put`, `lcd`, `llist`, `help`, and `exit` are available. `lcd` without
an argument prints the local directory; `lcd path` changes it. `llist` invokes
the host's `ls` directly and accepts its options and paths (e.g. `llist -la`),
without executing shell operators or expanding globs. For example:

```text
elua:/mmc> cd data
elua:/mmc/data> list
elua:/mmc/data> lcd ~/downloads
elua:/mmc/data> llist
elua:/mmc/data> put local.bin
elua:/mmc/data> get local.bin copy.bin
elua:/mmc/data> cd ..
elua:/mmc> exit
```

The remote directory is virtual and is checked through the broker before
changing it; it does not change the local working directory. Arguments may be
quoted. Relative remote paths use that directory; local paths use the host's
current directory. Optional destination names default to the source basename.
`put` overwrites an existing remote file immediately; `get` replaces an
existing local file only when the download completes. Exiting the shell leaves
the broker running; `./elua-agent stop` stops an auto-started broker.

The existing `./elua-agent start` foreground workflow remains available. Do
not run it while an auto-started broker is using the same API port. `status`
does not auto-start the broker.

## Build and reproduce the round trip

Use the dependencies in [`LWIP.md`](../new_doc/LWIP.md).
The agent is enabled in the PicoTCP board profiles and has no libcrypto dependency. Run from the repository root:

```sh
lua5.1 build_elua.lua board=sim_picotcp lua_version=lua55 \
  build_mode=build_dir_linearized build_dir=.build-sim-agent \
  output_dir=.build-sim-agent romfs_dir=tests/picotcp_romfs
python3 python/test_broker.py
# Run python/test_autostart_tap.py in its own PID and TAP namespace as below.
unshare -Urmn sh -ec '
  mount -t sysfs sysfs /sys
  ip link set lo up
  ip tuntap add dev elua0 mode tap
  ip addr add 192.168.254.1/30 dev elua0
  ip link set elua0 up
  python3 python/test_start_tap.py .build-sim-agent/elua_lua_sim_picotcp.elf
  python3 python/test_agent_tap.py .build-sim-agent/elua_lua_sim_picotcp.elf
  python3 python/test_sim_tap.py .build-sim-agent/elua_lua_sim_picotcp.elf
'
```

The autonomous startup test needs its own PID namespace so that a failed test
cannot leave a background broker running:

```sh
unshare -Urmpnf --mount-proc sh -ec '
  mount -t sysfs sysfs /sys
  ip link set lo up
  ip tuntap add dev elua0 mode tap
  ip addr add 192.168.254.1/30 dev elua0
  ip link set elua0 up
  python3 python/test_autostart_tap.py .build-sim-agent/elua_lua_sim_picotcp.elf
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
`agent disconnect` disables retries immediately. An online agent sends a normal
WebSocket Close (1000), stops processing requests, and waits up to two seconds
for the peer before releasing its socket. After unexpected disconnects it
retries at 1, 2, 4, 8, then 16 seconds; a successful upgrade resets the delay.
`test_agent_tap.py` checks the device handshake, shell responsiveness, Ping,
both Close paths, and reconnection over TAP. From a host terminal:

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

## Bonfire Arty milestone test (explicit hardware action)

The simulator uses Linux `getrandom`. The Arty has no documented hardware RNG:
provision `agent seed HEX64` over a trusted serial console once per boot before
connecting. Use a fresh, independent 32-byte value from a host CSPRNG (e.g.
Python `secrets.token_hex(32)`). **Never reuse the seed or use the bearer key
as the seed.** It remains in RAM, separate from the key sent in the handshake.
The device uses a monotonically increasing ChaCha20 block counter for nonces
and masks; disconnect/reconnect does not rewind it. Without a seed it refuses
to connect. This is not transport encryption; use an isolated trusted LAN.

For a milestone check, run the following from the repository root with the
board connected and `pyserial` available. Substitute the host's LAN address:

```sh
python3 python/test_arty_agent.py --host 192.168.26.61
```

This opens `/dev/ttyUSB1`, runs the canonical Arty build/reset/RAM-and-run
workflow, and waits for the eLua prompt. It provisions
ephemeral credentials, verifies status via the broker while the serial shell
remains usable, drops the connection to check reconnect, then disconnects.
Success marker: `ARTY_TEST_PASS`. No SD files or flash images are written.
For manual setup use `./build_reset_load_bonfire_arty_work.sh`, then the same
broker and shell commands as above with the host's LAN address. The
`bonfire_arty_work`, `sim_picotcp`, and `sim_picotcp_loopback` board profiles
select the agent in their `components` table; no build option is required.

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
  121 characters. The broker requests `fs.list` with a page `size` and follows
  `next` offsets with `fs.list.next` on the same request ID. The agent keeps one
  directory cursor, closes it at EOF or disconnect, and keeps each reply under
  the frame limit. HTTP and CLI clients still receive one `entries` list. With
  old firmware, large directories still return 413: reload the new firmware
  and restart the broker to enable paging.
- Writes **create or truncate immediately**, not atomically. An aborted upload
  closes the device file and can leave a partial or empty file. Do not overwrite
  valuable files. A transport failure never reports transfer success.
- Not implemented in this slice: remaining filesystem RPCs, persistent remote
  Lua and CLI profiles. The file round trip is tested on simulator FAT; the
  hardware tunnel test does not write the board's SD card.
