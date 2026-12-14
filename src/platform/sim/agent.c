/* Simulator agent. PicoTCP owns the socket; Linux supplies only entropy and
 * the handshake digest. All callbacks are independent of Lua state. */
#include "platform_conf.h"
#include "elua_agent.h"
#include "elua_agent_ws.h"
#include "elua_picotcp.h"
#include "pico_socket.h"
#include "pico_ipv4.h"
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <sys/random.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static enum { OFF, WAIT, CONNECTING, UPGRADE, ONLINE, CLOSING } state;
static const char *states[]={"off","waiting","connecting","handshake","online","closing"};
static struct pico_socket *sock;
static struct pico_ip4 address;
static char key[65], host[16], accept_key[29];
static unsigned port, enabled, delay=1;
static uint32_t deadline;
static uint16_t events;
static uint8_t rx[ELUA_AGENT_WS_MAX_PAYLOAD+8], tx[sizeof(rx)];
static size_t received, sent, queued;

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
  if (queued || getrandom(mask,sizeof(mask),0)!=sizeof(mask)) return 0;
  queued=elua_agent_ws_encode(tx,sizeof(tx),opcode,payload,size,mask); sent=0;
  return queued!=0;
}
static int handshake(void) {
  unsigned char nonce[16], digest[SHA_DIGEST_LENGTH], encoded[25]; char input[61]; int n;
  if (getrandom(nonce,sizeof(nonce),0)!=sizeof(nonce)) return 0;
  EVP_EncodeBlock(encoded,nonce,sizeof(nonce));
  snprintf(input,sizeof(input),"%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11",encoded);
  if (!SHA1((const unsigned char *)input,60,digest)) return 0;
  EVP_EncodeBlock((unsigned char *)accept_key,digest,sizeof(digest));
  n=snprintf((char *)tx,sizeof(tx),"GET /v1/agent/connect HTTP/1.1\r\nHost: %s:%u\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\nAuthorization: Bearer %s\r\nX-ELua-Agent-Protocol: 1\r\n\r\n",host,port,encoded,key);
  if (n<0 || n>=sizeof(tx)) return 0;
  queued=n; sent=0; state=UPGRADE; return 1;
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
    if (!strcasecmp(line,"Upgrade") && !strcasecmp(p,"websocket")) flags|=1;
    if (!strcasecmp(line,"Connection") && !strcasecmp(p,"Upgrade")) flags|=2;
    if (!strcasecmp(line,"Sec-WebSocket-Accept") && !strcmp(p,accept_key)) flags|=4;
  }
  return flags==7 ? 1 : -1;
}
void elua_agent_tick(void) {
  uint32_t now=PICO_TIME_MS(); int n; size_t used;
  if (!enabled) return;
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
    if (n<0 || (f.opcode==1 || f.opcode==2 ? !elua_agent_rpc(f.opcode,f.payload,f.length) : 0)) {
      uint8_t code[]={3,234}; /* protocol error 1002 */
      elua_agent_send(8,code,2); state=CLOSING; deadline=now+1000; return;
    }
    if (f.opcode==9 && !elua_agent_send(10,f.payload,f.length)) { reset(); return; }
    if (f.opcode==8) { elua_agent_send(8,f.payload,f.length); state=CLOSING; deadline=now+1000; }
  }
  memmove(rx,rx+used,received-used); received-=used;
}
void shell_agent(int argc,char **argv) {
  if (argc==2 && !strcmp(argv[1],"status")) { printf("agent: %s\n",states[state]); return; }
  if (argc==2 && !strcmp(argv[1],"disconnect")) { enabled=0; reset(); return; }
  if (argc==2 && !strcmp(argv[1],"connect") && port && key[0]) {
    if (!enabled) { enabled=1; delay=1; state=WAIT; deadline=PICO_TIME_MS(); }
    return;
  }
  if (enabled) { puts("Disconnect before changing agent settings"); return; }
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
}
