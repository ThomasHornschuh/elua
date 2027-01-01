# RISC-V toolchains: Newlib and Picolibc

This document describes the C-library variants used by eLua's RISC-V targets.
It is intentionally separate from the Lua runtime choice: `lua_version=lua51`
or `lua_version=lua55` selects the Lua interpreter embedded in firmware; it
does **not** select Newlib or Picolibc.

## Why both variants matter

Two valid RISC-V cross-toolchain layouts are in use:

| Variant | Typical installation | C library discovery |
| --- | --- | --- |
| Newlib | A locally built `riscv-gnu-toolchain`, for example `/home/thomas/opt/riscv-gnu-toolchain/bin/riscv64-unknown-elf-gcc` | GCC's normal multilib/sysroot lookup, including `libc.a` |
| Picolibc | Debian's RISC-V embedded GCC together with a separately installed Picolibc package, or a GCC built with Picolibc | GCC finds `picolibc.specs`; the build adds `-specs=picolibc.specs` |

A compiler named `riscv64-unknown-elf-gcc` can still generate the required
32-bit firmware when it supports the appropriate multilib.  The local Newlib
toolchain has been checked with:

```sh
/home/thomas/opt/riscv-gnu-toolchain/bin/riscv64-unknown-elf-gcc \
  -march=rv32im_zicsr_zifencei -mabi=ilp32 -print-file-name=libc.a
```

It returns its `rv32im/ilp32/libc.a`.  It does not provide Picolibc merely
because its target triplet is RISC-V.

## Target requirements

`bonfire_arty_minimal` and `bonfire_arty_work` require a compiler capable of:

```text
-march=rv32im_zicsr_zifencei -mabi=ilp32
```

`riscv32_spike` currently uses its established Picolibc configuration and is
not controlled by the selection described below.

## Prefix discovery

`build_data.lua` discovers a RISC-V compiler in this order:

1. `$TARGET_PREFIX-gcc`;
2. `riscv64-unknown-elf-gcc`;
3. `riscv32-unknown-elf-gcc`;
4. `riscv-none-embed-gcc`.

Set `TARGET_PREFIX` without a trailing hyphen.  For the local toolchain:

```sh
export PATH=/home/thomas/opt/riscv-gnu-toolchain/bin:$PATH
export TARGET_PREFIX=riscv64-unknown-elf
```

The older `riscv-unknown-elf32-*` naming mentioned in `README_RISCV.md` is not
automatically probed, but works when selected through `TARGET_PREFIX`.

## Verifying a toolchain

Before starting an eLua build, check both the compiler and the requested C
library:

```sh
export CC=riscv64-unknown-elf-gcc
$CC -dumpmachine
$CC -march=rv32im_zicsr_zifencei -mabi=ilp32 -x c -c -o /tmp/rv32-check.o - <<<'int x;'
$CC -march=rv32im_zicsr_zifencei -mabi=ilp32 -print-file-name=libc.a
$CC -print-file-name=picolibc.specs
rm -f /tmp/rv32-check.o
```

For the last command, a usable Picolibc installation returns an existing path.
If it prints the literal `picolibc.specs`, that specs file is not installed for
this compiler.

## C-library selection

The Bonfire Arty profiles (`bonfire_arty_minimal` and
`bonfire_arty_work`) accept an independent build option:

```text
libc=auto | newlib | picolibc
```

`auto` is the default. After eLua has selected the cross compiler, it runs:

```sh
$CC -print-file-name=picolibc.specs
```

If the result names an existing file, `auto` selects Picolibc; otherwise it
selects Newlib. GCC returning the unchanged literal `picolibc.specs` means
that Picolibc is unavailable. `libc=newlib` and `libc=picolibc` override
selection. A forced Picolibc build fails before compilation when the selected
compiler does not provide usable specs.

Picolibc builds add `ELUA_PICOLIBC` and `-specs=picolibc.specs`; Newlib builds
do not. Both use eLua's platform startup and syscall stubs and normal
`-lc -lgcc -lm` linkage. The probe always uses the selected cross compiler,
never host GCC, and no absolute sysroot or archive path is stored in the
repository. Explicit `libc` selection is currently rejected for other boards.

For example, the local Newlib toolchain can build either no-network Arty
profile:

```sh
lua5.1 build_elua.lua board=bonfire_arty_work libc=newlib \
  lua_version=lua55 build_mode=build_dir_linearized \
  build_dir=.build-bonfire-arty-work-newlib
```

To require Picolibc, use `libc=picolibc` with a compiler whose
`-print-file-name=picolibc.specs` output exists.

### Bonfire startup and file errors

Bonfire runs one execution context. The [linker script](../src/platform/bonfire/riscv_local.ld)
places initialized thread-local data (`.tdata`) in the RAM image and reserves
space for zero-initialized `.tbss` before `.sbss`. [Startup](../src/platform/bonfire/start.S)
sets the RISC-V thread pointer (`tp`) to `__tls_base` and clears memory from
`_edata` to `_end`. Keep these sections disjoint. Picolibc uses this storage
for `errno` and other per-thread state even in a single-threaded build.

Device callbacks set [`DM_ERRNO(r)`](../inc/newlib/reent.h) on failure.
Picolibc and the Linux simulator use the C library's `errno`. Newlib uses
the callback's reentrancy context. A failed operation such as opening a missing file must
return a failure indicator and provide the error code separately.

To check the integration on Arty, use a terminal that answers ANSI cursor
position requests and a fresh path on a writable SD card.

1. Run `lua -e "print(io.open('/mmc/kilotest.txt','r'))"`. A missing file
   should produce `nil`, a diagnostic, and error number 2 (`ENOENT`).
2. Run `edit /mmc/kilotest.txt`. Type `abc`, press Ctrl-S, then Ctrl-Q.
   Reopening the file should display one line and return to the shell on
   Ctrl-Q. An empty file should open with zero lines.
3. Check an existing file without a final newline. Kilo must display the
   last line exactly once. The editor uses `fgetc` because the Picolibc
   version tested on Arty returns zero at EOF from `getline`.
4. Run `edit /invalid/x.txt`. The console should show a device error
   immediately and return to the shell.
