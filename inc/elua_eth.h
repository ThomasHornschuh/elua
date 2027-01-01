#ifndef ELUA_ETH_H
#define ELUA_ETH_H

#include <stdint.h>

#define ELUA_ETH_MAX_FRAME 1518
// Allow a driver to read a final padded word.
#define ELUA_ETH_FRAME_WORDS ((ELUA_ETH_MAX_FRAME + 3 + sizeof(uint32_t) - 1) / sizeof(uint32_t))

typedef struct
{
  const uint8_t *data;
  uint32_t len;
  void *handle;
} elua_eth_frame;

const uint8_t *elua_eth_init(void);
void elua_eth_send_packet(const void *data, uint32_t len);

// Single foreground consumer. A successful acquisition pins the frame
// until release. Release it before acquiring another frame.
int elua_eth_rx_acquire(elua_eth_frame *frame);
void elua_eth_rx_release(elua_eth_frame *frame);

#endif
