/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - sockets on Windows and POSIX
 *
 * The few calls that differ: closing, the last error, a wait for
 * readability.  A Winsock SOCKET is kept in an int (wap_socket_t): the
 * handles Windows gives are small.
 */
#ifndef SIM_SOCKET_H
#define SIM_SOCKET_H

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define SIM_NO_SOCKET (-1)

/* Winsock started (once; a no-op elsewhere): 0, -1 */
int  sim_socket_startup(void);
void sim_socket_close(int sock);
/* The last call failed only because it would block or was interrupted */
int  sim_socket_retry(void);
/* Readable within timeout_ms: 1, 0 timed out, -1 error */
int  sim_socket_wait(int sock, int timeout_ms);
/* Non-blocking on (1) or off (0) */
void sim_socket_nonblocking(int sock, int on);

#endif /* SIM_SOCKET_H */
