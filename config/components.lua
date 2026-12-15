-- eLua components description

module( ..., package.seeall )
local at = require "attributes"
local gen = require "generators"
local sf = string.format

-------------------------------------------------------------------------------
-- Sermux support

local function sermux_auxcheck( eldesc, data, enabled )
  local v = data.SERMUX_BUFFER_SIZES.value
  if #v < 2 then
    return false, sf( "array 'buf_sizes' of element 'sermux' in section 'components' must have at least 2 elements" )
  end
  return true
end

local function sermux_auxgen( eldesc, data, generated )
  local v = data.SERMUX_BUFFER_SIZES.value
  return gen.print_define( 'SERMUX_NUM_VUART', #v )
end

-------------------------------------------------------------------------------
-- MMCFS support

local function mmcfs_auxcheck( eldesc, data, enabled )

  -- Only check when cs_port is defined 
  if  data.MMCFS_CS_PORT then 
    if not data.MMCFS_CS_PIN then
      return false, " section mmc : cs_port defined without cs_pin"
    end   
    local ports, pins, spis = data.MMCFS_CS_PORT.value, data.MMCFS_CS_PIN.value, data.MMCFS_SPI_NUM.value
    if #ports ~= #pins or #pins ~= #spis then
      return false, "non-equal sizes for values of 'cs_port', 'cs_pin' and 'spi' of element 'mmcfs' in secetion 'components'"
    end
  end   
  return true
end

local function tcpip_gen(eldesc, data, generated)
local out=''

 local stack=data.ELUA_CONF_IP_STACK.value

 if stack=="uip" then
    out= out .. gen.print_define('BUILD_UIP')
    generated.BUILD_UIP=true 
    if data.PICOTCP_BUFFERED.value then
      print("Warning: buffered parameter ignored for UIP stack")
    end  
 elseif stack=="picotcp" then
   out= out .. gen.print_define('BUILD_PICOTCP') ..
                gen.print_define('ELUA_PICOTCP_NG')
              
   generated.BUILD_PICOTCP=true 
   if data.PICOTCP_BUFFERED.value==1 then 
      out = out .. gen.print_define('PICOTCP_BUFFERED') ..
                   gen.simple_gen('PIOCTCP_NUMBUFFERS',data,generated)
                  
      generated.PICOTCP_BUFFERED=true
   end  
 end 

 out = out ..
      gen.simple_gen('ELUA_PICOTCP_ETHERNET',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_LOOPBACK',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_LOOPBACK_IP',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_LOOPBACK_NETMASK',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_TAP',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_TAP_NAME',data,generated)..
      gen.simple_gen('ELUA_PICOTCP_LOG',data,generated)..
      gen.simple_gen('ELUA_CONF_IPADDR',data,generated)..
      gen.simple_gen('ELUA_CONF_NETMASK',data,generated)..
      gen.simple_gen('ELUA_CONF_DEFGW',data,generated)..
      gen.simple_gen('ELUA_CONF_DNS',data,generated)..
      gen.simple_gen('PICOTCP_DHCP_TIMEOUT',data,generated)..
      gen.simple_gen('ELUA_CONF_HOSTNAME',data,generated)
     
 return out 
end


local function mmcfs_gen( eldesc, data, generated )

  local function get_boolean(v)
  
    return v and v ~= 0  
  end    
  
  local ports, pins, spis 
  spis= data.MMCFS_SPI_NUM.value
  if data.MMCFS_CS_PORT then 
    ports,pins = data.MMCFS_CS_PORT.value, data.MMCFS_CS_PIN.value
  end   
  local out = ''
  if #spis == 1 then -- single card
    if ports then 
      out = out .. gen.print_define( 'MMCFS_CS_PORT', ports[ 1 ] ) ..
                   gen.print_define( 'MMCFS_CS_PIN', pins[ 1 ] )
    end   
    out = out .. gen.print_define( 'MMCFS_SPI_NUM', spis[ 1 ] )
  else -- multiple cards
    if ports then 
      out = out .. gen.print_define( 'MMCFS_CS_PORT_ARRAY', ports ) ..
                   gen.print_define( 'MMCFS_CS_PIN_ARRAY', pins )
    end   
    out = out .. gen.print_define( 'MMCFS_SPI_NUM_ARRAY', spis )
  end
   
  local lfn_unicode= get_boolean(data.MMCFS_API_MODE.value) and '2' or '0' 
  local tiny = get_boolean(data.MMCFS_TINY.value) and '1' or '0'
  if get_boolean(data.MMCFS_USE_LOCKING.value) then
    out= out .. gen.print_define('MMCFS_USE_LOCKING')
  end 

  out = out .. gen.print_define('MMCFS_CODEPAGE',data.MMCFS_CODEPAGE.value) ..
    
        gen.simple_gen('MMCFS_USE_LFN',data,generated) ..
        gen.simple_gen('MMCFS_MAX_LFN',data,generated) ..
        gen.simple_gen('MMCFS_MAX_FDS',data,generated) ..
        gen.print_define('MMCFS_API_MODE',lfn_unicode) ..
        gen.print_define('MMCFS_TINY',tiny) ..
        gen.print_define('MMCFS_NUM_CARDS',#spis)
               
  return out
end

-------------------------------------------------------------------------------
-- Shell support

-- Mapping between shell commands and their corresponding functions in shell.c
local shell_cmd_map = {
  help = "shell_help", lua = "shell_lua", recv = "shell_recv", ver = "shell_ver",
  exit = "NULL", ls = "shell_ls", dir = "shell_ls", cat = "shell_cat",
  type = "shell_cat", cp = "shell_cp", wofmt = "shell_wofmt", mkdir = "shell_mkdir",
  rm = "shell_adv_rm", mv = "shell_adv_mv",edit="shell_edit",tftp = "shell_tftp"
}

local function shell_gen( eldesc, data, generated )
  local cmds, advv = data._DUMMY_SHELL_DATA.value, data.BUILD_ADVANCED_SHELL.value
  local data = '#define SHELL_COMMAND_LIST\\\n'
  for i, c in pairs( cmds ) do
      data = data .. sf('  { "%s", %s },\\\n', c, shell_cmd_map[c] )
  end
  data = data .. "  { NULL, NULL }\n"
  if advv == 1 then data = data .. "#define BUILD_ADVANCED_SHELL\n" end
  return data
end

-------------------------------------------------------------------------------
-- Return a CDC component
-- This should be included by each backend that supports USB UARTs

function cdc_uart()
  return {
    macro = "BUILD_USB_CDC",
    attrs = {
      buf_size = at.make_optional( at.int_log2_attr( 'CDC_BUF_SIZE', 2 ) )
    }
  }
end

-------------------------------------------------------------------------------
-- Public interface

-- Build all components needed by eLua, save them in the "components" table
function init()
  local components = {}

  -- Serial console
  components.sercon = {
    macro = 'BUILD_CON_GENERIC',
    attrs = {
      uart = at.uart_attr( 'CON_UART_ID' ),
      speed = at.int_attr( 'CON_UART_SPEED' ),
      timer = at.timer_attr( 'CON_TIMER_ID' ),
      flow = at.flow_control_attr( 'CON_FLOW_TYPE' ),
      buf_size = at.make_optional( at.int_log2_attr( 'CON_BUF_SIZE' ) )
    }
  }
  -- TCP/IP console
  components.tcpipcon = { macro = 'BUILD_CON_TCP', needs = 'tcpip' }
  -- UART buffering
  -- Not really a component, not quite a config ... Implementation wise,
  -- it is easier to declare it as a component
  components.uart_buffers = { macro = 'BUF_ENABLE_UART' }
  -- XMODEM
  components.xmodem = {
    macro = 'BUILD_XMODEM',
    attrs = {
      uart = at.uart_attr( 'CON_UART_ID' ),
      speed = at.int_attr( 'CON_UART_SPEED' ),
      timer = at.timer_attr( 'CON_TIMER_ID' ),
      flow = at.flow_control_attr( 'CON_FLOW_TYPE'),
      buf_size = at.make_optional( at.int_log2_attr( 'CON_BUF_SIZE' ) )
    }
  }
  -- Shell
  local shell_cmds_attr = at.choice_attr( '_DUMMY_SHELL_DATA', utils.table_keys( shell_cmd_map ), utils.table_keys( shell_cmd_map ))
  components.shell = { macro = 'BUILD_SHELL',
    attrs = {
      commands = at.array_of( shell_cmds_attr, false ),
      advanced = at.bool_attr( 'BUILD_ADVANCED_SHELL', false )
    },
    gen = shell_gen
  }
  -- Term
  components.term = {
    macro = 'BUILD_TERM',
    attrs = {
      uart = at.uart_attr( 'CON_UART_ID' ),
      speed = at.int_attr( 'CON_UART_SPEED' ),
      timer = at.timer_attr( 'CON_TIMER_ID' ),
      flow = at.flow_control_attr( 'CON_FLOW_TYPE' ),
      buf_size = at.make_optional( at.int_log2_attr( 'CON_BUF_SIZE' ) ),
      lines = at.int_attr( 'TERM_LINES' ),
      cols = at.int_attr( 'TERM_COLS' )
    }
  }
  -- C interrupt support
  components.cints = { macro = 'BUILD_C_INT_HANDLERS' }
  -- Lua interrupt support
  components.luaints = {
    macro = 'BUILD_LUA_INT_HANDLERS',
    attrs = {
      queue_size = at.int_log2_attr( 'PLATFORM_INT_QUEUE_LOG_SIZE', nil, nil, 5 )
    },
    needs = 'cints'
  }
  -- Linenoise
  components.linenoise = {
    macro = 'BUILD_LINENOISE',
    attrs = {
      shell_lines = at.int_attr( 'LINENOISE_HISTORY_SIZE_SHELL' ),
      lua_lines = at.int_attr( 'LINENOISE_HISTORY_SIZE_LUA' ),
      autosave_file = at.make_optional( at.string_attr( 'LINENOISE_AUTOSAVE_FNAME', 32 ) )
    }
  }
  -- RFS
  components.rfs = {
    macro = 'BUILD_RFS',
    attrs = {
      uart = at.uart_attr( 'RFS_UART_ID' ),
      speed = at.int_attr( 'RFS_UART_SPEED' ),
      timer = at.timer_attr( 'RFS_TIMER_ID' ),
      flow = at.flow_control_attr( 'RFS_FLOW_TYPE' ),
      buf_size = at.int_log2_attr( 'RFS_BUFFER_SIZE', nil, nil, 9 ),
      timeout = at.int_attr( 'RFS_TIMEOUT', nil, nil, 100000 )
    }
  }
  -- MMCFS
  components.mmcfs = {
    macro = 'BUILD_MMCFS',
    auxcheck = mmcfs_auxcheck,
    gen = mmcfs_gen,
    attrs = {
      cs_port =at.make_optional(at.array_of( at.int_attr( 'MMCFS_CS_PORT' ), true )),
      cs_pin = at.make_optional(at.array_of( at.int_attr( 'MMCFS_CS_PIN' ), true )),

      spi = at.array_of( at.int_attr( 'MMCFS_SPI_NUM' ), true ),

      codepage = at.choice_attr('MMCFS_CODEPAGE',{
        437,720,737,771,775,850,852,855,857,860,861,862,863,864,865,
        866,869,932,936,949,950,0
      },437),
      lfn = at.choice_attr('MMCFS_USE_LFN',{0,1,2},1),
      lfn_length=at.int_attr('MMCFS_MAX_LFN',30,255,30),
      use_utf8_api=at.bool_attr('MMCFS_API_MODE',false),
      tiny=at.bool_attr('MMCFS_TINY',true),
      files=at.int_attr('MMCFS_MAX_FDS',4,32,4),
      use_locking=at.bool_attr('MMCFS_USE_LOCKING',true)
    }
  }
  -- RPC
  -- (values are optional, since they are required only if booting in RPC mode)
  components.rpc = {
    macro = 'BUILD_RPC',
    attrs = {
      uart = at.make_optional( at.uart_attr( 'RPC_UART_ID' ) ),
      speed = at.make_optional( at.int_attr( 'RPC_UART_SPEED' ) ),
      timer = at.make_optional( at.timer_attr( 'RPC_TIMER_ID' ) )
    }
  }
  -- TCP/IP
  components.tcpip = {
    macro = 'BUILD_TCPIP',
    gen=tcpip_gen,
    attrs = {
      stack=at.choice_attr('ELUA_CONF_IP_STACK',{'uip','picotcp'},'uip'),
      buffered=at.bool_attr('PICOTCP_BUFFERED',false),
      buffers=at.int_attr('PIOCTCP_NUMBUFFERS',4,32,8),
      ethernet = at.make_optional(at.bool_attr('ELUA_PICOTCP_ETHERNET',false)),
      loopback = at.make_optional(at.bool_attr('ELUA_PICOTCP_LOOPBACK',false)),
      loopback_ip = at.make_optional(at.ip_attr('ELUA_PICOTCP_LOOPBACK_IP')),
      loopback_netmask = at.make_optional(at.ip_attr('ELUA_PICOTCP_LOOPBACK_NETMASK')),
      tap = at.make_optional(at.bool_attr('ELUA_PICOTCP_TAP',false)),
      tap_name = at.make_optional(at.string_attr('ELUA_PICOTCP_TAP_NAME',15)),
      log = at.make_optional(at.bool_attr('ELUA_PICOTCP_LOG',false)),
      ip = at.ip_attr( 'ELUA_CONF_IPADDR' ),
      netmask = at.ip_attr( 'ELUA_CONF_NETMASK' ),
      gw = at.ip_attr( 'ELUA_CONF_DEFGW' ),
      dns = at.ip_attr( 'ELUA_CONF_DNS' ),
      hostname = at.string_attr('ELUA_CONF_HOSTNAME',32,'"elua.local"'),
      dchp_timeout=at.int_attr('PICOTCP_DHCP_TIMEOUT',1000,60000,5000) -- Timeout in milliseconds
    }
  }
  -- Serial multiplexer
  components.sermux = {
    macro = 'BUILD_SERMUX',
    auxgen = sermux_auxgen,
    auxcheck = sermux_auxcheck,
    attrs = {
      uart = at.uart_attr( 'SERMUX_PHYS_ID' ),
      speed = at.int_attr( 'SERMUX_PHYS_SPEED' ),
      flow = at.flow_control_attr( 'SERMUX_FLOW_TYPE' ),
      buf_sizes = at.array_of( at.int_log2_attr( 'SERMUX_BUFFER_SIZES' ) )
    }
  }
  -- ADC
  components.adc = {
    macro = 'BUILD_ADC',
    attrs = {
      buf_size = at.make_optional( at.int_log2_attr( 'ADC_BUF_SIZE' ) )
    }
  }
  -- DNS client
  components.dns = { macro = 'BUILD_DNS', needs = 'tcpip' }
  -- DHCP client
  components.dhcp = { macro = 'BUILD_DHCPC', needs = 'tcpip' }
  -- TFTP Server
  components.tftp = { macro = 'BUILD_TFTP', needs = 'tcpip' }
  -- Outbound management agent: selected by the board, not the build command.
  components.agent = { macro = 'ELUA_MANAGEMENT_AGENT', needs = { 'tcpip', 'shell' } }
  -- ROMFS
  components.romfs = { macro = 'BUILD_ROMFS' }
  -- WOFS
  components.wofs = { macro = "BUILD_WOFS" }
  -- NIFFS
  components.niffs = {
    macro = "BUILD_NIFFS",
    attrs = {
      linear_area = at.make_optional( at.bool_attr( 'NIFFS_LINEAR_AREA' ) )
    }
  }

-- TH: Kilo Editor
  components.editor = { macro = "BUILD_EDITOR"}

  -- All done
  return components
end
