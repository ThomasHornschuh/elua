#include "platform_conf.h"
#ifdef ELUA_PICOTCP_NG

#include "elua_picotcp_device.h"
#include "pico_dev_loop.h"

#include <stdio.h>
#include <string.h>

static struct pico_ip4 configured_ipv4(uint8_t a, uint8_t b,
                                       uint8_t c, uint8_t d)
{
  struct pico_ip4 address;
  uint8_t octets[4] = { a, b, c, d };

  memcpy(&address.addr, octets, sizeof(octets));
  return address;
}

int elua_pico_loopback_init(struct pico_stack *stack,
                            struct pico_device **device,
                            struct pico_ip4 *address)
{
#if ELUA_PICOTCP_LOOPBACK
  struct pico_ip4 loopback_address = configured_ipv4(ELUA_PICOTCP_LOOPBACK_IP0,
                                                      ELUA_PICOTCP_LOOPBACK_IP1,
                                                      ELUA_PICOTCP_LOOPBACK_IP2,
                                                      ELUA_PICOTCP_LOOPBACK_IP3);
  struct pico_ip4 loopback_netmask = configured_ipv4(ELUA_PICOTCP_LOOPBACK_NETMASK0,
                                                      ELUA_PICOTCP_LOOPBACK_NETMASK1,
                                                      ELUA_PICOTCP_LOOPBACK_NETMASK2,
                                                      ELUA_PICOTCP_LOOPBACK_NETMASK3);

  *device = pico_loop_create(stack);
  if( !*device ||
      pico_ipv4_link_add(stack, *device, loopback_address, loopback_netmask) != 0 )
  {
    fprintf(stderr, "PicoTCP-NG: unable to configure loopback IPv4 device\n");
    *device = NULL;
    return -1;
  }
  *address = loopback_address;
#if ELUA_PICOTCP_LOG
  printf("PicoTCP-NG: loopback %u.%u.%u.%u/%u.%u.%u.%u ready\n",
         ELUA_PICOTCP_LOOPBACK_IP0, ELUA_PICOTCP_LOOPBACK_IP1,
         ELUA_PICOTCP_LOOPBACK_IP2, ELUA_PICOTCP_LOOPBACK_IP3,
         ELUA_PICOTCP_LOOPBACK_NETMASK0, ELUA_PICOTCP_LOOPBACK_NETMASK1,
         ELUA_PICOTCP_LOOPBACK_NETMASK2, ELUA_PICOTCP_LOOPBACK_NETMASK3);
#endif
#else
  (void)stack;
  (void)device;
  (void)address;
#endif
  return 0;
}

#endif
