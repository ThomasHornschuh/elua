#ifndef ELUA_AGENT_JSON_H
#define ELUA_AGENT_JSON_H

#include <stddef.h>
#include <stdint.h>

/* The wire protocol accepts a deliberately bounded, unescaped ASCII subset.
 * Field bits record presence independently of the field's value. */
#define AGENT_JSON_VERSION  1u
#define AGENT_JSON_ID       2u
#define AGENT_JSON_OP       4u
#define AGENT_JSON_ARGS     8u
#define AGENT_JSON_PATH    16u
#define AGENT_JSON_OFFSET  32u
#define AGENT_JSON_SIZE    64u

struct agent_request {
  unsigned id;
  unsigned version;
  unsigned offset;
  unsigned size;
  unsigned fields;
  char op[32];
  char path[122];
};

/* Returns zero for malformed input, unsupported fields, duplicate fields,
 * an invalid version/id, or trailing bytes. No input buffer is modified. */
int agent_json_parse(const uint8_t *input, size_t length,
                     struct agent_request *request);

#endif
