#ifndef ELUA_AGENT_FILESYSTEM_H
#define ELUA_AGENT_FILESYSTEM_H
#include "json.h"
#include <stddef.h>
#include <stdint.h>

/* A single active file or directory stream owns the connection until it
 * completes or agent_fs_abort() is called on any transport failure. */
void elua_agent_abort_file(void);
int agent_fs_active(void);
unsigned agent_fs_owner(void);
int agent_fs_binary(const uint8_t *data, size_t length);
int agent_fs_request(const struct agent_request *request);
#endif
