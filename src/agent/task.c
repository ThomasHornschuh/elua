#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#include "elua_agent_ws.h"
#include "elua_picotcp.h"
#include "handshake.h"
#include "random.h"
#include "task.h"
#include "pico_socket.h"
#include "pico_ipv4.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* This task is called cooperatively after the PicoTCP stack tick. Socket
 * callbacks only record events; no callback calls into Lua or the shell. */
enum task_state { OFF, WAIT, CONNECTING, UPGRADE, ONLINE, CLOSING, LOCAL_CLOSE, WAIT_CLOSE };
static enum task_state state;
static const char *states[] = { "off", "waiting", "connecting", "handshake",
                                "online", "closing", "closing", "closing" };
static struct pico_socket *sock;
static struct pico_ip4 address;
static char key[65], host[16], accept_key[29];
static unsigned port, enabled, delay = 1;
static uint32_t deadline;
static uint16_t events;
static uint8_t rx[ELUA_AGENT_WS_MAX_PAYLOAD + 8], tx[sizeof(rx)];
static size_t received, sent, queued;

/* Use the eLua system timer on every target, including the simulator. The
 * platform supplies microseconds; converting to uint32 milliseconds keeps
 * the existing wrap-safe deadline comparisons and matches the embedded
 * PicoTCP clock. Do not use the PicoTCP POSIX gettimeofday implementation. */
static uint32_t task_now_ms(void)
{
  return (uint32_t)(platform_timer_read_sys() / 1000u);
}

/* A reset releases all socket and operation resources. Unexpected failures
 * enter bounded backoff; explicit disconnect leaves the task disabled. */
static void reset(void)
{
  struct pico_socket *old = sock;
  sock = NULL;
  events = 0;
  received = sent = queued = 0;
  memset(tx, 0, sizeof(tx));
  elua_agent_abort_file();
  if (old) pico_socket_close(old);
  state = enabled ? WAIT : OFF;
  deadline = task_now_ms() + delay * 1000u;
  if (delay < 16) delay *= 2;
}

static void wakeup(uint16_t event, struct pico_socket *socket)
{
  if (socket == sock) events |= event;
}

int elua_agent_send(uint8_t opcode, const void *payload, size_t size)
{
  uint8_t mask[4];
  if (queued || !agent_random_bytes(mask, sizeof(mask))) return 0;
  queued = elua_agent_ws_encode(tx, sizeof(tx), opcode, payload, size, mask);
  sent = 0;
  return queued != 0;
}

static int begin_handshake(void)
{
  uint8_t nonce[16];
  char headers[160];
  int count;
  if (!agent_random_bytes(nonce, sizeof(nonce))) return 0;
  count = snprintf(headers, sizeof(headers),
                   "Authorization: Bearer %s\r\nX-ELua-Agent-Protocol: 1\r\n", key);
  if (count < 0 || (size_t)count >= sizeof(headers)) return 0;
  queued = agent_handshake_request(tx, sizeof(tx), host, port,
                                   "/v1/agent/connect", headers, nonce, accept_key);
  memset(headers, 0, sizeof(headers));
  if (!queued) return 0;
  sent = 0;
  state = UPGRADE;
  return 1;
}

/* A queued frame or HTTP request may require multiple PicoTCP writes. */
static int flush_output(void)
{
  int count;
  if (!queued) return 1;
  count = pico_socket_write(sock, tx + sent, queued - sent);
  if (count < 0) return -1;
  sent += count;
  if (sent != queued) return 0;
  memset(tx, 0, queued);
  sent = queued = 0;
  return 1;
}

static void protocol_close(uint32_t now)
{
  const uint8_t code[] = { 3, 234 }; /* RFC 6455 protocol error 1002. */
  elua_agent_send(8, code, sizeof(code));
  state = CLOSING;
  deadline = now + 1000;
}

/* Process at most one received frame per tick. Unconsumed data remains in the
 * bounded receive buffer, including a frame following the HTTP handshake. */
