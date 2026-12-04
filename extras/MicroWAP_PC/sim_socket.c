/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - sockets on Windows and POSIX (sim_socket.h)
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#endif
#include "sim_socket.h"

#ifdef _WIN32
int sim_socket_startup(void)
{
    static int started;
    WSADATA data;

    if (started)
        return 0;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        return -1;
    started = 1;
    return 0;
}

void sim_socket_close(int sock)
{
    if (sock != SIM_NO_SOCKET)
        closesocket((SOCKET)sock);
}

int sim_socket_retry(void)
{
    int err = WSAGetLastError();

    return err == WSAEWOULDBLOCK || err == WSAEINTR;
}

void sim_socket_nonblocking(int sock, int on)
{
    u_long mode = (u_long)on;

    ioctlsocket((SOCKET)sock, FIONBIO, &mode);
}
#else
int sim_socket_startup(void)
{
    return 0;
}

void sim_socket_close(int sock)
{
    if (sock != SIM_NO_SOCKET)
        close(sock);
}

int sim_socket_retry(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

void sim_socket_nonblocking(int sock, int on)
{
    int flags = fcntl(sock, F_GETFL, 0);

    if (flags < 0)
        return;
    if (on)
        flags |= O_NONBLOCK;
    else
        flags &= ~O_NONBLOCK;
    fcntl(sock, F_SETFL, flags);
}
#endif

int sim_socket_wait(int sock, int timeout_ms)
{
    fd_set fds;
    struct timeval wait;
    int ready;

    FD_ZERO(&fds);
    FD_SET(sock, &fds);
    wait.tv_sec = timeout_ms / 1000;
    wait.tv_usec = (timeout_ms % 1000) * 1000;
    ready = select(sock + 1, &fds, NULL, NULL, &wait);
    if (ready < 0)
        return -1;
    return ready > 0;
}
