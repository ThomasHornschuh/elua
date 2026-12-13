#include "platform_conf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include "shell.h"
#include "common.h"
#include "type.h"
#include "elua_stdio.h"

#if defined(BUILD_PICOTCP) && defined(BUILD_TFTP)

#include "elua_picotcp.h"
#include "pico_ipv4.h"
#include "pico_tftp.h"

const char shell_help_tftp[] = "\n";
const char shell_help_summary_tftp[] = "start the PicoTCP-NG TFTP server for /mmc/tftp";

#ifndef ELUA_TFTP_PATHPREFIX
#define ELUA_TFTP_PATHPREFIX "/mmc/tftp/"
#endif

#define ELUA_TFTP_FILENAME_MAX 96

typedef struct {
  FILE *file;
  uint16_t opcode;
  uint8_t buffer[PICO_TFTP_PAYLOAD_SIZE];
} tftp_file_context;

/* The server accepts a basename only.  This prevents a peer on the (trusted)
 * TFTP network from escaping ELUA_TFTP_PATHPREFIX through an absolute path or
 * a parent-directory component. */
static int tftp_filename_is_safe(const char *filename)
{
  size_t len;
  size_t i;

  if (!filename || !*filename || strchr(filename, '/') || strchr(filename, '\\'))
    return 0;
  len = strlen(filename);
  if (len >= ELUA_TFTP_FILENAME_MAX || !strcmp(filename, ".") || !strcmp(filename, ".."))
    return 0;
  for (i = 0; i < len; ++i)
    if (!isalnum((unsigned char)filename[i]) && filename[i] != '.' &&
        filename[i] != '_' && filename[i] != '-')
      return 0;
  return 1;
}

static void tftp_close_context(tftp_file_context *context)
{
  if (context->file)
    fclose(context->file);
  free(context);
}

static tftp_file_context *tftp_open_file(const char *filename, const char *mode,
                                         uint16_t opcode)
{
  char path[sizeof(ELUA_TFTP_PATHPREFIX) + ELUA_TFTP_FILENAME_MAX];
  tftp_file_context *context;
  int result;

  result = snprintf(path, sizeof(path), "%s%s", ELUA_TFTP_PATHPREFIX, filename);
  if (result < 0 || (size_t)result >= sizeof(path))
    return NULL;

  context = malloc(sizeof(*context));
  if (!context)
    return NULL;
  context->file = elua_fopen(path, mode);
  if (!context->file) {
    printf("TFTP: cannot open %s: %s\n", path, strerror(errno));
    free(context);
    return NULL;
  }
  context->opcode = opcode;
  return context;
}

static int tftp_transfer_callback(struct pico_tftp_session *session,
                                  uint16_t event, uint8_t *block,
                                  int32_t length, void *arg)
{
  tftp_file_context *context = (tftp_file_context *)arg;
  size_t count;

  if (event != PICO_TFTP_EV_OK) {
    printf("TFTP: transfer aborted (event %u): %s\n", (unsigned)event,
           block ? (char *)block : "no diagnostic");
    tftp_close_context(context);
    return -1;
  }

  if (context->opcode == PICO_TFTP_RRQ) {
    count = fread(context->buffer, 1, sizeof(context->buffer), context->file);
    if (ferror(context->file)) {
      printf("TFTP: read failure; aborting transfer\n");
      tftp_close_context(context);
      pico_tftp_abort(session, TFTP_ERR_EACC, "Local read failure");
      return -1;
    }
    if (pico_tftp_send(session, context->buffer, (int32_t)count) < 0) {
      printf("TFTP: unable to send file data; aborting transfer\n");
      tftp_close_context(context);
      pico_tftp_abort(session, TFTP_ERR_UNDEF, "Unable to send file data");
      return -1;
    }
    if (count < sizeof(context->buffer)) {
      printf("TFTP: download complete\n");
      tftp_close_context(context);
    }
    return 0;
  }

  if (length < 0 || fwrite(block, 1, (size_t)length, context->file) != (size_t)length) {
    printf("TFTP: local write failure; aborting transfer\n");
    tftp_close_context(context);
    pico_tftp_abort(session, TFTP_ERR_EACC, "Local write failure");
    return -1;
  }
  if (length < PICO_TFTP_PAYLOAD_SIZE) {
    printf("TFTP: upload complete\n");
    tftp_close_context(context);
  }
  return 0;
}

static void tftp_server_callback(union pico_address *address, uint16_t port,
                                 uint16_t opcode, char *filename, int32_t length)
{
  struct pico_stack *stack = elua_pico_get_stack();
  struct pico_tftp_session *session;
  tftp_file_context *context;
  const char *mode;

  (void)length;
  if (!stack)
    return;
  if (!tftp_filename_is_safe(filename)) {
    printf("TFTP: rejected unsafe filename\n");
    pico_tftp_reject_request(stack, address, port, TFTP_ERR_EACC,
                             "Only simple filenames are permitted");
    return;
  }

  if (opcode == PICO_TFTP_RRQ)
    mode = "rb";
  else if (opcode == PICO_TFTP_WRQ)
    mode = "wb";
  else {
    pico_tftp_reject_request(stack, address, port, TFTP_ERR_EILL, "Unsupported request");
    return;
  }

  context = tftp_open_file(filename, mode, opcode);
  if (!context) {
    pico_tftp_reject_request(stack, address, port,
                             opcode == PICO_TFTP_RRQ ? TFTP_ERR_ENOENT : TFTP_ERR_EACC,
                             opcode == PICO_TFTP_RRQ ? "File not found" : "Cannot create file");
    return;
  }

  session = pico_tftp_session_setup(stack, address, PICO_PROTO_IPV4);
  if (!session) {
    printf("TFTP: cannot create transfer session\n");
    tftp_close_context(context);
    pico_tftp_reject_request(stack, address, port, TFTP_ERR_UNDEF, "No transfer session");
    return;
  }

  if ((opcode == PICO_TFTP_RRQ &&
       pico_tftp_start_tx(stack, session, port, filename, tftp_transfer_callback, context) != 0) ||
      (opcode == PICO_TFTP_WRQ &&
       pico_tftp_start_rx(stack, session, port, filename, tftp_transfer_callback, context) != 0)) {
    printf("TFTP: cannot start transfer\n");
    tftp_close_context(context);
    pico_tftp_reject_request(stack, address, port, TFTP_ERR_UNDEF, "Cannot start transfer");
    return;
  }

  printf("TFTP: %s %s\n", opcode == PICO_TFTP_RRQ ? "serving" : "receiving", filename);
}

void shell_tftp(int argc, char **argv)
{
  (void)argv;
  if (argc != 1) {
    SHELL_SHOW_HELP(tftp);
    return;
  }
  if (elua_pico_tftp_listen(tftp_server_callback) != 0) {
    printf("TFTP: server already running or could not start\n");
    return;
  }
  printf("TFTP: server listening on UDP port 69 at %s\n", ELUA_TFTP_PATHPREFIX);
}

#else

const char shell_help_tftp[] = "";
const char shell_help_summary_tftp[] = "";

void shell_tftp(int argc, char **argv)
{
  shellh_not_implemented_handler(argc, argv);
}

#endif
