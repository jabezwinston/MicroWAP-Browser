/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the window on X11 (host.h)
 *
 * Plain Xlib, linked statically in the release build: one fixed-size
 * window, the pixels put with XPutImage, the left button and the
 * keyboard read back, and one poll() over the X connection and the
 * sockets.  Without a window the wait is host_none's.
 */
#define _DEFAULT_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "host_none.h"
#include "sim_icon.h"

#define MAX_SOCKETS 16

static Display             *g_display;
static Window               g_window;
static GC                   g_gc;
static XImage              *g_image;
static Atom                 g_delete_atom;
static int                  g_width;
static int                  g_height;
static const host_events_t *g_events;
static const uint32_t      *g_pixels;

/* The message box (host_message): a window of its own, while open */
#define BOX_PAD     14
#define BOX_TEXT    2048
#define BOX_CLOSE   "Click or press a key to close."
static Window       g_box;
static XFontStruct *g_box_font;
static char         g_box_text[BOX_TEXT];

/* A visual's channel mask: its lowest bit and its width */
static void mask_shift(unsigned long mask, int *shift, int *bits)
{
    *shift = 0;
    *bits = 0;
    if (!mask)
        return;
    while (!(mask & 1))
    {
        mask >>= 1;
        (*shift)++;
    }
    while (mask & 1)
    {
        mask >>= 1;
        (*bits)++;
    }
}

static unsigned long channel(uint32_t value, unsigned long mask)
{
    int shift;
    int bits;

    mask_shift(mask, &shift, &bits);
    if (bits < 8)
        value >>= 8 - bits;
    else
        value <<= bits - 8;
    return ((unsigned long)value << shift) & mask;
}

static void fill_image(void)
{
    Visual *visual = DefaultVisual(g_display, DefaultScreen(g_display));

    for (int row = 0; row < g_height; row++)
    {
        for (int col = 0; col < g_width; col++)
        {
            uint32_t pixel = g_pixels[row * g_width + col];
            unsigned long out = channel((pixel >> 16) & 0xff, visual->red_mask) |
                                channel((pixel >> 8) & 0xff, visual->green_mask) |
                                channel(pixel & 0xff, visual->blue_mask);
            XPutPixel(g_image, col, row, out);
        }
    }
}

/* The window's icon (_NET_WM_ICON): format 32 data is an array of long */
static void set_icon(void)
{
    size_t count = sizeof(sim_icon) / sizeof(sim_icon[0]);
    unsigned long *data = malloc(count * sizeof(*data));

    if (!data)
        return;
    for (size_t at = 0; at < count; at++)
        data[at] = sim_icon[at];
    XChangeProperty(g_display, g_window, XInternAtom(g_display, "_NET_WM_ICON", False),
                    XA_CARDINAL, 32, PropModeReplace, (const unsigned char *)data, (int)count);
    free(data);
}

static void put_image(void)
{
    if (!g_display || !g_image || !g_pixels)
        return;
    XPutImage(g_display, g_window, g_gc, g_image, 0, 0, 0, 0, (unsigned)g_width,
              (unsigned)g_height);
    XFlush(g_display);
}

int host_open(const char *title, int width, int height, const host_events_t *events)
{
    XSizeHints *hints;
    int screen;
    int depth;
    char *data;

    g_display = XOpenDisplay(NULL);
    if (!g_display)
        return -1;
    screen = DefaultScreen(g_display);
    depth = DefaultDepth(g_display, screen);
    if (depth < 15)
    {
        XCloseDisplay(g_display);
        g_display = NULL;
        return -1;
    }
    g_width = width;
    g_height = height;
    g_events = events;
    g_window = XCreateSimpleWindow(g_display, RootWindow(g_display, screen), 0, 0,
                                   (unsigned)width, (unsigned)height, 0,
                                   BlackPixel(g_display, screen),
                                   BlackPixel(g_display, screen));
    XStoreName(g_display, g_window, title);
    XChangeProperty(g_display, g_window, XInternAtom(g_display, "_NET_WM_NAME", False),
                    XInternAtom(g_display, "UTF8_STRING", False), 8, PropModeReplace,
                    (const unsigned char *)title, (int)strlen(title));
    set_icon();

    hints = XAllocSizeHints();
    if (hints)
    {
        hints->flags = PMinSize | PMaxSize;
        hints->min_width = width;
        hints->max_width = width;
        hints->min_height = height;
        hints->max_height = height;
        XSetWMNormalHints(g_display, g_window, hints);
        XFree(hints);
    }
    g_delete_atom = XInternAtom(g_display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_display, g_window, &g_delete_atom, 1);
    XSelectInput(g_display, g_window, ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 KeyPressMask | FocusChangeMask);

    g_gc = XCreateGC(g_display, g_window, 0, NULL);
    data = malloc((size_t)width * (size_t)height * 4);
    if (!data)
        return -1;
    g_image = XCreateImage(g_display, DefaultVisual(g_display, screen), (unsigned)depth,
                           ZPixmap, 0, data, (unsigned)width, (unsigned)height, 32, 0);
    if (!g_image)
        return -1;
    XMapWindow(g_display, g_window);
    XFlush(g_display);
    return 0;
}

