-- Lua 5.5 eLua virtual-filesystem smoke test.
local path = "/rom/lua55_fileio.lua"
local stream = assert(io.open(path, "r"))
local source = assert(stream:read("*a"))
assert(stream:close())

assert(source:match("elua%-lua55%-fileio"))
assert(assert(loadfile(path))() == "elua-lua55-fileio")

-- Check error numbers as well as messages. A stale errno can make a
-- failure look like success to a caller that checks the error code.
local function expect_error(code, result, message, actual)
  assert(result == nil)
  assert(type(message) == "string" and #message > 0)
  assert(actual == code, ("%s (expected %d, got %s)"):format(message, code, actual))
end

expect_error(2, io.open("/rom/missing.txt", "r"))  -- ENOENT
expect_error(30, io.open("/rom/missing.txt", "w")) -- EROFS
expect_error(2, io.open("/rom/missing.txt", "r"))
