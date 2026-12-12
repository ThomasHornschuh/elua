-- Lua 5.5 work configuration for the Bonfire Arty board.
--
-- This deliberately excludes TCP/IP/PicoTCP and the Lua net module while
-- retaining the serial console, timer and UART APIs, plus FATFS on MMC/SD.

return {
  cpu = 'BONFIRE_ARTY_10',
  components = {
    sercon = { uart = 0, speed = 500000, buf_size = 4096 },
    shell = { advanced = true },
    term = { lines = 25, cols = 80 },
    linenoise = { shell_lines = 20, lua_lines = 20 },
    -- Required by the buffered serial console and Lua interrupt handlers.
    cints = true,
    luaints = { queue_size = 32 },
    -- Keep the second UART available for the Bonfire GDB remote stub.
    bonfire_gdbserver = { uart = 1, speed = 500000 },
    mmcfs = { spi = 0, codepage = 850,
              use_utf8_api = false, tiny = false, use_locking = true,
              files = 32, lfn_length = 255 },
    romfs = true,
    editor = true,
    xmodem = true
  },
  config = {
    vtmr = { num = 4, freq = 50 },
    bonfire = {
      num_uarts = 2,
      uarts = { "UART0_BASE", "UART1_BASE" },
      uart_ints = { "UART0_INTNUM", "UART1_INTNUM" }
    }
  },
  modules = {
    -- Match sim's Lua/eLua modules and retain the Arty serial API.
    generic = { 'pd', 'all_lua', 'term', 'elua', 'tmr', 'cpu', 'uart' },
    platform = { 'riscv', 'gdbserver' }
  },
  macros = {
    'ZPUINO_UART',
    { 'UART_FIFO_THRESHOLD', 48 }
  },
  cpu_constants = {
    'INT_TMR_MATCH',
    'INT_UART_RX_FIFO',
    'GPIO_BASE',
    'MTIME_BASE',
    'SPIFLASH_BASE',
    'UART_BASE',
    'UART0_BASE',
    'UART1_BASE'
  }
}