static void process_input(uint32_t now)
{
  int result;
  size_t used;
  result = pico_socket_read(sock, rx + received, sizeof(rx) - received);
  if (result < 0) { reset(); return; }
  received += result;
  if (state == UPGRADE) {
    result = agent_handshake_response(rx, received, sizeof(rx), accept_key, &used);
    if (result < 0) { reset(); return; }
    if (!result) return;
    state = ONLINE;
    delay = 1;
  } else {
    struct elua_agent_ws_frame frame;
    result = elua_agent_ws_decode(rx, received, &frame, &used);
    if (!result) return;
    if (state == WAIT_CLOSE) {
      if (result < 0 || frame.opcode == 8) { reset(); return; }
      /* Do not execute requests after a local disconnect. */
    } else if (result < 0 ||
               ((frame.opcode == 1 || frame.opcode == 2) &&
                !elua_agent_rpc(frame.opcode, frame.payload, frame.length))) {
      protocol_close(now);
      return;
    }
    if (state != WAIT_CLOSE && frame.opcode == 9 &&
        !elua_agent_send(10, frame.payload, frame.length)) { reset(); return; }
    if (frame.opcode == 8) {
      elua_agent_send(8, frame.payload, frame.length);
      state = CLOSING;
      deadline = now + 1000;
    }
  }
  memmove(rx, rx + used, received - used);
  received -= used;
}

void elua_agent_tick(void)
{
  uint32_t now = task_now_ms();
  int result;
  if (state == OFF) return;
  if (state == WAIT) {
    if ((int32_t)(now - deadline) < 0) return;
    state = CONNECTING;
    deadline = now + 10000;
    sock = pico_socket_open(elua_pico_get_stack(), PICO_PROTO_IPV4, PICO_PROTO_TCP, wakeup);
    if (!sock || pico_socket_connect(sock, &address, short_be(port)) < 0) reset();
    return;
  }
  if ((events & (PICO_SOCK_EV_FIN | PICO_SOCK_EV_ERR | PICO_SOCK_EV_CLOSE)) ||
      (state != ONLINE && (int32_t)(now - deadline) >= 0)) { reset(); return; }
  if (state == CONNECTING) {
    if (!(events & PICO_SOCK_EV_CONN)) return;
    if (!begin_handshake()) { reset(); return; }
  }
  events = 0;
  result = flush_output();
  if (result < 0) { reset(); return; }
  if (!result) return;
  if (state == CLOSING) { reset(); return; }
  if (state == LOCAL_CLOSE) {
    const uint8_t normal[] = { 3, 232 }; /* RFC 6455 normal closure 1000. */
    if (!elua_agent_send(8, normal, sizeof(normal))) { reset(); return; }
    state = WAIT_CLOSE;
    return;
  }
  process_input(now);
}

const char *agent_task_status(void) { return states[state]; }
int agent_task_is_off(void) { return state == OFF; }
int agent_task_is_configured(void) { return port && key[0]; }

void agent_task_disconnect(void)
{
  enabled = 0;
  if (state == ONLINE) {
    elua_agent_abort_file();
    state = LOCAL_CLOSE;
    deadline = task_now_ms() + 2000;
  } else if (state != LOCAL_CLOSE && state != WAIT_CLOSE) {
    reset();
  }
}

void agent_task_connect(void)
{
  if (state == OFF) {
    enabled = 1;
    delay = 1;
    state = WAIT;
    deadline = task_now_ms();
  } else if (state == LOCAL_CLOSE || state == WAIT_CLOSE) {
    enabled = 1; /* Reconnect after the outstanding close handshake. */
  }
}

int agent_task_set_key(const char *text)
{
  size_t i, length = strlen(text);
  if (!length || length >= sizeof(key)) return 0;
  for (i = 0; i < length; ++i)
    if (!isalnum((unsigned char)text[i]) && !strchr("._~-", text[i])) return 0;
  memset(key, 0, sizeof(key));
  memcpy(key, text, length);
  return 1;
}

int agent_task_configure(const char *text, const char *port_text)
{
  char *end;
  long value = strtol(port_text, &end, 10);
  uint32_t ip;
  if (*end || value <= 0 || value > 65535 || strlen(text) >= sizeof(host) ||
      pico_string_to_ipv4(text, &ip)) return 0;
  address.addr = ip;
  strcpy(host, text);
  port = (unsigned)value;
  return 1;
}
#endif
