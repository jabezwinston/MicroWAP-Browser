/*
 * MicroWAP Browser — the PC network adapter
 *
 * Concrete wap_net_t built on BSD sockets (Winsock on Windows) +
 * getaddrinfo.  Used by the PC simulator and by network-touching tests;
 * mobile/embedded hosts supply their own adapter (see MicroWAP.cpp).
 *
 * Pass &posix_net to wap_set_net() before the network module starts (net_init).
 */
#ifndef WAP_NET_POSIX_H
#define WAP_NET_POSIX_H

#include "net/net.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const wap_net_t posix_net;

/* Optional: called every ~20 ms while a receive waits (the simulator
 * ticks the loading indicator and runs its loop there).  A nonzero return ends
 * the wait early, as a timeout (a cancelled fetch). */
void net_posix_set_idle(int (*idle)(void));

/* https:// (built with mbedTLS, NET_POSIX_TLS): trust the CAs in this
 * PEM file instead of the system store; NULL = the system store again. */
void net_posix_set_tls_ca(const char *pem_path);

#ifdef __cplusplus
}
#endif

#endif /* WAP_NET_POSIX_H */
