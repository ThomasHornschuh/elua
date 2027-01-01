#include "platform_conf.h"
#ifdef BUILD_LWIP
#include "elua_lwip.h"
#include "platform.h"
#include <stdio.h>
#include "lauxlib.h"
#include "lualib.h"
#include <string.h>

#define META "net.socket"

static int number(lua_State *L, int n)
{
  lua_pushinteger(L, n);
  return 1;
}

static EluaSocket **handle(lua_State *L)
{
  return luaL_checkudata(L, 1, META);
}

// Allocate Lua userdata before acquiring resources. If Lua raises an
// allocation error, no socket is left without an owner.
static EluaSocket **new_handle(lua_State *L)
{
  EluaSocket **h = lua_newuserdata(L, sizeof *h);
  *h = NULL;
  luaL_getmetatable(L, META);
  lua_setmetatable(L, -2);
  return h;
}

static int close_socket(lua_State *L)
{
  EluaSocket **h = handle(L);
  elua_lwip_close(*h);
  *h = NULL;
  return number(L, ELUA_NET_ERR_OK);
}

static int failure(lua_State *L, int e)
{
  lua_pushnil(L);
  number(L, e);
  return 2;
}

static uint16_t port(lua_State *L, int i)
{
  lua_Integer p = luaL_checkinteger(L, i);
  luaL_argcheck(L, p > 0 && p <= 65535, i, "invalid port");
  return p;
}

// Lua constructors and connection management
static int open_socket(lua_State *L)
{
  lua_Integer type = luaL_checkinteger(L, 1);
  luaL_argcheck(L, type == ELUA_NET_SOCK_STREAM || type == ELUA_NET_SOCK_DGRAM, 1,
                "invalid socket type");
  EluaSocket **out = new_handle(L);
  *out = elua_lwip_open(type);
  return *out ? 1 : failure(L, ELUA_NET_ERR_LIMIT_EXCEEDED);
}

static int listen_socket(lua_State *L)
{
  uint16_t listen_port = port(L, 1);
  EluaSocket **out = new_handle(L);
  *out = elua_lwip_listen(listen_port);
  return *out ? 1 : failure(L, ELUA_NET_ERR_LIMIT_EXCEEDED);
}

static timer_data_type timeout_arg(lua_State *L, int i)
{
  if (lua_gettop(L) >= i)
  {
    luaL_argcheck(L, luaL_checkinteger(L, i) == PLATFORM_TIMER_SYS_ID, i,
                  "system timer required");
  }
  lua_Integer t = luaL_optinteger(L, i + 1, PLATFORM_TIMER_INF_TIMEOUT);
  luaL_argcheck(L, t >= 0 && t <= PLATFORM_TIMER_INF_TIMEOUT, i + 1, "invalid timeout");
  return t;
}

static int accept_socket(lua_State *L)
{
  EluaSocket *listener = *handle(L);
  timer_data_type timeout = timeout_arg(L, 2);
  EluaSocket **client = new_handle(L);
  uint32_t peer;
  int status = elua_lwip_accept(listener, timeout, client, &peer);

  if (!*client)
  {
    lua_pushnil(L);
  }
  lua_pushinteger(L, peer);
  lua_pushinteger(L, status);
  return 3;
}

static int bind_socket(lua_State *L)
{
  return number(L, elua_lwip_bind(*handle(L), port(L, 2)));
}

static EluaEndpoint endpoint(lua_State *L, int index)
{
  return (EluaEndpoint){luaL_checkinteger(L, index), port(L, index + 1)};
}

static int connect_socket(lua_State *L)
{
  EluaSocket *socket = *handle(L);
  EluaEndpoint peer = endpoint(L, 2);
  return number(L, elua_lwip_connect(socket, peer, timeout_arg(L, 4)));
}

// Shared argument and result handling for stream and datagram I/O
static int send_data(lua_State *L, int to)
{
  EluaSocket *socket = *handle(L);
  size_t length, sent;
  const char *bytes = luaL_checklstring(L, 2, &length);
  EluaEndpoint peer;
  timer_data_type timeout = 0;
  if (to)
  {
    peer = endpoint(L, 3);
  }
  else
  {
    timeout = timeout_arg(L, 3);
  }

  int status = elua_lwip_send(socket, bytes, length, to ? &peer : NULL, timeout, &sent);
  lua_pushinteger(L, sent);
  lua_pushinteger(L, status);
  return 2;
}

static int send_socket(lua_State *L)
{
  return send_data(L, 0);
}

static int send_to(lua_State *L)
{
  return send_data(L, 1);
}

static int read_data(lua_State *L, int from)
{
  EluaSocket *socket = *handle(L);
  lua_Integer capacity = luaL_checkinteger(L, 2);
  luaL_argcheck(L, capacity > 0 && capacity <= UINT16_MAX, 2, "invalid size");
  timer_data_type timeout = timeout_arg(L, 3);

  // A poll with no data must not allocate a maximum-sized Lua buffer.
  uint16_t available;
  int status = elua_lwip_wait_rx(socket, from, timeout, &available);
  if (status != ELUA_NET_ERR_OK)
  {
    return failure(L, status);
  }

  EluaEndpoint peer;
  uint16_t received;
  if (capacity > available)
  {
    capacity = available;
  }
  char *data = lua_newuserdata(L, capacity);
  status = elua_lwip_recv(socket, data, capacity, from ? &peer : NULL, &received);
  if (status != ELUA_NET_ERR_OK && status != ELUA_NET_ERR_OVERFLOW)
  {
    return failure(L, status);
  }

  lua_pushlstring(L, data, received);
  lua_pushinteger(L, status);
  if (!from)
  {
    return 2;
  }

  lua_pushinteger(L, peer.ip);
  lua_pushinteger(L, peer.port);
  return 4;
}

