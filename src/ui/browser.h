/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 22-Oct-2026
 *
 * MicroWAP Browser - The browser around a page: the title bar, the soft keys,
 * the scrollbar, list rows, the loading screen
 *
 * The screen: a 9 px title bar, a gap, the view, the 5 px soft-key line.
 */
#ifndef WAP_UI_BROWSER_H
#define WAP_UI_BROWSER_H

#include "ui/gfx.h"

#define BAR_H          9                /* the title bar */
#define BAR_INSET      2
#define FOOTER_H       6                /* the soft keys and the gap above */
#define PILL_H         (CHAR_HEIGHT + 1)
#define ICON_H         7
#define FIELD_X        3                /* a full-width field's text */
#define FIELD_COLS     ((SCREEN_WIDTH - 2 * FIELD_X) / CHAR_WIDTH)
#define FIELD_BELOW    22               /* what an editor keeps below its field */
#define FIELD_ROWS_MAX 4
#define TICK_H         3                /* the ends of a field's underline */
#define FIELD_PAD      2
#define STATUS_TEXT_X  11
#define SCROLLBAR_W    1

/* The view: rows VIEW_TOP..VIEW_BOTTOM-1; text from VIEW_X0 to before
 * VIEW_RIGHT, whole cells */
#define VIEW_TOP       (BAR_H + 1)
#define VIEW_BOTTOM    (SCREEN_HEIGHT - FOOTER_H)
#define VIEW_H         (VIEW_BOTTOM - VIEW_TOP)
#define VIEW_X0        (SCREEN_WIDTH % CHAR_WIDTH >= 2 ? 1 : 0)
#define VIEW_RIGHT     (VIEW_X0 + (SCREEN_WIDTH - VIEW_X0) / CHAR_WIDTH * CHAR_WIDTH)
#define FOOTER_Y       (SCREEN_HEIGHT - MICRO_HEIGHT)

/* A list: rows PILL_H high from VIEW_TOP */
#define LIST_ROW_H     PILL_H
#define LIST_FIT       ((VIEW_BOTTOM - 1 - VIEW_TOP - LIST_ROW_H) / LIST_ROW_H + 1)
#define LIST_VISIBLE   (LIST_FIT < 1 ? 1 : LIST_FIT)

/* Text cut to max_cols cells, an ellipsis in the last when it is cut */
void browser_text_fit(int x, int y, const char *text, int max_cols, uint8_t style);

/* The title bar: the title, a badge (micro text) at the right */
void browser_header(const char *title, const char *badge);
#if WAP_SECURE_FETCH
void browser_header_lock(void);          /* the padlock of a secure page */
#endif

/* The soft keys and a centre label (the input mode, the position) */
void browser_footer(const char *left, const char *center, const char *right);

/* A scrollbar at the right, rows top..bottom */
void browser_scrollbar(int top, int bottom, int content_h, int view_h, int scroll);

/* A list row: its number (0 none), its icon (< 0 none), a value at the right */
void browser_list_row(int row, int selected, int number, int icon, const char *label,
                      const char *value);
void browser_list_heading(int row, const char *label);
void browser_list_scrollbar(int total, int first, int visible);

/* The signal icon: has its level changed since it was last drawn? */
int  browser_net_changed(void);

/* ---- Loading ----
 * A navigation's fetches, from begin to end: after WAP_LOADING_DELAY_MS a
 * full screen with the address (or, over a page, the address in the
 * title bar and a spinner), Cancel on the right soft key. */
void loading_begin(const char *url, int over_page);
void loading_end(void);
void loading_cancel(void);              /* the user's Cancel */
int  loading_dirty(void);               /* drawn since the last page */
void loading_clean(void);
void loading_wipe(void);                /* off the screen again */
int  loading_poll(void);                /* the host polled: cancelled? */

#endif /* WAP_UI_BROWSER_H */
