#include "handshake.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
  const uint8_t nonce[] = "the sample nonce";
  uint8_t request[512], response[256];
  char accept[29];
  size_t length, consumed = 0;
  const char *valid = "HTTP/1.1 101 Switching Protocols\r\n"
                      "Upgrade: websocket\r\nConnection: keep-alive, Upgrade\r\n"
                      "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
  length = agent_handshake_request(request, sizeof(request), "192.0.2.1", 80,
                                   "/chat", "X-Test: value\r\n", nonce, accept);
  assert(length && !strcmp(accept, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
  assert(strstr((char *)request, "GET /chat HTTP/1.1\r\n"));
  assert(strstr((char *)request, "X-Test: value\r\n"));
  assert(!strstr((char *)request, "Authorization:"));
  assert(!agent_handshake_request(request, 5, "192.0.2.1", 80, "/chat", "", nonce, accept));
  assert(!agent_handshake_request(request, sizeof(request), "192.0.2.1", 80, "/chat\r\nInjected:", "", nonce, accept));
  length = strlen(valid);
  memcpy(response, valid, length);
  response[length] = 0x89;
  assert(agent_handshake_response(response, length - 1, sizeof(response), accept, &consumed) == 0);
  assert(agent_handshake_response(response, length + 1, sizeof(response), accept, &consumed) == 1);
  assert(consumed == length && response[length] == 0x89);
  memcpy(response, valid, length);
  assert(agent_handshake_response(response, length, sizeof(response), "wrong", &consumed) == -1);
  puts("ELUA_AGENT_HANDSHAKE_PASS");
  return 0;
}
