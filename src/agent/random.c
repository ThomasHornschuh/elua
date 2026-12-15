#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "random.h"
#ifdef ELUA_SIMULATOR
#include <sys/random.h>

int agent_random_bytes(uint8_t *output, size_t length)
{
  return getrandom(output, length, 0) == (ssize_t)length;
}
int agent_random_ready(void) { return 1; }
int agent_random_set_seed(const char *hex) { (void)hex; return 0; }
#else
#include "elua_agent_nonce.h"
#include <string.h>

/* The Arty has no documented hardware RNG. Never substitute the bearer key,
 * pico_rand(), a clock, or a fixed boot seed for fresh external entropy. */
static uint8_t seed[32];
static uint32_t counter;
static int seeded;

static int hex_value(char character)
{
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  return -1;
}

int agent_random_set_seed(const char *text)
{
  size_t i;
  if (seeded || strlen(text) != 64) return 0;
  for (i = 0; i < 64; ++i)
    if (hex_value(text[i]) < 0) return 0;
  for (i = 0; i < 32; ++i)
    seed[i] = (uint8_t)((hex_value(text[i * 2]) << 4) | hex_value(text[i * 2 + 1]));
  seeded = 1;
  return 1;
}

int agent_random_ready(void) { return seeded; }

int agent_random_bytes(uint8_t *output, size_t length)
{
  uint8_t block[64];
  if (!seeded || length > sizeof(block) || counter == UINT32_MAX) return 0;
  elua_agent_random_block(seed, counter++, block);
  memcpy(output, block, length);
  return 1;
}
#endif
#endif
