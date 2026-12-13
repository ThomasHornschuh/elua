-- Comprehensive test for integer subtype compliance in eLua Lua 5.5
-- Run: lua tests/lua55/comprehensive_integers.lua

local passed = 0
local failed = 0
local skipped = 0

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

function test_skip(name, reason)
  print(string.format("[SKIP] %s: %s", name, reason))
  skipped = skipped + 1
end

print("=== eLua Lua 5.5 Comprehensive Integer Subtype Test ===")
print()

-- Test term module constants (integral values like flags)
print("--- Term Module ---")
local tm = require("term")
if tm.NOWAIT then test("term.NOWAIT", tm.NOWAIT, "integer"); end
if tm.WAIT then test("term.WAIT", tm.WAIT, "integer"); end

-- Test timer module (counter values and timing)
print()
print("--- Timer Module ---")
local tt = require("tmr")
if tt.SYS_TIMER then test("tmr.SYS_TIMER", tt.SYS_TIMER, "integer"); end

local sys = tt.SYS_TIMER
local start = tt.start(sys)
test("tmr.start()", start, "integer")

local t1 = tt.read()
test("tmr.read()", t1, "integer")

local diff = tt.gettimediff(sys, start - 100, start)
test("tmr.gettimediff()", diff, "integer")

local now_diff = tt.getdiffnow(sys, start - 100)
test("tmr.getdiffnow()", now_diff, "integer")

local mindelay = tt.getmindelay()
test("tmr.getmindelay()", mindelay, "integer")

local maxdelay = tt.getmaxdelay()
test("tmr.getmaxdelay()", maxdelay, "integer")

-- Test CPU module constants (may be nil in simulator)
print()
print("--- CPU Module ---")
local cpu_mod = require("cpu")
if cpu_mod.misa then test("cpu.misa type", cpu_mod.misa, "number"); else test_skip("cpu.misa", "not available in sim"); end

-- Test elua module heapstats (memory counters should be integers)
print()
print("--- Elua Module ---")
local ea = require("elua")
local stats = ea.heapstats()
if stats and type(stats) == "table" then
  for key, val in pairs(stats) do
    test("elua.heapstats." .. key, val, "integer")
  end
else
  print("[INFO] heapstats: " .. tostring(stats))
end

-- Test pd module (platform identifiers are strings, not integers!)
print()
print("--- PD Module ---")
local pd = require("pd")
if pd.platform then test("pd.platform type check", pd.platform(), "string"); end
if pd.cpu then print("[INFO] pd.cpu():", pd.cpu()); end
if pd.board then print("[INFO] pd.board():", pd.board()); end

print()
print(string.format("=== Summary: %d passed, %d failed, %d skipped ===", passed, failed, skipped))

if failed > 0 then
  print("FAILED - Some tests did not pass")
else
  print("PASSED - All integer subtype tests completed successfully!")
end

os.exit(failed)
