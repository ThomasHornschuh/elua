#include "platform_conf.h"
#ifdef BUILD_LWIP
#include "elua_lwip.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "platform.h"
#include <string.h>

u32_t sys_now(void)
{
  static timer_data_type prev;
  static uint64_t us;
  timer_data_type now = platform_timer_read_sys();
  us += now >= prev ? now - prev : PLATFORM_TIMER_SYS_MAX - prev + 1 + now;
  prev = now;
  return us / 1000;
}

#if BUILD_ELUA_ETH
#include "elua_eth.h"

static struct netif eth;

static err_t transmit(struct netif *n, struct pbuf *p)
{
  static uint32_t frame[ELUA_ETH_FRAME_WORDS];
  if (p->tot_len > ELUA_ETH_MAX_FRAME || pbuf_copy_partial(p, frame, p->tot_len, 0) != p->tot_len)
  {
    return ERR_BUF;
  }
  elua_eth_send_packet(frame, p->tot_len);
  return ERR_OK;
}

static err_t attach(struct netif *n)
{
  const u8 *mac = elua_eth_init();
  if (!mac)
  {
    return ERR_IF;
  }
  memcpy(n->hwaddr, mac, 6);
  n->hwaddr_len = 6;
  n->mtu = 1500;
  n->name[0] = 'e';
  n->name[1] = 'n';
  n->output = etharp_output;
  n->linkoutput = transmit;
  n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
  return ERR_OK;
}

// The board generator emits a separate constant for each IPv4 octet.
#define CONFIG_IP(dst, k) IP4_ADDR(&dst, k##0, k##1, k##2, k##3)

static int start_ethernet(void)
{
  ip4_addr_t ip, mask, gw;
  CONFIG_IP(ip, ELUA_CONF_IPADDR);
  CONFIG_IP(mask, ELUA_CONF_NETMASK);
  CONFIG_IP(gw, ELUA_CONF_DEFGW);

  if (!netif_add(&eth, &ip, &mask, &gw, NULL, attach, ethernet_input))
  {
    return -1;
  }

  netif_set_default(&eth);
  netif_set_up(&eth);
  netif_set_link_up(&eth);

#if LWIP_DHCP
  if (dhcp_start(&eth) != ERR_OK)
  {
    return -1;
  }
#else
  ip4_addr_t dns;
  CONFIG_IP(dns, ELUA_CONF_DNS);
  dns_setserver(0, &dns);
#endif
  return 0;
}

static void receive_frames(void)
{
  elua_eth_frame frame;
  for (int i = 0; i < 16 && elua_eth_rx_acquire(&frame); ++i)
  {
    struct pbuf *p = pbuf_alloc(PBUF_RAW, frame.len, PBUF_POOL);
    if (!p)
    {
      elua_eth_rx_release(&frame);
      continue;
    }

    err_t result = pbuf_take(p, frame.data, frame.len);
    elua_eth_rx_release(&frame);

    // ethernet_input takes ownership on success.
    if (result != ERR_OK || eth.input(p, &eth) != ERR_OK)
    {
      pbuf_free(p);
    }
  }
}
#endif

// Only the foreground may enter lwIP. Nested calls during startup or
// while dispatching callbacks must not run a second poll.
static int ready, busy;

void elua_lwip_poll(void)
{
  if (!ready || busy)
  {
    return;
  }
  busy = 1;
#if BUILD_ELUA_ETH
  receive_frames();
#endif
  netif_poll_all();
  sys_check_timeouts();
  busy = 0;
}

int elua_lwip_init(void)
{
  lwip_init();
  if (!netif_list)
  {
    return -1;
  }
  netif_set_default(netif_list);
#if BUILD_ELUA_ETH
  if (start_ethernet() != 0)
  {
    return -1;
  }
#endif
  ready = 1;
  return 0;
}
#endif
