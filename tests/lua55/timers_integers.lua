local tmr = require("tmr")
print("--- Testing tmr integer returns ---")
print("tmr.SYS_TIMER:", tmr.SYS_TIMER)
print("math.type(tmr.SYS_TIMER):", math.type(tmr.SYS_TIMER))
assert(math.type(tmr.SYS_TIMER) == "integer", "SYS_TIMER should be integer, got: " .. math.type(tmr.SYS_TIMER))

local sys = tmr.SYS_TIMER
local start = tmr.start(sys)
print("tmr.start():", start)
print("math.type(tmr.start()):", math.type(start))
assert(math.type(start) == "integer", "start should be integer, got: " .. math.type(start))

local t1 = tmr.read()
print("tmr.read():", t1)
print("math.type(tmr.read()):", math.type(t1))
assert(math.type(t1) == "integer", "tmr.read() should be integer, got: " .. math.type(t1))

local diff = tmr.gettimediff(sys, start - 100, start)
print("tmr.gettimediff():", diff)
print("math.type(tmr.gettimediff()):", math.type(diff))
assert(math.type(diff) == "integer", "gettimediff should be integer, got: " .. math.type(diff))

local now_diff = tmr.getdiffnow(sys, start - 100)
print("tmr.getdiffnow():", now_diff)
print("math.type(tmr.getdiffnow()):", math.type(now_diff))
assert(math.type(now_diff) == "integer", "getdiffnow should be integer, got: " .. math.type(now_diff))

local mindelay = tmr.getmindelay()
print("tmr.getmindelay():", mindelay)
print("math.type(tmr.getmindelay()):", math.type(mindelay))
assert(math.type(mindelay) == "integer", "getmindelay should be integer, got: " .. math.type(mindelay))

local maxdelay = tmr.getmaxdelay()
print("tmr.getmaxdelay():", maxdelay)
print("math.type(tmr.getmaxdelay()):", math.type(maxdelay))
assert(math.type(maxdelay) == "integer", "getmaxdelay should be integer, got: " .. math.type(maxdelay))

print("--- All tmr tests PASSED ---")
