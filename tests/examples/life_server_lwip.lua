-- life_server_lwip.lua
-- eLua version by Bogdan Marinescu, www.eluaproject.net
-- original by Dave Bollinger <DBollinger@compuserve.com> posted to lua-l
-- modified to use ANSI terminal escape sequences
-- modified to use for instead of while
-- TH: Wrapped a TCP Server around it.

-- Run with lua /rom/life_server_lwip.lua [-l], then connect to TCP 5050.
-- Each client gets 50 generations, or repeating cycles with -l.
local M = {}

function M.worker(socket, doloop)
    local outbuff = {}

    local function write(...)
      for _, value in ipairs({...}) do
        outbuff[#outbuff + 1] = tostring(value)
      end
    end

    local function flush()
      local frame = table.concat(outbuff)
      outbuff = {}
      -- Yield even when the TCP window is full so other clients keep running.
      local offset = 1
      while offset <= #frame do
        local sent, err = net.send(socket, frame:sub(offset), tmr.SYS_TIMER, 0)
        if err ~= net.ERR_OK and err ~= net.ERR_TIMEOUT then
          error("TCP send failed: " .. tostring(err))
        end
        offset = offset + sent
        coroutine.yield()
      end
    end

    local function ARRAY2D(w,h)
      local t = {w=w,h=h}
      for y=1,h do
        t[y] = {}
        for x=1,w do
          t[y][x]=0
        end
      end
      return t
    end

    local CELLS = {}

    -- give birth to a "shape" within the cell array
    function CELLS:spawn(shape,left,top)
      for y=0,shape.h-1 do
        for x=0,shape.w-1 do
          self[top+y][left+x] = shape[y*shape.w+x+1]
        end
      end
    end

    -- run the CA and produce the next generation
    function CELLS:evolve(next)
      local ym1,y,yp1,yi=self.h-1,self.h,1,self.h
      while yi > 0 do
        local xm1,x,xp1,xi=self.w-1,self.w,1,self.w
        while xi > 0 do
          local sum = self[ym1][xm1] + self[ym1][x] + self[ym1][xp1] +
                      self[y][xm1] + self[y][xp1] +
                      self[yp1][xm1] + self[yp1][x] + self[yp1][xp1]
          next[y][x] = ((sum==2) and self[y][x]) or ((sum==3) and 1) or 0
          xm1,x,xp1,xi = x,xp1,xp1+1,xi-1
        end
        ym1,y,yp1,yi = y,yp1,yp1+1,yi-1
      end
    end


   -- output the array to screen
    function CELLS:draw()
      local ALIVE="O"
      local DEAD="-"
      local line={}

      line[self.w]="" -- preallocate to tune performance
      for y=1,self.h do
       --coroutine.yield()
       for x=1,self.w do
         line[x]=(((self[y][x]>0) and ALIVE) or DEAD)
        end
        write(table.concat(line),"\027[K\r\n")
      end
    end

    CELLS.__index=CELLS

    -- constructor
    function CELLS:CELLS(w,h)
      local c = ARRAY2D(w,h)
      setmetatable(c,self)
      return c
    end

    --
    -- shapes suitable for use with spawn() above
    --
    local HEART = { 1,0,1,1,0,1,1,1,1; w=3,h=3 }
    local GLIDER = { 0,0,1,1,0,1,0,1,1; w=3,h=3 }
    local EXPLODE = { 0,1,0,1,1,1,1,0,1,0,1,0; w=3,h=4 }
    local FISH = { 0,1,1,1,1,1,0,0,0,1,0,0,0,0,1,1,0,0,1,0; w=5,h=4 }
    local BUTTERFLY = { 1,0,0,0,1,0,1,1,1,0,1,0,0,0,1,1,0,1,0,1,1,0,0,0,1; w=5,h=5 }

    -- the main routine
    local function LIFE(w,h,supress_out)

      local thisgen
      local nextgen
      local s_time

      local function init()
        -- create two arrays
        thisgen = CELLS:CELLS(w,h)
        nextgen = CELLS:CELLS(w,h)
        -- create some life
        -- about 1000 generations of fun, then a glider steady-state
        thisgen:spawn(GLIDER,5,4)
        thisgen:spawn(EXPLODE,25,10)
        thisgen:spawn(FISH,4,12)
      end

      if tmr~=nil then
        s_time=tmr.read()
      end

      init()

      local gen=1
      write("\027[2J")      -- ANSI clear screen

      while 1 do
        thisgen:evolve(nextgen)
        thisgen,nextgen = nextgen,thisgen
        if not supress_out then
            write("\027[H")     -- ANSI home cursor
            thisgen:draw()
            if math.pi==nil then -- lualong...
              write("Life - generation ",gen,", mem ", string.format("%d",collectgarbage('count')), " kB\n")
            else
              write("Life - generation ",gen,", mem ",string.format("%3.1f",collectgarbage('count')), " kB\n")
            end
            flush()
        end
        gen=gen+1
        if not doloop and gen>50 then break end
        -- Start over after 250 generations
        if gen>250 then
          gen=1
          init()
        end

      end

      if s_time~=nil then
        local time_str
        s_time=tmr.getdiffnow(nil,s_time)
        if math.pi==nil then
          time_str=string.format("%d",s_time/ 1000000).." sec"
        else
          time_str=string.format("%5.3f",s_time / 1000000).." sec"
        end
        if supress_out then
          write("\027[H")     -- ANSI home cursor
          thisgen:draw()
        end
        write("Execution time ",time_str," (",s_time/1000,") ms\n")
      end
      flush()
    end



    LIFE(32,16,false)
end

function M.dispatcher(loop)
  local listener = assert(net.listen(5050), "Cannot listen on port 5050")
  local workers = {}
  print("Life listening on TCP port 5050")
  if uart then print("Press a key on UART0 to stop") end

  while not uart or uart.getchar(0, 0) == "" do
    -- accept also polls lwIP. A timeout just means no pending connection.
    local client, ip, err = net.accept(listener, tmr.SYS_TIMER, 0)
    if client then
      print("Connected", net.unpackip(ip, "*s"))
      workers[client] = coroutine.create(M.worker)
    elseif err ~= net.ERR_TIMEOUT then
      print("Accept failed", err)
      break
    end

    for socket, worker in pairs(workers) do
      local ok, message = coroutine.resume(worker, socket, loop)
      if not ok then print("Client disconnected", message) end
      if coroutine.status(worker) == "dead" then
        net.close(socket)
        workers[socket] = nil
      end
    end
  end

  net.close(listener)
  for socket in pairs(workers) do net.close(socket) end
  print("Life server stopped")
end

if arg and type(arg[0]) == "string" then
  M.dispatcher(arg[1] == "-l")
end

return M
