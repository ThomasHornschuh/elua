local rev = "77dcd25a72509eb83f72b033d219b1d40cd8eb95"
if not require("lfs").attributes("lwip") then
  assert(os.execute("git clone --depth 1 --branch STABLE-2_2_1_RELEASE https://github.com/lwip-tcpip/lwip.git lwip")==0, "lwIP download failed")
end
local git = io.popen("git -C lwip rev-parse HEAD")
assert(git:read() == rev, "Expected lwIP revision "..rev.." in lwip/")
git:close()
addi{"lwip/src/include", "inc/lwip_port"}
local files = {}
local core = [[
  init def dns inet_chksum ip mem memp netif pbuf raw stats sys timeouts
  tcp tcp_in tcp_out altcp altcp_alloc altcp_tcp udp
  ipv4/etharp ipv4/icmp ipv4/ip4_frag ipv4/ip4 ipv4/ip4_addr
]]
for name in core:gmatch("%S+") do
  table.insert(files,"lwip/src/core/"..name..".c")
end
if comp.lwip_dhcp then
  addm("LWIP_DHCP=1")
  table.insert(files,"lwip/src/core/ipv4/dhcp.c")
  table.insert(files,"lwip/src/core/ipv4/acd.c")
end
if comp.lwip_tftp then
  addm("ELUA_LWIP_TFTP=1")
  table.insert(files,"lwip/src/apps/tftp/tftp.c")
end
return table.concat(files," ").." lwip/src/netif/ethernet.c"
