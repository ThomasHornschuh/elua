local peer = net.packip("192.168.254.1")
local t = tmr.SYS_TIMER
local wait = 2000000

local function log(fmt, ...)
  print("[Lua] " .. string.format(fmt, ...))
end

local function check(step, actual, expected, err)
  log("%s: actual=%s expected=%s err=%s", step, tostring(actual),
      tostring(expected), tostring(err))
  assert(actual == expected, step .. " failed")
end

log("Local IP=%s peer=%s timeout=%d us", net.unpackip(net.local_ip(), "*s"),
    net.unpackip(peer, "*s"), wait)
log("1/4 DNS: resolving peer.test")
local ip, err = net.lookup("peer.test", t, wait)
check("DNS peer.test", ip and net.unpackip(ip, "*s"), "192.168.254.1", err)

log("2/4 DNS: resolving missing.test (expect NXDOMAIN)")
ip, err = net.lookup("missing.test", t, wait)
check("DNS missing.test", ip, nil, err)
assert(err ~= net.ERR_TIMEOUT, "DNS timed out instead of returning NXDOMAIN")

local function exchange(protocol, kind, request, reply)
  log("%s: opening socket and connecting to 192.168.254.1:8080", protocol)
  local sock = assert(net.socket(kind))
  local status = net.connect(sock, peer, 8080, t, wait)
  check(protocol .. " connect", status, net.ERR_OK, status)
  log("%s TX %d bytes %q", protocol, #request, request)
  local sent, senderr = net.send(sock, request, t, wait)
  check(protocol .. " bytes sent", sent, #request, senderr)
  assert(senderr == net.ERR_OK, protocol .. " send failed")
  log("%s: waiting for reply", protocol)
  local data, recverr = net.recv(sock, 10, t, wait)
  check(protocol .. " RX", data, reply, recverr)
  assert(recverr == net.ERR_OK, protocol .. " receive failed")
  return sock
end

log("3/4 TCP: request, reply and intentional reset")
local c = exchange("TCP", net.SOCK_STREAM, "hello", "world")
log("TCP: waiting for RST (expect ERR_ABORTED)")
local _, reset = net.recv(c, 10, t, wait)
check("TCP reset", reset, net.ERR_ABORTED, reset)
net.close(c)

log("4/4 UDP: request and reply")
local u = exchange("UDP", net.SOCK_DGRAM, "ping", "pong")
net.close(u)
log("Sockets closed, all checks passed")
print("LWIP_TAP_PASS")
