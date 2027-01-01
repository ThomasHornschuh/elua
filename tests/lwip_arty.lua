-- Run from /mmc/tftp/ with tests/lwip_arty.py on a LAN peer.
local t, wait = tmr.SYS_TIMER, 5000000
local listener = assert(net.listen(18033))
local udp = assert(net.socket(net.SOCK_DGRAM))
assert(net.bind(udp,18033)==0)
print("ARTY_TEST_READY",net.unpackip(net.local_ip(),"*s"))
local client = assert(net.accept(listener,t,60000000))
for i=1,1000 do
  local data=""
  while #data<1024 do
    data=data..assert(net.recv(client,1024-#data,t,wait))
  end
  assert(net.send(client,data,t,wait)==#data)
  local msg,err,ip,port=net.recvfrom(udp,512,t,wait)
  assert(msg and err==0)
  assert(net.sendto(udp,msg,ip,port)==#msg)
  if i%100==0 then print("ARTY_TEST_PROGRESS",i) end
end
net.close(client)
net.close(udp)
net.close(listener)
print("ARTY_TEST_PASS")
