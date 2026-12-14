#include "platform_conf.h"
#ifdef ELUA_PICOTCP_NG

#include "elua_net.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#endif
#include "elua_picotcp_device.h"
#include "pico_ipv4.h"
#include "pico_socket.h"
#ifdef BUILD_TFTP
#include "pico_tftp.h"
#endif
#ifdef BUILD_DHCPC
#include "pico_dhcp_client.h"
#endif
#ifdef BUILD_DNS
#include "pico_dns_client.h"
#endif
#include "pico_stack.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(ELUA_SIMULATOR)
#include <time.h>
#endif

#define MAX_PENDING 8
#define READ_BUFFER_SIZE 1460

#if ELUA_PICOTCP_LOG
#define pico_boot_log(...) fprintf(stdout, __VA_ARGS__)
#else
#define pico_boot_log(...) do { } while(0)
#endif

typedef struct {
  int accept_request;
  struct pico_socket *sock;
  struct pico_ip4 remote;
} pending_accept_t;

static struct pico_stack *pico_stack;
static struct pico_device *pico_device;
static struct pico_device *loopback_device;
static struct pico_ip4 local_address;
static pending_accept_t pending_accepts[MAX_PENDING];
static t_socketcallback socket_callback;
static int tick_semaphore;
static int last_error = ELUA_NET_ERR_OK;
#ifdef BUILD_DHCPC
static int dhcp_state = ELUA_DHCP_UNCONFIGURED;
static uint32_t dhcp_uid;
#endif
#if !defined(ELUA_SIMULATOR)
/* PicoTCP-NG's generic GCC architecture consumes this monotonic millisecond
 * clock.  The platform system timer reports microseconds. */
volatile unsigned int pico_ms_tick;
#endif
static uintptr_t last_closed_socket;
static int last_closed_socket_bound;

/* PicoTCP-NG requires the embedding application to supply TCP sequence
 * randomness.  Keep this independent of the Linux TAP backend so a future
 * hardware device adapter can use the same stack wrapper. */
uint32_t pico_rand(void)
{
  static uint32_t state;

  if( state == 0 )
    state = (uint32_t)platform_timer_read_sys() ^
            (uint32_t)(uintptr_t)&state ^ 0x6d2b79f5u;
  state = state * 1664525u + 1013904223u;
  return state;
}

static int find_pending_accept(uint16_t port)
{
  int i;
  for( i = 0; i < MAX_PENDING; ++i )
    if( pending_accepts[i].accept_request &&
        pending_accepts[i].sock->local_port == short_be(port) )
      return i;
  return -1;
}

static void socket_event(uint16_t events, struct pico_socket *sock)
{
  if( events & PICO_SOCK_EV_CONN )
  {
    int i;
    for( i = 0; i < MAX_PENDING; ++i )
    {
      if( !pending_accepts[i].accept_request )
      {
        uint16_t port;
        struct pico_socket *accepted =
          pico_socket_accept(sock, &pending_accepts[i].remote, &port);
        if( accepted )
        {
          pending_accepts[i].sock = accepted;
          pending_accepts[i].accept_request = 1;
          if( socket_callback )
            socket_callback(ELUA_NET_CONNECT, (uintptr_t)sock);
        }
        return;
      }
    }
    fprintf(stderr, "PicoTCP-NG: incoming connection dropped (accept queue full)\n");
  }
  if( !socket_callback )
    return;
  if( events & PICO_SOCK_EV_RD )
    socket_callback(ELUA_NET_READ, (uintptr_t)sock);
  if( events & PICO_SOCK_EV_WR )
    socket_callback(ELUA_NET_WRITE, (uintptr_t)sock);
  if( events & PICO_SOCK_EV_FIN )
    socket_callback(ELUA_NET_FIN, (uintptr_t)sock);
  if( events & PICO_SOCK_EV_ERR )
    socket_callback(ELUA_NET_EVENT_ERR, (uintptr_t)sock);
  if( events & PICO_SOCK_EV_CLOSE )
  {
    pico_socket_shutdown(sock, PICO_SHUT_WR);
    socket_callback(ELUA_NET_CLOSE, (uintptr_t)sock);
  }
}

