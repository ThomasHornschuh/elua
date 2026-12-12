-- Lua 5.5 eLua builds must use eLua filesystem mount points, not host paths.
local expected = "/mmc/?.lua;/mmc/?.lc;/wo/?.lua;/wo/?.lc;/rom/?.lua;/rom/?.lc"
assert(package.path == expected,
  ("unexpected package.path: %q"):format(package.path))
assert(package.cpath == "", ("unexpected package.cpath: %q"):format(package.cpath))
