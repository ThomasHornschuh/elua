#ifndef ELUA_AGENT_NONCE_H
#define ELUA_AGENT_NONCE_H
#include <stdint.h>
#include <stddef.h>

/* RFC 6455 handshake strings including the terminating NUL. */
void elua_agent_keys(const uint8_t nonce[16], char key[25], char accept[29]);

/* RFC 8439 ChaCha20 block with a per-boot random key, zero nonce and a
 * monotonic block counter. This is only used to generate WebSocket masks
 * and handshake nonces, never to encrypt application data. */
void elua_agent_random_block(const uint8_t key[32], uint32_t counter, uint8_t block[64]);
#endif