static void wait_for_stack(void)
{
  elua_pico_tick();
#if defined(ELUA_SIMULATOR)
  {
    struct timespec delay = { 0, 1000000 };
    nanosleep(&delay, NULL);
  }
#endif
}

static int map_socket_option(int option)
{
  switch( option )
  {
    case PICO_TCP_NODELAY:
      return PICO_SOCKET_OPT_TCPNODELAY;
    case PICO_SOCKET_OPT_KEEPIDLE:
    case PICO_SOCKET_OPT_KEEPINTVL:
    case PICO_SOCKET_OPT_RCVBUF:
    case PICO_SOCKET_OPT_SNDBUF:
      return option;
    default:
      return -1;
  }
}

static void deinit_stack(void)
{
  heap_pico_timer_ref *timers;
  int i;

  if( !pico_stack )
    return;
  timers = pico_stack->Timers;
  pico_stack_deinit(pico_stack);
  if( timers )
  {
    for( i = 0; i < MAX_BLOCK_COUNT; ++i )
      if( timers->top[i] )
        PICO_FREE(timers->top[i]);
    PICO_FREE(timers);
  }
  PICO_FREE(pico_stack);
  pico_stack = NULL;
}

static int parse_ipv4(const char *text, struct pico_ip4 *address)
{
  uint32_t parsed;

  if( !text || !*text || pico_string_to_ipv4(text, &parsed) < 0 )
    return 0;
  address->addr = parsed;
  return 1;
}

#ifdef BUILD_DHCPC
static void dhcp_callback(void *cookie, int code)
{
  if( code != PICO_DHCP_SUCCESS )
  {
    dhcp_state = ELUA_DCHP_FAILURE;
    fprintf(stderr, "PicoTCP-NG: DHCP negotiation failed; retry continues in background\n");
    return;
  }
  local_address = pico_dhcp_get_address(cookie);
  dhcp_state = ELUA_DHCP_SUCCESS;
#ifdef BUILD_DNS
  {
    struct pico_ip4 server = pico_dhcp_get_nameserver(cookie, 0);
    if( server.addr )
      pico_dns_client_nameserver(pico_stack, &server, PICO_DNS_NS_ADD);
  }
#endif
  pico_boot_log("PicoTCP-NG: DHCP lease installed\n");
}
#endif

int elua_pico_init(void)
{
  struct pico_ip4 platform_address = { 0 };

  pico_boot_log("PicoTCP-NG: booting stack\n");
  if( pico_stack_init(&pico_stack) != 0 || !pico_stack )
  {
    fprintf(stderr, "PicoTCP-NG: stack initialization failed\n");
    if( pico_stack )
      PICO_FREE(pico_stack);
    pico_stack = NULL;
    return -1;
  }

  if( elua_pico_loopback_init(pico_stack, &loopback_device, &local_address) != 0 )
    goto fail;
#if ELUA_PICOTCP_ETHERNET
  if( elua_pico_ethernet_device_init(pico_stack, &pico_device, &platform_address) != 0 )
    goto fail;
#else
  if( elua_pico_platform_device_init(pico_stack, &pico_device, &platform_address) != 0 )
    goto fail;
#endif

  /* A physical interface takes precedence when it is configured.  This keeps
   * net.local_ip() deterministic while retaining a usable loopback fallback. */
  if( pico_device )
  {
    local_address = platform_address;
#ifdef BUILD_DHCPC
    if( pico_dhcp_initiate_negotiation(pico_device, dhcp_callback, &dhcp_uid) != 0 )
    {
      dhcp_state = ELUA_DCHP_FAILURE;
      fprintf(stderr, "PicoTCP-NG: unable to start DHCP; retry requires restart\n");
    }
#endif
#ifdef BUILD_DNS
    pico_dns_client_init(pico_stack);
#endif
  }
  if( !loopback_device && !pico_device )
  {
    fprintf(stderr, "PicoTCP-NG: board configuration enables no network device\n");
    goto fail;
  }
  return 0;

fail:
#if !ELUA_PICOTCP_ETHERNET
  elua_pico_platform_device_shutdown();
#endif
  deinit_stack();
  pico_device = NULL;
  loopback_device = NULL;
  return -1;
}

