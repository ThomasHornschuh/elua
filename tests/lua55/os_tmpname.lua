local name = assert(os.tmpname())
local file = assert(io.open(name, "wb"))
assert(file:write("elua tmpname test\n"))
assert(file:close())
assert(os.remove(name))

-- A host file cannot be moved into the simulator's virtual ROM.
local from = assert(os.tmpname())
local to = assert(os.tmpname())
local ok, _, code = os.rename(from, "/rom/missing.txt")
assert(not ok and code == 18) -- EXDEV
assert(os.rename(from, to))
assert(os.remove(to))
