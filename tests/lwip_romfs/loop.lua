local ip = net.packip("127.0.0.1")
local t = tmr.SYS_TIMER
assert(net.local_ip()==ip)
assert(net.unpackip(ip,"*s")=="127.0.0.1")
assert(net.lookup("127.0.0.1")==ip)
local l=assert(net.listen(8181))
local c=assert(net.socket(net.SOCK_STREAM))
assert(net.connect(c,ip,8181,t,500000)==0)
local s=assert(net.accept(l,t,500000))
local _,e=net.recv(s,10,t,1000)
assert(e==net.ERR_TIMEOUT)
for i=1,100 do
 local data=string.rep("abc",1000)
 assert(net.send(c,data,t,500000)==#data)
 local got=""
 while #got<#data do got=got..assert(net.recv(s,511,t,500000)) end
 assert(got==data)
 assert(net.send(s,"ok")==2)
 assert(net.recv(c,2,t,500000)=="ok")
end
local count,code=net.send(c,string.rep("x",32000),t,10000)
assert(count>0 and count<32000 and code==net.ERR_TIMEOUT)
while count>0 do
 local block=assert(net.recv(s,count,t,500000))
 count=count-#block
end
net.close(c)
assert(net.close(c)==0)
assert(select(2,net.recv(c,1,t,0))==net.ERR_INVALID_SOCKET)
local _,fin=net.recv(s,10,t,500000)
assert(fin==net.ERR_CLOSED)
net.close(s)
net.close(l)
local u=assert(net.socket(net.SOCK_DGRAM))
local v=assert(net.socket(net.SOCK_DGRAM))
assert(net.bind(v,9191)==0)
assert(net.sendto(u,"udp",ip,9191)==3)
local msg,err,addr,p=net.recvfrom(v,20,t,500000)
assert(msg=="udp" and err==0 and addr==ip)
assert(net.sendto(v,msg,addr,p)==3)
assert(net.recv(u,4,t,500000)=="udp")
-- A short UDP read returns a prefix and discards the rest of that datagram.
assert(net.sendto(u, "oversize", ip, 9191) == 8)
local prefix, overflow, source, source_port = net.recvfrom(v, 3, t, 500000)
assert(prefix == "ove" and overflow == net.ERR_OVERFLOW)
assert(source == ip and source_port == p)
assert(select(2, net.recvfrom(v, 3, t, 0)) == net.ERR_TIMEOUT)
assert(net.sendto(u, "", ip, 9191) == 0)
assert(net.recv(v, 1, t, 500000) == "")

-- More iterations than the ALTCP pool size catch leaked listener wrappers.
for i = 1, 40 do
  local listener = assert(net.listen(8200))
  assert(not net.listen(8200))
  local pending, _, status = net.accept(listener, t, 0)
  assert(pending == nil and status == net.ERR_TIMEOUT)
  assert(net.close(listener) == net.ERR_OK)
end

-- A full queue belongs to the listener until accept transfers ownership.
local listener = assert(net.listen(8201))
local clients = {}
for i = 1, 4 do
  clients[i] = assert(net.socket(net.SOCK_STREAM))
  assert(net.connect(clients[i], ip, 8201, t, 500000) == net.ERR_OK)
end
local accepted, address = net.accept(listener, t, 500000)
assert(accepted and address == ip)
net.close(listener)
assert(net.send(clients[1], "ok", t, 500000) == 2)
assert(net.recv(accepted, 2, t, 500000) == "ok")
net.close(accepted)
for _, client in ipairs(clients) do
  assert(select(2, net.recv(client, 1, t, 500000)) == net.ERR_CLOSED)
  net.close(client)
end

local pool={}
while true do
 local x=net.socket(net.SOCK_DGRAM)
 if not x then break end
 pool[#pool+1]=x
end
assert(#pool>0)
pool=nil
collectgarbage()
assert(net.socket(net.SOCK_DGRAM))
print("LWIP_LOOP_PASS")
