/* PicoTCP owns the socket. All callbacks are independent of Lua state. */
#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent_nonce.h"
#include "elua_agent.h"
#include "elua_agent_ws.h"
#include "elua_picotcp.h"
#include "pico_socket.h"
#include "pico_ipv4.h"
#ifdef ELUA_SIMULATOR
#include <sys/random.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static enum { OFF, WAIT, CONNECTING, UPGRADE, ONLINE, CLOSING, LOCAL_CLOSE, WAIT_CLOSE } state;
static const char *states[]={"off","waiting","connecting","handshake","online","closing","closing","closing"};
static struct pico_socket *sock;
static struct pico_ip4 address;
static char key[65], host[16], accept_key[29];
static unsigned port, enabled, delay=1;
static uint32_t deadline;
static uint16_t events;
static uint8_t rx[ELUA_AGENT_WS_MAX_PAYLOAD+8], tx[sizeof(rx)];
static size_t received, sent, queued;

#ifdef ELUA_SIMULATOR
static int random_bytes(uint8_t *out,size_t n) {
  return getrandom(out,n,0)==(ssize_t)n;
}
#else
/* No hardware RNG on the Arty. Never use the bearer token (visible on ws),
 * pico_rand(), a clock or a fixed boot seed to generate client masks. */
static uint8_t seed[32];
static uint32_t counter;
static int seeded;
static int hexval(char c) {
  if (c>='0' && c<='9') return c-'0';
  if (c>='a' && c<='f') return c-'a'+10;
  if (c>='A' && c<='F') return c-'A'+10;
  return -1;
}
static int set_seed(const char *text) {
  size_t i;
  if (seeded || strlen(text)!=64) return 0;
  for (i=0;i<64;i++) if (hexval(text[i])<0) return 0;
  for (i=0;i<32;i++) seed[i]=(uint8_t)((hexval(text[i*2])<<4)|hexval(text[i*2+1]));
  seeded=1; return 1;
}
static int random_bytes(uint8_t *out,size_t n) {
  uint8_t block[64];
  if (!seeded || n>sizeof(block) || counter==UINT32_MAX) return 0;
  elua_agent_random_block(seed,counter++,block);
  memcpy(out,block,n); return 1;
}
#endif

static void reset(void) {
  struct pico_socket *old=sock;
  sock=NULL; events=0; received=sent=queued=0; memset(tx,0,sizeof(tx));
  elua_agent_abort_file();
  if (old) pico_socket_close(old);
  state=enabled ? WAIT : OFF;
  deadline=PICO_TIME_MS()+delay*1000u;
  if (delay<16) delay*=2;
}
static void wakeup(uint16_t ev,struct pico_socket *s) {
  if (s==sock) events|=ev;
}
int elua_agent_send(uint8_t opcode,const void *payload,size_t size) {
  uint8_t mask[4];
  if (queued || !random_bytes(mask,sizeof(mask))) return 0;
  queued=elua_agent_ws_encode(tx,sizeof(tx),opcode,payload,size,mask); sent=0;
  return queued!=0;
}
static int handshake(void) {
  uint8_t nonce[16]; char encoded[25]; int n;
  if (!random_bytes(nonce,sizeof(nonce))) return 0;
  elua_agent_keys(nonce,encoded,accept_key);
  n=snprintf((char *)tx,sizeof(tx),"GET /v1/agent/connect HTTP/1.1\r\nHost: %s:%u\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\nAuthorization: Bearer %s\r\nX-ELua-Agent-Protocol: 1\r\n\r\n",host,port,encoded,key);
  if (n<0 || n>=sizeof(tx)) return 0;
  queued=n; sent=0; state=UPGRADE; return 1;
}
/* HTTP tokens are case-insensitive. Connection may include keep-alive as
 * well as Upgrade, in either order. Never accept a substring match. */
