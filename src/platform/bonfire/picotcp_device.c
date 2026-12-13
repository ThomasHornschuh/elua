#include "platform_conf.h"
#ifdef ELUA_PICOTCP_NG

#include "elua_picotcp_device.h"

/* The Arty loopback profile deliberately has no physical device yet.  Draft 3
 * replaces this no-op initializer with the EtherLite adapter. */
int elua_pico_platform_device_init(struct pico_stack *stack,
                                   struct pico_device **device,
                                   struct pico_ip4 *address)
{
  (void)stack;
  *device = NULL;
  address->addr = 0;
  return 0;
}

void elua_pico_platform_device_shutdown(void)
{
}

#endif
