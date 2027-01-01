# eLua management agent: implementation handover

Status recorded on 2026-12-15 at commit `95703cd5` on `lua_5_5_port`.
This document is a snapshot for a future implementation session, not a claim
that the open GitHub issues are complete. Before continuing, check the current
working tree, origin remote, issue bodies and dependency states; preserve any
uncommitted work. Project documentation and GitHub comments are English.

## Purpose and current scope

An eLua device connects **outbound** over WebSocket to a single-device Linux
broker. The host CLI talks to the broker over loopback HTTP; it does not use a
shell transcript for filesystem operations. PicoTCP callbacks are independent
of the Lua network callback bridge. One device and one active operation are
supported; there is no request queue for an offline device.

`new_doc/ELUA_AGENT_PROTOCOL.md` is the broader PoC protocol **design**. It
includes intended operations that do not yet exist. Use the implementation
and `python/README.md` for current behavior; do not infer implementation from
the protocol's operation list. In particular, remote Lua is not implemented.

## Issue status at this snapshot

All of these issues were open on `origin` (`ThomasHornschuh/elua`) when this
handover was written. Do not close or edit them without explicit instruction.

| Issue | Status and remaining work |
| --- | --- |
| [#28](https://github.com/ThomasHornschuh/elua/issues/28) outbound tunnel | Functional simulator/Arty tunnel, shell controls, handshake, masking, Ping/Pong/Close, status and bounded reconnect. Tested on TAP and the local Arty. Review all issue criteria and outstanding security/lifecycle tests before claiming the issue complete. |
| [#29](https://github.com/ThomasHornschuh/elua/issues/29) filesystem RPC | `list`, chunked `read` and `write` implemented; **`stat`, `delete`, `mkdir`, `rmdir` are not**. Existing path restrictions are narrower than the issue's absolute eLua-path requirement. More structured errors, cleanup and board coverage remain. |
| [#30](https://github.com/ThomasHornschuh/elua/issues/30) Lua REPL RPC | Not implemented: `lua.open/eval/close`, exclusive ownership shared with local Lua, teardown and broker WebSocket proxy all remain. A non-yielding evaluation may delay networking; no scheduling guarantee is intended. |
| [#31](https://github.com/ThomasHornschuh/elua/issues/31) Python CLI | Partial CLI, automatic broker startup, file shell, list/get/put exist. Profiles, remaining filesystem commands, remote Lua REPL and its history/output separation remain. The file shell is **not** a Lua REPL. |
| [#32](https://github.com/ThomasHornschuh/elua/issues/32) MCP | Not implemented; depends on the shared Python client/CLI work. |

#29 and #30 depend on #28; #31 depends on #29 and #30; #32 depends on #31.
The user previously requested a CLI-centric workflow and was dissatisfied with
manual key/seed entry. Continue one explicitly authorized issue/step at a time
and pause for acceptance as required by the issue-implementation workflow.

## Source map and lifecycle

- `src/agent/task.c`: cooperative connection state machine, bounded RX/TX,
  socket events, timeout/backoff, close and frame dispatch. It uses
  `platform_timer_read_sys()` for deadlines on simulator and hardware.
- `src/agent/handshake.c`, `websocket.c`, `json.c`, `rpc.c`: handshake,
  frame codec, bounded request parser and RPC dispatch respectively.
- `src/agent/filesystem.c`: one file/directory stream, paginated listing and
  bounded binary chunks; transport shutdown closes active handles.
- `src/agent/random.c`, `nonce.c`: platform entropy policy, WebSocket nonce/
  mask generation and the protocol's SHA-1 accept calculation.
- `src/agent/shell.c`, `task.h`, `inc/elua_agent*.h`: device shell frontend,
  internal task interface and public integration/codec interfaces. See also
  `src/agent/README.md`.
- `src/elua_picotcp_ng.c`: stack poll calls `elua_agent_tick()`. No agent code
  calls Lua network callbacks. `src/shell/shell.c` filters key/seed from shell
  history while retaining safe agent commands.
- `boards/known/bonfire_arty_work.lua`, `sim_picotcp.lua`, and
  `sim_picotcp_loopback.lua`: select the agent as a board component.
  `config/components.lua` / `config/config.lua` validate the component. Do not
  reintroduce a required `agent=true` build option for these board profiles.
- `python/elua_host/broker.py`, `wire.py`, `client.py`: host broker, wire codec
  and reusable HTTP client. `__main__.py`, `shell.py`, `autostart.py`, and
  `start.py` implement CLI, interactive file shell and temporary bootstrap.
  The repository-root executable is `./elua-agent`.

The simulator platform timer is monotonic. The agent task now uses this eLua
platform timer on both targets, rather than `gettimeofday`. **The third-party
PicoTCP-NG simulator POSIX backend still uses `gettimeofday` internally**;
removing that remaining distinction was not implemented or validated.

## Working functionality and limits

- Agent RPCs: `agent.status`, `fs.list` / `fs.list.next`, `fs.read.begin`,
  `fs.write.begin`, `fs.write.end` and stream acknowledgments. Host routes:
  `GET /v1/status`, `GET /v1/fs/list`, `GET/PUT /v1/fs/file`.
- Frames are bounded to 2048 bytes; file chunks to 512 bytes; file size to
  16 MiB. One acknowledged chunk is in flight. Listings use bounded pages and
  are combined by the broker. Disconnect/offset errors abort the stream.
- Current paths are limited to printable ASCII `/mmc` and `/rom` with further
  parsing restrictions; JSON strings are a bounded, unescaped ASCII subset.
  This is **not** the general absolute-eLua-path support requested by #29.
- Upload creates/truncates the target immediately. On failure it can leave an
  empty/partial file. Download uses a temporary local file and replaces the
  destination only after successful completion. Never overwrite user data in
  a test; choose a fresh name and verify absence first.
- `./elua-agent list /mmc`, `get`, `put`, and `shell` auto-start a background
  broker and temporarily provision the device through `/dev/ttyUSB1`. The
  shell supports remote `list`/`ls`, `cd`, `pwd`, `get`, `put`, plus local
  `lcd` and `llist`; `exit` leaves the broker running, `./elua-agent stop`
  stops the CLI-managed broker. `list --json` is available. The ls-like text
  uses **placeholder** permissions, owner/group and date; they are not device
  metadata. Human-readable paths with spaces require quoting.
- `./elua-agent start` is the older foreground mode. `status` does not start a
  broker. `--serial`, `--board`, `--bind` and `--port` allow local overrides;
  see `./elua-agent --help` and `python/README.md`.
- The CLI/broker and `new_doc/ELUA_AGENT_PROTOCOL.md` currently differ in some
  details (e.g. implemented paged listing and the serial bootstrap). Preserve
  current clients or explicitly coordinate any wire-protocol changes.

## Security and bootstrap constraints

This is plaintext `ws` on a trusted network: Bearer authentication identifies
the device to the broker but does not authenticate the broker, encrypt traffic,
prevent replay, or supply multi-user host authorization. The broker HTTP API
binds to loopback; protect host access and never expose device secrets in logs,
URLs, CLI flags, test transcripts or Git.

The simulator obtains random bytes with Linux `getrandom`. The Arty has no
documented hardware RNG: after each boot it requires a fresh 32-byte seed,
independent of the bearer key, sent over a trusted serial connection. ChaCha20
with a monotonic counter generates WebSocket nonces/masks. The automatic CLI
bootstrap hides this from the user but **does not remove the serial dependency**.
The user explicitly wants a future solution without serial; do not present this
as solved or substitute a predictable timer, fixed seed, or the bearer key.
Design secure provisioning/entropy separately before removing serial.

## Builds and tests

Lua 5.1 runs the build script; `lua_version=lua55` selects firmware Lua.
PicoTCP-NG is GPL-2.0-only OR GPL-3.0-only; review distribution obligations.
For exact simulator build commands, isolated TAP/PID namespaces and prerequisites
(including `ip`, `mtools`, `/dev/net/tun` and pyserial), use `python/README.md`.
The agent clock object check is `bash tests/check_agent_task_clock.sh` after a
`sim_picotcp` build. Focused host C tests are `tests/elua_agent_{json,handshake,nonce,ws}_test.c`;
Python tests include `python/test_broker.py`, `test_listing.py`, `test_shell.py`,
`test_agent_tap.py`, `test_autostart_tap.py`, and `test_sim_tap.py`. Run the
appropriate compile/test commands rather than assuming old results still hold.

The local board workflow is documented in `new_doc/BONFIRE_ARTY_HARDWARE.md`:
`bonfire_arty_work`, `/dev/ttyUSB1` at 500000 baud, boot monitor `192.168.26.127`,
RAM address `0x10000`, local RISC-V toolchain. The user explicitly clarified that
**Arty networking tests are permitted** and should be grouped at a meaningful
milestone rather than repeated after every small change. Some installed skill
text incorrectly calls this profile no-network; the actual current board profile
enables PicoTCP/EtherLite/DHCP. Do not silently disable those components.
`./build_reset_load_bonfire_arty_work.sh` is the canonical local build/reset/
RAM-and-run workflow and has real hardware side effects; never write boot flash.
`python3 python/test_arty_agent.py --host 192.168.26.61` invokes that workflow,
checks serial boot, authenticated status, shell responsiveness, reconnect and
explicit disconnect. It needs exclusive serial access and does not write SD.

## Recorded validation and caveats

- At the handover commit, a simulator `sim_picotcp` build and TAP tests covered
  authentication/handshake, Ping/Close, reconnect, CLI auto-start and shell,
  121-entry paginated FAT listing, empty and multi-chunk file transfers,
  read-only/missing file handling and interrupted upload. Separate host codec,
  JSON and handshake tests passed. These are historical results, not current
  runtime guarantees.
- The local `bonfire_arty_work` was built, RAM-loaded and serial-confirmed;
  `ARTY_STATUS_PASS`, `ARTY_RECONNECT_PASS`, `ARTY_TEST_PASS` were observed,
  followed by a successful CLI shell/status check. The Arty build reported
  PicoTCP and `src/kilo.c` compiler warnings and an RWX LOAD-segment linker
  warning; do not call the build warning-free.
- An earlier board file round-trip transferred 2306 bytes and compared them
  byte-for-byte; that test left `/mmc/T0552AF.BIN` on the board because delete
  RPC is not implemented. Do not assume it still exists or delete it without
  user approval. The later tunnel test did not write the SD card.
- No MCP, remote Lua teardown, broad filesystem operation set, serial-free
  bootstrapping, TLS, or multi-device support has been validated.