void elua_pico_shutdown(void)
{
  /* The simulator terminates immediately after this call.  PicoTCP-NG's
   * stack teardown can invoke device/socket callbacks after the Lua state has
   * gone away, so only release the host device here and let process exit
   * reclaim the stack.  A reusable hardware lifecycle needs its own ordered
   * shutdown path. */
#if !ELUA_PICOTCP_ETHERNET
  elua_pico_platform_device_shutdown();
#endif
  pico_device = NULL;
}

void elua_pico_tick(void)
{
  if( pico_stack && !tick_semaphore )
  {
#if !defined(ELUA_SIMULATOR)
    pico_ms_tick = (unsigned int)(platform_timer_read_sys() / 1000u);
#endif
    ++tick_semaphore;
    pico_stack_tick(pico_stack);
#ifdef ELUA_MANAGEMENT_AGENT
    elua_agent_tick();
#endif
    --tick_semaphore;
  }
}

void elua_pico_unwind(void)
{
  tick_semaphore = 0;
}

struct pico_stack *elua_pico_get_stack(void)
{
  return pico_stack;
}

int elua_pico_tftp_listen(void (*callback)(union pico_address *address,
                                           uint16_t port, uint16_t opcode,
                                           char *filename, int32_t length))
{
#if defined(BUILD_TFTP)
  if( !pico_stack || !callback )
    return -1;
  return pico_tftp_listen(pico_stack, PICO_PROTO_IPV4, callback);
#else
  (void)callback;
  return -1;
#endif
}

void elua_pico_setdebug(bool enabled)
{
  (void)enabled;
}

int elua_pico_setdebug_output(const char *filename)
{
  (void)filename;
  return filename ? ENOTSUP : 0;
}

void elua_pico_set_socketcallback(t_socketcallback callback)
{
  socket_callback = callback;
}

uintptr_t elua_pico_getsocketoption(uintptr_t socket, int option)
{
  uintptr_t value = 0;
  int mapped_option = map_socket_option(option);
  return mapped_option >= 0 &&
         pico_socket_getoption((struct pico_socket *)socket, mapped_option, &value) == 0 ?
         value : (uintptr_t)-1;
}

int elua_pico_setsocketoption(uintptr_t socket, int option, int value)
{
  uintptr_t option_value = (uintptr_t)value;
  int mapped_option = map_socket_option(option);
  return mapped_option >= 0 ?
         pico_socket_setoption((struct pico_socket *)socket, mapped_option, &option_value) : -1;
}

uint32_t elua_pico_timer_add(uint64_t expire,
                             void (*timer)(uint64_t, void *), void *arg)
{
  return pico_stack ? pico_timer_add(pico_stack, expire, timer, arg) : 0;
}

void elua_pico_timer_cancel(uint32_t id)
{
  if( pico_stack )
    pico_timer_cancel(pico_stack, id);
}

#ifdef BUILD_DNS
static void dns_complete(dns_result_t *result)
{
  result->success = true; /* Completion; ipaddr remains zero on lookup failure. */
  if( result->cb )
    result->cb(result);
}

static void dns_numeric_callback(uint64_t time, void *argument)
{
  (void)time;
  dns_complete((dns_result_t *)argument);
}

static void dns_callback(char *text_address, void *argument)
{
  dns_result_t *result = (dns_result_t *)argument;

  if( text_address )
  {
    struct pico_ip4 address;
    if( parse_ipv4(text_address, &address) )
      result->ipaddr = address.addr;
  }
  dns_complete(result);
}
#endif

dns_result_t *elua_net_lookup_async(const char *hostname, t_dnscallback callback)
{
#ifdef BUILD_DNS
  dns_result_t *result;
  struct pico_ip4 numeric;

  if( !hostname || !pico_stack )
    return NULL;
  result = malloc(sizeof(*result));
  if( !result )
    return NULL;
  result->ipaddr = 0;
  result->success = false;
  result->cb = callback;
  if( parse_ipv4(hostname, &numeric) )
  {
    result->ipaddr = numeric.addr;
    if( !callback )
    {
      result->success = true;
      return result;
    }
    if( pico_timer_add(pico_stack, 0, dns_numeric_callback, result) != 0 )
      return result;
    free(result);
    return NULL;
  }
  if( pico_dns_client_getaddr(pico_stack, hostname, dns_callback, result) == 0 )
    return result;
  free(result);
#else
  (void)hostname;
  (void)callback;
#endif
  return NULL;
}

