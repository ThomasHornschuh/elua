
local source_dir = "picotcp"
local board = comp.board:lower()
local is_simulator = board == "sim_picotcp" or board == "sim_picotcp_loopback"
local is_bonfire_arty = board == "bonfire_arty_work"
local build_dir = "build-elua-" .. board
local revision = "d2f46200b0768bb1d08aff6ed575abeacf8cb557"

local function run(command, description)
  local result = os.execute(command)
  if result ~= 0 then
    print(string.format("[CONFIG] ERROR: %s failed; see the command output above.", description))
    os.exit(1)
  end
end

if not utils.is_dir(source_dir) then
  print("[CONFIG] Fetching pinned PicoTCP-NG source (GPL-2.0-only OR GPL-3.0-only).")
  run("git clone https://github.com/virtualsquare/picotcp.git " .. source_dir, "PicoTCP-NG clone")
elseif not utils.is_dir(source_dir .. "/.git") then
  print("[CONFIG] ERROR: " .. source_dir .. " exists but is not a PicoTCP-NG checkout.")
  os.exit(1)
end

run("git -C " .. source_dir .. " checkout --detach " .. revision, "PicoTCP-NG revision checkout")

local checked_out = utils.exec_capture("git -C " .. source_dir .. " rev-parse HEAD")
if checked_out ~= revision then
  print("[CONFIG] ERROR: expected PicoTCP-NG revision " .. revision .. ", got " .. checked_out)
  os.exit(1)
end

print("WARNING: PicoTCP-NG is GPL-2.0-only OR GPL-3.0-only; consider the applicable GPL terms before distributing binaries that include it.")
if not is_simulator and not is_bonfire_arty then
  print("[CONFIG] ERROR: PicoTCP-NG is supported only by sim_picotcp profiles and bonfire_arty_work.")
  os.exit(1)
end

local extra_cflags = ""
local dhcp_client = 1
local dns_client = 1
local tftp = 1
local device_loop = comp.picotcp_loopback
local generic = 0

if is_simulator then
  print("[CONFIG] Building PicoTCP-NG for the native Linux simulator.")
  -- Keep upstream diagnostics local to the simulator build.  The pinned
  -- checkout is never patched or vendored by eLua.
  extra_cflags = "-include ../src/platform/sim/picotcp_warning_policy.h"
  if comp.picotcp_log == 1 then
    extra_cflags = extra_cflags .. " -Ddbg=printf"
  end
  dhcp_client = 0
  dns_client = 0
  tftp = 0
else
  print("[CONFIG] Building PicoTCP-NG for Bonfire Arty RV32.")
  -- The selected compiler has an RV64 prefix but builds RV32IM firmware.
  -- Supply the ABI explicitly to the third-party Makefile, which does not
  -- inherit eLua's platform flags at this stage.
  extra_cflags = "-march=rv32im_zicsr_zifencei -mabi=ilp32"
  generic = 1
end

local ar = comp.CC:gsub("gcc$", "ar")
local ranlib = comp.CC:gsub("gcc$", "ranlib")
local build_command = string.format(
  "make -j -s -C %s PREFIX=%s CC=%s AR=%s RANLIB=%s DEBUG=0 GENERIC=%d EXTRA_CFLAGS='%s' TCP=1 UDP=1 ETH=1 IPV4=1 IPV4FRAG=1 ICMP4=1 " ..
  "MCAST=0 NAT=0 DEVLOOP=%d DHCP_CLIENT=%d DHCP_SERVER=0 DNS_CLIENT=%d MDNS=0 TFTP=%d " ..
  "AODV=0 OLSR=0 SNTP_CLIENT=0 IPV6=0 TUN=0 TAP=0 VDE=0 PCAP=0 PPP=0 " ..
  "6LOWPAN=0 PACKET_SOCKET=0 RAW=0 lib",
  source_dir, build_dir, comp.CC, ar, ranlib, generic, extra_cflags, device_loop,
  dhcp_client, dns_client, tftp
)

local prefix = source_dir .. "/" .. build_dir
local stamp = prefix .. "/.elua-build-fingerprint"
-- Upstream moves object files to PREFIX, so a later `make lib` recompiles all
-- objects.  Reuse its archive only for a clean checkout and identical eLua
-- configuration.  A dirty checkout deliberately builds every time.
local git_status = utils.exec_capture(
  "git -C " .. source_dir .. " status --porcelain --untracked-files=all -- . ':(exclude)build-elua-*'", true)
local configuration = build_command .. "\n" .. (utils.get_hash_of_file("config/picotcp.lua") or "")
if is_simulator then
  configuration = configuration .. "\n" .. (utils.get_hash_of_file("src/platform/sim/picotcp_warning_policy.h") or "")
end
local cache_key = checked_out .. ":" .. utils.get_hash_of_string(configuration)
local stamp_file = io.open(stamp, "r")
local old_cache_key = stamp_file and stamp_file:read("*l") or nil
if stamp_file then stamp_file:close() end

if git_status == "" and old_cache_key == cache_key and
   utils.is_file(prefix .. "/lib/libpicotcp.a") and
   utils.is_file(prefix .. "/include/pico_stack.h") then
  print("[CONFIG] Reusing unchanged PicoTCP-NG build.")
else
  print("[CONFIG] Building PicoTCP-NG.")
  os.remove(stamp)
  run(build_command, "PicoTCP-NG build")
  if git_status == "" then
    local new_stamp = assert(io.open(stamp, "w"))
    new_stamp:write(cache_key, "\n")
    new_stamp:close()
  end
end
addlf(sf("-L%s/lib", prefix))
addlib("picotcp")
addi(prefix .. "/include")

uip_files = ""