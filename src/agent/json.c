#include "json.h"
#include <ctype.h>
#include <string.h>

struct cursor {
  const uint8_t *current;
  const uint8_t *end;
};

static void skip_space(struct cursor *cursor)
{
  while (cursor->current < cursor->end && *cursor->current &&
         strchr(" \r\n\t", *cursor->current))
    ++cursor->current;
}

static int consume(struct cursor *cursor, int character)
{
  skip_space(cursor);
  if (cursor->current == cursor->end || *cursor->current != character)
    return 0;
  ++cursor->current;
  return 1;
}

static int parse_string(struct cursor *cursor, char *out, size_t capacity)
{
  size_t used = 0;
  if (!consume(cursor, '"'))
    return 0;
  while (cursor->current < cursor->end && *cursor->current != '"') {
    unsigned character = *cursor->current++;
    if (character < 32 || character >= 127 || character == '\\' || used + 1 >= capacity)
      return 0;
    out[used++] = (char)character;
  }
  out[used] = 0;
  return consume(cursor, '"');
}

static int parse_number(struct cursor *cursor, unsigned *out)
{
  unsigned number = 0;
  skip_space(cursor);
  if (cursor->current == cursor->end || !isdigit(*cursor->current))
    return 0;
  if (*cursor->current == '0' && cursor->end - cursor->current > 1 &&
      isdigit(cursor->current[1]))
    return 0;
  do {
    unsigned digit = *cursor->current++ - '0';
    if (number > (2147483647u - digit) / 10)
      return 0;
    number = number * 10 + digit;
  } while (cursor->current < cursor->end && isdigit(*cursor->current));
  *out = number;
  return 1;
}

static int parse_object(struct cursor *cursor, struct agent_request *request, int args)
{
  char key[12];
  if (!consume(cursor, '{'))
    return 0;
  if (consume(cursor, '}'))
    return 1;
  do {
    unsigned field;
    if (!parse_string(cursor, key, sizeof(key)) || !consume(cursor, ':'))
      return 0;
    if (!args && !strcmp(key, "v")) {
      field = AGENT_JSON_VERSION;
      if (!parse_number(cursor, &request->version)) return 0;
    } else if (!args && !strcmp(key, "id")) {
      field = AGENT_JSON_ID;
      if (!parse_number(cursor, &request->id)) return 0;
    } else if (!args && !strcmp(key, "op")) {
      field = AGENT_JSON_OP;
      if (!parse_string(cursor, request->op, sizeof(request->op))) return 0;
    } else if (!args && !strcmp(key, "args")) {
      field = AGENT_JSON_ARGS;
      if (!parse_object(cursor, request, 1)) return 0;
    } else if (args && !strcmp(key, "path")) {
      field = AGENT_JSON_PATH;
      if (!parse_string(cursor, request->path, sizeof(request->path))) return 0;
    } else if (args && !strcmp(key, "offset")) {
      field = AGENT_JSON_OFFSET;
      if (!parse_number(cursor, &request->offset)) return 0;
    } else if (args && !strcmp(key, "size")) {
      field = AGENT_JSON_SIZE;
      if (!parse_number(cursor, &request->size)) return 0;
    } else {
      return 0;
    }
    if (request->fields & field)
      return 0;
    request->fields |= field;
  } while (consume(cursor, ','));
  return consume(cursor, '}');
}

int agent_json_parse(const uint8_t *input, size_t length,
                     struct agent_request *request)
{
  struct cursor cursor;
  if (!input || !request)
    return 0;
  memset(request, 0, sizeof(*request));
  cursor.current = input;
  cursor.end = input + length;
  if (!parse_object(&cursor, request, 0))
    return 0;
  skip_space(&cursor);
  return cursor.current == cursor.end &&
         (request->fields & (AGENT_JSON_VERSION | AGENT_JSON_ID | AGENT_JSON_OP)) ==
           (AGENT_JSON_VERSION | AGENT_JSON_ID | AGENT_JSON_OP) &&
         request->version == 1 && request->id != 0;
}
