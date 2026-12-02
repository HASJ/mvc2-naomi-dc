/*
 * net_udp.h  GekkoNet's packets over UDP (net_udp.c)
 */

#ifndef NET_UDP_H
#define NET_UDP_H

#include <stddef.h>
#include <stdint.h>

#include "gekkonet.h"

#define NET_UDP_READS_MOST 256    /* packets a read gives at most: a flood can't hold the game up */

GekkoNetAdapter* net_udp_open(unsigned short port);    /* 0: any port */
void net_udp_close(void);
int net_udp_resolve(const char* in, char* out, size_t out_size);
int net_udp_broadcast(void);            /* the socket may send to 255.255.255.255: 1 when it can */
void net_udp_broadcast_all(const void* p, int n, unsigned short port);  /* to each network this host is on */
int net_udp_on_link(uint32_t ip);          /* on one of this host's networks */
int net_udp_random(unsigned char* p, int n);
int net_udp_read_full(void);              /* the last read stopped at its cap */

#endif
