#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#include "elua_agent_ws.h"
#include "filesystem.h"
#include "elua_stdio.h"
#include "devman.h"
#include <stdio.h>
#include <string.h>

#define FILE_LIMIT (16u * 1024u * 1024u)
#define CHUNK_SIZE 512u
#define STREAM_HEADER_SIZE 9u

/* One directory or file stream may own the transport at a time. This state
 * is released on stream completion and every transport shutdown path. */
static FILE *file;
static DM_DIR *directory;
static unsigned page_size;
static unsigned owner, offset, total;
static int writing;
static char body[ELUA_AGENT_WS_MAX_PAYLOAD];

static int reply(unsigned id, const char *result)
{
  static char message[ELUA_AGENT_WS_MAX_PAYLOAD + 1];
  int count = snprintf(message, sizeof(message),
                       "{\"v\":1,\"id\":%u,\"type\":\"result\",\"result\":%s}",
                       id, result);
  return count > 0 && (size_t)count < sizeof(message) &&
         elua_agent_send(1, message, (size_t)count);
}

static int error(unsigned id, const char *code)
{
  char message[160];
  int count = snprintf(message, sizeof(message),
                       "{\"v\":1,\"id\":%u,\"type\":\"error\","
                       "\"code\":\"%s\",\"message\":\"%s\"}", id, code, code);
  return count > 0 && (size_t)count < sizeof(message) &&
         elua_agent_send(1, message, (size_t)count);
}

void elua_agent_abort_file(void)
{
  if (file) fclose(file);
  if (directory) dm_closedir(directory);
  file = NULL;
  directory = NULL;
  page_size = owner = offset = total = 0;
  writing = 0;
}

/* The simulator's elua_fopen falls back to the host filesystem for unknown
 * devices. Only permit registered device paths with a nonempty filename. */
static int device_file(const char *path)
{
  const char *slash = strchr(path + 1, '/');
  int i;
  if (!slash || !slash[1]) return 0;
  for (i = 0; i < dm_get_num_devices(); ++i) {
    const char *name = dm_get_instance_at(i)->name;
    if (strlen(name) == (size_t)(slash - path) && !strncmp(name, path, slash - path))
      return 1;
  }
  return 0;
}

static int list_page(unsigned id)
{
  struct dm_dirent *entry;
  unsigned count = 0;
  size_t used = sizeof("{\"entries\":[") - 1;
  strcpy(body, "{\"entries\":[");
  for (;;) {
    const unsigned char *name;
    int length;
    /* Do not advance the directory cursor until the largest possible name,
     * page suffix, and RPC envelope can fit in the remaining frame. */
    if (page_size && count &&
        (count >= page_size || sizeof(body) - used < DM_MAX_FNAME_LENGTH + 160u)) {
      offset += count;
      snprintf(body + used, sizeof(body) - used, "],\"next\":%u}", offset);
      return reply(id, body);
    }
    entry = dm_readdir(directory);
    if (!entry) break;
    name = (const unsigned char *)entry->fname;
    while (*name && *name >= 32 && *name < 127 && *name != '"' && *name != '\\')
      ++name;
    if (*name) {
      elua_agent_abort_file();
      return error(id, "unsupported_name");
    }
    length = snprintf(body + used, sizeof(body) - used,
                      "%s{\"name\":\"%s\",\"type\":\"%s\",\"size\":%lu}",
                      count ? "," : "", entry->fname,
                      DM_DIRENT_IS_DIR(entry) ? "directory" : "file",
                      (unsigned long)entry->fsize);
    if (length < 0 || used + length + 64 >= sizeof(body)) {
      elua_agent_abort_file();
      return error(id, "too_large");
    }
    used += length;
    ++count;
  }
  elua_agent_abort_file();
  strcpy(body + used, "]}");
  return reply(id, body);
}

static void put32(uint8_t *destination, unsigned value)
{
  destination[0] = value >> 24;
  destination[1] = value >> 16;
  destination[2] = value >> 8;
  destination[3] = value;
}

