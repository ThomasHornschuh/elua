-- eLua Lua 5.5 Integer Subtype Smoke Test for Bonfire Arty
-- Validates that integral eLua values are returned as Lua integers (math.type == "integer")
-- Run via eLua TFTP server from /mmc/tftp/ (no ROMFS required)

local passed = 0
local failed = 0

function test_integer(name, value)
  local mt = math.type(value)
  if mt == "integer" then
    print(string.format("[PASS] %s: math.type(%s) = %s", name, tostring(value), mt))
    passed = passed + 1
  else
    print(string.format("[FAIL] %s: math.type(%s) = '%s' (expected 'integer')", 
                        name, tostring(value), mt))
    failed = failed + 1
  end
end

print("=== eLua Lua 5.5 Integer Subtype Validation ===")
print()

-- Test cpu module constants and raw memory reads
if cpu then
  print("--- CPU Module ---")
  
  -- CPU register read operations (should be integers)
  test_integer("cpu.r8", cpu.r8(0x20000000))
  test_integer("cpu.r16", cpu.r16(0x20000000))
  test_integer("cpu.r32", cpu.r32(0x20000000))
  
  -- CPU constants (should be integers)
  if cpu.misa then test_integer("cpu.misa", cpu.misa end)
  if cpu.mimpid then test_integer("cpu.mimpid", cpu.mimpid end)
end

-- Test timer module functions and constants
if tmr then
  print()
  print("--- Timer Module ---")
  
  -- Timer read operations (should be integers)
  local t1 = tmr.read()
  test_integer("tmr.read()", t1)
  
  local start_val = 100
  local end_val = 200
  local diff = tmr.gettimediff(PLATFORM_TIMER_SYS_ID, start_val, end_val)
  test_integer("tmr.gettimediff()", diff)
  
  local now_diff = tmr.getdiffnow(PLATFORM_TIMER_SYS_ID, start_val)
  test_integer("tmr.getdiffnow()", now_diff)
  
  local mindelay = tmr.getmindelay()
  test_integer("tmr.getmindelay()", mindelay)
  
  local maxdelay = tmr.getmaxdelay()
  test_integer("tmr.getmaxdelay()", maxdelay)
  
  -- Timer constants (should be integers)
  if tmr.SYS_TIMER then test_integer("tmr.SYS_TIMER", tmr.SYS_TIMER end)
  if tmr.INT_ONESHOT then test_integer("tmr.INT_ONESHOT", tmr.INT_ONESHOT end)
  if tmr.INT_CYCLIC then test_integer("tmr.INT_CYCLIC", tmr.INT_CYCLIC end)
end

-- Test UART constants (should be integers)
if uart then
  print()
  print("--- UART Module ---")
  
  -- UART constants (should be integers)
  if uart.PAR_NONE then test_integer("uart.PAR_NONE", uart.PAR_NONE end)
  if uart.STOP_1 then test_integer("uart.STOP_1", uart.STOP_1 end)
end

-- Test SPI read results (should be integers)
if spi then
  print()
  print("--- SPI Module ---")
  
  -- Read a single byte (should be integer 0-255)
  local spi_val = spi.readwrite(PLATFORM_SPI_SLAVE, 0x88)
  test_integer("spi.readwrite()", spi_val)
end

-- Test term constants (should be integers)
if term then
  print()
  print("--- Term Module ---")
  
  -- Input mode constants (should be integers)
  if term.NOWAIT then test_integer("term.NOWAIT", term.NOWAIT end)
  if term.WAIT then test_integer("term.WAIT", term.WAIT end)
end

-- Test Bonfire RISC-V counters (should be integers for u64 values)
if bonfire and bonfire.riscv then
  print()
  print("--- Bonfire RISC-V Module ---")
  
  -- Read cycle counter (u64, should be integer when lua_Integer is 64-bit)
  local cycles = bonfire.riscv.readmcycle()
  test_integer("bonfire.riscv.readmcycle()", cycles)
  
  -- Read instruction retired counter (u64, should be integer)
  local instret = bonfire.riscv.readminstret()
  test_integer("bonfire.riscv.readminstret()", instret)
  
  -- CSR read (should be integer)
  local misa_csr = bonfire.riscv.readcsr(CSR_MISA)
  test_integer("bonfire.riscv.readcsr(MISA)", misa_csr)
end

-- Print summary
print()
print(string.format("=== Summary: %d passed, %d failed ===", passed, failed))

if failed > 0 then
  os.exit(1)
else
  print("All integer subtype tests PASSED!")
end
