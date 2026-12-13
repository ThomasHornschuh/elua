local elua = require("elua")
print("--- Testing elua module integer returns ---")

-- Test version string
print("elua.version():", elua.version())

-- Test heapstats - check what it returns
local stats = elua.heapstats()
if type(stats) == "table" then
  print("heapstats is a table with keys:", table.concat(table.keys(stats), ", "))
  for key, val in pairs(stats) do
    print("elua.heapstats." .. key .. ":", val)
    print("math.type(elua.heapstats." .. key .. "):", math.type(val))
    assert(math.type(val) == "integer", key .. " should be integer, got: " .. math.type(val))
  end
elseif type(stats) == "string" or type(stats) == "number" then
  print("heapstats returns:", stats, "(type:", type(stats) .. ")")
else
  print("heapstats returns unexpected type:", type(stats))
end

print("--- All elua tests completed ---")
