-- PicoTCP-NG loopback integration test.
-- The dispatcher owns coroutine scheduling; net callbacks only queue events,
-- so socket operations always run from the normal Lua execution context.
local port = 18080
local loopback = net.packip("127.0.0.1")
local timer = tmr.SYS_TIMER
local duration_us = 30 * 1000 * 1000
local tick_us = 1000

local dispatcher = {
  tasks = {},
  events = {},
  running = true,
  start = tmr.start(timer),
}

local function elapsed_us()
  return tmr.getdiffnow(timer, dispatcher.start)
end

local function log(role, message)
  print(string.format("[loopback %7.3fs] %-10s %s",
                      elapsed_us() / 1000000, role, message))
end

function dispatcher.post(name, ...)
  dispatcher.events[#dispatcher.events + 1] = { name = name, args = {...} }
  log("callback", "queued " .. name)
end

function dispatcher.wait(name, timeout_us)
  return coroutine.yield({ name = name,
                           deadline = timeout_us and elapsed_us() + timeout_us })
end

function dispatcher.sleep(timeout_us)
  local event = dispatcher.wait("dispatcher:timer", timeout_us)
  assert(event == "timeout", "dispatcher timer received an unexpected event")
end

local function resume_task(task, ...)
  local ok, request = coroutine.resume(task.co, ...)
  assert(ok, string.format("%s coroutine failed: %s", task.name, tostring(request)))
  if coroutine.status(task.co) == "dead" then
    task.done = true
    task.waiting = nil
    log(task.name, "finished")
  else
    assert(type(request) == "table" and request.name,
           task.name .. " yielded an invalid dispatcher request")
    task.waiting = request
  end
end

function dispatcher.spawn(name, body)
  local task = { name = name, co = coroutine.create(body) }
  dispatcher.tasks[#dispatcher.tasks + 1] = task
  resume_task(task)
end

function dispatcher.pump()
  net.tick()

  while #dispatcher.events > 0 do
    local event = table.remove(dispatcher.events, 1)
    for _, task in ipairs(dispatcher.tasks) do
      if not task.done and task.waiting and task.waiting.name == event.name then
        task.waiting = nil
        resume_task(task, event.name, table.unpack(event.args))
      end
    end
  end

  local now = elapsed_us()
  for _, task in ipairs(dispatcher.tasks) do
    if not task.done and task.waiting and task.waiting.deadline and
       now >= task.waiting.deadline then
      local waited_for = task.waiting.name
      task.waiting = nil
      resume_task(task, "timeout", waited_for)
    end
  end
end

local listener = assert(net.listen(port), "net.listen failed")
net.callback(listener, function(event, socket)
  dispatcher.post("listener:" .. event, socket)
end)
log("dispatcher", "listening on 127.0.0.1:" .. port)

local received_replies = 0
local server_socket
local client_socket

dispatcher.spawn("receiver", function()
  dispatcher.post("receiver-ready")
  local event = dispatcher.wait("listener:connect", 5000000)
  assert(event == "listener:connect", "receiver timed out waiting for client")

  server_socket = assert(net.accept(port, timer, 1000000), "net.accept failed")
  net.callback(server_socket, function(socket_event, socket)
    dispatcher.post("receiver:" .. socket_event, socket)
  end)
  log("receiver", "accepted client")

  while dispatcher.running do
    local received_event = dispatcher.wait("receiver:read", 1000000)
    if received_event == "receiver:read" then
      local request, receive_error = net.recv(server_socket, 128, timer, 0)
      if request and #request > 0 then
        log("receiver", "received '" .. request .. "'")
        local reply = "ack:" .. request
        local sent, send_error = net.send(server_socket, reply)
        assert(sent == #reply, "receiver send failed: " .. tostring(send_error))
        log("receiver", "sent '" .. reply .. "'")
      else
        log("receiver", "read notification without payload: " .. tostring(receive_error))
      end
    end
  end
end)

dispatcher.spawn("sender", function()
  local event = dispatcher.wait("receiver-ready", 1000000)
  assert(event == "receiver-ready", "sender did not receive receiver-ready")

  client_socket = assert(net.socket(net.SOCK_STREAM), "net.socket failed")
  net.callback(client_socket, function(socket_event, socket)
    dispatcher.post("sender:" .. socket_event, socket)
  end)
  assert(net.connect(client_socket, loopback, port) == net.ERR_OK,
         "net.connect failed")
  log("sender", "connect requested")

  -- Allow the TCP handshake to complete before the first application write.
  dispatcher.sleep(250000)
  local sequence = 1
  while dispatcher.running do
    local request = "message-" .. sequence
    local sent, send_error = net.send(client_socket, request)
    assert(sent == #request, "sender send failed: " .. tostring(send_error))
    log("sender", "sent '" .. request .. "'")

    local reply
    local reply_deadline = elapsed_us() + 2000000
    repeat
      local received_event = dispatcher.wait("sender:read", 2000000)
      if received_event == "sender:read" then
        local candidate, receive_error = net.recv(client_socket, 128, timer, 0)
        if candidate and #candidate > 0 then
          reply = candidate
        else
          log("sender", "read notification without payload: " .. tostring(receive_error))
        end
      end
    until reply or elapsed_us() >= reply_deadline
    assert(reply == "ack:" .. request,
           "sender timed out or received an invalid reply to " .. request ..
           ": " .. tostring(reply))
    received_replies = received_replies + 1
    log("sender", "received '" .. reply .. "'")
    sequence = sequence + 1

    dispatcher.sleep(1000000)
  end
end)

local next_report = 5 * 1000 * 1000
while elapsed_us() < duration_us do
  dispatcher.pump()
  if elapsed_us() >= next_report then
    log("dispatcher", "heartbeat; replies=" .. received_replies)
    next_report = next_report + 5 * 1000 * 1000
  end
  tmr.delay(timer, tick_us)
end

dispatcher.running = false
log("dispatcher", "30-second run complete; replies=" .. received_replies)
assert(received_replies > 0, "no loopback reply was received")
if client_socket then net.close(client_socket) end
if server_socket then net.close(server_socket) end
net.close(listener)
print("ELUA_PICOTCP_LOOPBACK_PASS")
