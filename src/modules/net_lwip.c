#include "platform_conf.h"
#ifdef BUILD_LWIP
#include "elua_lwip.h"
#include "elua_net.h"
#include "lauxlib.h"
#include "lualib.h"
#include "lwip/dns.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include <string.h>

#define META "net.socket"
#define LIMIT ELUA_NET_ERR_LIMIT_EXCEEDED
#define INVALID ELUA_NET_ERR_INVALID_SOCKET
#define TIMEOUT ELUA_NET_ERR_TIMEDOUT
#define CLOSED ELUA_NET_ERR_CLOSED
#define ABORTED ELUA_NET_ERR_ABORTED
#define COUNT 24

// Pending accepts own a slot before Lua obtains a handle.
typedef struct socket_state State;
struct socket_state {
  struct tcp_pcb *tcp;
  struct udp_pcb *udp;
  State *pending[4];
  int used, listening, count, connected, error;
  struct pbuf *rx;
  ip_addr_t peer;
  u16_t port;
};
static State slots[COUNT];
static State *allocate(void) {
  for (int i = 0; i < COUNT; i++)
    if (!slots[i].used) {
      slots[i] = (State){.used = 1};
      return &slots[i];
    }
  return NULL;
}
static void release(State *s) {
  if (!s)
    return;
  while (s->count)
    release(s->pending[--s->count]);
  if (s->rx)
    pbuf_free(s->rx);
  if (s->udp)
    udp_remove(s->udp);
  if (s->tcp) {
    struct tcp_pcb *p = s->tcp;
    tcp_arg(p, NULL);
    if (s->listening)
      tcp_accept(p, NULL);
    else {
      tcp_recv(p, NULL);
      tcp_err(p, NULL);
    }
    if (tcp_close(p) != ERR_OK)
      tcp_abort(p);
  }
  *s = (State){0};
}
// lwIP has already destroyed the PCB.
static void failed(void *arg, err_t e) {
  State *s = arg;
  s->tcp = NULL;
  s->error = ABORTED;
}
static err_t received(void *arg, struct tcp_pcb *p, struct pbuf *b, err_t e) {
  State *s = arg;
  if (!b)
    s->error = CLOSED;
  else if (s->rx)
    pbuf_cat(s->rx, b);
  else
    s->rx = b;
  return ERR_OK;
}
static void attach_tcp(State *s, struct tcp_pcb *p) {
  s->tcp = p;
  tcp_arg(p, s);
  tcp_err(p, failed);
  tcp_recv(p, received);
}
static err_t connected(void *arg, struct tcp_pcb *p, err_t e) {
  ((State *)arg)->connected = 1;
  return ERR_OK;
}
static err_t accepted(void *arg, struct tcp_pcb *p, err_t e) {
  State *l = arg;
  if (!p || e != ERR_OK || l->count == 4)
    return ERR_MEM;
  State *s = allocate();
  if (!s)
    return ERR_MEM;
  attach_tcp(s, p);
  s->connected = 1;
  s->peer = p->remote_ip;
  l->pending[l->count++] = s;
  return ERR_OK;
}
static void datagram(void *arg, struct udp_pcb *p, struct pbuf *b,
                     const ip_addr_t *ip, u16_t port) {
  State *s = arg;
  if (s->rx) {
    pbuf_free(b);
    return;
  }
  s->rx = b;
  s->peer = *ip;
  s->port = port;
}
static int number(lua_State *L, int n) {
  lua_pushinteger(L, n);
  return 1;
}
static State **handle(lua_State *L) { return luaL_checkudata(L, 1, META); }
static State **new_handle(lua_State *L) {
  State **h = lua_newuserdata(L, sizeof *h);
  *h = NULL;
  luaL_getmetatable(L, META);
  lua_setmetatable(L, -2);
  return h;
}
static int close_socket(lua_State *L) {
  State **h = handle(L);
  release(*h);
  *h = NULL;
  return number(L, 0);
}
static int failure(lua_State *L, int e) {
  lua_pushnil(L);
  number(L, e);
  return 2;
}
static u16_t port(lua_State *L, int i) {
  lua_Integer p = luaL_checkinteger(L, i);
  luaL_argcheck(L, p > 0 && p <= 65535, i, "invalid port");
  return p;
}
static int create(lua_State *L, int listen) {
  int type = listen ? 0 : luaL_checkinteger(L, 1);
  u16_t n = listen ? port(L, 1) : 0;
  luaL_argcheck(L, type == 0 || type == 1, 1, "invalid socket type");
  State **h = new_handle(L);
  State *s = allocate();
  if (!s)
    return failure(L, LIMIT);
  if (type == 1) {
    s->udp = udp_new();
    if (s->udp)
      udp_recv(s->udp, datagram, s);
  } else {
    struct tcp_pcb *p = tcp_new();
    if (p && listen) {
      struct tcp_pcb *q =
          tcp_bind(p, IP_ADDR_ANY, n) == ERR_OK ? tcp_listen(p) : NULL;
      if (!q)
        tcp_close(p);
      else {
        s->tcp = q;
        s->listening = 1;
        tcp_arg(q, s);
        tcp_accept(q, accepted);
      }
    } else if (p)
      attach_tcp(s, p);
  }
  if (!s->udp && !s->tcp) {
    release(s);
    return failure(L, LIMIT);
  }
  *h = s;
  return 1;
}
static int open_socket(lua_State *L) { return create(L, 0); }
static int listen_socket(lua_State *L) { return create(L, 1); }
typedef struct {
  timer_data_type start, limit;
} Deadline;
static Deadline deadline(lua_State *L, int i) {
  if (lua_gettop(L) >= i)
    luaL_argcheck(L, luaL_checkinteger(L, i) == PLATFORM_TIMER_SYS_ID, i,
                  "system timer required");
  lua_Integer t = luaL_optinteger(L, i + 1, PLATFORM_TIMER_INF_TIMEOUT);
  luaL_argcheck(L, t >= 0 && t <= PLATFORM_TIMER_INF_TIMEOUT, i + 1,
                "invalid timeout");
  return (Deadline){platform_timer_read_sys(), t};
}
static int expired(Deadline d) {
  timer_data_type now = platform_timer_read_sys();
  return d.limit != PLATFORM_TIMER_INF_TIMEOUT &&
         (now >= d.start
              ? now - d.start
              : PLATFORM_TIMER_SYS_MAX - d.start + 1 + now) >= d.limit;
}
static int accept_socket(lua_State *L) {
  State *l = *handle(L);
  Deadline d = deadline(L, 2);
  if (!l || !l->listening) {
    lua_pushnil(L);
    number(L, 0);
    number(L, INVALID);
    return 3;
  }
  State **h = new_handle(L);
  do {
    elua_lwip_poll();
    if (l->count)
      break;
  } while (!expired(d));
  if (!l->count) {
    lua_pushnil(L);
    number(L, 0);
    number(L, TIMEOUT);
    return 3;
  }
  *h = l->pending[0];
  memmove(l->pending, l->pending + 1, --l->count * sizeof(State *));
  lua_pushinteger(L, (*h)->peer.addr);
  number(L, 0);
  return 3;
}
static int bind_socket(lua_State *L) {
  State *s = *handle(L);
  return number(
      L, s && s->udp
             ? (udp_bind(s->udp, IP_ADDR_ANY, port(L, 2)) == ERR_OK ? 0 : LIMIT)
             : INVALID);
}
static int connect_socket(lua_State *L) {
  State *s = *handle(L);
  ip_addr_t ip = {.addr = luaL_checkinteger(L, 2)};
  u16_t n = port(L, 3);
  Deadline d = deadline(L, 4);
  if (!s || s->listening || s->error || s->connected)
    return number(L, INVALID);
  if (s->udp)
    return number(L, udp_connect(s->udp, &ip, n) == ERR_OK ? 0 : ABORTED);
  if (tcp_connect(s->tcp, &ip, n, connected) != ERR_OK)
    return number(L, ABORTED);
  do {
    elua_lwip_poll();
    if (s->connected || s->error)
      return number(L, s->error);
  } while (!expired(d));
  tcp_abort(s->tcp);
  return number(L, TIMEOUT);
}
static int send_data(lua_State *L, int to) {
  State *s = *handle(L);
  size_t len, sent = 0;
  const char *bytes = luaL_checklstring(L, 2, &len);
  int error = 0;
  if (!s || s->listening || (!s->udp && (to || !s->connected)))
    error = INVALID;
  else if (s->udp) {
    ip_addr_t ip = {.addr = to ? luaL_checkinteger(L, 3) : 0};
    u16_t n = to ? port(L, 4) : 0;
    struct pbuf *b =
        len <= 65507 ? pbuf_alloc(PBUF_TRANSPORT, len, PBUF_RAM) : NULL;
    if (!b)
      error = LIMIT;
    else {
      pbuf_take(b, bytes, len);
      err_t e = to ? udp_sendto(s->udp, b, &ip, n) : udp_send(s->udp, b);
      pbuf_free(b);
      if (e)
        error = ABORTED;
      else
        sent = len;
    }
  } else {
    Deadline d = deadline(L, 3);
    while (sent < len) {
      elua_lwip_poll();
      if (s->error) {
        error = s->error;
        break;
      }
      size_t n = tcp_sndbuf(s->tcp);
      if (n > len - sent)
        n = len - sent;
      err_t e =
          n ? tcp_write(s->tcp, bytes + sent, n, TCP_WRITE_FLAG_COPY) : ERR_MEM;
      if (!e)
        sent += n;
      else if (e != ERR_MEM) {
        error = ABORTED;
        break;
      }
      tcp_output(s->tcp);
      if (sent < len && expired(d)) {
        error = TIMEOUT;
        break;
      }
    }
  }
  lua_pushinteger(L, sent);
  number(L, error);
  return 2;
}
static int send_socket(lua_State *L) { return send_data(L, 0); }
static int send_to(lua_State *L) { return send_data(L, 1); }
static int read_data(lua_State *L, int from) {
  State *s = *handle(L);
  lua_Integer max = luaL_checkinteger(L, 2);
  luaL_argcheck(L, max > 0 && max <= 65535, 2, "invalid size");
  Deadline d = deadline(L, 3);
  if (!s || s->listening || (!s->udp && (from || !s->connected)))
    return failure(L, INVALID);
  do {
    elua_lwip_poll();
    if (s->rx || s->error)
      break;
  } while (!expired(d));
  if (!s->rx)
    return failure(L, s->error ? s->error : TIMEOUT);
  u16_t n = s->rx->tot_len;
  if (n > max)
    n = max;
  char *buf = lua_newuserdata(L, n + 1);
  pbuf_copy_partial(s->rx, buf, n, 0);
  lua_pushlstring(L, buf, n);
  int error = 0;
  if (s->udp) {
    if (n < s->rx->tot_len)
      error = ELUA_NET_ERR_OVERFLOW;
    pbuf_free(s->rx);
    s->rx = NULL;
  } else {
    s->rx = pbuf_free_header(s->rx, n);
    if (s->tcp)
      tcp_recved(s->tcp, n);
  }
  number(L, error);
  if (from) {
    lua_pushinteger(L, s->peer.addr);
    number(L, s->port);
    return 4;
  }
  return 2;
}
static int recv_socket(lua_State *L) { return read_data(L, 0); }
static int recv_from(lua_State *L) { return read_data(L, 1); }
static int tick(lua_State *L) {
  elua_lwip_poll();
  return 0;
}
static int local_ip(lua_State *L) {
  lua_pushinteger(L, netif_default->ip_addr.addr);
  return 1;
}