int elua_pico_change_nameserver(elua_net_ip address, uint8_t flag)
{
#ifdef BUILD_DNS
  struct pico_ip4 server;
  if( !pico_stack )
    return -1;
  server.addr = address.ipaddr;
  return pico_dns_client_nameserver(pico_stack, &server,
                                    flag ? PICO_DNS_NS_ADD : PICO_DNS_NS_DEL);
#else
  (void)address;
  (void)flag;
  return -1;
#endif
}

elua_net_ip elua_net_get_localip(void)
{
  elua_net_ip address;
  address.ipaddr = local_address.addr;
  return address;
}

int elua_pico_isbound(uintptr_t socket)
{
  return socket != 0 && socket == last_closed_socket && last_closed_socket_bound;
}

int elua_net_dhcp_state(void)
{
#ifdef BUILD_DHCPC
  return dhcp_state;
#else
  return ELUA_DCHP_DISABLED;
#endif
}

elua_net_socket_t elua_net_socket(int type)
{
  struct pico_socket *sock;
  if( !pico_stack )
    return 0;
  sock = pico_socket_open(pico_stack, PICO_PROTO_IPV4,
                          type == ELUA_NET_SOCK_STREAM ? PICO_PROTO_TCP : PICO_PROTO_UDP,
                          socket_event);
  return (uintptr_t)sock;
}

int elua_net_close(elua_net_socket_t socket)
{
  struct pico_socket *sock = (struct pico_socket *)socket;
  int result;
  if( !sock )
    return ELUA_NET_ERR_INVALID_SOCKET;
  last_closed_socket = socket;
  last_closed_socket_bound = (sock->state & PICO_SOCKET_STATE_BOUND) != 0;
  result = pico_socket_close(sock);
  return result == 0 ? ELUA_NET_ERR_OK : ELUA_NET_ERR_INVALID_SOCKET;
}

elua_net_size elua_net_recvbuf(elua_net_socket_t socket, luaL_Buffer *buffer,
                               elua_net_size maxsize, s16 readto,
                               unsigned timer_id, timer_data_type timeout)
{
  timer_data_type started = timeout ? platform_timer_start(timer_id) : 0;
  struct pico_socket *sock = (struct pico_socket *)socket;
  elua_net_size received = 0;
  bool callback_mode = tick_semaphore != 0;
  char data[READ_BUFFER_SIZE];

  (void)readto;
  if( !sock )
    return 0;
  if( maxsize == 0 )
  {
    last_error = ELUA_NET_ERR_OK;
    return 0;
  }
  do
  {
    int len = pico_socket_read(sock, data,
                               (int)((maxsize - received) < sizeof(data) ?
                                     maxsize - received : sizeof(data)));
    if( len > 0 )
    {
      luaL_addlstring(buffer, data, (size_t)len);
      received += (elua_net_size)len;
    }
    else if( len < 0 )
    {
      last_error = ELUA_NET_ERR_ABORTED;
      return (elua_net_size)-1;
    }
    if( received || callback_mode )
    {
      last_error = ELUA_NET_ERR_OK;
      return received;
    }
    if( timeout == 0 ||
        (timeout != PLATFORM_TIMER_INF_TIMEOUT &&
         platform_timer_get_diff_crt(timer_id, started) >= timeout) )
    {
      last_error = ELUA_NET_ERR_WAIT_TIMEDOUT;
      return (elua_net_size)-1;
    }
    wait_for_stack();
  } while( received < maxsize );
  last_error = ELUA_NET_ERR_OK;
  return received;
}

