#include "platform_conf.h"
#ifdef ELUA_MANAGEMENT_AGENT
#include "elua_agent.h"
#include "elua_agent_ws.h"
#include "elua_stdio.h"
#include "devman.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>


#define FILE_LIMIT (16u * 1024u * 1024u)
#define CHUNK 512
struct request { unsigned id, version, offset, size, fields; char op[32], path[122]; };
struct cursor { const uint8_t *p, *end; };
static FILE *file;
static DM_DIR *directory;
static unsigned page_size;
static unsigned owner, offset, total;
static int writing;
static char body[ELUA_AGENT_WS_MAX_PAYLOAD];

/* Parse the bounded request schema, independently of JSON key order. All
 * accepted strings in this initial profile are printable unescaped ASCII. */
static void space(struct cursor *c) {
  while (c->p < c->end && strchr(" \r\n\t", *c->p) && *c->p) ++c->p;
}
static int take(struct cursor *c, int want) {
  space(c);
  if (c->p == c->end || *c->p != want) return 0;
  ++c->p; return 1;
}
static int string(struct cursor *c, char *out, size_t cap) {
  size_t n = 0;
  if (!take(c, '"')) return 0;
  while (c->p != c->end && *c->p != '"') {
    unsigned ch = *c->p++;
    if (ch < 32 || ch >= 127 || ch == '\\' || n+1 >= cap) return 0;
    out[n++] = ch;
  }
  out[n] = 0; return take(c, '"');
}
static int number(struct cursor *c, unsigned *out) {
  unsigned n = 0;
  space(c);
  if (c->p == c->end || !isdigit(*c->p)) return 0;
  if (*c->p == '0' && c->end-c->p > 1 && isdigit(c->p[1])) return 0;
  do {
    unsigned d = *c->p++ - '0';
    if (n > (2147483647u-d)/10) return 0;
    n = n*10+d;
  } while (c->p < c->end && isdigit(*c->p));
  *out = n; return 1;
}
static int object(struct cursor *c, struct request *r, int args) {
  char key[12];
  if (!take(c, '{')) return 0;
  if (take(c, '}')) return 1;
  do {
    unsigned bit;
    if (!string(c,key,sizeof(key)) || !take(c, ':')) return 0;
    if (!args && !strcmp(key,"v")) { bit=1; if (!number(c,&r->version)) return 0; }
    else if (!args && !strcmp(key,"id")) { bit=2; if (!number(c,&r->id)) return 0; }
    else if (!args && !strcmp(key,"op")) { bit=4; if (!string(c,r->op,sizeof(r->op))) return 0; }
    else if (!args && !strcmp(key,"args")) { bit=8; if (!object(c,r,1)) return 0; }
    else if (args && !strcmp(key,"path")) { bit=16; if (!string(c,r->path,sizeof(r->path))) return 0; }
    else if (args && !strcmp(key,"offset")) { bit=32; if (!number(c,&r->offset)) return 0; }
    else if (args && !strcmp(key,"size")) { bit=64; if (!number(c,&r->size)) return 0; }
    else return 0;
    if (r->fields & bit) return 0;
    r->fields |= bit;
  } while (take(c, ','));
  return take(c, '}');
}

static int reply(unsigned id, const char *result) {
  static char msg[ELUA_AGENT_WS_MAX_PAYLOAD+1];
  int n = snprintf(msg,sizeof(msg),"{\"v\":1,\"id\":%u,\"type\":\"result\",\"result\":%s}",id,result);
  return n > 0 && n < sizeof(msg) && elua_agent_send(1,msg,n);
}
static int error(unsigned id, const char *code) {
  char msg[160];
  int n = snprintf(msg,sizeof(msg),"{\"v\":1,\"id\":%u,\"type\":\"error\",\"code\":\"%s\",\"message\":\"%s\"}",id,code,code);
  return elua_agent_send(1,msg,n);
}
void elua_agent_abort_file(void) {
  if (file) fclose(file);
  if (directory) dm_closedir(directory);
  directory=NULL; page_size=0;
  file=NULL; owner=offset=total=0; writing=0;
}
/* elua_fopen falls back to host fopen on unmatched paths in the simulator.
 * For file operations insist on a registered device and a nonempty filename. */
