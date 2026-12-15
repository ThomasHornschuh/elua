-- Linux simulator with PicoTCP-NG internal loopback only.

return {
  cpu = 'linux',
  components = {
    sercon = { uart = 0, speed = 0 },
    wofs = true,
    romfs = true,
    shell = { advanced = true },
    term = { lines = 25, cols = 80 },
    linenoise = { shell_lines = 20, lua_lines = 50 },
    mmcfs = { spi = 0, cs_port = 0, cs_pin = 0 },
    agent = true,
    tcpip = {
      stack = "picotcp",
      loopback = true,
      loopback_ip = "127.0.0.1",
      loopback_netmask = "255.0.0.0",
      tap = false,
      tap_name = '"elua0"',
      log = true,
      -- Unused while TAP is disabled, but retained as a complete tcpip
      -- component configuration.
      ip = "192.168.254.2",
      netmask = "255.255.255.252",
      gw = "0.0.0.0",
      dns = "0.0.0.0",
    },
  },
  config = {
    vtmr = { num = 4, freq = 10 },
  },
  modules = {
    generic = { 'pd', 'all_lua', 'term', 'elua', 'tmr', 'cpu', 'net' }
  }
}
