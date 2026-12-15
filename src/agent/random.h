#ifndef ELUA_AGENT_RANDOM_H
#define ELUA_AGENT_RANDOM_H
#include <stddef.h>
#include <stdint.h>

/* Simulator uses OS entropy; Bonfire requires a fresh host-provided seed. */
int agent_random_bytes(uint8_t *output, size_t length);
int agent_random_ready(void);
int agent_random_set_seed(const char *hex);
#endif
