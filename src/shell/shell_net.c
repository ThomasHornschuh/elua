#include "platform_conf.h"
#if defined(BUILD_LWIP) && defined(BUILD_SHELL)
#include "shell.h"
#include "platform.h"
#include "elua_lwip.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/dns.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/init.h"
#include "lwip/raw.h"
#include "lwip/sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ping_wait(void) {
#ifdef ELUA_SIMULATOR
  usleep(1000);
#endif
}

const char shell_help_summary_net[] = "show network configuration";
const char shell_help_net[] = "status\n  Show IPv4 interfaces, routing, DHCP and DNS.\n";
const char shell_help_summary_ping[] = "send ICMP echo requests";
const char shell_help_ping[] =
    "[-c count] <IPv4 address or host>\n"
    "  Send 1-100 probes (default 4), one second per probe.\n";

void shell_net(int argc, char **argv) {
  if (argc != 2 || strcmp(argv[1], "status")) {
    SHELL_SHOW_HELP(net);
    return;
  }
  elua_lwip_poll();
  printf("lwIP %s  IPv4  TCP UDP ICMP  (NO_SYS)\n", LWIP_VERSION_STRING);
  struct netif *n;
  NETIF_FOREACH(n) {
    printf("\n%c%c%u%s", n->name[0], n->name[1], n->num,
           n == netif_default ? " (default)" : "");
#if ELUA_LWIP_TAP
    if (n->flags & NETIF_FLAG_ETHERNET)
      printf("  TAP %s", ELUA_LWIP_TAP_NAME);
#endif
    printf("  %s  link %s", netif_is_up(n) ? "UP" : "DOWN",
           netif_is_link_up(n) ? "UP" : "DOWN");
    if (n->mtu) printf("  MTU %u", n->mtu);
    printf("\n");
    if (n->hwaddr_len) {
      printf("  MAC      ");
      for (unsigned i = 0; i < n->hwaddr_len; ++i)
        printf("%s%02x", i ? ":" : "", n->hwaddr[i]);
      printf("\n");
    }
    printf("  IPv4     %s\n", ip4addr_ntoa(netif_ip4_addr(n)));
    printf("  Netmask  %s\n", ip4addr_ntoa(netif_ip4_netmask(n)));
    printf("  Gateway  %s\n", ip4_addr_isany_val(*netif_ip4_gw(n)) ?
           "none" : ip4addr_ntoa(netif_ip4_gw(n)));
    const char *dhcp = "disabled";
#if LWIP_DHCP
    if (netif_dhcp_data(n) && netif_dhcp_data(n)->state != DHCP_STATE_OFF)
      dhcp = dhcp_supplied_address(n) ? "lease active" : "waiting for lease";
#endif
    printf("  DHCP     %s\n", dhcp);
  }
  printf("\nDNS servers:");
  int found = 0;
  for (unsigned i = 0; i < DNS_MAX_SERVERS; ++i) {
    const ip_addr_t *addr = dns_getserver(i);
    if (!ip_addr_isany(addr)) {
      printf(" %s", ipaddr_ntoa(addr));
      found = 1;
    }
  }
  puts(found ? "" : " none");
}

// A DNS reply can arrive after the shell command has timed out.
static int pending;
static ip_addr_t result;
static void resolved(const char *name, const ip_addr_t *addr, void *arg) {
  result.addr = addr ? addr->addr : 0;
  pending = 0;
}

static int resolve(const char *host, ip_addr_t *dest) {
  if (ipaddr_aton(host, dest))
    return !ip_addr_isany(dest);
  elua_lwip_poll();
  if (pending || ip_addr_isany(dns_getserver(0))) {
    puts(pending ? "DNS request still pending" : "No DNS server configured");
    return 0;
  }
  err_t err = dns_gethostbyname(host, &result, resolved, NULL);
  if (err == ERR_INPROGRESS) {
    pending = 1;
    u32_t start = sys_now();
    while (pending && sys_now() - start < 5000) {
      elua_lwip_poll();
      ping_wait();
    }
    if (pending) {
      puts("DNS timeout");
      return 0;
    }
  } else if (err != ERR_OK)
    return 0;
  *dest = result;
  return !ip_addr_isany(dest);
}

struct request {
  struct icmp_echo_hdr header;
  u8_t payload[56];
};

