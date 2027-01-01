-- Linux simulator with opt-in lwIP TAP networking.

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
    tcpip = {
      stack = "lwip",
      tap = true,
      tap_name = '"elua0"',
      ip = "192.168.254.2",
      netmask = "255.255.255.252",
      gw = "0.0.0.0",
      dns = "192.168.254.1",
    },
  },
  config = {
    vtmr = { num = 4, freq = 10 },
  },
  modules = {
    generic = { 'pd', 'all_lua', 'term', 'elua', 'tmr', 'cpu', 'net' }
  }
}
