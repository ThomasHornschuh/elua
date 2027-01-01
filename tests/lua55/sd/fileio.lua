-- Run in a writable FAT directory. Never overwrite an existing fixture.
local dir = ... or "/mmc/lua55"
local path = dir .. "/fileio.a"
local moved = dir .. "/fileio.b"

local function expect_error(code, result, message, actual)
  assert(result == nil, "unexpected success")
  assert(type(message) == "string" and #message > 0)
  assert(actual == code, ("%s (expected %d, got %s)"):format(message, code, actual))
end

expect_error(2, io.open(path, "r"))
expect_error(2, io.open(moved, "r"))
expect_error(30, io.open("/rom/missing.txt", "w"))
expect_error(2, io.open("/rom/missing.txt", "r"))
if pd.platform() ~= "SIM" then
  -- The simulator delegates unknown paths to the host filesystem.
  expect_error(19, io.open("/invalid/missing.txt", "r"))
end

local f = assert(io.open(path, "w"))
assert(f:close())
f = assert(io.open(path, "r"))
assert(f:read("l") == nil)
assert(f:close())

f = assert(io.open(path, "w"))
assert(f:write("first\nlast"))
assert(f:close())
assert(os.rename(path, moved))
expect_error(2, io.open(path, "r"))

f = assert(io.open(moved, "r"))
assert(f:read("l") == "first")
assert(f:read("l") == "last")
assert(f:read("l") == nil)
assert(f:seek("end", -4) == 6)
assert(f:read("a") == "last")
assert(f:close())

assert(os.remove(moved))
expect_error(2, os.remove(moved))
expect_error(2, os.rename(moved, path))
print("ELUA_FILEIO_PASS")
