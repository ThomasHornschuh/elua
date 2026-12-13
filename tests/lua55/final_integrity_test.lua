-- Final integrity test for issue #26 integer subtype changes
-- This tests backward compatibility with existing eLua tests
-- while verifying the integer subtype property

print("=== Issue #26: Integer Subtype Compliance ===")
print()

local passed = 0
local failed = 0

function assert_int(name, value)
  local t = math.type(value) or "number"
  if t == "integer" then
    print("[PASS] ", name, "=", value, "(type: integer)")
    passed = passed + 1
  else
    print("[FAIL] ", name, "=", tostring(value), "(type: ", t, ")")
    failed = failed + 1
  end
end

function assert_value(name, actual, expected)
  if actual == expected then
    print("[PASS] ", name)
    passed = passed + 1
  else
    print("[FAIL] ", name, ":", tostring(actual), "!= ", tostring(expected))
    failed = failed + 1
  end
end

-- Test 1: Timer constants are integers
print("--- Timer Constants ---")
local tmr = require("tmr")
assert_int("tmr.SYS_TIMER", tmr.SYS_TIMER)

-- Test 2: Timer operations return integers
print()
print("--- Timer Operations ---")
local sys = tmr.SYS_TIMER
local start = tmr.start(sys)
assert_int("tmr.start()", start)
tmr.delay(sys, 5000)
local end_val = tmr.read(sys)
assert_int("tmr.read()", end_val)

-- Test 3: Timer delta functions return integers  
print()
print("--- Timer Deltas ---")
local diff = tmr.gettimediff(sys, start, end_val)
assert_int("tmr.gettimediff()", diff)
local now_diff = tmr.getdiffnow(sys, start)
assert_int("tmr.getdiffnow()", now_diff)

-- Test 4: Term constants are integers
print()
print("--- Term Constants ---")
local term = require("term")
if term.NOWAIT then assert_int("term.NOWAIT", term.NOWAIT); end
if term.WAIT then assert_int("term.WAIT", term.WAIT); end

-- Test 5: Backward compatibility - existing romfs test still passes
print()
print("--- Romfs Timer Test ---")
local ok, err = pcall(dofile, "romfs/lua55_timers.lua")
if ok then
  print("[PASS] romfs/lua55_timers.lua executed successfully")
  passed = passed + 1
else
  print("[FAIL] romfs/lua55_timers.lua failed:", err)
  failed = failed + 1
end

print()
print(string.format("=== Final: %d passed, %d failed ===", passed, failed))
if failed == 0 then
  print("SUCCESS - All integer subtype checks passed!")
else
  print("FAILURE - Some tests failed")
end
os.exit(failed)
