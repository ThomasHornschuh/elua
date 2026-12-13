#ifndef ELUA_PICOTCP_DEVICE_H
#define ELUA_PICOTCP_DEVICE_H

#include "pico_device.h"
#include "pico_ipv4.h"
#include "pico_stack.h"

/* Device lifecycle contract:
 * - Initializers return 0 when no device is selected or setup succeeds.
 * - A nonzero result leaves no registered platform device and must include an
 *   actionable platform diagnostic.
 * - On success, the returned address is a usable address for local_ip().
 * - The wrapper owns stack destruction; the platform owns external resources
 *   and releases them through its shutdown callback. */
int elua_pico_loopback_init(struct pico_stack *stack,
                            struct pico_device **device,
                            struct pico_ip4 *address);
int elua_pico_ethernet_device_init(struct pico_stack *stack,
                                   struct pico_device **device,
                                   struct pico_ip4 *address);

int elua_pico_platform_device_init(struct pico_stack *stack,
                                   struct pico_device **device,
                                   struct pico_ip4 *address);
void elua_pico_platform_device_shutdown(void);

#endif
