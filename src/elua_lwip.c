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

#if ELUA_LWIP_TAP || defined(ELUA_PLATFORM_BONFIRE)
#ifdef ELUA_PLATFORM_BONFIRE
#include "elua_int.h"
#include "lwip/dhcp.h"
// One producer in the EtherLite IRQ, one consumer in poll context.
#define RING_SIZE 8
static struct {
  u32 len;
  uint32_t data[381];
} rx[RING_SIZE];
static volatile unsigned head, tail;
static volatile unsigned drops;

static void rx_irq(elua_int_resnum unused) {
  for (int i = 0; i < 2; ++i) {
    unsigned next = (head + 1) % RING_SIZE;
    u32 len = platform_eth_get_packet_nb(rx[head].data, sizeof rx[head].data);
    if (!len)
      break;
    if (next == tail || len > 1518 || len < 14) {
      ++drops;
      continue;
    }
    rx[head].len = len;
    __asm__ volatile("" ::: "memory");
    head = next;
  }
}
static u32 dequeue(void *dest) {
  if (tail == head)
    return 0;
  __asm__ volatile("" ::: "memory");
  u32 len = rx[tail].len;
  memcpy(dest, rx[tail].data, len);
  __asm__ volatile("" ::: "memory");
  tail = (tail + 1) % RING_SIZE;
  return len;
}
#endif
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
#ifdef ELUA_PLATFORM_BONFIRE
    u32 len = dequeue(frame);
#else
    u32 len = platform_eth_get_packet_nb(frame, sizeof frame);
#endif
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
#if ELUA_LWIP_TAP || defined(ELUA_PLATFORM_BONFIRE)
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
#if ELUA_LWIP_TAP || defined(ELUA_PLATFORM_BONFIRE)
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
#ifdef ELUA_PLATFORM_BONFIRE
  elua_int_set_c_handler(INT_ETHERNET_RECV, rx_irq);
  platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0, PLATFORM_CPU_ENABLE);
  if (dhcp_start(&eth) != ERR_OK)
    return -1;
#else
  dns_setserver(0, &dns);
#endif
#endif
  ready = 1;
  return 0;
}
#endif