// A timed out lookup keeps its context until lwIP completes it.
static int resolving;
static ip_addr_t answer;
static void resolved(const char *name, const ip_addr_t *ip, void *arg) {
  answer.addr = ip ? ip->addr : 0;
  resolving = 0;
}
static int lookup(lua_State *L) {
  const char *name = luaL_checkstring(L, 1);
  Deadline d = deadline(L, 2);
  if (resolving)
    return failure(L, LIMIT);
  err_t e = dns_gethostbyname(name, &answer, resolved, NULL);
  if (e == ERR_INPROGRESS)
    resolving = 1;
  else if (e)
    return failure(L, ABORTED);
  while (resolving) {
    elua_lwip_poll();
    if (resolving && expired(d))
      return failure(L, TIMEOUT);
  }
  if (!answer.addr)
    return failure(L, ABORTED);
  lua_pushinteger(L, answer.addr);
  return 1;
}
static int net_packip(lua_State *L) {
  elua_net_ip ip;
  unsigned i;
  lua_Integer temp;

  if (lua_isnumber(L, 1))
    for (i = 0; i < 4; i++) {
      temp = luaL_checkinteger(L, i + 1);
      if (temp < 0 || temp > 255)
        return luaL_error(L, "invalid IP address");
      ip.ipbytes[i] = temp;
    }
  else {
    const char *pip = luaL_checkstring(L, 1);
    int len;
    unsigned octets[4];

    if (sscanf(pip, "%3u.%3u.%3u.%3u%n", octets, octets + 1, octets + 2,
               octets + 3, &len) != 4 ||
        (size_t)len != lua_rawlen(L, 1))
      return luaL_error(L, "invalid IP address");
    for (i = 0; i < 4; i++) {
      if (octets[i] > 255)
        return luaL_error(L, "invalid IP address");
      ip.ipbytes[i] = (u8)octets[i];
    }
  }
  lua_pushinteger(L, ip.ipaddr);
  return 1;
}

