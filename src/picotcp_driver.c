#include "platform_conf.h"

/* Generic PicoTCP-NG Ethernet device.  It deliberately knows only eLua's
 * platform_eth_* contract and the eLua interrupt API; MAC-specific drivers
 * remain completely stack agnostic. */
#if defined(ELUA_PICOTCP_NG) && defined(ELUA_PLATFORM_BONFIRE)

#include "elua_picotcp_device.h"
#include "platform.h"
#include "pico_device.h"
#include "pico_stack.h"

#include <string.h>

#define ELUA_PICOTCP_FRAME_MAX 1524u

typedef u8 eth_frame_t[ELUA_PICOTCP_FRAME_MAX];

#ifdef PICOTCP_BUFFERED
static eth_frame_t rx_frames[PIOCTCP_NUMBUFFERS];
static u32 rx_lengths[PIOCTCP_NUMBUFFERS];
static unsigned int rx_write;
static unsigned int rx_read;
static elua_int_c_handler previous_rx_handler;
/* Lua's net.get_driver_stats() exposes these legacy generic-driver counters. */
u64 net_fifo_overflow;
u64 net_total_packets;

#define rx_empty() (rx_write == rx_read)
#define rx_full() (((rx_write + 1u) % PIOCTCP_NUMBUFFERS) == rx_read)
#define rx_advance(index) ((index) = ((index) + 1u) % PIOCTCP_NUMBUFFERS)

/* Invoked by eLua's INT_ETHERNET_RECV dispatch.  The platform IRQ handler
 * acknowledges the hardware and publishes the eLua interrupt; this handler
 * only copies frames into the generic stack-side queue. */
static void ethernet_rx_interrupt(elua_int_resnum resnum)
{
  u32 length;

  while( !rx_full() )
  {
    length = platform_eth_get_packet_nb(rx_frames[rx_write], ELUA_PICOTCP_FRAME_MAX);
    if( length == 0 )
      break;
    if( length <= ELUA_PICOTCP_FRAME_MAX )
    {
      ++net_total_packets;
      rx_lengths[rx_write] = length;
      rx_advance(rx_write);
    }
  }
  if( rx_full() )
  {
    if( platform_eth_get_packet_nb(NULL, 0) != 0 )
    {
      ++net_total_packets;
      ++net_fifo_overflow;
    }
  }
  if( previous_rx_handler )
    previous_rx_handler(resnum);
}
#endif

static int ethernet_send(struct pico_device *device, void *buffer, int length)
{
  (void)device;
  if( length < 0 || (unsigned int)length > ELUA_PICOTCP_FRAME_MAX )
    return -1;
  platform_eth_send_packet(buffer, (u32)length);
  return length;
}

static int ethernet_poll(struct pico_device *device, int score)
{
#ifdef PICOTCP_BUFFERED
  int previous_state = platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0,
                                                   PLATFORM_CPU_DISABLE);
  while( score > 0 && !rx_empty() )
  {
    /* PicoTCP can cause callbacks, so do not hold the eLua interrupt lock. */
    platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0, previous_state);
    pico_stack_recv(device, rx_frames[rx_read], rx_lengths[rx_read]);
    previous_state = platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0,
                                                 PLATFORM_CPU_DISABLE);
    rx_advance(rx_read);
    --score;
  }
  platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0, previous_state);
#else
  while( score > 0 )
  {
    eth_frame_t frame;
    u32 length = platform_eth_get_packet_nb(frame, sizeof(frame));
    if( length == 0 )
      break;
    if( length <= sizeof(frame) )
    {
      pico_stack_recv(device, frame, length);
      --score;
    }
  }
#endif
  return score;
}

static int ethernet_link_state(struct pico_device *device)
{
  (void)device;
  return 1;
}

static struct pico_ip4 configured_ipv4(u8 a, u8 b, u8 c, u8 d)
{
  struct pico_ip4 address;
  const u8 octets[4] = { a, b, c, d };
  memcpy(&address.addr, octets, sizeof(octets));
  return address;
}

int elua_pico_ethernet_device_init(struct pico_stack *stack,
                                   struct pico_device **device,
                                   struct pico_ip4 *address)
{
  const u8 *mac;
  struct pico_ip4 netmask;

  *device = NULL;
  address->addr = 0;
#if ELUA_PICOTCP_ETHERNET
  *device = PICO_ZALLOC(sizeof(**device));
  if( !*device )
    return -1;
  mac = platform_eth_init();
  if( !mac )
    goto fail;
  (*device)->send = ethernet_send;
  (*device)->poll = ethernet_poll;
  (*device)->link_state = ethernet_link_state;
  if( pico_device_init(stack, *device, "eth0", mac) != 0 )
    goto fail;
#ifdef PICOTCP_BUFFERED
  (void)platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0, PLATFORM_CPU_ENABLE);
  previous_rx_handler = elua_int_set_c_handler(INT_ETHERNET_RECV,
                                                ethernet_rx_interrupt);
#endif
  *address = configured_ipv4(ELUA_CONF_IPADDR0, ELUA_CONF_IPADDR1,
                             ELUA_CONF_IPADDR2, ELUA_CONF_IPADDR3);
  netmask = configured_ipv4(ELUA_CONF_NETMASK0, ELUA_CONF_NETMASK1,
                            ELUA_CONF_NETMASK2, ELUA_CONF_NETMASK3);
  /* DHCP replaces this initial link with the leased address on ACK. */
  if( pico_ipv4_link_add(stack, *device, *address, netmask) == 0 )
    return 0;
fail:
  PICO_FREE(*device);
  *device = NULL;
  return -1;
#else
  (void)stack;
  return 0;
#endif
}
#endif
