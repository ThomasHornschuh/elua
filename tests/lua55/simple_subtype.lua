-- Simple smoke test for integer subtype changes in eLua Lua 5.5 modules
-- Run via: lua tests/lua55/simple_subtype.lua

local passed = 0
local failed = 0
local errors = {}

function test(name, value, expected_type)
  local actual_type = math.type(value) or "number"
  if actual_type == expected_type then
    print(string.format("[PASS] %s", name))
    passed = passed + 1
  else
    print(string.format("[FAIL] %s: got '%s' (expected '%s')", name, actual_type, expected_type))
    failed = failed + 1
  end
end

function test_error(name, err)
  print(string.format("[ERROR] %s: %s", name, err or "unknown error"))
  table.insert(errors, {name=name, err=err})
end

print("=== eLua Lua 5.5 Integer Subtype Smoke Test ===")
print()

-- Test term module constants (NOWAIT/WAIT)
if term then
  print("--- Term Module ---")
  if term.NOWAIT ~= nil then test("term.NOWAIT", term.NOWAIT, "integer"); end
  if term.WAIT ~= nil then test("term.WAIT", term.WAIT, "integer"); end
end

-- Test timer module constants and functions
if tmr then
  print()
  print("--- Timer Module ---")
  
  -- Timer constants
  if tmr.SYS_TIMER then test("tmr.SYS_TIMER", tmr.SYS_TIMER, "integer"); end
  
  -- Timer read operations
  local t1 = tmr.read()
  if t1 ~= nil then test("tmr.read()", t1, "integer"); end
  
  local start_val = 100
  local end_val = 200
  local diff = tmr.gettimediff(PLATFORM_TIMER_SYS_ID or PLATFORM_TIMER_SYS_ID, start_val, end_val)
  if diff ~= nil then test("tmr.gettimediff()", diff, "integer"); end
  
  local now_diff = tmr.getdiffnow(PLATFORM_TIMER_SYS_ID or PLATFORM_TIMER_SYS_ID, start_val)
  if now_diff ~= nil then test("tmr.getdiffnow()", now_diff, "integer"); end
  
  local mindelay = tmr.getmindelay()
  if mindelay ~= nil then test("tmr.getmindelay()", mindelay, "integer"); end
  
  local maxdelay = tmr.getmaxdelay()
  if maxdelay ~= nil then test("tmr.getmaxdelay()", maxdelay, "integer"); end
end

-- Test UART constants
if uart then
  print()
  print("--- UART Module ---")
  
  -- Try to access some common UART constants
  local uart_consts = {"PAR_NONE", "STOP_1", "STOP_2"}
  for _, const in ipairs(uart_consts) do
    if uart[const] ~= nil then test("uart." .. const, uart[const], "integer"); end
  end
end

-- Test CPU module constants (if available in simulator)
if cpu then
  print()
  print("--- CPU Module ---")
  
  -- Try to access some CPU constants
  local cpu_consts = {"misa", "mimpid"}
  for _, const in ipairs(cpu_consts) do
    if cpu[const] ~= nil then test("cpu." .. const, cpu[const], "integer"); end
  end
end

-- Test SPI module (if available)
if spi then
  print()
  print("--- SPI Module ---")
  
  -- Try to access SPI constants
  local spi_consts = {"MASTER", "SLAVE"}
  for _, const in ipairs(spi_consts) do
    if spi[const] ~= nil then test("spi." .. const, spi[const], "integer"); end
  end
end

-- Test elua module
if elua then
  print()
  print("--- Elua Module ---")
  
  -- Get heapstats and verify some values are integers
  local stats = elua.heapstats()
  if stats then
    for key, val in pairs(stats) do
      test("elua.heapstats." .. key, val, "integer")
    end
  end
end

-- Test pd module
if pd then
  print()
  print("--- PD Module ---")
  
  -- Platform info
  local plat = pd.platform()
  if plat ~= nil then test("pd.platform()", plat, "integer"); end
  
  local cpu_arch = pd.cpu()
  if cpu_arch ~= nil then test("pd.cpu()", cpu_arch, "string"); end
  
  local board_name = pd.board()
  if board_name ~= nil then test("pd.board()", board_name, "string"); end
end

print()
print(string.format("=== Summary: %d passed, %d failed, %d errors ===", passed, failed, #errors))

if #errors > 0 then
  print("Errors:")
  for _, e in ipairs(errors) do
    print("  - " .. e.name .. ": " .. (e.err or "unknown"))
  end
end

if failed > 0 then
  os.exit(1)
else
  print()
  print("All integer subtype smoke tests PASSED!")
end