void host_present(const uint32_t *pixels)
{
    g_pixels = pixels;
    if (!g_display)
        return;
    fill_image();
    put_image();
}

/* ---- The message box ---- */
static int box_line_count(void)
{
    int count = 1;

    for (const char *at = g_box_text; *at; at++)
        count += *at == '\n';
    return count;
}

static int box_line_height(void)
{
    return g_box_font->ascent + g_box_font->descent + 2;
}

/* The widest line, in pixels */
static int box_text_width(void)
{
    int widest = XTextWidth(g_box_font, BOX_CLOSE, (int)strlen(BOX_CLOSE));
    const char *line = g_box_text;

    for (;;)
    {
        const char *end = strchr(line, '\n');
        int len = end ? (int)(end - line) : (int)strlen(line);
        int width = XTextWidth(g_box_font, line, len);
        if (width > widest)
            widest = width;
        if (!end)
            return widest;
        line = end + 1;
    }
}

static void box_draw(void)
{
    GC gc = XCreateGC(g_display, g_box, 0, NULL);
    int screen = DefaultScreen(g_display);
    int pos_y = BOX_PAD + g_box_font->ascent;
    const char *line = g_box_text;

    XSetFont(g_display, gc, g_box_font->fid);
    XSetForeground(g_display, gc, BlackPixel(g_display, screen));
    for (;;)
    {
        const char *end = strchr(line, '\n');
        int len = end ? (int)(end - line) : (int)strlen(line);
        XDrawString(g_display, g_box, gc, BOX_PAD, pos_y, line, len);
        pos_y += box_line_height();
        if (!end)
            break;
        line = end + 1;
    }
    pos_y += box_line_height();
    XDrawString(g_display, g_box, gc, BOX_PAD, pos_y, BOX_CLOSE, (int)strlen(BOX_CLOSE));
    XFreeGC(g_display, gc);
}

static void box_close(void)
{
    if (!g_box)
        return;
    XDestroyWindow(g_display, g_box);
    g_box = 0;
    XFlush(g_display);
}

void host_message(const char *title, const char *text)
{
    XSizeHints *hints;
    int screen;
    int width;
    int height;
    int pos_x = 0;
    int pos_y = 0;
    Window child;

    if (!g_display)
        return;
    box_close();
    if (!g_box_font)
        g_box_font = XLoadQueryFont(g_display, "fixed");
    if (!g_box_font)
        return;
    snprintf(g_box_text, sizeof(g_box_text), "%s", text);
    width = box_text_width() + 2 * BOX_PAD;
    height = (box_line_count() + 2) * box_line_height() + 2 * BOX_PAD;
    /* over the phone, near its top */
    XTranslateCoordinates(g_display, g_window, DefaultRootWindow(g_display), 0, 0, &pos_x,
                          &pos_y, &child);
    pos_x += (g_width - width) / 2;
    pos_y += 40;
    screen = DefaultScreen(g_display);
    g_box = XCreateSimpleWindow(g_display, RootWindow(g_display, screen), pos_x, pos_y,
                                (unsigned)width, (unsigned)height, 1,
                                BlackPixel(g_display, screen),
                                WhitePixel(g_display, screen));
    XStoreName(g_display, g_box, title);
    XSetTransientForHint(g_display, g_box, g_window);
    hints = XAllocSizeHints();
    if (hints)
    {
        hints->flags = PPosition | PMinSize | PMaxSize;
        hints->x = pos_x;
        hints->y = pos_y;
        hints->min_width = width;
        hints->max_width = width;
        hints->min_height = height;
        hints->max_height = height;
        XSetWMNormalHints(g_display, g_box, hints);
        XFree(hints);
    }
    XSetWMProtocols(g_display, g_box, &g_delete_atom, 1);
    XSelectInput(g_display, g_box, ExposureMask | ButtonPressMask | KeyPressMask);
    XMapRaised(g_display, g_box);
    XFlush(g_display);
}

