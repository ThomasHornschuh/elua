// Network services provided by eLua

#ifndef __ELUA_NET_H__
#define __ELUA_NET_H__

#include "platform_conf.h"
#include "lauxlib.h"
#include "platform.h"
#include "elua_net_types.h"

// eLua network typedefs
//typedef s16 elua_net_size;
typedef size_t elua_net_size;
typedef int elua_net_socket_t;


enum 
{
  ELUA_DHCP_UNCONFIGURED= 0,
  ELUA_DHCP_SUCCESS,
  ELUA_DCHP_FAILURE,
  ELUA_DCHP_DISABLED
};




// eLua services ports
#define ELUA_NET_TELNET_PORT          23

// 'no lastchar' for read to char (recv)
#define ELUA_NET_NO_LASTCHAR          ( -1 )

// eLua TCP/IP functions
elua_net_socket_t elua_net_socket( int type );
int elua_net_close( elua_net_socket_t s );
elua_net_size elua_net_recvbuf( elua_net_socket_t s, luaL_Buffer *buf, elua_net_size maxsize, s16 readto, unsigned timer_id, timer_data_type to_us );
elua_net_size elua_net_recv( elua_net_socket_t s, void *buf, elua_net_size maxsize, s16 readto, unsigned timer_id, timer_data_type to_us );
elua_net_size elua_net_send( elua_net_socket_t s, const void* buf, elua_net_size len );
elua_net_socket_t elua_accept( u16 port, unsigned timer_id, timer_data_type to_us, elua_net_ip* pfrom );
int elua_net_connect( elua_net_socket_t s, elua_net_ip addr, u16 port );
elua_net_ip elua_net_lookup( const char* hostname );
int elua_listen( u16 port,BOOL flisten ); // Added TH

int elua_net_get_last_err( elua_net_socket_t s );
int elua_net_get_telnet_socket( void );


#endif
