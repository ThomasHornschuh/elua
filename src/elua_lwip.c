// Cooperative IPv4 socket implementation. No callback enters Lua.
#include "platform_conf.h"
#ifdef BUILD_LWIP

#include "elua_lwip.h"
#include "platform.h"
#include "lwip/altcp.h"
#include "lwip/dns.h"
#include "lwip/udp.h"
#include <string.h>

#define SOCKET_COUNT 24
#define ACCEPT_DEPTH 4

// Pending accepts own a slot before Lua obtains a handle.
struct elua_lwip_socket
{
  struct altcp_pcb *tcp;
  struct udp_pcb *udp;
  EluaSocket *pending[ACCEPT_DEPTH];
  int used;
  int listening;
  int connected;
  int error;
  unsigned count;
  struct pbuf *rx;
  ip_addr_t peer;
  u16_t port;
};

static EluaSocket slots[SOCKET_COUNT];

static EluaSocket *allocate_socket(void)
{
  for (int i = 0; i < SOCKET_COUNT; i++)
  {
    if (!slots[i].used)
    {
      slots[i] = (EluaSocket){.used = 1};
      return &slots[i];
    }
  }
  return NULL;
}

void elua_lwip_close(EluaSocket *socket)
{
  if (!socket)
  {
    return;
  }

  // Pending connections still belong to this listener.
  while (socket->count)
  {
    elua_lwip_close(socket->pending[--socket->count]);
  }
  if (socket->rx)
  {
    pbuf_free(socket->rx);
  }

  if (socket->udp)
  {
    udp_remove(socket->udp);
  }
  if (socket->tcp)
  {
    struct altcp_pcb *pcb = socket->tcp;
    // Detach callbacks before releasing a slot that another socket may reuse.
    altcp_arg(pcb, NULL);
    if (socket->listening)
    {
      altcp_accept(pcb, NULL);
    }
    else
    {
      altcp_recv(pcb, NULL);
      altcp_err(pcb, NULL);
    }
    if (altcp_close(pcb) != ERR_OK)
    {
      altcp_abort(pcb);
    }
  }
  *socket = (EluaSocket){0};
}

// lwIP has already destroyed the PCB.
static void on_tcp_error(void *arg, err_t status)
{
  EluaSocket *socket = arg;
  socket->tcp = NULL;
  socket->error = ELUA_NET_ERR_ABORTED;
}

static err_t on_receive(void *arg, struct altcp_pcb *pcb, struct pbuf *packet, err_t status)
{
  EluaSocket *socket = arg;
  if (!packet)
  {
    socket->error = ELUA_NET_ERR_CLOSED;
  }
  else if (socket->rx)
  {
    pbuf_cat(socket->rx, packet);
  }
  else
  {
    socket->rx = packet;
  }
  return ERR_OK;
}

static void attach_tcp(EluaSocket *socket, struct altcp_pcb *pcb)
{
  socket->tcp = pcb;
  altcp_arg(pcb, socket);
  altcp_err(pcb, on_tcp_error);
  altcp_recv(pcb, on_receive);
}

static err_t on_connect(void *arg, struct altcp_pcb *pcb, err_t status)
{
  ((EluaSocket *)arg)->connected = 1;
  return ERR_OK;
}

static err_t on_accept(void *arg, struct altcp_pcb *pcb, err_t status)
{
  EluaSocket *listener = arg;
  if (!pcb || status != ERR_OK || listener->count == ACCEPT_DEPTH)
  {
    return ERR_MEM;
  }
  EluaSocket *socket = allocate_socket();
  if (!socket)
  {
    return ERR_MEM;
  }
  attach_tcp(socket, pcb);
  socket->connected = 1;
  socket->peer = *altcp_get_ip(pcb, 0);
  listener->pending[listener->count++] = socket;
  return ERR_OK;
}

static void on_datagram(void *arg, struct udp_pcb *pcb, struct pbuf *packet,
                        const ip_addr_t *ip, u16_t port)
{
  EluaSocket *socket = arg;
  if (socket->rx)
  {
    pbuf_free(packet);
    return;
  }
  socket->rx = packet;
  socket->peer = *ip;
  socket->port = port;
}

typedef struct
{
  timer_data_type start, limit;
} Deadline;

static int expired(Deadline d)
{
  timer_data_type now = platform_timer_read_sys();
  timer_data_type elapsed =
      now >= d.start ? now - d.start : PLATFORM_TIMER_SYS_MAX - d.start + 1 + now;
  return d.limit != PLATFORM_TIMER_INF_TIMEOUT && elapsed >= d.limit;
}

