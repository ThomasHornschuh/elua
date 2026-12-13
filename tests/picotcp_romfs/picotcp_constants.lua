-- Lua 5.5 must register eLua network status and socket constants as integers.
local constants = {
  "SOCK_STREAM", "SOCK_DGRAM", "ERR_OK", "ERR_TIMEDOUT", "ERR_CLOSED",
  "ERR_ABORTED", "ERR_OVERFLOW", "ELUA_NET_ERR_INVALID_SOCKET",
  "NO_TIMEOUT", "INF_TIMEOUT",
}

for _, name in ipairs(constants) do
  assert(math.type(net[name]) == "integer", name .. " is not an integer")
end

print("ELUA_PICOTCP_CONSTANTS_INTEGER_PASS")
