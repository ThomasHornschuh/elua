#pragma once
#include <stdint.h>

// eLua net error codes
enum
{
  ELUA_NET_ERR_OK = 0,
  ELUA_NET_ERR_TIMEDOUT,
  ELUA_NET_ERR_CLOSED,
  ELUA_NET_ERR_ABORTED,
  ELUA_NET_ERR_OVERFLOW,
  ELUA_NET_ERR_LIMIT_EXCEEDED,
  ELUA_NET_ERR_WAIT_TIMEDOUT,
  ELUA_NET_ERR_INVALID_SOCKET
};

// Socket types
#define ELUA_NET_SOCK_STREAM          0
#define ELUA_NET_SOCK_DGRAM           1

// eLua IP address type
typedef union
{
  uint32_t ipaddr;
  uint8_t ipbytes[ 4 ];
  uint16_t ipwords[ 2 ];
} elua_net_ip;
