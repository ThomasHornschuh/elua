#include "handshake.h"
#include "elua_agent_nonce.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

size_t agent_handshake_request(uint8_t *output, size_t capacity,
                               const char *host, unsigned port, const char *path,
                               const char *extra_headers, const uint8_t nonce[16],
                               char accept[29])
{
  char encoded[25];
  int count;
  size_t headers_length;
  if (!output || !host || !path || !extra_headers || !nonce || !accept ||
      path[0] != '/' || strpbrk(path, " \r\n") || strpbrk(host, " \r\n"))
    return 0;
  headers_length = strlen(extra_headers);
  if (headers_length && (headers_length < 2 ||
      strcmp(extra_headers + headers_length - 2, "\r\n") ||
      strstr(extra_headers, "\r\n\r\n")))
    return 0;
  elua_agent_keys(nonce, encoded, accept);
  count = snprintf((char *)output, capacity,
                   "GET %s HTTP/1.1\r\n"
                   "Host: %s:%u\r\n"
                   "Upgrade: websocket\r\n"
                   "Connection: Upgrade\r\n"
                   "Sec-WebSocket-Version: 13\r\n"
                   "Sec-WebSocket-Key: %s\r\n"
                   "%s\r\n",
                   path, host, port, encoded, extra_headers);
  return count < 0 || (size_t)count >= capacity ? 0 : (size_t)count;
}

/* HTTP header tokens are case-insensitive, comma-separated values. */
static int has_token(const char *value, const char *token)
{
  const char *end, *next;
  size_t length = strlen(token);
  while (*value) {
    while (*value == ' ' || *value == '\t') ++value;
    next = strchr(value, ',');
    end = next ? next : value + strlen(value);
    while (end > value && (end[-1] == ' ' || end[-1] == '\t')) --end;
    if ((size_t)(end - value) == length && !strncasecmp(value, token, length))
      return 1;
    if (!next) break;
    value = next + 1;
  }
  return 0;
}

int agent_handshake_response(uint8_t *buffer, size_t length, size_t capacity,
                             const char *accept, size_t *consumed)
{
  char *value, *end, *line;
  unsigned flags = 0;
  size_t used;

  /* Search only the HTTP prefix: the peer may have sent a frame as well. */
  for (used = 4; used <= length; ++used)
    if (!memcmp(buffer + used - 4, "\r\n\r\n", 4)) break;
  if (used > length)
    return length == capacity ? -1 : 0;
  if (memchr(buffer, 0, used)) return -1;
  buffer[used - 2] = 0;
  line = (char *)buffer;
  end = strstr(line, "\r\n");
  if (!end) return -1;
  *end = 0;
  if (strncmp(line, "HTTP/1.1 101 ", 13)) return -1;
  for (line = end + 2; *line; line = end + 2) {
    end = strstr(line, "\r\n");
    if (!end) return -1;
    *end = 0;
    value = strchr(line, ':');
    if (!value) return -1;
    *value++ = 0;
    while (*value == ' ' || *value == '\t') ++value;
    if (!strcasecmp(line, "Upgrade") && has_token(value, "websocket")) flags |= 1;
    if (!strcasecmp(line, "Connection") && has_token(value, "upgrade")) flags |= 2;
    if (!strcasecmp(line, "Sec-WebSocket-Accept")) {
      size_t n = strlen(value);
      while (n && (value[n-1] == ' ' || value[n-1] == '\t')) value[--n] = 0;
      if ((flags & 4) || strcmp(value, accept)) return -1;
      flags |= 4;
    }
    /* The client did not request extension or subprotocol negotiation. */
    if (!strcasecmp(line, "Sec-WebSocket-Extensions") ||
        !strcasecmp(line, "Sec-WebSocket-Protocol")) return -1;
  }
  if (flags != 7) return -1;
  *consumed = used;
  return 1;
}