static int has_token(const char *value,const char *token) {
  const char *end,*next;
  size_t len=strlen(token);
  while (*value) {
    while (*value==' ' || *value=='\t') ++value;
    next=strchr(value,',');
    end=next ? next : value+strlen(value);
    while (end>value && (end[-1]==' ' || end[-1]=='\t')) --end;
    if ((size_t)(end-value)==len && !strncasecmp(value,token,len)) return 1;
    if (!next) break;
    value=next+1;
  }
  return 0;
}
static int upgraded(size_t *used) {
  char *p,*end,*line; unsigned flags=0;
  /* Search only the HTTP prefix: a frame may follow the headers. */
  for (*used=4; *used<=received; ++*used) if (!memcmp(rx+*used-4,"\r\n\r\n",4)) break;
  if (*used>received) return received==sizeof(rx) ? -1 : 0;
  if (memchr(rx,0,*used)) return -1;
  rx[*used-2]=0;
  line=(char *)rx; end=strstr(line,"\r\n"); if (!end) return -1;
  *end=0; if (strncmp(line,"HTTP/1.1 101 ",13)) return -1;
  for (line=end+2; *line; line=end+2) {
    end=strstr(line,"\r\n"); if (!end) return -1; *end=0;
    p=strchr(line,':'); if (!p) return -1; *p++=0; while (*p==' ' || *p=='\t') ++p;
    if (!strcasecmp(line,"Upgrade") && has_token(p,"websocket")) flags|=1;
    if (!strcasecmp(line,"Connection") && has_token(p,"upgrade")) flags|=2;
    if (!strcasecmp(line,"Sec-WebSocket-Accept")) {
      size_t len=strlen(p);
      while (len && (p[len-1]==' ' || p[len-1]=='\t')) p[--len]=0;
      if ((flags&4) || strcmp(p,accept_key)) return -1;
      flags|=4;
    }
    /* Neither extension nor subprotocol negotiation was requested. */
    if (!strcasecmp(line,"Sec-WebSocket-Extensions") || !strcasecmp(line,"Sec-WebSocket-Protocol")) return -1;
  }
  return flags==7 ? 1 : -1;
}
void elua_agent_tick(void) {
  uint32_t now=PICO_TIME_MS(); int n; size_t used;
  if (state==OFF) return;
  if (state==WAIT) {
    if ((int32_t)(now-deadline)<0) return;
    state=CONNECTING; deadline=now+10000;
    sock=pico_socket_open(elua_pico_get_stack(),PICO_PROTO_IPV4,PICO_PROTO_TCP,wakeup);
    if (!sock || pico_socket_connect(sock,&address,short_be(port))<0) reset();
    return;
  }
  if ((events & (PICO_SOCK_EV_FIN|PICO_SOCK_EV_ERR|PICO_SOCK_EV_CLOSE)) ||
      (state!=ONLINE && (int32_t)(now-deadline)>=0)) { reset(); return; }
  if (state==CONNECTING) {
    if (!(events&PICO_SOCK_EV_CONN)) return;
    if (!handshake()) { reset(); return; }
  }
  events=0;
  if (queued) {
    n=pico_socket_write(sock,tx+sent,queued-sent);
    if (n<0) { reset(); return; }
    sent+=n;
    if (sent!=queued) return;
    memset(tx,0,queued); sent=queued=0;
  }
  if (state==CLOSING) { reset(); return; }
  if (state==LOCAL_CLOSE) {
    const uint8_t normal[]={3,232}; /* 1000, normal closure */
    if (!elua_agent_send(8,normal,sizeof(normal))) { reset(); return; }
    state=WAIT_CLOSE;
    return;
  }
  n=pico_socket_read(sock,rx+received,sizeof(rx)-received);
  if (n<0) { reset(); return; }
  received+=n;
  if (state==UPGRADE) {
    n=upgraded(&used);
    if (n<0) { reset(); return; }
    if (!n) return;
    state=ONLINE; delay=1;
  } else {
    struct elua_agent_ws_frame f;
    n=elua_agent_ws_decode(rx,received,&f,&used);
    if (!n) return;
    if (state==WAIT_CLOSE) {
      if (n<0 || f.opcode==8) { reset(); return; }
      /* Do not execute requests after a local disconnect. */
    } else if (n<0 || (f.opcode==1 || f.opcode==2 ? !elua_agent_rpc(f.opcode,f.payload,f.length) : 0)) {
      uint8_t code[]={3,234}; /* protocol error 1002 */
      elua_agent_send(8,code,2); state=CLOSING; deadline=now+1000; return;
    }
    if (state!=WAIT_CLOSE && f.opcode==9 && !elua_agent_send(10,f.payload,f.length)) { reset(); return; }
    if (f.opcode==8) { elua_agent_send(8,f.payload,f.length); state=CLOSING; deadline=now+1000; }
  }
  memmove(rx,rx+used,received-used); received-=used;
}
void shell_agent(int argc,char **argv) {
  if (argc==2 && !strcmp(argv[1],"status")) { printf("agent: %s\n",states[state]); return; }
  if (argc==2 && !strcmp(argv[1],"disconnect")) {
    enabled=0;
    if (state==ONLINE) {
      elua_agent_abort_file();
      state=LOCAL_CLOSE; deadline=PICO_TIME_MS()+2000;
    } else if (state!=LOCAL_CLOSE && state!=WAIT_CLOSE) reset();
    return;
  }
  if (argc==2 && !strcmp(argv[1],"connect") && port && key[0]) {
#ifndef ELUA_SIMULATOR
    if (!seeded) { puts("Provision a fresh seed first: agent seed HEX64"); return; }
#endif
    if (state==OFF) { enabled=1; delay=1; state=WAIT; deadline=PICO_TIME_MS(); }
    else if (state==LOCAL_CLOSE || state==WAIT_CLOSE) enabled=1; /* reconnect after Close */
    return;
  }
  if (state!=OFF) { puts("Disconnect before changing agent settings"); return; }
#ifndef ELUA_SIMULATOR
  if (argc==3 && !strcmp(argv[1],"seed")) {
    if (!set_seed(argv[2])) puts("Expected 64 hex digits, once per boot");
    return;
  }
#endif
  if (argc==3 && !strcmp(argv[1],"key")) {
    size_t i,n=strlen(argv[2]);
    if (n && n<sizeof(key)) {
      for (i=0;i<n;++i) if (!isalnum((unsigned char)argv[2][i]) && !strchr("._~-",argv[2][i])) break;
      if (i==n) { memset(key,0,sizeof(key)); memcpy(key,argv[2],n); return; }
    }
  }
  if (argc==4 && !strcmp(argv[1],"configure")) {
    char *end; long p=strtol(argv[3],&end,10); uint32_t ip;
    if (!*end && p>0 && p<=65535 && strlen(argv[2])<sizeof(host) && !pico_string_to_ipv4(argv[2],&ip)) {
      address.addr=ip; strcpy(host,argv[2]); port=p; return;
    }
  }
  puts("agent key TOKEN | configure IPv4 PORT | connect | disconnect | status");
#ifndef ELUA_SIMULATOR
  puts("agent seed HEX64 (fresh host-generated entropy, once per boot)");
#endif
}
#endif /* ELUA_MANAGEMENT_AGENT */