/* One binary record is accepted or sent per acknowledged offset. */
static int chunk(int receive, const uint8_t *data, size_t length)
{
  uint8_t packet[STREAM_HEADER_SIZE + CHUNK_SIZE];
  unsigned id = owner;
  size_t count = total - offset < CHUNK_SIZE ? total - offset : CHUNK_SIZE;
  put32(packet, id);
  packet[4] = 1;
  put32(packet + 5, offset);
  if (receive) {
    if (length <= STREAM_HEADER_SIZE || length - STREAM_HEADER_SIZE > count ||
        memcmp(data, packet, STREAM_HEADER_SIZE)) return 0;
    count = length - STREAM_HEADER_SIZE;
    if (fwrite(data + STREAM_HEADER_SIZE, 1, count, file) != count) goto failed;
    offset += count;
    snprintf(body, sizeof(body), "{\"offset\":%u}", offset);
    return reply(id, body);
  }
  if (!count) {
    elua_agent_abort_file();
    return reply(id, "{\"stream\":\"end\"}");
  }
  if (fread(packet + STREAM_HEADER_SIZE, 1, count, file) != count) goto failed;
  offset += count;
  return elua_agent_send(2, packet, STREAM_HEADER_SIZE + count);
failed:
  elua_agent_abort_file();
  return error(id, "io_error");
}

int agent_fs_active(void) { return file != NULL || directory != NULL; }
unsigned agent_fs_owner(void) { return owner; }

int agent_fs_binary(const uint8_t *data, size_t length)
{
  return file && writing && chunk(1, data, length);
}

int agent_fs_request(const struct agent_request *request)
{
  const struct agent_request *r = request;
  long size;
  if (directory) {
    if (owner != r->id) return error(r->id, "busy");
    if (strcmp(r->op, "fs.list.next") || !(r->fields & AGENT_JSON_OFFSET) ||
        r->offset != offset) return 0;
    return list_page(r->id);
  }
  if (file) {
    if (owner != r->id) return error(r->id, "busy");
    if (!writing && !strcmp(r->op, "stream.ack") &&
        (r->fields & AGENT_JSON_OFFSET) && r->offset == offset)
      return chunk(0, NULL, 0);
    if (writing && !strcmp(r->op, "fs.write.end") && offset == total) {
      int result = fclose(file);
      file = NULL;
      elua_agent_abort_file();
      return result ? error(r->id, "io_error") : reply(r->id, "{\"stream\":\"end\"}");
    }
    return 0;
  }
  if ((strncmp(r->path, "/mmc", 4) && strncmp(r->path, "/rom", 4)) ||
      (r->path[4] && r->path[4] != '/') || strstr(r->path, "..") || strchr(r->path, ':'))
    return error(r->id, "invalid_path");
  if (!strcmp(r->op, "fs.list")) {
    directory = dm_opendir(r->path);
    if (!directory) return error(r->id, "not_found");
    owner = r->id;
    offset = 0;
    page_size = r->size; /* Zero keeps the original single-response contract. */
    return list_page(r->id);
  }
  if (!device_file(r->path)) return error(r->id, "invalid_path");
  if (!strcmp(r->op, "fs.write.begin")) {
    if (strncmp(r->path, "/mmc/", 5)) return error(r->id, "read_only");
    if (!(r->fields & AGENT_JSON_SIZE) || r->size > FILE_LIMIT) return error(r->id, "too_large");
    file = elua_fopen(r->path, "wb");
    if (!file) return error(r->id, "write_failed");
    writing = 1;
    total = r->size;
  } else if (!strcmp(r->op, "fs.read.begin")) {
    file = elua_fopen(r->path, "rb");
    if (!file) return error(r->id, "not_found");
    if (fseek(file, 0, SEEK_END) || (size = ftell(file)) < 0 || size > FILE_LIMIT ||
        fseek(file, 0, SEEK_SET)) {
      elua_agent_abort_file();
      return error(r->id, "io_error");
    }
    total = (unsigned)size;
  } else {
    return error(r->id, "unknown_operation");
  }
  owner = r->id;
  offset = 0;
  snprintf(body, sizeof(body), "{\"stream\":\"begin\",\"size\":%u}", total);
  return reply(owner, body);
}
#endif
