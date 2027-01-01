#pragma once
#include <stdint.h>
#include <stdlib.h>

static inline uint32_t port_random(void)
{
  uint32_t ticks;
  __asm__ volatile("csrr %0, mcycle" : "=r"(ticks));
  static uint32_t state;
  state = (state + ticks) * 1664525u + 1013904223u;
  return state;
}
