-- Bonfire Arty PicoTCP-NG DHCP/DNS smoke test.
-- Run with: lua /rom/picotcp_arty_dns.lua
local net = require "net"

local function text(ip)
  return net.unpackip(ip, "*s")
end

print("ARTY_ISSUE23_DNS_BEGIN")
print("ARTY_ISSUE23_LOCAL_IP=" .. text(net.local_ip()))
local numeric = net.lookup("192.168.26.2")
if numeric == 0 then
  print("ARTY_ISSUE23_DNS_FAIL:numeric")
  return
end
print("ARTY_ISSUE23_NUMERIC=" .. text(numeric))

-- The local DHCP DNS server must be able to resolve this public name.
local resolved = net.lookup("github.com")
if resolved == 0 then
  print("ARTY_ISSUE23_DNS_FAIL:github.com")
  return
end
print("ARTY_ISSUE23_DNS_IP=" .. text(resolved))
print("ARTY_ISSUE23_DNS_PASS")
