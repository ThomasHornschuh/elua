#include "platform_conf.h"
#if defined(BUILD_LWIP) && defined(ELUA_PLATFORM_BONFIRE) &&                   \
    defined(BUILD_SHELL)
#include "elua_stdio.h"
#include "lwip/apps/tftp_server.h"
#include "lwip/dhcp.h"
#include "shell.h"
#include <ctype.h>
#include <string.h>

const char shell_help_summary_tftp[] = "serve /mmc/tftp/ over TFTP";
const char shell_help_tftp[] =
    "[stop]\n  Serve one binary transfer at a time on UDP 69.\n";

static void *open_file(const char *name, const char *mode, u8_t write) {
  char path[112];
  if (!*name || strlen(name) >= 96 || !strcmp(name, ".") ||
      !strcmp(name, "..") || (strcmp(mode, "octet") && strcmp(mode, "OCTET")))
    return NULL;
  for (const char *c = name; *c; ++c)
    if (!isalnum((unsigned char)*c) && !strchr("._-", *c))
      return NULL;
  snprintf(path, sizeof path, "/mmc/tftp/%s", name);
  return elua_fopen(path, write ? "wb" : "rb");
}
static void close_file(void *file) { fclose(file); }
static int read_file(void *file, void *buf, int len) {
  int n = fread(buf, 1, len, file);
  return ferror((FILE *)file) ? -1 : n;
}
static int write_file(void *file, struct pbuf *p) {
  for (; p; p = p->next)
    if (fwrite(p->payload, 1, p->len, file) != p->len)
      return -1;
  return fflush(file);
}
static void transfer_error(void *file, int err, const char *msg, int len) {
  printf("TFTP peer error %d\n", err);
}
void shell_tftp(int argc, char **argv) {
  static int running;
  static const struct tftp_context ops = {open_file, close_file, read_file,
                                          write_file, transfer_error};
  if (argc == 2 && !strcmp(argv[1], "stop")) {
    if (running)
      tftp_cleanup();
    running = 0;
    puts("TFTP stopped");
  } else if (argc != 1)
    SHELL_SHOW_HELP(tftp);
  else if (running)
    puts("TFTP already running");
  else if (!dhcp_supplied_address(netif_default))
    puts("TFTP: waiting for DHCP");
  else if (tftp_init_server(&ops) != ERR_OK)
    puts("TFTP: start failed");
  else {
    running = 1;
    puts("TFTP: serving /mmc/tftp/ on UDP 69");
  }
}
#endif
