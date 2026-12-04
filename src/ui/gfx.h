/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - The framebuffer and what draws on it
 *
 * One bit a pixel, rows of FB_STRIDE bytes, the leftmost pixel the high
 * bit; 1 is ink.  Text is 5x7 glyphs in 6x8 cells, or the 3x5 micro font
 * of the soft keys and labels.
 */
#ifndef WAP_GFX_H
#define WAP_GFX_H

#include <stdint.h>
#include "wap_config.h"

/* Text styles */
#define STYLE_NORMAL    0x00
#define STYLE_BOLD      0x01
#define STYLE_UNDERLINE 0x02
#define STYLE_INVERT    0x04
#define STYLE_ITALIC    0x08
#define STYLE_DOT       0x10            /* the underline dotted */
#define STYLE_DOTTED    (STYLE_UNDERLINE | STYLE_DOT)

#define MICRO_WIDTH     3
#define MICRO_HEIGHT    5
#define MICRO_ADVANCE   4
#define MICRO_KEEP_CASE 0x10            /* or'ed into a micro colour: a-c stay small */

enum {
    ICON_DD,                            /* a select's arrow */
    ICON_BOX,
    ICON_BOXON,
    ICON_RADIO,
    ICON_RADIOON,
    ICON_ELL,                           /* the ellipsis of cut text */
    ICON_HOUR,
    ICON_ALERT,
#if WAP_SECURE_FETCH
    ICON_LOCK,
#endif
    ICON_COUNT
};

extern uint8_t gfx_fb[FB_SIZE];

void gfx_clear(void);
void gfx_plot(int x, int y, int color);
int  gfx_pixel(int x, int y);
void gfx_fill(int x, int y, int w, int h, int color);
void gfx_hline(int x, int y, int w);
void gfx_round(int x, int y, int w, int h);     /* the four corners cleared */
void gfx_bitmap(int x, int y, const uint8_t *bits, int w, int h, int color);
void gfx_icon(int x, int y, int icon, int color);
int  gfx_icon_width(int icon);

/* Clipping: what plots, a band of rows and of columns */
void gfx_clip_y(int top, int bottom);
void gfx_clip_x(int left, int right);
void gfx_clip_reset(void);

/* A character's cells: 1 for a glyph (*standin NULL), else its stand-in
 * (in tmp, 5 bytes) and its length */
int  gfx_cells(uint32_t cp, const char **standin, char *tmp);
/* One cell: a glyph, or the stand-in's first character */
void gfx_char(int x, int y, uint32_t cp, uint8_t style);
/* UTF-8 text, at most max_cells cells */
void gfx_text_cells(int x, int y, const char *text, int max_cells, uint8_t style);
/* ... up to the screen's right edge */
void gfx_text(int x, int y, const char *text, uint8_t style);
int  gfx_count_cells(const char *text);
int  gfx_text_width(const char *text);
/* Glyphs k times their size (no stand-ins: '?') */
void gfx_text_scaled(int x, int y, const char *text, int scale, int color);

/* Micro text: upper case, at most max_chars characters (< 0: all); the
 * x past it */
int  gfx_micro(int x, int y, const char *text, int max_chars, int color);
int  gfx_micro_width(const char *text);

/* WBMP type 0 (WAE Media Types: 4.5): its size; drawn scaled to dst_w x
 * dst_h (0: its own), 0 when it is not one */
int  gfx_wbmp_size(const uint8_t *data, int len, int *width, int *height);
int  gfx_wbmp(int x, int y, const uint8_t *data, int len, int dst_w, int dst_h);

/* What was drawn, for a host that reads the screen as text */
#ifndef FEATURE_CANVAS_TRACE
#define FEATURE_CANVAS_TRACE 0
#endif
#if FEATURE_CANVAS_TRACE
typedef struct {
    void (*draw_char)(void *user, int x, int y, uint32_t cp, uint8_t style);
    void (*clear)(void *user);
    void (*fill_rect)(void *user, int x, int y, int w, int h, int color);
    void (*draw_micro)(void *user, int x, int y, const char *text, int color);
} gfx_trace_t;
void gfx_set_trace(const gfx_trace_t *trace, void *user);
#endif

#endif /* WAP_GFX_H */