/* The box's own events: drawn, or closed */
static void box_event(XEvent *event)
{
    switch (event->type)
    {
    case Expose:
        if (event->xexpose.count == 0)
            box_draw();
        break;
    case ButtonPress:
    case KeyPress:
        box_close();
        break;
    case ClientMessage:
        if ((Atom)event->xclient.data.l[0] == g_delete_atom)
            box_close();
        break;
    default:
        break;
    }
}

static void on_key(XKeyEvent *event)
{
    char text[8];
    KeySym sym = NoSymbol;
    int len = XLookupString(event, text, sizeof(text), &sym, NULL);

    switch (sym)
    {
    case XK_BackSpace:
        g_events->key(HOST_KEY_BACKSPACE, 0);
        return;
    case XK_Return:
    case XK_KP_Enter:
        g_events->key(HOST_KEY_ENTER, 0);
        return;
    case XK_Up:
    case XK_KP_Up:
        g_events->key(HOST_KEY_UP, 0);
        return;
    case XK_Down:
    case XK_KP_Down:
        g_events->key(HOST_KEY_DOWN, 0);
        return;
    default:
        break;
    }
    if (len == 1 && text[0] >= 32 && text[0] < 127)
        g_events->key(HOST_KEY_CHAR, text[0]);
}

static void dispatch(XEvent *event)
{
    if (g_box && event->xany.window == g_box)
    {
        box_event(event);
        return;
    }
    if (event->xany.window != g_window)
        return;                     /* a box closed with events queued */
    switch (event->type)
    {
    case Expose:
        if (event->xexpose.count == 0)
            put_image();
        break;
    case ButtonPress:
        if (event->xbutton.button == Button1)
            g_events->mouse(event->xbutton.x, event->xbutton.y, 1);
        break;
    case ButtonRelease:
        if (event->xbutton.button == Button1)
            g_events->mouse(event->xbutton.x, event->xbutton.y, 0);
        break;
    case FocusOut:
        /* The button's release may go elsewhere */
        g_events->mouse(-1, -1, 0);
        break;
    case KeyPress:
        on_key(&event->xkey);
        break;
    case ClientMessage:
        if ((Atom)event->xclient.data.l[0] == g_delete_atom)
            g_events->close();
        break;
    default:
        break;
    }
}

/* Every queued event: 1 if there were any */
static int drain(void)
{
    int any = 0;

    while (g_display && XPending(g_display))
    {
        XEvent event;
        XNextEvent(g_display, &event);
        dispatch(&event);
        any = 1;
    }
    return any;
}

void host_wait(const int *socks, int count, int timeout_ms, int *ready)
{
    struct pollfd fds[MAX_SOCKETS + 1];

    if (!g_display)
    {
        host_none_wait(socks, count, timeout_ms, ready);
        return;
    }
    if (drain())
        timeout_ms = 0;
    if (count > MAX_SOCKETS)
        count = MAX_SOCKETS;
    fds[0].fd = ConnectionNumber(g_display);
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    for (int idx = 0; idx < count; idx++)
    {
        fds[idx + 1].fd = socks[idx];
        fds[idx + 1].events = POLLIN;
        fds[idx + 1].revents = 0;
    }
    if (poll(fds, (nfds_t)count + 1, timeout_ms) <= 0)
        return;
    for (int idx = 0; idx < count; idx++)
        if (fds[idx + 1].revents)
            ready[idx] = 1;
    if (fds[0].revents)
        drain();
}

void host_forget_socket(int sock)
{
    (void)sock;
}