// TCP and UDP creation. A NULL allocator selects plain TCP in ALTCP.
EluaSocket *elua_lwip_open(int type)
{
  EluaSocket *socket = allocate_socket();
  if (!socket)
  {
    return NULL;
  }

  if (type == ELUA_NET_SOCK_DGRAM)
  {
    socket->udp = udp_new();
    if (socket->udp)
    {
      udp_recv(socket->udp, on_datagram, socket);
      return socket;
    }
  }
  else if (type == ELUA_NET_SOCK_STREAM)
  {
    struct altcp_pcb *pcb = altcp_new(NULL);
    if (pcb)
    {
      attach_tcp(socket, pcb);
      return socket;
    }
  }

  elua_lwip_close(socket);
  return NULL;
}

EluaSocket *elua_lwip_listen(uint16_t port)
{
  EluaSocket *listener = allocate_socket();
  if (!listener)
  {
    return NULL;
  }

  struct altcp_pcb *pcb = altcp_new(NULL);
  if (pcb && altcp_bind(pcb, IP_ADDR_ANY, port) == ERR_OK)
  {
    listener->tcp = altcp_listen(pcb);
  }

  if (!listener->tcp)
  {
    if (pcb)
    {
      altcp_close(pcb);
    }
    elua_lwip_close(listener);
    return NULL;
  }

  listener->listening = 1;
  altcp_arg(listener->tcp, listener);
  altcp_accept(listener->tcp, on_accept);
  return listener;
}

int elua_lwip_accept(EluaSocket *listener, uint64_t timeout, EluaSocket **client,
                     uint32_t *peer)
{
  *client = NULL;
  *peer = 0;
  if (!listener || !listener->listening)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  Deadline wait = {platform_timer_read_sys(), timeout};
  do
  {
    elua_lwip_poll();
    if (listener->count)
    {
      break;
    }
  } while (!expired(wait));

  if (!listener->count)
  {
    return ELUA_NET_ERR_TIMEDOUT;
  }

  *client = listener->pending[0];
  *peer = (*client)->peer.addr;
  listener->count--;
  memmove(listener->pending, listener->pending + 1, listener->count * sizeof(EluaSocket *));
  return ELUA_NET_ERR_OK;
}

int elua_lwip_bind(EluaSocket *socket, uint16_t port)
{
  if (!socket || !socket->udp)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }
  return udp_bind(socket->udp, IP_ADDR_ANY, port) == ERR_OK ? ELUA_NET_ERR_OK
                                                            : ELUA_NET_ERR_LIMIT_EXCEEDED;
}

int elua_lwip_connect(EluaSocket *socket, EluaEndpoint peer, uint64_t timeout)
{
  if (!socket || socket->listening || socket->error || socket->connected)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  ip_addr_t address = {.addr = peer.ip};
  if (socket->udp)
  {
    return udp_connect(socket->udp, &address, peer.port) == ERR_OK ? ELUA_NET_ERR_OK
                                                                   : ELUA_NET_ERR_ABORTED;
  }

  Deadline wait = {platform_timer_read_sys(), timeout};
  if (altcp_connect(socket->tcp, &address, peer.port, on_connect) != ERR_OK)
  {
    return ELUA_NET_ERR_ABORTED;
  }

  do
  {
    elua_lwip_poll();
    if (socket->connected || socket->error)
    {
      return socket->error;
    }
  } while (!expired(wait));

  // Abort runs the error callback, which invalidates the PCB.
  altcp_abort(socket->tcp);
  return ELUA_NET_ERR_TIMEDOUT;
}

// Sending: UDP transfers one datagram, TCP can report a partial write.
static int send_datagram(EluaSocket *socket, const void *data, size_t length,
                         const EluaEndpoint *peer)
{
  if (length > 65507)
  {
    return ELUA_NET_ERR_LIMIT_EXCEEDED;
  }
  struct pbuf *packet = pbuf_alloc(PBUF_TRANSPORT, length, PBUF_RAM);
  if (!packet)
  {
    return ELUA_NET_ERR_LIMIT_EXCEEDED;
  }

  err_t status = pbuf_take(packet, data, length);
  if (status == ERR_OK)
  {
    if (peer)
    {
      ip_addr_t address = {.addr = peer->ip};
      status = udp_sendto(socket->udp, packet, &address, peer->port);
    }
    else
    {
      status = udp_send(socket->udp, packet);
    }
  }

  pbuf_free(packet);
  return status == ERR_OK ? ELUA_NET_ERR_OK : ELUA_NET_ERR_ABORTED;
}

