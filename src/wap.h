/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Apr-2026
 *
 * MicroWAP Browser - The host interface
 *
 * The one header a host includes.  The host fills in a wap_host_t (its
 * display, network, storage, ...) and wap_options_t, calls wap_begin()
 * once, then wap_key() for each key and wap_loop() often.
 */
#ifndef WAP_H
#define WAP_H

#include <stdint.h>
#include "net/net.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- What the host provides (NULL: it has none) ---- */

typedef struct {
    void *user;                         /* handed to every hook */
    /* The framebuffer (gfx_fb) to the display; status_only:
     * only the soft-key line changed, while a page loads */
    void (*show)(int status_only, void *user);
    /* While a fetch waits: the host's own events (a key may cancel it) */
    void (*poll)(void *user);
    /* A dialog's next key (WAP_KEY_OK ...), *ch the character typed */
    int  (*await_key)(char *ch, void *user);
    /* Sockets, TLS, the clock and random bytes (net/net.h) */
    const wap_net_t *net;
    /* Recent pages kept over a restart: one blob per key; load returns
     * the bytes read (0 none), save 0 on success */
    int  (*load)(const char *key, void *buf, int cap, void *user);
    int  (*save)(const char *key, const void *buf, int len, void *user);
    /* Bookmarks (add and remove optional: read-only without them) */
    int  (*bookmark_count)(void *user);
    int  (*bookmark_get)(int idx, char *url, int url_cap, char *title, int title_cap,
                         void *user);
    int  (*bookmark_add)(const char *url, const char *title, void *user);
    int  (*bookmark_remove)(int idx, void *user);
    /* WMLScript's Console library (NULL: standard output) */
    void (*console)(const char *text, int newline, void *user);
} wap_host_t;

/* A dialog's keys (await_key) */
#define WAP_KEY_OK        1
#define WAP_KEY_CANCEL    2
#define WAP_KEY_UP        3
#define WAP_KEY_DOWN      4
#define WAP_KEY_CHAR      5
#define WAP_KEY_BACKSPACE 6

/* A fixed bookmark list, when the host has no bookmark hooks */
typedef struct {
    const char *url;
    const char *title;
} wap_bookmark_t;

/* The splash screen: a logo (1 bit a pixel, rows of whole bytes) and a
 * title, shown at least min_ms */
#define WAP_SPLASH_CENTER   0
#define WAP_SPLASH_SIDE     1
#define WAP_SPLASH_WORDMARK 2
typedef struct {
    const uint8_t *logo;
    uint8_t        logo_w, logo_h;
    const char    *title;
    const char    *subtitle;
    uint8_t        layout;
    uint16_t       min_ms;
} wap_splash_t;

typedef struct {
    const char           *home;         /* opened first; NULL the start screen */
    const wap_splash_t   *splash;
    const wap_bookmark_t *bookmarks;
    int                   bookmark_count;
    const char           *charset;      /* decks that name none (NULL: guess) */
    uint8_t               no_hash_address;  /* # held outside an editor: nothing
                                               (else the URL bar) */
} wap_options_t;

void wap_begin(const wap_host_t *host, const wap_options_t *options);

/* ---- Keys ----
 * A character (1..255) is typed as it is; the phone's keys: */
enum {
    WAP_UP = 0x100, WAP_DOWN, WAP_SELECT, WAP_SOFT_LEFT, WAP_SOFT_RIGHT,
    WAP_SOFT_RIGHT_LONG, WAP_BACK,
    WAP_HASH,                           /* the input mode */
    WAP_HASH_LONG,                      /* 123 */
    WAP_STAR,                           /* the next T9 word, special characters */
    WAP_ADDRESS,                        /* the URL bar */
    WAP_DIGIT = 0x120,                  /* + 0..9: a keypad digit */
    WAP_DIGIT_LONG = 0x130              /* + 0..9: held */
};
void wap_key(int key);

/* Timers, the loading screen, saving the recent pages: 1 when the
 * screen changed (shown already) */
int  wap_loop(void);

/* In the host's own network waits: the loading indicator, a Cancel */
void wap_loading_tick(void);

/* The screen, 1 bit a pixel (1 ink), rows of FB_STRIDE bytes */
extern uint8_t gfx_fb[];
int wap_pixel(int x, int y);

/* The title bar's height and the soft-key line's top row */
void wap_browser_rows(int *header_h, int *footer_y);

/* The signal icon in the title bar: WAP_NET_HIDDEN, WAP_NET_OFFLINE, or
 * 1..4 bars */
#define WAP_NET_HIDDEN  (-1)
#define WAP_NET_OFFLINE 0
void wap_set_net_status(int level);
int  wap_net_status(void);

/* The splash before wap_begin (a slow start-up): shown now through the
 * host's display, its status line and progress (0-100, BUSY, HIDE) */
#define WAP_SPLASH_BUSY (-1)
#define WAP_SPLASH_HIDE (-2)
void wap_splash_show(const wap_host_t *host, const wap_splash_t *splash);
void wap_splash_status(const char *text);
void wap_splash_progress(int pct);

/* A browser variable ($(name)) */
const char *wap_var(const char *name);

/* Bookmark files: "url title" a line; 1 for a bookmark, 0 a comment or
 * blank line.  The line for one: its length, or -1 */
int wap_bookmark_parse_line(const char *line, char *url, int url_cap, char *title,
                            int title_cap);
int wap_bookmark_format_line(char *out, int cap, const char *url, const char *title);

#ifdef __cplusplus
}
#endif

#endif /* WAP_H */
