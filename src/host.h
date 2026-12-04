/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 24-Mar-2026
 *
 * MicroWAP Browser - The host as the browser's layers see it
 *
 * What the host handed to wap_begin (wap.h), behind plain calls that do
 * nothing for what it left out.  browser/host.c holds them.
 */
#ifndef WAP_HOST_H
#define WAP_HOST_H

#include <stdint.h>

/* The host's hooks (wap_begin, wap_splash_show) */
#include "wap.h"
void host_set(const wap_host_t *hooks);

/* The framebuffer to the display (status_only: only the footer has
 * changed, while a page loads) */
void host_show(int status_only);

/* Let the host run while a fetch waits (its events, a Cancel key) */
void host_poll(void);

/* The next key of a modal dialog (WAP_KEY_*, wap.h), *ch a character */
int  host_await_key(char *ch);

/* WMLScript's Console library */
void host_console(const char *text, int newline);

/* The host's store: the bytes read (0 none); 0 saved */
int  host_store_load(const char *key, void *buf, int cap);
int  host_store_save(const char *key, const void *buf, int len);

/* The host's bookmarks */
int  host_bm_hooked(void);
int  host_bm_writable(void);
int  host_bm_count(void);
int  host_bm_get(int idx, char *url, int url_cap, char *title, int title_cap);
int  host_bm_add(const char *url, const char *title);
int  host_bm_remove(int idx);

#endif /* WAP_HOST_H */
