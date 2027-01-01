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
| RISC-V toolchain | `riscv64-unknown-elf-* (GCC 14.2, Picolibc on Debian 13)` |

Use a serial-terminal program configured for `/dev/ttyUSB1` at 500000 baud.
After a reset, this UART initially shows the Bonfire boot monitor. No manual
boot-monitor interaction is needed for the normal eLua TFTP workflow.

## Canonical build, reset, load, and test preparation

Use the repository-root script for the local `bonfire_arty_work` board:

```sh
./build_reset_load_bonfire_arty_work.sh
```

For a remote board, set `ARTY_SSH_HOST` to a local SSH alias and run
the same script. Keep the alias configuration in ~/.ssh/config. The bare-metal
build and objcopy run locally. The remote mode streams the binary to a temporary
file on the hardware host, checks the byte count and removes it on exit.
The hardware host needs openFPGALoader, ping and curl with TFTP support.

The script resets the FPGA, waits for the boot monitor at `BONFIRE_HOST`
(default `192.168.26.127`) and uploads to `!10000` for execution in RAM.
Verify the eLua prompt on the serial console. The monitor has its own network
stack and its lease does not establish that eLua obtained an address.

## Ethernet, DHCP, and DNS checks

The two networked Arty profiles use lwIP 2.2.1, the existing EtherLite MAC
and IPv4 DHCP. The receive interrupt copies frames to a seven-frame queue.
The cooperative poll processes packets, timeouts and loopback. Loopback
remains available while waiting for a lease. The link flag reflects driver
initialization, not a physical PHY measurement. The cycle counter supplies
non-cryptographic randomness. See [the net API](LWIP.md).

Check these commands on a DHCP-enabled test LAN, replacing the DNS name
with a known local name:

```text
net status
ping -c 1 127.0.0.1
ping -c 2 fritz.box
lua -e "print(net.unpackip(net.local_ip(), '*s'))"
```

Expect an active lease, nonzero address and the gateway and DNS servers
offered by the LAN. Confirm the Lua address matches the Ethernet interface.

## eLua TFTP server

The `tftp` shell command starts the lwIP TFTP server on UDP port 69. Run
it only after the DHCP lease is installed and create the serving directory
first:

```text
mkdir /mmc/tftp
tftp
TFTP: serving /mmc/tftp/ on UDP 69
```

The command starts one server for the running firmware; a second invocation
reports that it is already running. A controlled host on the same trusted LAN
can download a board file (TFTP RRQ) and upload a host file (TFTP WRQ), for
example with BusyBox:

```sh
# Board -> host: requires /mmc/tftp/known.txt on the Arty.
busybox tftp -g -r known.txt -l /tmp/known.txt <arty-dhcp-ip>

# Host -> board: creates or overwrites /mmc/tftp/upload.txt on the Arty.
busybox tftp -p -l /tmp/send.txt -r upload.txt <arty-dhcp-ip>
```

The server accepts only simple basenames of 1–20 bytes made from letters, digits,
`.`, `_`, and `-`; it rejects absolute paths, directory separators, `.` and
`..`. Consequently both reads and writes stay below `/mmc/tftp`. The server supports a single octet-mode
transfer at a time. Clients receive TFTP errors for invalid names, missing
files or concurrent requests. Use `tftp stop` when done. An interrupted write
can leave a partial file.

For the TCP/UDP hardware test, choose an unused filename and run on the LAN
peer with ARTY_IP set to the current firmware lease:

```sh
curl --tftp-no-options -T tests/lwip_arty.lua "tftp://$ARTY_IP/echo33.lua"
# On the board run: lua /mmc/tftp/echo33.lua
# After ARTY_TEST_READY, within 60 seconds:
python3 tests/lwip_arty.py "$ARTY_IP"
```

Verify 1000 round trips and ARTY_TEST_PASS on UART. Remove the test file
with `rm /mmc/tftp/echo33.lua` in the eLua shell.

TFTP has no authentication, confidentiality, or integrity protection. Anyone
who can reach UDP port 69 on the selected network can read permitted files or
write/overwrite permitted names. Use it only on an isolated, trusted test LAN;
do not expose the board or its TFTP port to an untrusted network. If a transfer
stalls, preserve the serial diagnostic, verify the DHCP address and peer
routing/firewall, then retry with a fresh filename. The boot monitor's TFTP
service at `192.168.26.127` is separate and is not an eLua TFTP test target.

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
