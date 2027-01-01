#pragma once

#include "elua_net_types.h"
#include <stddef.h>
#include <stdint.h>

int elua_lwip_init(void);
void elua_lwip_poll(void);

// Handles are owned by the caller until close. Addresses are packed IPv4.
// Timeout values are microseconds on the platform system timer.
typedef struct elua_lwip_socket EluaSocket;

typedef struct
{
  uint32_t ip;
  uint16_t port;
} EluaEndpoint;

EluaSocket *elua_lwip_open(int type);
EluaSocket *elua_lwip_listen(uint16_t port);
void elua_lwip_close(EluaSocket *socket);

int elua_lwip_accept(EluaSocket *listener, uint64_t timeout, EluaSocket **client,
                     uint32_t *peer);
int elua_lwip_bind(EluaSocket *socket, uint16_t port);
int elua_lwip_connect(EluaSocket *socket, EluaEndpoint peer, uint64_t timeout);

// A non-NULL peer selects UDP sendto/recvfrom. Check the actual byte count
// even on timeout (partial TCP write) or overflow (truncated datagram).
int elua_lwip_send(EluaSocket *socket, const void *data, size_t length,
                   const EluaEndpoint *peer, uint64_t timeout, size_t *sent);

// Wait without consuming data, then copy at most capacity bytes from the queue.
int elua_lwip_wait_rx(EluaSocket *socket, int datagram_only, uint64_t timeout,
                      uint16_t *available);
int elua_lwip_recv(EluaSocket *socket, void *data, uint16_t capacity, EluaEndpoint *peer,
                   uint16_t *received);

uint32_t elua_lwip_local_ip(void);
int elua_lwip_lookup(const char *name, uint64_t timeout, uint32_t *address);
