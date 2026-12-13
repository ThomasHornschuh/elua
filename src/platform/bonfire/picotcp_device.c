#include "platform_conf.h"
#ifdef ELUA_PICOTCP_NG

#include "elua_picotcp_device.h"

#include <string.h>

static struct pico_ip4 board_ipv4(u8 a, u8 b, u8 c, u8 d)
{
  struct pico_ip4 address;
  const u8 bytes[4] = { a, b, c, d };
  memcpy(&address.addr, bytes, sizeof(bytes));
  return address;
}

int elua_pico_platform_device_init(struct pico_stack *stack,
                                   struct pico_device **device,
                                   struct pico_ip4 *address)
{
  struct pico_ip4 netmask;

  *device = elua_pico_ethernet_create(stack, "eth0");
  if( !*device )
    return -1;
  *address = board_ipv4(ELUA_CONF_IPADDR0, ELUA_CONF_IPADDR1,
                        ELUA_CONF_IPADDR2, ELUA_CONF_IPADDR3);
  netmask = board_ipv4(ELUA_CONF_NETMASK0, ELUA_CONF_NETMASK1,
                       ELUA_CONF_NETMASK2, ELUA_CONF_NETMASK3);
  /* DHCP needs a link object before its ACK path replaces it with the lease. */
  return pico_ipv4_link_add(stack, *device, *address, netmask) == 0 ? 0 : -1;
}

void elua_pico_platform_device_shutdown(void)
{
}
#endif
