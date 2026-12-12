---
name: arty-implementation
description: Implement a selected GitHub issue or a directly described feature/bug fix for the locally connected Bonfire Arty `bonfire_arty_work` target, then build, load, and end-to-end test it on the board. Use for real-hardware Arty implementation, debugging, and validation work.
compatibility: Requires the local Bonfire Arty at 192.168.26.127, `/dev/ttyUSB1`, the local RISC-V toolchain, Lua 5.1 build runtime, `openFPGALoader`, curl/TFTP, and permission to reset and load the board.
---

# Implement and validate on the local Bonfire Arty

Implement exactly one user-authorized feature or bug fix at a time, then prove its
observable behavior on the local hardware. This skill is specifically for the
machine-local `bonfire_arty_work` profile, not a generic Arty setup.

## Operating rules

- Work from `git rev-parse --show-toplevel`. Preserve all pre-existing changes:
  never reset, clean, stash, commit, push, change remotes, install packages, or
  overwrite unrelated work.
- The board profile is **always** `bonfire_arty_work`, with Lua 5.5 firmware.
  It is a no-network profile: do not enable or attempt to validate PicoTCP,
  DHCP, DNS, TFTP, or Ethernet as part of this target. The boot monitor's TFTP
  service is separate from eLua networking.
- Building/loading with the canonical script resets the FPGA and immediately
  starts the new firmware. The task request authorizes that normal workflow.
  Do not reset merely to investigate an unrelated issue. Do not manually
  recreate its build/reset/upload sequence.
- Never claim hardware validation from a successful build, ping, or TFTP
  upload. Require serial evidence of an eLua boot and of the feature's stated
  success condition.
- Keep implementation and test changes narrow. General Lua/runtime features
  apply to every applicable Lua 5.5 target unless the work item explicitly
  limits their scope; do not add a board-specific conditional merely to avoid
  testing another target. If the task is ambiguous or a test would require
  unsafe hardware action, explain the blocker and ask before proceeding.
- Put ad-hoc host-side Python, Lua, shell, serial-capture, and transfer helpers
  only in `.agent-tmp/<feature>-XXXXXX/`, which is ignored by Git. Remove that
  directory after the helper has been used. Never leave such fragments in the
  repository root.

## 1. Establish the work item

The input is either a direct feature/bug description or a GitHub issue.

1. For a supplied issue number/URL, read its full body and relevant linked or
   blocking issues with `gh issue view`. Do not edit issue metadata, comment,
   close it, or begin a different issue without explicit permission.
2. If the user asks to choose an issue, list open issues (`gh issue list`) with
   number, title, summary, blockers, and URL, then wait for an explicit
   selection. For a direct description, restate the intended behavior and
   acceptance criteria.
3. Inspect the working tree, board configuration, relevant implementation,
   existing tests, and all applicable `new_doc/` guidance before edits. In
   particular, read `new_doc/LUA55_PORT_STATUS.md`,
   `new_doc/LUA55_MODULE_PORTING.md`, `new_doc/LUA55_TESTING.md`,
   `new_doc/RISCV_TOOLCHAINS.md`, and `new_doc/BONFIRE_ARTY_HARDWARE.md`.
4. Present a short plan naming changed paths, host checks, board test steps,
   and the serial success marker. Do not guess missing acceptance criteria.

## 2. Important project constraints (condensed from `new_doc/`)

- `lua5.1` runs the **host build script** only. `lua_version=lua55` selects the
  firmware runtime. Each firmware image contains exactly one Lua runtime; never
  combine Lua 5.1 and Lua 5.5 or restore the `onelua.c` design.
- Lua 5.5 intentionally has no Lua-5.1 LTR/ROM-table optimisation. It uses
  mutable normal tables (`LUA_OPTIMIZE_MEMORY=0`). Do not use Lua 5.1 VM
  internals (`TValue`, `Table`, `lua_State`, etc.) in a Lua-5.5 path and do not
  treat `lua_isrotable()` as true. Emergency-GC controls are Lua-5.1-only.
- Shared Lua-facing modules belong in `src/modules/`, not a duplicate
  `modules55/` tree. Use `inc/lua_compat.h`/the existing LTR compatibility
  path for the small supported legacy API surface; use public Lua APIs and a
  small documented `#if defined(ELUA_LUA55)` branch only for real behavioral
  differences.
- A new Lua module must be both compiled and registered: keep
  `config/modules.lua`, `src/modules/auxmods.h`, the board's
  `modules.generic` selection, and (where appropriate) Lua 5.5 registration
  in sync. A successful C compile does not prove `require` works.
- Preserve Lua 5.1 compatibility for shared code. For a general Lua/runtime or
  module change, use `./build_elua_sim.sh lua51` and
  `./build_elua_sim.sh lua55`, run `bash tests/run_lua55_sim_tests.sh`, and add
  a focused smoke test under `tests/lua55/` when behavior is Lua-visible. The
  simulator is the normal compatibility gate for general features; do not
  switch to or load another hardware target unless its acceptance criteria
  require it. It is never a substitute for Arty peripheral testing.
