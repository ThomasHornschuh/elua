#ifndef ELUA_AGENT_WS_H
#define ELUA_AGENT_WS_H

#include <stddef.h>
#include <stdint.h>

/* The transport owns its buffers. These routines neither allocate nor retain
 * pointers. Incoming server frames must be unmasked and unfragmented. */
#define ELUA_AGENT_WS_MAX_PAYLOAD 2048u

enum elua_agent_ws_result {
  ELUA_AGENT_WS_ERROR = -1,
  ELUA_AGENT_WS_INCOMPLETE = 0,
  ELUA_AGENT_WS_OK = 1
};

struct elua_agent_ws_frame {
  uint8_t opcode;
  const uint8_t *payload;
  size_t length;
};

/* Decode one complete server frame; consumed is set only on success. */
int elua_agent_ws_decode(const uint8_t *buffer, size_t length,
                         struct elua_agent_ws_frame *frame, size_t *consumed);

/* Encode a masked client frame. The caller must provide a fresh masking key
 * for each frame. Returns the encoded length, or zero on error. */
size_t elua_agent_ws_encode(uint8_t *output, size_t capacity, uint8_t opcode,
                            const uint8_t *payload, size_t length,
                            const uint8_t mask[4]);

#endif
