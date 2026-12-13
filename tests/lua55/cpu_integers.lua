local cpu = require("cpu")
print("--- Testing cpu module integer returns ---")

-- Test CPU constants
if cpu.misa then
  print("cpu.misa:", cpu.misa)
  print("math.type(cpu.misa):", math.type(cpu.misa))
  assert(math.type(cpu.misa) == "integer", "misa should be integer")
end

if cpu.mimpid then
  print("cpu.mimpid:", cpu.mimpid)
  print("math.type(cpu.mimpid):", math.type(cpu.mimpid))
  assert(math.type(cpu.mimpid) == "integer", "mimpid should be integer")
end

-- Test raw memory reads (should be integers for integral values)
local addr = 0x20000000 -- dummy address, just testing the call type
local val8 = cpu.r8(addr)
print("cpu.r8():", val8)
if val8 then print("math.type(cpu.r8()):", math.type(val8)); end

local val16 = cpu.r16(addr)
print("cpu.r16():", val16)
if val16 then print("math.type(cpu.r16()):", math.type(val16)); end

local val32 = cpu.r32(addr)
print("cpu.r32():", val32)
if val32 then print("math.type(cpu.r32()):", math.type(val32)); end

print("--- All cpu tests completed ---")
