#include "elua_agent_nonce.h"
#include <string.h>

static uint32_t rol(uint32_t x, unsigned n) { return (x << n) | (x >> (32-n)); }

static void base64(const uint8_t *input, size_t n, char *out)
{
  const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  while (n) {
    uint32_t word = (uint32_t)input[0] << 16;
    if (n > 1) word |= (uint32_t)input[1] << 8;
    if (n > 2) word |= input[2];
    *out++ = alphabet[word >> 18]; *out++ = alphabet[(word >> 12) & 63];
    *out++ = n > 1 ? alphabet[(word >> 6) & 63] : '=';
    *out++ = n > 2 ? alphabet[word & 63] : '=';
    if (n <= 3) break;
    input += 3; n -= 3;
  }
  *out = 0;
}

/* The only SHA-1 message we need is always the 60 bytes key || GUID.
 * Two 64-byte SHA-1 blocks, including the big-endian bit length 480.
 * This digest is the WebSocket protocol check, NOT authentication. */
void elua_agent_keys(const uint8_t nonce[16], char key[25], char accept[29])
{
  uint8_t message[128] = {0}, digest[20];
  uint32_t h[] = {0x67452301,0xefcdab89,0x98badcfe,0x10325476,0xc3d2e1f0};
  unsigned block, i;
  base64(nonce,16,key);
  memcpy(message,key,24);
  memcpy(message+24,"258EAFA5-E914-47DA-95CA-C5AB0DC85B11",36);
  message[60]=0x80; message[126]=1; message[127]=0xe0;
  for (block=0; block<2; ++block) {
    uint32_t w[80], a=h[0], b=h[1], c=h[2], d=h[3], e=h[4];
    for (i=0;i<80;++i) {
      uint32_t f,k,t;
      if (i<16) {
        const uint8_t *p=message+64*block+4*i;
        w[i]=((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
      } else w[i]=rol(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
      if (i<20) { f=(b&c)|(~b&d); k=0x5a827999; }
      else if (i<40) { f=b^c^d; k=0x6ed9eba1; }
      else if (i<60) { f=(b&c)|(b&d)|(c&d); k=0x8f1bbcdc; }
      else { f=b^c^d; k=0xca62c1d6; }
      t=rol(a,5)+f+e+k+w[i]; e=d; d=c; c=rol(b,30); b=a; a=t;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e;
  }
  for (i=0;i<20;++i) digest[i]=(uint8_t)(h[i/4]>>(24-8*(i%4)));
  base64(digest,20,accept);
}

static void quarter(uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d)
{
  *a+=*b; *d=rol(*d^*a,16); *c+=*d; *b=rol(*b^*c,12);
  *a+=*b; *d=rol(*d^*a,8);  *c+=*d; *b=rol(*b^*c,7);
}

void elua_agent_random_block(const uint8_t key[32],uint32_t counter,uint8_t block[64])
{
  uint32_t s[16]={0x61707865,0x3320646e,0x79622d32,0x6b206574}, x[16];
  unsigned i,j;
  for (i=0;i<32;++i) s[4+i/4] |= (uint32_t)key[i] << (8*(i%4));
  s[12]=counter;
  memcpy(x,s,sizeof(x));
  for (i=0;i<10;++i) {
    for (j=0;j<4;++j) quarter(x+j,x+4+j,x+8+j,x+12+j);
    for (j=0;j<4;++j) quarter(x+j,x+4+(j+1)%4,x+8+(j+2)%4,x+12+(j+3)%4);
  }
  for (i=0;i<16;++i) {
    x[i]+=s[i];
    for (j=0;j<4;++j) block[4*i+j]=(uint8_t)(x[i]>>(8*j));
  }
}
