#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <sys/random.h>
static inline uint32_t port_random(void) {
  uint32_t r;
  if (getrandom(&r, sizeof r, 0) != sizeof r)
    abort();
  return r;
}
#define LWIP_RAND() port_random()