// Lua: ip0, ip1, ip2, ip3 = unpackip( iptype, "*n" ), or
//               string_ip = unpackip( iptype, "*s" )
static int net_unpackip(lua_State *L) {
  elua_net_ip ip;
  unsigned i;
  const char *fmt;

  ip.ipaddr = (u32)luaL_checkinteger(L, 1);
  fmt = luaL_checkstring(L, 2);
  if (!strcmp(fmt, "*n")) {
    for (i = 0; i < 4; i++)
      lua_pushinteger(L, ip.ipbytes[i]);
    return 4;
  } else if (!strcmp(fmt, "*s")) {
    lua_pushfstring(L, "%d.%d.%d.%d", (int)ip.ipbytes[0], (int)ip.ipbytes[1],
                    (int)ip.ipbytes[2], (int)ip.ipbytes[3]);
    return 1;
  } else
    return luaL_error(L, "format specifier must be *n or *s");
}
static const luaL_Reg api[] = {{"socket", open_socket},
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
                               {NULL, NULL}};
LUALIB_API int luaopen_net(lua_State *L) {
  luaL_newmetatable(L, META);
  lua_pushcfunction(L, close_socket);
  lua_setfield(L, -2, "__gc");
  lua_pop(L, 1);
  luaL_newlib(L, api);
#define FIELD(k, v)                                                            \
  lua_pushinteger(L, v);                                                       \
  lua_setfield(L, -2, #k)
  FIELD(SOCK_STREAM, 0);
  FIELD(SOCK_DGRAM, 1);
  FIELD(ERR_OK, 0);
  FIELD(ERR_CLOSED, CLOSED);
  FIELD(ERR_ABORTED, ABORTED);
  FIELD(ERR_TIMEOUT, TIMEOUT);
  FIELD(ERR_LIMIT_EXCEEDED, LIMIT);
  FIELD(ERR_INVALID_SOCKET, INVALID);
  FIELD(ERR_OVERFLOW, ELUA_NET_ERR_OVERFLOW);
  FIELD(NO_TIMEOUT, 0);
  FIELD(INF_TIMEOUT, PLATFORM_TIMER_INF_TIMEOUT);
  return 1;
}
void elua_net_cleanup(void) {}
#endif
