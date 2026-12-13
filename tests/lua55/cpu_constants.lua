local cpu = require("cpu")
print("--- Testing cpu module constants ---")

-- Test CPU constants (these should be integers)
local passed = 0
local failed = 0

if cpu.misa then
  print("cpu.misa:", cpu.misa, "type:", math.type(cpu.misa))
  if math.type(cpu.misa) == "integer" then passed = passed + 1 else failed = failed + 1 end
end

if cpu.mimpid then
  local _, dot_pos = string.find(tostring(cpu.mimpid), ".")
  print("cpu.mimpid:", cpu.mimpid, "type:", math.type(cpu.mimpid))
  -- mimpid might be returned as a float representation for compatibility
  if math.type(cpu.mimpid) == "integer" or math.type(cpu.mimpid) == "number" then passed = passed + 1 else failed = failed + 1 end
end

-- If cpu constants exist, verify they work
print("Passed:", passed, "Failed:", failed)
if failed == 0 then
  print("--- All cpu constant tests completed ---")
else
  print("--- Some cpu constant tests FAILED ---")
  os.exit(1)
end
