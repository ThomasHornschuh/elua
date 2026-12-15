#include "json.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int parse(const char *text, struct agent_request *request)
{
  return agent_json_parse((const uint8_t *)text, strlen(text), request);
}

int main(void)
{
  struct agent_request request;
  assert(parse("{\"args\":{\"size\":24,\"path\":\"/mmc\"},\"op\":\"fs.list\",\"id\":42,\"v\":1}", &request));
  assert(request.id == 42 && request.size == 24 && !strcmp(request.path, "/mmc"));
  assert(!parse("{\"v\":1,\"id\":1,\"id\":2,\"op\":\"agent.status\"}", &request));
  assert(!parse("{\"v\":2,\"id\":1,\"op\":\"agent.status\"}", &request));
  assert(!parse("{\"v\":1,\"id\":0,\"op\":\"agent.status\"}", &request));
  assert(!parse("{\"v\":1,\"id\":2147483648,\"op\":\"agent.status\"}", &request));
  assert(!parse("{\"v\":1,\"id\":1,\"op\":\"agent.status\"}extra", &request));
  assert(!parse("{\"v\":1,\"id\":1,\"op\":\"fs.list\",\"args\":{\"path\":\"/a\\nb\"}}", &request));
  puts("ELUA_AGENT_JSON_PASS");
  return 0;
}
