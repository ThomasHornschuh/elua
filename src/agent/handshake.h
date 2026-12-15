#ifndef ELUA_AGENT_HANDSHAKE_H
#define ELUA_AGENT_HANDSHAKE_H
#include <stddef.h>
#include <stdint.h>

/* Build the bounded RFC 6455 client upgrade request and its expected accept.
 * Returns its byte length, or zero when the destination is too small. */
size_t agent_handshake_request(uint8_t *output, size_t capacity,
                               const char *host, unsigned port, const char *key,
                               const uint8_t nonce[16], char accept[29]);

/* Parse the HTTP response in place, stopping at the first header terminator.
 * Returns 1 on success, 0 when incomplete, -1 on invalid/oversized input.
 * On success consumed identifies the first byte after the HTTP response;
 * additional WebSocket frame bytes are left untouched. */
int agent_handshake_response(uint8_t *buffer, size_t length, size_t capacity,
                             const char *accept, size_t *consumed);
#endif
