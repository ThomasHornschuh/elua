local rev = "77dcd25a72509eb83f72b033d219b1d40cd8eb95"
if not require("lfs").attributes("lwip") then
  assert(os.execute("git clone --depth 1 --branch STABLE-2_2_1_RELEASE https://github.com/lwip-tcpip/lwip.git lwip")==0, "lwIP download failed")
end
local git = io.popen("git -C lwip rev-parse HEAD")
assert(git:read() == rev, "Expected lwIP revision "..rev.." in lwip/")
git:close()
addi{"lwip/src/include", "inc/lwip_port"}
local files = {}
for name in ("init def dns inet_chksum ip mem memp netif pbuf raw stats sys tcp tcp_in tcp_out timeouts udp ipv4/etharp ipv4/icmp ipv4/ip4_frag ipv4/ip4 ipv4/ip4_addr"):gmatch("%S+") do
  table.insert(files,"lwip/src/core/"..name..".c")
end
if comp.cpu:lower() == "bonfire_arty_10" then
  table.insert(files,"lwip/src/core/ipv4/dhcp.c")
  table.insert(files,"lwip/src/core/ipv4/acd.c")
  table.insert(files,"lwip/src/apps/tftp/tftp.c")
end
return table.concat(files," ").." lwip/src/netif/ethernet.c"
