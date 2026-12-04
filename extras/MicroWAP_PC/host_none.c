/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - waiting with no window (host_none.h)
 */
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#endif
#include "sim_socket.h"
#include "host_none.h"

static void sleep_ms(int timeout_ms)
{
#ifdef _WIN32
    if (timeout_ms < 0)
        Sleep(INFINITE);
    else
        Sleep((DWORD)timeout_ms);
#else
    struct timeval wait;

    wait.tv_sec = timeout_ms / 1000;
    wait.tv_usec = (timeout_ms % 1000) * 1000;
    if (timeout_ms < 0)
        select(0, NULL, NULL, NULL, NULL);
    else
        select(0, NULL, NULL, NULL, &wait);
#endif
}

int host_none_wait(const int *socks, int count, int timeout_ms, int *ready)
{
    fd_set fds;
    struct timeval wait;
    struct timeval *limit = NULL;
    int top = 0;
    int found = 0;

    if (count == 0)
    {
        /* Windows' select() needs a socket */
        sleep_ms(timeout_ms);
        return 0;
    }
    FD_ZERO(&fds);
    for (int idx = 0; idx < count; idx++)
    {
        FD_SET(socks[idx], &fds);
        if (socks[idx] > top)
            top = socks[idx];
    }
    if (timeout_ms >= 0)
    {
        wait.tv_sec = timeout_ms / 1000;
        wait.tv_usec = (timeout_ms % 1000) * 1000;
        limit = &wait;
    }
    if (select(top + 1, &fds, NULL, NULL, limit) <= 0)
        return 0;
    for (int idx = 0; idx < count; idx++)
    {
        if (FD_ISSET(socks[idx], &fds))
        {
            ready[idx] = 1;
            found = 1;
        }
    }
    return found;
}
