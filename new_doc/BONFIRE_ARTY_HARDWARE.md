# Local Bonfire Arty hardware workflow

This document records the local development-board connection and recovery
workflow for the Bonfire Arty work profile. It is
machine-specific operational documentation, not a portability claim for other
Arty boards or boot-monitor installations.

## Local connection details

| Item | Value |
| --- | --- |
| Board profile | `bonfire_arty_work` |
| Serial device | `/dev/ttyUSB1` |
| Serial speed | 500000 baud |
| Boot-monitor TFTP host | `192.168.26.127` |
| eLua load address | `0x10000` |
| RISC-V toolchain | `/home/thomas/opt/riscv-gnu-toolchain/bin/riscv64-unknown-elf-*` |

Use a serial-terminal program configured for `/dev/ttyUSB1` at 500000 baud.
After a reset, this UART initially shows the Bonfire boot monitor. No manual
boot-monitor interaction is needed for the normal eLua TFTP workflow.

## Canonical build, reset, load, and test preparation

Use the repository-root script for the local `bonfire_arty_work` board:

```sh
./build_reset_load_bonfire_arty_work.sh
```

This is the canonical local workflow. It builds the selected `bonfire_arty_work`
PicoTCP-NG loopback profile, then uses the local Bare-Metal toolchain
rather than the system `riscv64-linux-gnu-*` compiler, incrementally builds the
current Lua 5.5 target without cleaning, creates the raw binary in the normal
repository-root output location, resets the FPGA, waits for the boot monitor
to answer at `192.168.26.127`, and uploads the binary as `!10000` to load and
run it at `0x10000`.

Do not reconstruct these steps manually for ordinary local build-and-test
iterations. The script has hardware side effects: it resets the FPGA and
starts the newly built firmware. After it finishes, verify eLua through
`/dev/ttyUSB1`; a successful TFTP transfer alone does not prove that eLua
booted.

The boot monitor's TFTP transfer is separate from eLua's PicoTCP-NG stack;
a successful upload does not validate eLua networking. The
`load-elua-bonfire-arty-tftp` skill uses this script for the local work
profile. Use its generic TFTP procedures only for a different explicitly
selected board profile or transfer mode.

## Interactive checks

At the eLua shell, enter Lua with `lua`. For the Bonfire RISC-V module, the
existing supported CSR scope is limited to `misa`, `mimpid`, `mstatus`, `mie`,
and `mip`. For example:

```lua
print(bonfire.riscv.readcsr(bonfire.riscv.mimpid))
```

Do not use raw-memory write operations through the `cpu` module during a
basic module smoke check.

## Reset and recovery

If eLua crashes, a new image must be loaded, or the serial console is no
longer usable, reset the FPGA:

```sh
openFPGALoader -r --board arty
```

The reset returns the board to the Bonfire boot monitor. It can then receive a
new eLua raw binary through the TFTP workflow above.