static int device_file(const char *path) {
  const char *slash = strchr(path + 1, '/');
  int i;
  if (!slash || !slash[1]) return 0;
  for (i=0; i<dm_get_num_devices(); ++i) {
    const char *name = dm_get_instance_at(i)->name;
    if (strlen(name) == (size_t)(slash-path) && !strncmp(name,path,slash-path)) return 1;
  }
  return 0;
}
static int list_page(unsigned id) {
  struct dm_dirent *e;
  unsigned count=0;
  size_t used=sizeof("{\"entries\":[")-1;
  strcpy(body,"{\"entries\":[");
  for (;;) {
    /* Stop before advancing the cursor if even a maximum-length name may
     * not fit. Reserve room for metadata, the page suffix and RPC envelope. */
    if (page_size && count && (count>=page_size || sizeof(body)-used<DM_MAX_FNAME_LENGTH+160u)) {
      offset+=count;
      snprintf(body+used,sizeof(body)-used,"],\"next\":%u}",offset);
      return reply(id,body);
    }
    e=dm_readdir(directory);
    if (!e) break;
    const unsigned char *p=(const unsigned char *)e->fname;
    int n;
    while (*p && *p>=32 && *p<127 && *p!='"' && *p!='\\') ++p;
    if (*p) { elua_agent_abort_file(); return error(id,"unsupported_name"); }
    n=snprintf(body+used,sizeof(body)-used,"%s{\"name\":\"%s\",\"type\":\"%s\",\"size\":%lu}",count?",":"",e->fname,DM_DIRENT_IS_DIR(e)?"directory":"file",(unsigned long)e->fsize);
    if (n<0 || used+n+64 >= sizeof(body)) { elua_agent_abort_file(); return error(id,"too_large"); }
    used+=n; ++count;
  }
  elua_agent_abort_file(); strcpy(body+used,"]}"); return reply(id,body);
}
static void put32(uint8_t *p,unsigned v) {
  p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}
static int chunk(int receive,const uint8_t *data,size_t len) {
  uint8_t packet[9+CHUNK]; unsigned id=owner;
  size_t n=total-offset < CHUNK ? total-offset : CHUNK;
  put32(packet,id); packet[4]=1; put32(packet+5,offset);
  if (receive) {
    if (len<=9 || len-9>n || memcmp(data,packet,9)) return 0;
    n=len-9;
    if (fwrite(data+9,1,n,file)!=n) goto failed;
    offset+=n; snprintf(body,sizeof(body),"{\"offset\":%u}",offset); return reply(id,body);
  }
  if (!n) { elua_agent_abort_file(); return reply(id,"{\"stream\":\"end\"}"); }
  if (fread(packet+9,1,n,file)!=n) goto failed;
  offset+=n; return elua_agent_send(2,packet,9+n);
failed:
  elua_agent_abort_file(); return error(id,"io_error");
}
int elua_agent_rpc(uint8_t opcode,const uint8_t *data,size_t len) {
  struct cursor c={data,data+len}; struct request r={0}; long size;
  if (opcode==2) return file && writing && chunk(1,data,len);
  if (opcode!=1 || !object(&c,&r,0)) return 0;
  space(&c);
  if (c.p!=c.end || (r.fields&7)!=7 || r.version!=1 || !r.id) return 0;
  if (directory) {
    if (owner!=r.id) return error(r.id,"busy");
    if (strcmp(r.op,"fs.list.next") || !(r.fields&32) || r.offset!=offset) return 0;
    return list_page(r.id);
  }
  if (file) {
    if (owner!=r.id) return error(r.id,"busy");
    if (!writing && !strcmp(r.op,"stream.ack") && (r.fields&32) && r.offset==offset) return chunk(0,NULL,0);
    if (writing && !strcmp(r.op,"fs.write.end") && offset==total) {
      int rc=fclose(file); file=NULL; elua_agent_abort_file();
      return rc ? error(r.id,"io_error") : reply(r.id,"{\"stream\":\"end\"}");
    }
    return 0;
  }
  if (!strcmp(r.op,"agent.status")) return reply(r.id,"{\"online\":true}");
  /* Never allow libc to interpret a simulator host path. */
  if ((strncmp(r.path,"/mmc",4) && strncmp(r.path,"/rom",4)) ||
      (r.path[4] && r.path[4]!='/') || strstr(r.path,"..") || strchr(r.path,':')) return error(r.id,"invalid_path");
  if (!strcmp(r.op,"fs.list")) {
    directory=dm_opendir(r.path);
    if (!directory) return error(r.id,"not_found");
    owner=r.id; offset=0;
    /* Without size, preserve the original single-response contract. */
    page_size=r.size;
    return list_page(r.id);
  }
  if (!device_file(r.path)) return error(r.id,"invalid_path");
  if (!strcmp(r.op,"fs.write.begin")) {
    if (strncmp(r.path,"/mmc/",5)) return error(r.id,"read_only");
    if (!(r.fields&64) || r.size>FILE_LIMIT) return error(r.id,"too_large");
    file=elua_fopen(r.path,"wb"); if (!file) return error(r.id,"write_failed");
    writing=1; total=r.size;
  } else if (!strcmp(r.op,"fs.read.begin")) {
    file=elua_fopen(r.path,"rb"); if (!file) return error(r.id,"not_found");
    if (fseek(file,0,SEEK_END) || (size=ftell(file))<0 || size>FILE_LIMIT || fseek(file,0,SEEK_SET)) {
      elua_agent_abort_file(); return error(r.id,"io_error");
    }
    total=(unsigned)size;
  } else return error(r.id,"unknown_operation");
  owner=r.id; offset=0;
  snprintf(body,sizeof(body),"{\"stream\":\"begin\",\"size\":%u}",total); return reply(owner,body);
}
#endif
