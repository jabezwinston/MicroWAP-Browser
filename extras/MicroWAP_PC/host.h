/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the window
 *
 * One fixed-size window showing the phone's pixels, with the mouse and
 * the keyboard reported back.  host_x11.c (Xlib), host_win32.c (GDI),
 * host_cocoa.m (macOS) and host_none.c (no window) are the four; the
 * same simulator runs on each.
 */
#ifndef SIM_HOST_H
#define SIM_HOST_H

#include <stdint.h>

/* The keyboard: text, and four keys */
#define HOST_KEY_CHAR      0        /* ch: a printable ASCII character */
#define HOST_KEY_BACKSPACE 1
#define HOST_KEY_ENTER     2
#define HOST_KEY_UP        3
#define HOST_KEY_DOWN      4

typedef struct {
    void (*mouse)(int pos_x, int pos_y, int down);
    void (*key)(int kind, int ch);
    void (*close)(void);
} host_events_t;

/* The window, shown: 0, -1 when there is no display */
int  host_open(const char *title, int width, int height, const host_events_t *events);
/* The pixels (0x00RRGGBB, width x height) on the screen */
void host_present(const uint32_t *pixels);

/* A message box over the window: the title, and ASCII text in lines
 * ('\n').  Windows and macOS wait for its OK; X11 shows a window of its
 * own that a click or a key closes.  Nothing without a window. */
void host_message(const char *title, const char *text);

/* Wait up to timeout_ms (-1: no limit) for the window or the sockets.
 * Window events go to the callbacks; ready[idx] is set to 1 for each
 * socket that can be read (or was closed). */
void host_wait(const int *socks, int count, int timeout_ms, int *ready);

/* A socket that is no longer waited on (it may be closed next) */
void host_forget_socket(int sock);

#endif /* SIM_HOST_H */