struct probe {
  ip_addr_t dest;
  u16_t id, seq;
  int replied;
  u8_t ttl;
};

static u8_t echo_reply(void *arg, struct raw_pcb *pcb, struct pbuf *p,
                       const ip_addr_t *source) {
  struct probe *probe = arg;
  struct request reply;
  u16_t offset = ip_current_header_tot_len();
  if (!ip_addr_cmp(source, &probe->dest) || p->tot_len != offset + sizeof reply ||
      pbuf_copy_partial(p, &reply, sizeof reply, offset) != sizeof reply ||
      reply.header.type != ICMP_ER || reply.header.code != 0 ||
      reply.header.id != probe->id || reply.header.seqno != probe->seq ||
      inet_chksum(&reply, sizeof reply) != 0)
    return 0;
  probe->ttl = IPH_TTL(ip4_current_header());
  probe->replied = 1;
  pbuf_free(p);
  return 1;
}

static err_t send_echo(struct raw_pcb *pcb, const struct probe *probe) {
  struct pbuf *p = pbuf_alloc(PBUF_IP, sizeof(struct request), PBUF_RAM);
  if (!p)
    return ERR_MEM;
  struct request *req = p->payload;
  memset(req, 0, sizeof *req);
  req->header.type = ICMP_ECHO;
  req->header.id = probe->id;
  req->header.seqno = probe->seq;
  req->header.chksum = inet_chksum(req, sizeof *req);
  err_t err = raw_sendto(pcb, p, &probe->dest);
  pbuf_free(p);
  return err;
}

void shell_ping(int argc, char **argv) {
  long count = 4;
  if (argc == 4 && !strcmp(argv[1], "-c")) {
    char *end;
    count = strtol(argv[2], &end, 10);
    if (*end || count < 1 || count > 100) {
      SHELL_SHOW_HELP(ping);
      return;
    }
  } else if (argc != 2 || argv[1][0] == '-') {
    SHELL_SHOW_HELP(ping);
    return;
  }
  const char *host = argv[argc - 1];
  struct probe probe = {.id = (u16_t)LWIP_RAND()};
  if (!resolve(host, &probe.dest)) {
    printf("ping: cannot resolve %s\n", host);
    return;
  }
  struct raw_pcb *pcb = raw_new(IP_PROTO_ICMP);
  if (!pcb) {
    puts("ping: no raw PCB available");
    return;
  }
  raw_recv(pcb, echo_reply, &probe);
  char addr[IP4ADDR_STRLEN_MAX];
  ipaddr_ntoa_r(&probe.dest, addr, sizeof addr);
  printf("PING %s (%s) 56 data bytes\n", host, addr);
  unsigned sent = 0, received = 0, total = 0, min = 1000000, max = 0;
  for (unsigned i = 1; i <= count; ++i) {
    probe.seq = lwip_htons(i);
    probe.replied = 0;
    u32_t start = sys_now();
    timer_data_type started = platform_timer_read_sys();
    err_t err = send_echo(pcb, &probe);
    if (err != ERR_OK) {
      printf("ping: send failed (lwIP error %d)\n", err);
      break;
    }
    ++sent;
    while (!probe.replied && sys_now() - start < 1000) {
      elua_lwip_poll();
      if (!probe.replied)
        ping_wait();
    }
    if (probe.replied) {
      unsigned us = platform_timer_get_diff_us(PLATFORM_TIMER_SYS_ID, started, platform_timer_read_sys());
      ++received;
      total += us;
      if (us < min) min = us;
      if (us > max) max = us;
      printf("64 bytes from %s: icmp_seq=%u ttl=%u time=%u.%03u ms\n", addr, i, probe.ttl, us / 1000, us % 1000);
    } else {
      printf("Request timeout for icmp_seq=%u\n", i);
    }
    while (i < count && sys_now() - start < 1000) {
      elua_lwip_poll();
      ping_wait();
    }
  }
  raw_remove(pcb);
  printf("%u packet%s transmitted, %u received", sent, sent == 1 ? "" : "s", received);
  if (sent) printf(", %u%% packet loss", 100 * (sent - received) / sent);
  printf("\n");
  if (received)
    printf("rtt min/avg/max = %u/%u/%u us\n", min, total / received, max);
}
#endif