int elua_lwip_send(EluaSocket *socket, const void *data, size_t length,
                   const EluaEndpoint *peer, uint64_t timeout, size_t *sent)
{
  *sent = 0;
  if (!socket || socket->listening)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  if (socket->udp)
  {
    int status = send_datagram(socket, data, length, peer);
    if (status == ELUA_NET_ERR_OK)
    {
      *sent = length;
    }
    return status;
  }

  if (peer || !socket->connected)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  const char *bytes = data;
  Deadline wait = {platform_timer_read_sys(), timeout};
  while (*sent < length)
  {
    elua_lwip_poll();
    if (socket->error)
    {
      return socket->error;
    }

    size_t chunk = altcp_sndbuf(socket->tcp);
    if (chunk > length - *sent)
    {
      chunk = length - *sent;
    }
    if (chunk)
    {
      err_t status = altcp_write(socket->tcp, bytes + *sent, chunk, TCP_WRITE_FLAG_COPY);
      if (status == ERR_OK)
      {
        *sent += chunk;
      }
      else if (status != ERR_MEM)
      {
        return ELUA_NET_ERR_ABORTED;
      }
    }

    // ERR_MEM is transient. Flush outstanding data before retrying.
    altcp_output(socket->tcp);
    if (*sent < length && expired(wait))
    {
      return ELUA_NET_ERR_TIMEDOUT;
    }
  }
  return ELUA_NET_ERR_OK;
}

// Receiving: wait for data before asking the caller to allocate a buffer.
int elua_lwip_wait_rx(EluaSocket *socket, int datagram_only, uint64_t timeout,
                      uint16_t *available)
{
  if (!socket || socket->listening)
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }
  if (!socket->udp && (datagram_only || !socket->connected))
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  Deadline wait = {platform_timer_read_sys(), timeout};
  do
  {
    elua_lwip_poll();
    if (socket->rx || socket->error)
    {
      break;
    }
  } while (!expired(wait));

  // Deliver buffered data before reporting a peer FIN or reset.
  if (!socket->rx)
  {
    return socket->error ? socket->error : ELUA_NET_ERR_TIMEDOUT;
  }

  *available = socket->rx->tot_len;
  return ELUA_NET_ERR_OK;
}

int elua_lwip_recv(EluaSocket *socket, void *data, uint16_t capacity, EluaEndpoint *peer,
                   uint16_t *received)
{
  if (!socket || !socket->rx || (peer && !socket->udp))
  {
    return ELUA_NET_ERR_INVALID_SOCKET;
  }

  uint16_t available = socket->rx->tot_len;
  uint16_t count = available < capacity ? available : capacity;
  *received = pbuf_copy_partial(socket->rx, data, count, 0);

  if (socket->udp)
  {
    if (peer)
    {
      *peer = (EluaEndpoint){socket->peer.addr, socket->port};
    }
    pbuf_free(socket->rx);
    socket->rx = NULL;
    return count < available ? ELUA_NET_ERR_OVERFLOW : ELUA_NET_ERR_OK;
  }

  // Reopen the receive window only for bytes consumed by the application.
  socket->rx = pbuf_free_header(socket->rx, *received);
  if (socket->tcp)
  {
    altcp_recved(socket->tcp, *received);
  }
  return ELUA_NET_ERR_OK;
}

uint32_t elua_lwip_local_ip(void)
{
  return netif_default->ip_addr.addr;
}

// A timed out lookup keeps its context until lwIP completes it.
static int resolving;
static ip_addr_t answer;

static void resolved(const char *name, const ip_addr_t *ip, void *arg)
{
  answer.addr = ip ? ip->addr : 0;
  resolving = 0;
}

int elua_lwip_lookup(const char *name, uint64_t timeout, uint32_t *address)
{
  Deadline wait = {platform_timer_read_sys(), timeout};
  if (resolving)
  {
    return ELUA_NET_ERR_LIMIT_EXCEEDED;
  }

  err_t status = dns_gethostbyname(name, &answer, resolved, NULL);
  if (status == ERR_INPROGRESS)
  {
    resolving = 1;
  }
  else if (status != ERR_OK)
  {
    return ELUA_NET_ERR_ABORTED;
  }

  while (resolving)
  {
    elua_lwip_poll();
    if (resolving && expired(wait))
    {
      return ELUA_NET_ERR_TIMEDOUT;
    }
  }

  if (!answer.addr)
  {
    return ELUA_NET_ERR_ABORTED;
  }
  *address = answer.addr;
  return ELUA_NET_ERR_OK;
}
#endif
