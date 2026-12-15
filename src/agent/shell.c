#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#include "random.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

/* The eLua shell is a configuration frontend, not a network callback. It
 * never prints the key or seed; the terminal itself may echo entered text. */
void shell_agent(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "status")) {
    printf("agent: %s\n", agent_task_status());
    return;
  }
  if (argc == 2 && !strcmp(argv[1], "disconnect")) {
    agent_task_disconnect();
    return;
  }
  if (argc == 2 && !strcmp(argv[1], "connect") && agent_task_is_configured()) {
#ifndef ELUA_SIMULATOR
    if (!agent_random_ready()) {
      puts("Provision a fresh seed first: agent seed HEX64");
      return;
    }
#endif
    agent_task_connect();
    return;
  }
  if (!agent_task_is_off()) {
    puts("Disconnect before changing agent settings");
    return;
  }
#ifndef ELUA_SIMULATOR
  if (argc == 3 && !strcmp(argv[1], "seed")) {
    if (!agent_random_set_seed(argv[2])) puts("Expected 64 hex digits, once per boot");
    return;
  }
#endif
  if (argc == 3 && !strcmp(argv[1], "key") && agent_task_set_key(argv[2])) return;
  if (argc == 4 && !strcmp(argv[1], "configure") &&
      agent_task_configure(argv[2], argv[3])) return;
  puts("agent key TOKEN | configure IPv4 PORT | connect | disconnect | status");
#ifndef ELUA_SIMULATOR
  puts("agent seed HEX64 (fresh host-generated entropy, once per boot)");
#endif
}
#endif
