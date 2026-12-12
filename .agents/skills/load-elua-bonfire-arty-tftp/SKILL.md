---
name: load-elua-bonfire-arty-tftp
description: Build a loadable eLua image for a Bonfire Arty board and transfer it with the Bonfire boot monitor's TFTP service to RAM or its SPIFFS flash filesystem. Use when preparing, loading, running, or diagnosing eLua firmware on a Bonfire Arty via TFTP.
compatibility: Requires Linux or another host with Lua 5.1, an RV32IM RISC-V Bare-Metal cross toolchain with a supported Newlib or Picolibc configuration, its objcopy, curl with TFTP support, and network reachability to a running Bonfire boot monitor.
---

# Build and load eLua on Bonfire Arty over TFTP

The boot monitor is implemented in [`bonfire-boot/tftp.c`](https://github.com/bonfireprocessor/bonfire-software/tree/master/bonfire-boot). It accepts TFTP uploads on UDP port 69 after DHCP and mounts its SPIFFS filesystem.

## Safety rules

- Work from the eLua repository root (`git rev-parse --show-toplevel`) and preserve all existing changes. Do not reset, clean, stash, commit, push, alter remotes, or install packages unless the user explicitly requests it.
- Treat `!<address>` uploads as execution on real hardware. A user instruction that explicitly supplies the board profile, IP address, image path, and `!<address>` mode is sufficient authorization; do not request a second confirmation. If any of those values is absent, ask only for the missing value before running the command.
- Treat a normal TFTP filename as a persistent write to the boot monitor's SPIFFS filesystem. Do not overwrite or delete an existing flash file without explicit user approval.
- Do **not** use the monitor's raw boot-image flash commands (`W`, `R`) for an ordinary TFTP upload. That is a separate flash region and format.
- A TFTP server has one transfer buffer/session. Wait for an upload to finish before starting another.
- For the locally connected `bonfire_arty_work` board, use `./build_reset_load_bonfire_arty_work.sh` as the canonical build/reset/load workflow. Do not reconstruct its build, FPGA-reset, ping-wait, and `!10000` upload steps manually. Running this script resets hardware and starts the newly built firmware.

## 1. Understand the monitor protocol

The uploaded data is copied as received; it is **not ELF** and it has no TFTP-specific header.

| TFTP remote filename | Monitor action after a successful upload |
|---|---|
| `name.bin` | Copies the raw bytes into the SPIFFS filesystem under `name.bin`. |
| `@10000` | Copies the raw bytes into RAM at hexadecimal address `0x00010000`; does not start it. |
| `!10000` | Copies the raw bytes into RAM at hexadecimal address `0x00010000`, flushes caches, and immediately jumps there. |

The current boot monitor defines its load base as `0x00010000`; eLua's Bonfire linker script also links `.text` at `0x00010000`. Therefore the normal target address for an eLua image is `0x00010000`.

A regular SPIFFS upload is made persistent by `spiffs_save()` only after the TFTP session closes successfully. At the serial monitor prompt, use `S` to enter its shell, then `ls` and `run name.bin` to inspect and execute a saved image. The `run` command loads the file at the monitor's load base and starts it.

The monitor has a different optional *raw boot-image* mechanism: it writes a 4 KiB header immediately before the RAM image to a dedicated SPI-flash boot region. That header contains magic `0x55aaddbb`, a 4 KiB page count, and a break address. It is created by the monitor's serial `W` command after an XMODEM upload; it must **not** be prepended to an image uploaded by TFTP.

## 2. Check prerequisites and the monitor

Use the Arty board profile explicitly supplied by the user; never silently substitute another profile. Confirm that it exists before building:

```sh
BOARD=<user-supplied-board-name>
test -f "boards/known/${BOARD}.lua" || {
  printf 'Unknown eLua board profile: %s\n' "$BOARD" >&2
  exit 2
}
```

The repository contains `bonfire_arty`, `bonfire_arty_minimal`, and `bonfire_arty_work`. At present, the full `bonfire_arty` profile is deliberately rejected because it selects PicoTCP-NG and PicoTCP-NG is supported only on `sim_picotcp` profiles. Report that build-time diagnostic; do not bypass it or silently switch profiles. The no-network `bonfire_arty_minimal` and `bonfire_arty_work` profiles do not need eLua networking for the boot monitor to receive TFTP. The local work profile is the canonical-script case described above.

Check the selected toolchain before building. `TARGET_PREFIX` has no trailing hyphen:

```sh
export TARGET_PREFIX=riscv64-unknown-elf
CC="${TARGET_PREFIX}-gcc"
OBJCOPY="${TARGET_PREFIX}-objcopy"
command -v lua5.1
command -v "$CC"
command -v "$OBJCOPY"
command -v curl
"$CC" -march=rv32im_zicsr_zifencei -mabi=ilp32 \
  -print-file-name=picolibc.specs
```

The last command must return an existing `picolibc.specs` file, not the literal string `picolibc.specs`. If a prerequisite is absent, report it and ask before installing anything.

For the standard lab board, probe reachability without changing board state:

```sh
ping -c 2 -W 1 192.168.26.127
# A deliberately nonexistent read should return the monitor's
# "file could not be opened" TFTP error; it does not write flash or RAM.
curl --connect-timeout 2 --max-time 5 --output /dev/null \
  'tftp://192.168.26.127/__elua_tftp_read_probe_does_not_exist__'
```

An ICMP reply alone does not prove the TFTP monitor is running. The expected failed read response does.

## 3. Build a raw eLua image

For the local `bonfire_arty_work` profile, run the repository-root canonical script instead of the manual steps below:

```sh
./build_reset_load_bonfire_arty_work.sh
```

It incrementally builds, generates the raw binary, resets the FPGA, waits for
`192.168.26.127` to answer ping, and uploads to `!10000`. Its successful exit
confirms upload completion, not serial eLua boot; verify that separately on
`/dev/ttyUSB1` at 500000 baud.

For another explicitly selected profile or transfer mode, use the manual
procedure below. The build driver is Lua 5.1; `lua_version=lua55` selects the
firmware runtime. `BOARD` must remain the profile explicitly selected by the
user.

```sh
ROOT=$(git rev-parse --show-toplevel)
BOARD=<user-supplied-board-name>
cd "$ROOT"
test -f "boards/known/${BOARD}.lua" || {
  printf 'Unknown eLua board profile: %s\n' "$BOARD" >&2
  exit 2
}
OUT="$ROOT/out-${BOARD}"
BUILD="$ROOT/.build-${BOARD}"
mkdir -p "$OUT"

lua5.1 build_elua.lua board="$BOARD" lua_version=lua55 \
  build_mode=build_dir_linearized build_dir="$BUILD" output_dir="$OUT"

ELF="$OUT/elua_lua_${BOARD}.elf"
BIN="$OUT/elua_lua_${BOARD}.bin"
"${TARGET_PREFIX}-objcopy" -O binary "$ELF" "$BIN"
"${TARGET_PREFIX}-readelf" -h "$ELF" | grep 'Entry point'
stat -c '%n: %s bytes' "$ELF" "$BIN"
```

`objcopy -O binary` is required because the Bonfire TFTP server does not parse ELF program headers. Verify that the ELF entry point is `0x10000` before transfer. The monitor's `tftp.c` limits a single upload to 16 MiB; the Arty boot-monitor configuration also reserves only its configured RAM range. Do not upload an oversized image.

## 4. Load into RAM

Set the host explicitly. URL-encode `@`/`!` so curl passes the intended remote filename to TFTP.

### Load only

```sh
HOST=192.168.26.127
curl --fail --upload-file "$BIN" "tftp://${HOST}/%4010000"
```

The image is volatile. At the serial monitor prompt, inspect if needed (`D 0x10000`) and start it with:

```text
G 0x10000
```

### Load and run immediately

When the user has explicitly supplied the board profile, target IP, image path,
and `!10000` mode, run directly without a separate confirmation:

```sh
curl --fail --upload-file "$BIN" "tftp://${HOST}/%2110000"
```

The monitor jumps to the image after the transfer closes, so its serial prompt is replaced by eLua output. Reset the board to return to the monitor.

## 5. Save in the monitor SPIFFS filesystem

Choose a short, descriptive filename and confirm that replacing it is acceptable:

```sh
HOST=192.168.26.127
REMOTE=elua55.bin
curl --fail --upload-file "$BIN" "tftp://${HOST}/${REMOTE}"
```

Then use the boot-monitor serial console:

```text
S
ls
run elua55.bin
```

`run` loads that SPIFFS file to `0x10000` and starts it. This is persistence in the monitor's SPIFFS filesystem, **not** automatic boot firmware; it requires `run` after a monitor reset unless a separate monitor boot policy is configured.

## 6. Report results accurately

Report the exact board profile, toolchain prefix, ELF/BIN paths and sizes, monitor IP, selected mode (RAM-only, RAM-and-run, or SPIFFS), and the TFTP result. Distinguish a successful upload from a successful eLua boot: confirm the latter only from serial output or another observable board response.
