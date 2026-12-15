#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#include "filesystem.h"
#include "json.h"
#include <stdio.h>
#include <string.h>

/* Dispatch is deliberately independent of the transport's socket lifetime.
 * Returning zero tells the transport to close a malformed protocol stream. */
int elua_agent_rpc(uint8_t opcode, const uint8_t *data, size_t length)
{
  struct agent_request request;
  char response[128];
  int count;

  if (opcode == 2)
    return agent_fs_binary(data, length);
  if (opcode != 1 || !agent_json_parse(data, length, &request))
    return 0;

  /* An active stream owns its request id until completion. Filesystem code
   * also checks the stream operation and offset before touching any handle. */
  if (agent_fs_active())
    return agent_fs_request(&request);

  if (!strcmp(request.op, "agent.status")) {
    count = snprintf(response, sizeof(response),
                     "{\"v\":1,\"id\":%u,\"type\":\"result\","
                     "\"result\":{\"online\":true}}", request.id);
    if (count < 0 || (size_t)count >= sizeof(response))
      return 0;
    return elua_agent_send(1, response, (size_t)count);
  }
  return agent_fs_request(&request);
}
#endif
