#ifndef ELUA_AGENT_H
#define ELUA_AGENT_H
#include <stddef.h>
#include <stdint.h>

void elua_agent_tick(void);
void shell_agent(int argc, char **argv);
int elua_agent_send(uint8_t opcode, const void *payload, size_t size);
int elua_agent_rpc(uint8_t opcode, const uint8_t *payload, size_t size);
void elua_agent_abort_file(void);
#endif