elua_net_size elua_net_recv(elua_net_socket_t socket, void *buffer, elua_net_size maxsize,
                            s16 readto, unsigned timer_id, timer_data_type timeout)
{
  timer_data_type started = timeout ? platform_timer_start(timer_id) : 0;
  struct pico_socket *sock = (struct pico_socket *)socket;
  elua_net_size received = 0;
  bool callback_mode = tick_semaphore != 0;

  (void)readto;
  if( !sock )
    return 0;
  if( maxsize == 0 )
  {
    last_error = ELUA_NET_ERR_OK;
    return 0;
  }
  do
  {
    int len = pico_socket_read(sock, (char *)buffer + received,
                               (int)(maxsize - received));
    if( len > 0 )
    {
      received += (elua_net_size)len;
      last_error = ELUA_NET_ERR_OK;
      return received;
    }
    if( len < 0 )
    {
      last_error = ELUA_NET_ERR_ABORTED;
      return (elua_net_size)-1;
    }
    if( callback_mode )
    {
      last_error = ELUA_NET_ERR_OK;
      return 0;
    }
    if( timeout == 0 ||
        (timeout != PLATFORM_TIMER_INF_TIMEOUT &&
         platform_timer_get_diff_crt(timer_id, started) >= timeout) )
    {
      last_error = ELUA_NET_ERR_WAIT_TIMEDOUT;
      return (elua_net_size)-1;
    }
    wait_for_stack();
  } while( received < maxsize );
  last_error = ELUA_NET_ERR_OK;
  return received;
}

elua_net_size elua_net_send(elua_net_socket_t socket, const void *buffer, elua_net_size len)
{
  int result = pico_socket_write((struct pico_socket *)socket,
                                 buffer, (int)len);
  last_error = result < 0 ? ELUA_NET_ERR_ABORTED : ELUA_NET_ERR_OK;
  return result < 0 ? (elua_net_size)-1 : (elua_net_size)result;
}

elua_net_socket_t elua_accept(u16 port, unsigned timer_id, timer_data_type timeout,
                elua_net_ip *remote_ip)
{
  timer_data_type started = timeout ? platform_timer_start(timer_id) : 0;
  bool callback_mode = tick_semaphore != 0;
  int pending;

  do
  {
    pending = find_pending_accept(port);
    if( pending >= 0 )
    {
      remote_ip->ipaddr = pending_accepts[pending].remote.addr;
      pending_accepts[pending].accept_request = 0;
      last_error = ELUA_NET_ERR_OK;
      return (uintptr_t)pending_accepts[pending].sock;
    }
    if( callback_mode || timeout == 0 ||
        (timeout != PLATFORM_TIMER_INF_TIMEOUT &&
         platform_timer_get_diff_crt(timer_id, started) >= timeout) )
    {
      remote_ip->ipaddr = 0;
      last_error = ELUA_NET_ERR_WAIT_TIMEDOUT;
      return 0;
    }
    wait_for_stack();
  } while( 1 );
}

int elua_net_connect(elua_net_socket_t socket, elua_net_ip address, u16 port)
{
  int result = pico_socket_connect((struct pico_socket *)socket,
                                   &address.ipaddr, short_be(port));
  last_error = result < 0 ? ELUA_NET_ERR_ABORTED : ELUA_NET_ERR_OK;
  return result;
}

elua_net_ip elua_net_lookup(const char *hostname)
{
  elua_net_ip address = { 0 };
  struct pico_ip4 parsed;

  if( parse_ipv4(hostname, &parsed) )
  {
    address.ipaddr = parsed.addr;
    return address;
  }
#ifdef BUILD_DNS
  {
    dns_result_t *result = elua_net_lookup_async(hostname, NULL);
    uint64_t started = platform_timer_read_sys();
    if( !result )
      return address;
    while( !result->success &&
           platform_timer_read_sys() - started <
             (uint64_t)PICOTCP_DHCP_TIMEOUT * 1000u )
      wait_for_stack();
    if( result->success )
      address.ipaddr = result->ipaddr;
    free(result);
  }
#endif
  return address;
}

int elua_listen(u16 port, BOOL listen)
{
  struct pico_socket *sock;
  struct pico_ip4 any = { 0 };
  uint16_t port_be = short_be(port);

  if( !listen || !port || !pico_stack )
    return -1;
  sock = pico_socket_open(pico_stack, PICO_PROTO_IPV4, PICO_PROTO_TCP, socket_event);
  if( !sock )
    return 0;
  if( pico_socket_bind(sock, &any, &port_be) != 0 ||
      pico_socket_listen(sock, MAX_PENDING) != 0 )
  {
    pico_socket_close(sock);
    return 0;
  }
  return (uintptr_t)sock;
}

int elua_net_get_last_err(elua_net_socket_t socket)
{
  (void)socket;
  return last_error;
}

int elua_net_get_telnet_socket(void)
{
  return 0;
}

#endif
