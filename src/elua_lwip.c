#include "platform_conf.h"
#ifdef BUILD_LWIP
#include "elua_lwip.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "platform.h"
#include <string.h>

u32_t sys_now(void) {
  static timer_data_type prev;
  static uint64_t us;
  timer_data_type now = platform_timer_read_sys();
  us += now >= prev ? now - prev : PLATFORM_TIMER_SYS_MAX - prev + 1 + now;
  prev = now;
  return us / 1000;
}

#if ELUA_LWIP_TAP
static struct netif eth;
static err_t transmit(struct netif *n, struct pbuf *p) {
  static uint32_t frame[381];
  if (p->tot_len > 1518 ||
      pbuf_copy_partial(p, frame, p->tot_len, 0) != p->tot_len)
    return ERR_BUF;
  platform_eth_send_packet(frame, p->tot_len);
  return ERR_OK;
}
static err_t attach(struct netif *n) {
  const u8 *mac = platform_eth_init();
  if (!mac)
    return ERR_IF;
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
static void receive_frames(void) {
  static uint32_t frame[381];
  for (int i = 0; i < 16; i++) {
    u32 len = platform_eth_get_packet_nb(frame, sizeof frame);
    if (!len)
      break;
    if (len < 14 || len > 1518)
      continue;
    struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);
    if (p &&
        (pbuf_take(p, frame, len) != ERR_OK || eth.input(p, &eth) != ERR_OK))
      pbuf_free(p);
  }
}
#endif

static int ready, busy;
void elua_lwip_poll(void) {
  if (!ready || busy)
    return;
  busy = 1;
#if ELUA_LWIP_TAP
  receive_frames();
#endif
  netif_poll_all();
  sys_check_timeouts();
  busy = 0;
}

int elua_lwip_init(void) {
  lwip_init();
  if (!netif_list)
    return -1;
  netif_set_default(netif_list);
#if ELUA_LWIP_TAP
  ip4_addr_t ip, mask, gw, dns;
#define CONFIG_IP(dst, k) IP4_ADDR(&dst, k##0, k##1, k##2, k##3)
  CONFIG_IP(ip, ELUA_CONF_IPADDR);
  CONFIG_IP(mask, ELUA_CONF_NETMASK);
  CONFIG_IP(gw, ELUA_CONF_DEFGW);
  CONFIG_IP(dns, ELUA_CONF_DNS);
  if (!netif_add(&eth, &ip, &mask, &gw, NULL, attach, ethernet_input))
    return -1;
  netif_set_default(&eth);
  netif_set_up(&eth);
  netif_set_link_up(&eth);
  dns_setserver(0, &dns);
#endif
  ready = 1;
  return 0;
}
#endif