static int recv_socket(lua_State *L)
{
  return read_data(L, 0);
}

static int recv_from(lua_State *L)
{
  return read_data(L, 1);
}

static int tick(lua_State *L)
{
  elua_lwip_poll();
  return 0;
}

static int local_ip(lua_State *L)
{
  lua_pushinteger(L, elua_lwip_local_ip());
  return 1;
}

static int lookup(lua_State *L)
{
  const char *name = luaL_checkstring(L, 1);
  uint32_t address;
  int status = elua_lwip_lookup(name, timeout_arg(L, 2), &address);
  if (status != ELUA_NET_ERR_OK)
  {
    return failure(L, status);
  }

  lua_pushinteger(L, address);
  return 1;
}

static int net_packip(lua_State *L)
{
  elua_net_ip ip;
  unsigned i;
  lua_Integer temp;

  if (lua_isnumber(L, 1))
  {
    for (i = 0; i < 4; i++)
    {
      temp = luaL_checkinteger(L, i + 1);
      if (temp < 0 || temp > 255)
      {
        return luaL_error(L, "invalid IP address");
      }
      ip.ipbytes[i] = temp;
    }
  }
  else
  {
    const char *pip = luaL_checkstring(L, 1);
    int len;
    unsigned octets[4];

    if (sscanf(pip, "%3u.%3u.%3u.%3u%n", octets, octets + 1, octets + 2, octets + 3, &len) !=
            4 ||
        (size_t)len != lua_rawlen(L, 1))
    {
      return luaL_error(L, "invalid IP address");
    }
    for (i = 0; i < 4; i++)
    {
      if (octets[i] > 255)
      {
        return luaL_error(L, "invalid IP address");
      }
      ip.ipbytes[i] = (u8)octets[i];
    }
  }
  lua_pushinteger(L, ip.ipaddr);
  return 1;
}

// Lua: ip0, ip1, ip2, ip3 = unpackip( iptype, "*n" ), or
//               string_ip = unpackip( iptype, "*s" )
static int net_unpackip(lua_State *L)
{
  elua_net_ip ip;
  unsigned i;
  const char *fmt;

  ip.ipaddr = (u32)luaL_checkinteger(L, 1);
  fmt = luaL_checkstring(L, 2);
  if (!strcmp(fmt, "*n"))
  {
    for (i = 0; i < 4; i++)
    {
      lua_pushinteger(L, ip.ipbytes[i]);
    }
    return 4;
  }
  else if (!strcmp(fmt, "*s"))
  {
    lua_pushfstring(L, "%d.%d.%d.%d", (int)ip.ipbytes[0], (int)ip.ipbytes[1],
                    (int)ip.ipbytes[2], (int)ip.ipbytes[3]);
    return 1;
  }
  else
  {
    return luaL_error(L, "format specifier must be *n or *s");
  }
}

static const luaL_Reg api[] = {
    {"socket", open_socket},
    {"listen", listen_socket},
    {"accept", accept_socket},
    {"close", close_socket},
    {"connect", connect_socket},
    {"bind", bind_socket},
    {"send", send_socket},
    {"sendto", send_to},
    {"recv", recv_socket},
    {"recvfrom", recv_from},
    {"tick", tick},
    {"local_ip", local_ip},
    {"lookup", lookup},
    {"packip", net_packip},
    {"unpackip", net_unpackip},
    {NULL, NULL},
};

LUALIB_API int luaopen_net(lua_State *L)
{
  luaL_newmetatable(L, META);
  lua_pushcfunction(L, close_socket);
  lua_setfield(L, -2, "__gc");
  lua_pop(L, 1);
  luaL_newlib(L, api);

#define FIELD(k, v)                                                                          \
  lua_pushinteger(L, v);                                                                     \
  lua_setfield(L, -2, #k)

  FIELD(SOCK_STREAM, ELUA_NET_SOCK_STREAM);
  FIELD(SOCK_DGRAM, ELUA_NET_SOCK_DGRAM);
  FIELD(ERR_OK, ELUA_NET_ERR_OK);
  FIELD(ERR_CLOSED, ELUA_NET_ERR_CLOSED);
  FIELD(ERR_ABORTED, ELUA_NET_ERR_ABORTED);
  FIELD(ERR_TIMEOUT, ELUA_NET_ERR_TIMEDOUT);
  FIELD(ERR_LIMIT_EXCEEDED, ELUA_NET_ERR_LIMIT_EXCEEDED);
  FIELD(ERR_INVALID_SOCKET, ELUA_NET_ERR_INVALID_SOCKET);
  FIELD(ERR_OVERFLOW, ELUA_NET_ERR_OVERFLOW);
  FIELD(NO_TIMEOUT, 0);
  FIELD(INF_TIMEOUT, PLATFORM_TIMER_INF_TIMEOUT);
#undef FIELD

  return 1;
}

// Shared Lua shutdown hook. Socket userdata own all Lua-side resources.
void elua_net_cleanup(void)
{
}
#endif
