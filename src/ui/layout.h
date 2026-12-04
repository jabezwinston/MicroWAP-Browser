/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - A card on the screen (WML 1.3: 11 The Structure of WML
 * Decks, text and layout)
 *
 * layout_card lays the card out (where each focusable item is, the
 * <do>s, the height), then draws the part of it in view with the title
 * bar and the soft keys.
 */
#ifndef WAP_LAYOUT_H
#define WAP_LAYOUT_H

#include "net/net.h"
#include "text/dom.h"
#include "text/url.h"

/* A <do>'s type (WML 1.3: 9.7): the first of each, unless optional */
enum { DO_ACCEPT, DO_PREV, DO_OPTIONS, DO_HELP, DO_RESET, DO_DELETE, DO_TYPES };

typedef struct {
    node_t   node;
    uint8_t  tabindex;                  /* 0 none (WML 1.3: 11.6.1) */
    int16_t  y, h;                      /* in the card, pixels */
} focus_item_t;

typedef struct {
    int          content_height;
    int          focus_count;
    focus_item_t focus[MAX_FOCUS_ITEMS];
    node_t       do_type[DO_TYPES];
    node_t       do_list[MAX_DO_ITEMS]; /* the Options menu: all but prev */
    int          do_total;
#if FEATURE_TEXT_PAGES
    uint16_t     text_top;              /* a text page: the byte the top row shows */
#endif
} layout_result_t;

typedef struct {
    node_t          card;
    int             scroll;             /* the view's top, in the card */
    int             focus;              /* the focused item */
    wml_var_fn      get_var;
    const char     *base;               /* the deck's URL (images), NULL none */
    wap_response_t *fetch;              /* where an image is fetched */
} layout_view_t;

void layout_card(const layout_view_t *view, layout_result_t *result);

/* A title or a label as shown: its variables substituted into the
 * layout's text, from byte `at` (0 or VDATA_2), where it stays until the
 * next one there; text itself when it has none */
#define VDATA_2 (MAX_VAR_VALUE / 2)
const char *layout_vdata(const char *text, int at, wml_var_fn get_var);

#if FEATURE_WAP_NETWORK
/* The images of the cards: WAP_MAX_PDU bytes, free for another use once
 * layout_drop_images() forgets them */
extern uint8_t layout_images[WAP_MAX_PDU];
void layout_drop_images(void);

/* An image page (a WBMP fetched on its own) shows data, the reply's
 * body; fetched again when the body has been reused.  url NULL: the
 * page is not one. */
void layout_hold_image(const char *url, const uint8_t *data, int len);
#endif

#endif /* WAP_LAYOUT_H */
