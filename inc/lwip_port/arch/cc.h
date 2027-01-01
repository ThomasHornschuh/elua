#pragma once
#include <stdint.h>
#include <stdlib.h>
#ifdef ELUA_PLATFORM_BONFIRE
static inline uint32_t port_random(void) {
  uint32_t ticks;
  __asm__ volatile("csrr %0, mcycle" : "=r"(ticks));
  static uint32_t state;
  state = (state + ticks) * 1664525u + 1013904223u;
  return state;
}
#else
#include <sys/random.h>
static inline uint32_t port_random(void) {
  uint32_t r;
  if (getrandom(&r, sizeof r, 0) != sizeof r)
    abort();
  return r;
}
#endif
#define LWIP_RAND() port_random()
