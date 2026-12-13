-- Integer Subtype Compliance Test for Issue #26
print("=== Issue #26: Integer Subtype Test on Bonfire Arty ===")
print()

local passed = 0
local failed = 0

function test(name, value, expected_type)
  local actual_type = math.type(value) or "number"
  if actual_type == expected_type then
    print("[PASS] ", name, "=", tostring(value), "(type: ", actual_type, ")")
    passed = passed + 1
  else
    print("[FAIL] ", name, "=", tostring(value), "(expected: ", expected_type, ", got: ", actual_type, ")")
    failed = failed + 1
  end
end

print("--- Timer Module ---")
local tmr = require("tmr")
test("tmr.SYS_TIMER", tmr.SYS_TIMER, "integer")

local sys = tmr.SYS_TIMER
local start = tmr.start(sys)
test("tmr.start()", start, "integer")

tmr.delay(sys, 10000)
local end_val = tmr.read(sys)
test("tmr.read()", end_val, "integer")

local diff = tmr.gettimediff(sys, start - 100, end_val)
test("tmr.gettimediff()", diff, "integer")

local now_diff = tmr.getdiffnow(sys, start - 100)
test("tmr.getdiffnow()", now_diff, "integer")

local mindelay = tmr.getmindelay()
test("tmr.getmindelay()", mindelay, "integer")

local maxdelay = tmr.getmaxdelay()
test("tmr.getmaxdelay()", maxdelay, "integer")

print()
print("--- Term Module ---")
local term = require("term")
if term.NOWAIT then test("term.NOWAIT", term.NOWAIT, "integer"); end
if term.WAIT then test("term.WAIT", term.WAIT, "integer"); end

print()
print(string.format("=== Results: %d passed, %d failed ===", passed, failed))
os.exit(failed)