- The board requires RV32IM with `-march=rv32im_zicsr_zifencei -mabi=ilp32`.
  The local toolchain is `/home/thomas/opt/riscv-gnu-toolchain/bin` with prefix
  `riscv64-unknown-elf` (no trailing hyphen). `libc=auto` chooses Picolibc only
  when that selected compiler has a real `picolibc.specs`; otherwise it selects
  Newlib. Never hard-code a sysroot, Picolibc archive, or machine-specific path
  into `conf.lua` to mask a toolchain failure.
- `bonfire_arty_work` includes serial console, MMC/FatFS, timers, terminal,
  `pd`, `elua`, `tmr`, `cpu`, `uart`, and `bonfire.riscv`/`bonfire.gdbserver`.
  It deliberately omits networking. Avoid `cpu.w8`, `cpu.w16`, and `cpu.w32`
  during basic smoke tests. Supported Bonfire CSR reads are limited to `misa`,
  `mimpid`, `mstatus`, `mie`, and `mip`.

## 3. Implement and test locally first

1. Make reviewable source, test, and English documentation changes only as
   required by the work item. Inspect the diff for accidental generated files.
2. Run focused host tests and builds that fit the change. For shared Lua/module
   work, at minimum run the two simulator builds and the Lua-5.5 runner noted
   above. Use `build_elua_sim.sh` so each runtime keeps its isolated build
   directory; do not delete existing ones. A general feature passing those
   checks needs an Arty load only when the work item's acceptance criteria are
   Arty-specific or hardware-observable.
3. Treat warnings as evidence to investigate, not as harmless. Capture command
   output and failures. Do not proceed to a hardware claim if required host
   verification fails, unless the user explicitly asks for diagnostic hardware
   work anyway.

## 4. Prepare an end-to-end board test

Design a bounded test that checks the changed behavior and prints unambiguous
markers such as `ARTY_TEST_BEGIN`, `ARTY_TEST_PASS`, or `ARTY_TEST_FAIL: ...`.
It must have a timeout or finite iteration count; do not leave interrupt
handlers, infinite loops, or ongoing peripheral activity behind.

The local connection is:

| Item | Value |
| --- | --- |
| serial | `/dev/ttyUSB1`, 500000 baud |
| boot monitor | `192.168.26.127` |
| eLua load address | `0x10000` |
| target | `bonfire_arty_work` |

Use the mounted SD card for nontrivial test assets. Create an isolated,
feature-named directory such as `/mmc/arty-implementation-<issue-or-slug>`;
do not remove or overwrite user files. The eLua shell enters the Lua REPL with
`lua`; Ctrl-D returns to the shell.

Initially, put small test files on the SD card through the serial Lua REPL:
invoke `lua`, then send an inline Lua chunk which creates the directory and
writes the file, with correctly escaped/encoded content and an explicit close
and success marker. For larger or repeated assets, it is acceptable to add a
small host-side console-transfer utility in Lua or Python and a matching
receiver on the board. It must use a framed, acknowledged protocol (length or
chunk number plus checksum), time out, write only below the dedicated work
folder, and report a final checksum/byte count. Test the transfer itself before
using it as test evidence. Do not assume a raw paste is complete or correct.

For timer/CPU changes, include the documented hardware smoke checks as
applicable: verify that `require("cpu")`, `require("tmr")`, and
`require("uart")` return tables; inspect `cpu.INT_TMR_MATCH`,
`tmr.SYS_TIMER`, and `tmr.set_match_int`; then run a bounded timer-match test
using `cpu.set_int_handler`, `cpu.sei`, and `tmr.set_match_int`. Do not make
real-time latency or exact interrupt-count claims beyond the observed bounded
test.

## 5. Build, reset, load, and observe

Use this repository-root command for every normal local Arty build/load:

```sh
./build_reset_load_bonfire_arty_work.sh
```

It incrementally builds Lua 5.5, produces a raw binary, resets the FPGA, waits
for the boot monitor, and sends the raw image via TFTP as `!10000`. It is the
only normal local workflow: do not substitute a manual objcopy, reset, ping,
or curl sequence. Its success confirms upload completion, **not** an eLua boot.

Open/record the serial console at 500000 baud before or immediately after the
load. Confirm the eLua prompt after the script completes, then execute the
prepared test and capture its complete relevant output. If the board crashes
or the console is unusable, recover with the canonical script; for reset-only
recovery use `openFPGALoader -r --board arty`, which returns to the monitor.

## 6. Completion report and issue handling

Report concisely:

- work item and acceptance criteria;
- changed paths and why;
- host builds/tests and results, including warnings or skipped checks;
- exact hardware profile, build/load script result, and serial boot evidence;
- exact end-to-end command/test, `ARTY_TEST_*` output, and SD work directory;
- remaining limitations, assumptions, and validation not performed.

Do not say the board, module, or peripheral was validated unless the serial
result actually demonstrates it. Leave changes uncommitted. Only after an
explicit user request may you comment on or close a GitHub issue.
