#include "elua_agent_ws.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
  const uint8_t mask[] = { 0x37, 0xfa, 0x21, 0x3d };
  const uint8_t expected[] = { 0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d,
                               0x7f, 0x9f, 0x4d, 0x51, 0x58 };
  uint8_t buf[ELUA_AGENT_WS_MAX_PAYLOAD + 8], payload[126];
  struct elua_agent_ws_frame frame;
  size_t used = 42, n;
  const uint8_t hello[] = { 0x81, 5, 'H', 'e', 'l', 'l', 'o' };
  const uint8_t masked[] = { 0x81, 0x80 };
  const uint8_t fragmented[] = { 0x01, 0 };
  const uint8_t reserved[] = { 0xc1, 0 };
  const uint8_t oversized[] = { 0x82, 126, 8, 1 };
  const uint8_t long_length[] = { 0x82, 127 };
  const uint8_t bad_control[] = { 0x89, 126 };
  const uint8_t short_close[] = { 0x88, 1, 0 };
  const uint8_t noncanonical[] = { 0x81, 126, 0, 1 };
  const uint8_t ping[] = { 0x89, 1, 'x' };

  n = elua_agent_ws_encode(buf, sizeof(buf), 1, (const uint8_t *)"Hello", 5, mask);
  assert(n == sizeof(expected) && !memcmp(buf, expected, n));
  assert(elua_agent_ws_decode(hello, 1, &frame, &used) == ELUA_AGENT_WS_INCOMPLETE && used == 42);
  assert(elua_agent_ws_decode(hello, 6, &frame, &used) == ELUA_AGENT_WS_INCOMPLETE);
  assert(elua_agent_ws_decode(hello, sizeof(hello), &frame, &used) == ELUA_AGENT_WS_OK);
  assert(used == sizeof(hello) && frame.opcode == 1 && frame.length == 5 && !memcmp(frame.payload, "Hello", 5));
  assert(elua_agent_ws_decode(ping, sizeof(ping), &frame, &used) == ELUA_AGENT_WS_OK && frame.opcode == 9);
  assert(elua_agent_ws_decode(masked, sizeof(masked), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(fragmented, sizeof(fragmented), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(reserved, sizeof(reserved), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(oversized, sizeof(oversized), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(long_length, sizeof(long_length), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(bad_control, sizeof(bad_control), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(short_close, sizeof(short_close), &frame, &used) == ELUA_AGENT_WS_ERROR);
  assert(elua_agent_ws_decode(noncanonical, sizeof(noncanonical), &frame, &used) == ELUA_AGENT_WS_ERROR);
  memset(payload, 0x55, sizeof(payload));
  n = elua_agent_ws_encode(buf, sizeof(buf), 2, payload, sizeof(payload), mask);
  assert(n == 134 && buf[1] == 0xfe && buf[2] == 0 && buf[3] == 126);
  assert(!elua_agent_ws_encode(buf, 133, 2, payload, sizeof(payload), mask));
  assert(!elua_agent_ws_encode(buf, sizeof(buf), 9, payload, sizeof(payload), mask));
  assert(!elua_agent_ws_encode(buf, sizeof(buf), 0, NULL, 0, mask));
  puts("ELUA_AGENT_WS_PASS");
  return 0;
}
