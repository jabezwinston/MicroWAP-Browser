/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - A card on the screen
 *
 * Two passes over the card: the first lays it out (the focus items, the
 * <do>s, each line's alignment and height), the second draws what is in
 * view.  The DOM is walked through its parent links, not by recursion;
 * an element deeper than RENDER_MAX_DEPTH is left out.  Text wraps at
 * words (WML 1.3: 11.8.3), a table divides the width by its columns
 * (11.8.5), an image sits in the line (11.9), a focused link is a pill.
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "text/utf8.h"
#include "ui/browser.h"
#include "ui/layout.h"
#include "wap_scratch.h"

#define SCRATCH (&wap_scratch.layout)

/* A line's alignment and its height above the baseline, from the first
 * pass, for the lines in view */
#define LINE_INFO_MAX (SCREEN_HEIGHT / CHAR_HEIGHT + 2)

typedef struct {
    int16_t cy;
    uint8_t ascent;
    uint8_t xoff;
} line_info_t;

static struct {
    int          cx, cy;                /* the pen, in the card */
    int          line_h;
    int16_t      ascent, descent;
    int16_t      x0, right;             /* the column */
    int16_t      ink;                   /* past the line's last mark */
    int16_t      xoff;                  /* the line's alignment (second pass) */
    uint8_t      line_ascent;
    uint8_t      style, align, pass, measure, flat;
    int16_t      scroll;
    int          focus_at, focus;       /* the item counter, the focused one */
    uint8_t      pill, pill_open;       /* the focused link, drawn inverted */
    int16_t      pill_y, pill_end, pill_text;
    layout_result_t     *result;
    const layout_view_t *view;
    line_info_t  lines[LINE_INFO_MAX];
    uint8_t      line_count;
} lay;

static const char *attr(node_t node, uint8_t id)
{
    return dom_attr(node, id);
}

/* ---- Lines ---- */

static void pill_close(void)
{
    if (!lay.pill_open)
        return;
    lay.pill_open = 0;
    if (lay.pill_end > lay.pill_text)
        gfx_fill(lay.pill_text, lay.pill_y, lay.pill_end - lay.pill_text, CHAR_HEIGHT, 0);
    gfx_plot(lay.pill_text - 1, lay.pill_y, 0);
    gfx_plot(lay.pill_text - 1, lay.pill_y + CHAR_HEIGHT - 1, 0);
}

static void line_start(void)
{
    lay.line_h = CHAR_HEIGHT;
    lay.ascent = CHAR_HEIGHT;
    lay.descent = 0;
    lay.ink = lay.x0;
    lay.xoff = 0;
    lay.line_ascent = CHAR_HEIGHT;
    if (lay.pass != 1 || lay.measure || lay.flat)
        return;
    for (int idx = 0; idx < lay.line_count; idx++)
    {
        if (lay.lines[idx].cy == lay.cy)
        {
            lay.xoff = lay.lines[idx].xoff;
            lay.line_ascent = lay.lines[idx].ascent;
            break;
        }
    }
}

/* The first pass: a line's alignment, its ascent (an image) */
static void line_record(void)
{
    if (lay.pass != 0 || lay.measure || lay.flat)
        return;
    int xoff = 0;
    if (lay.align && lay.ink > lay.x0)
    {
        int room = lay.right - lay.ink;
        xoff = lay.align == 1 ? room / 2 : room;
        if (xoff < 0)
            xoff = 0;
    }
    if (lay.ascent > CHAR_HEIGHT)
    {
        /* its focus items sit on the baseline */
        layout_result_t *res = lay.result;
        for (int idx = res->focus_count - 1; idx >= 0 && res->focus[idx].y == lay.cy; idx--)
            res->focus[idx].y += lay.ascent - CHAR_HEIGHT;
    }
    else if (!xoff)
    {
        return;
    }
    int in_view = lay.cy + lay.line_h > lay.scroll && lay.cy < lay.scroll + VIEW_H;
    if (in_view && lay.line_count < LINE_INFO_MAX)
    {
        line_info_t *info = &lay.lines[lay.line_count++];
        info->cy = lay.cy;
        info->ascent = (uint8_t)lay.ascent;
        info->xoff = (uint8_t)xoff;
    }
}

/* The screen row of the line's text */
static int text_row(void)
{
    return lay.cy - lay.scroll + VIEW_TOP + lay.line_ascent - CHAR_HEIGHT;
}

static void line_break(void)
{
    pill_close();
    line_record();
    lay.cx = lay.x0;
    lay.cy += lay.line_h;
    line_start();
}

static void line_flush(void)
{
    if (lay.cx > lay.x0)
        line_break();
}

static int row_visible(int row)
{
    return row >= VIEW_TOP && row + CHAR_HEIGHT <= VIEW_BOTTOM;
}

static int advance(void)
{
    int width = CHAR_WIDTH;
    if (lay.style & STYLE_ITALIC)
        width++;
    if (lay.style & STYLE_BOLD)
        width++;
    return width;
}

/* ---- Text ---- */

/* The pill's left edge, rounded, when it opens at x */
static void pill_open(int x, int row)
{
    lay.pill_open = 1;
    lay.pill_y = (int16_t)row;
    lay.pill_text = (int16_t)x;
    if (x > 0)
    {
        gfx_fill(x - 1, row, 1, CHAR_HEIGHT, 1);
        gfx_plot(x - 1, row, 0);
        gfx_plot(x - 1, row + CHAR_HEIGHT - 1, 0);
    }
}

static void draw_pill_char(int x, int row, uint32_t ch, int width)
{
    int first = 0;
    if (lay.pill_open && lay.pill_y != row)
        pill_close();
    if (!lay.pill_open)
    {
        pill_open(x, row);
        first = 1;
    }
    gfx_char(x, row, ch, lay.style | STYLE_INVERT);
    if (first && x == 0)
    {
        gfx_plot(0, row, 0);
        gfx_plot(0, row + CHAR_HEIGHT - 1, 0);
    }
    lay.pill_end = (int16_t)(x + width);
    if (ch != ' ')
        lay.pill_text = lay.pill_end;
}

/* One cell of text at the pen, the line broken first if it is full */
static void emit_char(uint32_t ch)
{
    int width = advance();
    if (lay.cx + width > lay.right)
        line_break();
    if (lay.pass == 1)
    {
        int row = text_row();
        int x = lay.cx + lay.xoff;
        if (row_visible(row) && lay.pill)
            draw_pill_char(x, row, ch, width);
        else if (row_visible(row))
            gfx_char(x, row, ch, lay.style);
    }
    lay.cx += width;
    if (ch != ' ')
        lay.ink = (int16_t)lay.cx;
}

/* A character: its glyph, or its stand-in's cells */
WAP_NOINLINE
static void emit_cp(uint32_t cp)
{
    const char *standin;
    char tmp[5];
    int count = gfx_cells(cp, &standin, tmp);
    if (!standin)
    {
        emit_char(cp);
        return;
    }
    for (int idx = 0; idx < count; idx++)
        emit_char((uint8_t)standin[idx]);
}

WAP_NOINLINE
static int cp_cells(const char **at)
{
    const char *standin;
    char tmp[5];
    return gfx_cells(utf8_get(at), &standin, tmp);
}

WAP_NOINLINE
static int run_cells(const char *text, int len)
{
    const char *end = text + len;
    int count = 0;
    while (text < end)
        count += cp_cells(&text);
    return count;
}

/* The character at `at`: its bytes */
WAP_NOINLINE
static int emit_at(const char *at)
{
    const char *next = at;
    emit_cp(utf8_get(&next));
    return (int)(next - at);
}

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r';
}

/* Its variables substituted, the soft hyphens taken out */
static char *text_of(const char *raw, int conv)
{
    char *text = SCRATCH->text;
    wml_subst(raw, text, MAX_VAR_VALUE, conv, lay.view->get_var);
    char *out = text;
    for (const char *in = text; *in; in++)
    {
        if ((uint8_t)in[0] == 0xC2 && (uint8_t)in[1] == 0xAD)
            in++;
        else
            *out++ = *in;
    }
    *out = '\0';
    return text;
}

/* Words: a space between them, a word that would not fit on the line
 * starts the next (unless it fits on none) */
static void layout_text(const char *raw)
{
    const char *at = text_of(raw, CONV_NOESC);
    int width = advance();
    while (*at)
    {
        if (is_space(*at))
        {
            while (is_space(*at))
                at++;
            if (lay.cx > lay.x0 && lay.cx + width <= lay.right)
                emit_char(' ');
            else if (lay.cx > lay.x0)
                line_break();
            continue;
        }
        int bytes = (int)strcspn(at, " \t\n\r");
        int word = run_cells(at, bytes) * width;
        if (lay.cx > lay.x0 && lay.cx + word > lay.right && word <= lay.right - lay.x0)
            line_break();
        for (const char *end = at + bytes; at < end; )
            at += emit_at(at);
    }
}

const char *layout_vdata(const char *text, int at, wml_var_fn get_var)
{
    if (!text || !strchr(text, '$'))
        return text;
    char *out = SCRATCH->text + at;
    wml_subst(text, out, MAX_VAR_VALUE - at, CONV_NOESC, get_var);
    return out;
}

/* ---- Focus items ---- */

/* The next focusable item: is it the focused one? */
static int push_focus(node_t node)
{
    int focused = lay.focus_at == lay.focus;
    layout_result_t *res = lay.result;
    if (lay.pass == 0 && !lay.measure && res->focus_count < MAX_FOCUS_ITEMS)
    {
        focus_item_t *item = &res->focus[res->focus_count++];
        item->node = node;
        item->tabindex = dom.node[node].tabindex;
        item->y = (int16_t)lay.cy;
        item->h = CHAR_HEIGHT;
    }
    lay.focus_at++;
    return focused;
}

static void link_begin(int focused)
{
    if (focused && lay.pass == 1)
        lay.pill = 1;
    else
        lay.style |= STYLE_DOTTED;
}

static void link_end(void)
{
    if (!lay.pill)
        return;
    pill_close();
    lay.pill = 0;
}

/* ---- <do> (WML 1.3: 9.7) ---- */

static int is_task(uint8_t type)
{
    return type == EL_GO || type == EL_PREV || type == EL_REFRESH || type == EL_NOOP;
}

/* Is the <do>'s task a noop (9.7: it hides an inherited one)? */
static int binds_noop(node_t node)
{
    for (node_t kid = dom.node[node].child; kid; kid = dom.node[kid].next)
        if (is_task(dom.node[kid].type))
            return dom.node[kid].type == EL_NOOP;
    return 0;
}

static const char do_types[] = "accept\0" "prev\0" "options\0" "help\0" "reset\0" "delete\0";

static int do_type_of(node_t node)
{
    const char *type = attr(node, AT_TYPE);
    return type ? names_find(do_types, type, (int)strlen(type)) : -1;
}

static void collect_do(node_t node)
{
    layout_result_t *res = lay.result;
    if (!attr(node, AT_TYPE) || binds_noop(node))
        return;
    int type = do_type_of(node);
    if (!(dom.node[node].flags & F_OPTIONAL) && type >= 0 && !res->do_type[type])
        res->do_type[type] = node;
    if (type != DO_PREV && res->do_total < MAX_DO_ITEMS)
        res->do_list[res->do_total++] = node;
}

static const char *do_name(node_t node)
{
    const char *name = attr(node, AT_NAME);
    return name ? name : attr(node, AT_TYPE);
}

/* The node after `node` in the subtree of `root`, in document order;
 * with `skip`, not into node's own subtree */
static node_t next_in(node_t root, node_t node, int skip)
{
    if (!skip && dom.node[node].child)
        return dom.node[node].child;
    while (node != root && !dom.node[node].next)
        node = dom.node[node].parent;
    return node == root ? 0 : dom.node[node].next;
}

/* Does the card have a <do> of this name (WML 1.3: 11.6.2.1, it shadows
 * the template's)?  Templates inside it are not looked into. */
static int card_shadows(node_t card, const char *name)
{
    node_t node = dom.node[card].child;
    while (node)
    {
        const char *own = dom.node[node].type == EL_DO ? do_name(node) : NULL;
        if (own && name && !strcmp(own, name))
            return 1;
        node = next_in(card, node, dom.node[node].type == EL_TEMPLATE);
    }
    return 0;
}

/* ---- Forms (WML 1.3: 11.6) ---- */

#define DD_ROOM 7                       /* a select's arrow */

static void draw_field_text(int x, int row, const char *label, int masked, int cols,
                            uint8_t style)
{
    int count = 0;
    const char *at = label;
    while (*at && count < cols)
    {
        uint32_t ch = ' ';
        if (masked)
        {
            ch = '*';
            utf8_get(&at);
        }
        else if (is_space(*at) || *at == '\v' || *at == '\f')
        {
            while (*at && (is_space(*at) || *at == '\v' || *at == '\f'))
                at++;
            if (!*at)
                break;
        }
        else
        {
            const char *standin;
            char tmp[5];
            uint32_t cp = utf8_get(&at);
            int cells = gfx_cells(cp, &standin, tmp);
            for (int idx = 0; idx < cells && count < cols; idx++, count++)
            {
                uint32_t shown = standin ? (uint8_t)standin[idx] : cp;
                gfx_char(x + FIELD_PAD + count * CHAR_WIDTH, row, shown, style);
            }
            continue;
        }
        gfx_char(x + FIELD_PAD + count * CHAR_WIDTH, row, ch, style);
        count++;
    }
}

/* An input or a select: a box of `cols` cells, an underline with ticks,
 * filled when focused */
WAP_NOINLINE
static void layout_field(node_t node, const char *label, int masked, int cols, int is_select)
{
    int width = FIELD_PAD + cols * CHAR_WIDTH + (is_select ? DD_ROOM : 1);
    if (lay.cx > lay.x0 && lay.cx + width > lay.right && width <= lay.right - lay.x0)
        line_break();
    int focused = push_focus(node);
    int row = text_row();
    if (lay.pass == 1 && row_visible(row))
    {
        int x = lay.cx + lay.xoff;
        uint8_t style = focused ? STYLE_INVERT : STYLE_NORMAL;
        if (focused)
            gfx_fill(x, row, width, CHAR_HEIGHT, 1);
        draw_field_text(x, row, label, masked, cols, style);
        if (is_select)
            gfx_icon(x + FIELD_PAD + cols * CHAR_WIDTH, row + 2, ICON_DD, !focused);
        if (focused)
        {
            gfx_round(x, row, width, CHAR_HEIGHT);
        }
        else
        {
            gfx_hline(x, row + CHAR_HEIGHT - 1, width);
            gfx_fill(x, row + CHAR_HEIGHT - TICK_H, 1, TICK_H, 1);
            gfx_fill(x + width - 1, row + CHAR_HEIGHT - TICK_H, 1, TICK_H, 1);
        }
    }
    lay.cx += width;
    lay.ink = (int16_t)lay.cx;
}

/* As wide as maxlength, else as its value (8 at least); 4 to 12 cells */
static void layout_input(node_t node)
{
    const char *name = attr(node, AT_NAME);
    const char *val = NULL;
    if (lay.view->get_var && name)
        val = lay.view->get_var(name);
    if (!val)
        val = attr(node, AT_VALUE);
    if (!val)
        val = "";
    const char *maxlength = attr(node, AT_MAXLENGTH);
    int limit = maxlength ? atoi(maxlength) : 0;
    int cols = limit > 0 ? limit : gfx_count_cells(val);
    if (limit <= 0 && cols < 8)
        cols = 8;
    if (cols < 4)
        cols = 4;
    if (cols > 12)
        cols = 12;
    int fit = (lay.right - lay.x0 - 3) / CHAR_WIDTH;
    if (cols > fit)
        cols = fit;
    layout_field(node, val, (dom.node[node].flags & F_PASSWORD) != 0, cols, 0);
}

/* An option's text: its last text child */
static const char *option_label(node_t option)
{
    const char *text = NULL;
    for (node_t kid = dom.node[option].child; kid; kid = dom.node[kid].next)
        if (dom.node[kid].type == EL_TEXT)
            text = dom_text(kid);
    return text;
}

#define SELECT_MAX_DEPTH 5              /* optgroups looked into */

/* The label of the option whose value is val; *first the first option's
 * label (optgroups to SELECT_MAX_DEPTH) */
static const char *select_match(node_t select, const char *val, const char **first)
{
    node_t node = dom.node[select].child;
    int depth = 0;
    while (node)
    {
        uint8_t type = dom.node[node].type;
        int into = 0;
        if (type == EL_OPTION)
        {
            const char *own = attr(node, AT_VALUE);
            if (!*first)
                *first = option_label(node);
            if (val && own && !strcmp(val, own))
                return option_label(node);
        }
        else if (type == EL_OPTGROUP && depth < SELECT_MAX_DEPTH && dom.node[node].child)
        {
            into = 1;
        }
        if (into)
        {
            depth++;
            node = dom.node[node].child;
            continue;
        }
        while (node != select && !dom.node[node].next)
        {
            node = dom.node[node].parent;
            depth--;
        }
        node = node == select ? 0 : dom.node[node].next;
    }
    return NULL;
}

/* The cells of a label shown with its white space folded */
static int folded_cells(const char *text)
{
    int count = 0;
    for (const char *at = text; *at; )
    {
        if (!is_space(*at) && *at != '\v' && *at != '\f')
        {
            count += cp_cells(&at);
            continue;
        }
        while (*at && (is_space(*at) || *at == '\v' || *at == '\f'))
            at++;
        if (*at)
            count++;
    }
    return count;
}

WAP_NOINLINE
static void layout_select(node_t node)
{
    const char *name = attr(node, AT_NAME);
    const char *val = NULL;
    const char *first = NULL;
    if (lay.view->get_var && name)
        val = lay.view->get_var(name);
    const char *shown = select_match(node, val, &first);
    if (!shown)
        shown = first;
    int cells = 1;
    if (shown)
    {
        while (*shown && (is_space(*shown) || *shown == '\v' || *shown == '\f'))
            shown++;
        cells = folded_cells(shown);
    }
    int fit = (lay.right - lay.x0 - 9) / CHAR_WIDTH;
    layout_field(node, shown ? shown : "?", 0, cells < fit ? cells : fit, 1);
}

/* ---- Preformatted text (WML 1.3: 11.8.4), text pages ---- */

static void pre_tab(void)
{
    int stops = 4 - ((lay.cx - lay.x0) / CHAR_WIDTH) % 4;
    for (int idx = 0; idx < stops; idx++)
        emit_char(' ');
}

/* As written: its own line breaks and tabs; a text page (wrap) also
 * wraps at words */
WAP_NOINLINE
static void pre_run(const char *at, int wrap)
{
    int width = advance();
#if FEATURE_TEXT_PAGES
    const char *start = at;
#endif
    while (*at)
    {
#if FEATURE_TEXT_PAGES
        if (wrap && lay.cx == lay.x0 && lay.cy <= lay.scroll)
            lay.result->text_top = (uint16_t)(at - start);
#endif
        if (*at == '\n' || *at == '\r')
        {
            if (at[0] == '\r' && at[1] == '\n')
                at++;
            at++;
            line_break();
            continue;
        }
        if (*at == '\t')
        {
            pre_tab();
            at++;
            continue;
        }
        if (wrap && lay.cx > lay.x0 && *at == ' ' && lay.cx + width > lay.right)
        {
            at++;
            line_break();
            continue;
        }
        if (wrap && lay.cx > lay.x0 && *at != ' ' && (at[-1] == ' ' || at[-1] == '\t'))
        {
            int word = run_cells(at, (int)strcspn(at, " \t\n\r")) * width;
            if (lay.cx + word > lay.right && word <= lay.right - lay.x0)
                line_break();
        }
        emit_cp(utf8_get(&at));
    }
}

static void pre_text(node_t node)
{
    const char *text = dom_text(node);
    if (!text)
        return;
    int raw = FEATURE_TEXT_PAGES && (dom.node[node].flags & F_RAW);
    if (!raw)
    {
        wml_subst(text, SCRATCH->text, MAX_VAR_VALUE, CONV_NOESC, lay.view->get_var);
        text = SCRATCH->text;
    }
    pre_run(text, raw);
}

/* ---- Fieldsets (WML 1.3: 11.6.4) ---- */

static void fieldset_title(node_t node)
{
    const char *title = layout_vdata(attr(node, AT_TITLE), 0, lay.view->get_var);
    line_flush();
    if (!title)
        return;
    int row = lay.cy - lay.scroll + VIEW_TOP;
    if (lay.pass == 1 && row_visible(row))
    {
        int x = gfx_micro(lay.x0, row + 1, title, 24, 1) + 3;
        for (; x < lay.right - 1; x += 2)
            gfx_plot(x, row + 3, 1);
    }
    lay.cx = lay.x0;
    lay.cy += CHAR_HEIGHT;
    line_start();
}

/* ---- Images (WML 1.3: 11.9) ---- */

#if FEATURE_WAP_NETWORK
uint8_t layout_images[WAP_MAX_PDU];

/* The cache: entries one after another from IMAGE_BASE (a load stages
 * its URL and referer before it), each a header and the image's bytes,
 * as many as fit.  Others borrow the buffer (a dialog keeps the screen
 * at its end, a script call its arguments, a GET its fields), so each
 * entry keeps a checksum: from a broken one on, all are fetched again. */
#define IMAGE_BASE (2 * WAP_MAX_URL)
#define IMAGE_ROOM (WAP_MAX_PDU - IMAGE_BASE)
#define IMAGE_AT(at) (layout_images + IMAGE_BASE + (at))

_Static_assert(IMAGE_ROOM >= WAP_MAX_PDU / 2, "room for a card's images");

typedef struct {
    uint32_t key;                       /* the URL's hash */
    uint16_t len, sum;                  /* len 0: its fetch failed */
    uint8_t  layout;                    /* the last layout that showed it */
} image_entry_t;

static struct {
    uint16_t       used;                /* entries' bytes from IMAGE_BASE */
    uint8_t        layout;              /* counts the layouts */
    uint32_t       held_key;            /* an image page's */
    const uint8_t *held;
    uint16_t       held_len, held_sum;
} images;

void layout_drop_images(void)
{
    images.used = 0;
}

/* FNV-1a, never 0 */
static uint32_t image_key(const char *url)
{
    uint32_t hash = 2166136261u;
    while (*url)
        hash = (hash ^ (uint8_t)*url++) * 16777619u;
    return hash ? hash : 1;
}

/* Fletcher-16: has the buffer been reused? */
static uint16_t image_sum(const uint8_t *data, int len)
{
    uint16_t low = 0, high = 0;
    while (len--)
    {
        low = (uint16_t)((low + *data++) % 255);
        high = (uint16_t)((high + low) % 255);
    }
    return (uint16_t)(high << 8 | low);
}

void layout_hold_image(const char *url, const uint8_t *data, int len)
{
    images.held_key = url ? image_key(url) : 0;
    images.held = data;
    images.held_len = (uint16_t)len;
    images.held_sum = image_sum(data, len);
}

/* A fetched image: its body, or NULL */
static int fetch_image(const char *url)
{
    wap_response_t *resp = lay.view->fetch;
    if (wap_get(url, resp) != 0 || resp->status != 200 || resp->body_len <= 4)
        return 0;
    return resp->body_len;
}

/* The image page's own, fetched again if its buffer was reused */
static const uint8_t *held_image(const char *url, int *len)
{
    if (images.held_len && image_sum(images.held, images.held_len) != images.held_sum)
    {
        images.held_len = 0;
        int got = fetch_image(url);
        if (got)
            layout_hold_image(url, lay.view->fetch->body, got);
    }
    if (!images.held_len)
        return NULL;
    *len = images.held_len;
    return images.held;
}

/* key: its entry, marked as shown in this layout: the image's bytes, *len
 * of them (0: its fetch failed), or *len -1 when there is none.  key 0:
 * the entries this layout has not shown go.  A broken one goes either
 * way, and all after it */
WAP_NOINLINE
static const uint8_t *image_scan(uint32_t key, int *len)
{
    image_entry_t entry;
    int kept = 0, size;
    *len = -1;
    for (int at = 0; at < images.used; at += size)
    {
        uint8_t *here = IMAGE_AT(at);
        memcpy(&entry, here, sizeof(entry));
        size = (int)sizeof(entry) + entry.len;
        int match = key && entry.key == key;   /* not a broken one's 0 */
        if (at + size > images.used ||
            (match && image_sum(here + sizeof(entry), entry.len) != entry.sum))
            break;
        if (match)
        {
            here[offsetof(image_entry_t, layout)] = images.layout;
            *len = entry.len;
            return here + sizeof(entry);
        }
        if (key || entry.layout == images.layout)
        {
            if (kept != at)
                memmove(IMAGE_AT(kept), here, (size_t)size);
            kept += size;
        }
    }
    images.used = (uint16_t)kept;
    return NULL;
}

/* The fetched image (len 0: it failed) kept: where its bytes are, the
 * reply's when there is no room (the entries this layout has not shown
 * go first: a card's images stay, any past the room are fetched again) */
WAP_NOINLINE
static const uint8_t *image_keep(uint32_t key, const uint8_t *data, int len)
{
    image_entry_t entry = { key, (uint16_t)len, image_sum(data, len), images.layout };
    int room = IMAGE_ROOM - (int)sizeof(entry) - len;
    if (images.used > room)
        image_scan(0, &len);
    if (images.used > room)
        return data;
    uint8_t *at = IMAGE_AT(images.used);
    memcpy(at, &entry, sizeof(entry));
    memcpy(at + sizeof(entry), data, entry.len);
    images.used = (uint16_t)(images.used + sizeof(entry) + entry.len);
    return at + sizeof(entry);
}

/* An image from the cache, else fetched into it */
static const uint8_t *image_get(const char *url, int *len)
{
    uint32_t key = image_key(url);
    if (key == images.held_key)
        return held_image(url, len);
    const uint8_t *kept = image_scan(key, len);
    if (*len >= 0)
        return *len ? kept : NULL;
    int got = fetch_image(url);
    const uint8_t *data = image_keep(key, lay.view->fetch->body, got);
    *len = got;
    return got ? data : NULL;
}

/* GIF, JPEG and PNG are not drawn: their alt text is */
static int unsupported(const char *url)
{
    int len = (int)strcspn(url, "?#");
    for (const char *ext = ".gif\0" ".jpg\0" ".jpeg\0" ".png\0"; *ext; ext += strlen(ext) + 1)
    {
        int ext_len = (int)strlen(ext);
        if (len >= ext_len && ascii_case_equal(url + len - ext_len, ext, ext_len))
            return 1;
    }
    return 0;
}

/* How much of an image of height h is above the baseline (11.9 align) */
static int image_ascent(uint8_t flags, int h)
{
    int up = h;
    if (lay.flat || (flags & F_IMG_TOP))
        up = CHAR_HEIGHT;
    else if (flags & F_IMG_MIDDLE)
        up = CHAR_HEIGHT / 2 + (h + 1) / 2;
    if (up > h)
        up = h;
    return up > 255 ? 255 : up;
}

/* A WBMP in the line (fit: an image page, shrunk to the column) */
static int draw_image(const uint8_t *data, int len, uint8_t flags, int fit)
{
    int w = 0, h = 0;
    if (len <= 4 || !gfx_wbmp_size(data, len, &w, &h) || w <= 0 || h <= 0)
        return 0;
    if (fit && w > lay.right - lay.x0)
    {
        int column = lay.right - lay.x0;
        h = (int)((long)h * column / w);
        if (h < 1)
            h = 1;
        w = column;
    }
    if (lay.cx > lay.x0 && lay.cx + w > lay.right)
        line_break();
    int up = image_ascent(flags, h);
    if (up > lay.ascent)
        lay.ascent = (int16_t)up;
    if (h - up > lay.descent)
        lay.descent = (int16_t)(h - up);
    if (lay.ascent + lay.descent > lay.line_h)
        lay.line_h = lay.ascent + lay.descent;
    if (lay.pass == 1)
    {
        int row = text_row() + CHAR_HEIGHT - up;
        if (row + h > VIEW_TOP && lay.cy - lay.scroll < VIEW_H)
            gfx_wbmp(lay.cx + lay.xoff, row, data, len, w, h);
    }
    lay.cx += w;
    lay.ink = (int16_t)lay.cx;
    return 1;
}

/* An http:// or https:// WBMP (src is any URI, WML 1.3: 11.9), else the
 * alt text.  An https:// one is a TLS connection of its own, made while
 * the card is laid out */
static int layout_image(node_t node)
{
    const char *src = attr(node, AT_SRC);
    if (!src || !lay.view->base || !net_is_active())
        return 0;
    wml_subst(src, SCRATCH->text, MAX_VAR_VALUE, CONV_ESCAPE, lay.view->get_var);
    url_resolve(lay.view->base, SCRATCH->text, SCRATCH->url, WAP_MAX_URL);
    const char *url = SCRATCH->url;
    int web = !strncmp(url, "http://", 7) || !strncmp(url, "https://", 8);
    if (!web || unsupported(url))
        return 0;
    int len = 0;
    const uint8_t *data = image_get(url, &len);
    int page = images.held_key && data == images.held;
    return data && draw_image(data, len, dom.node[node].flags, page);
}
#endif

WAP_NOINLINE
static void layout_img(node_t node)
{
#if FEATURE_WAP_NETWORK
    if (layout_image(node))
        return;
#endif
    const char *alt = attr(node, AT_ALT);
    if (alt)
    {
        layout_text(alt);
        return;
    }
    emit_char('[');
    emit_char('?');
    emit_char(']');
}

/* ---- The walk ---- */

/* What an element saves to give back when it ends */
typedef struct {
    uint8_t style, align;
} saved_t;

static void walk(node_t parent, int depth);

static uint8_t p_align(node_t node)
{
    const char *align = attr(node, AT_ALIGN);
    if (!align)
        return 0;
    if (!strcmp(align, "center"))
        return 1;
    return !strcmp(align, "right") ? 2 : 0;
}

/* An element begins: 1 to walk into it (its end comes), 0 not */
static int element_begin(node_t node, saved_t *saved)
{
    const dom_node_t *nd = &dom.node[node];
    saved->style = lay.style;
    saved->align = lay.align;
    switch (nd->type)
    {
    case EL_TEXT:
        if (nd->data && dom.node[nd->parent].type == EL_PRE)
            pre_text(node);
        else if (nd->data)
            layout_text(dom_text(node));
        return 0;
    case EL_BR:
        line_break();
        return 0;
    case EL_P:
        if (!nd->child)
            return 0;
        line_flush();
        lay.align = p_align(node);
        return 1;
    case EL_PRE:
    case EL_FIELDSET:
        if (nd->type == EL_PRE)
            line_flush();
        else
            fieldset_title(node);
        return 1;
    case EL_A:
    case EL_ANCHOR:
        link_begin(push_focus(node));
        return 1;
    case EL_B:
    case EL_STRONG:
    case EL_BIG:
        lay.style |= STYLE_BOLD;
        return 1;
    case EL_I:
    case EL_EM:
        lay.style |= STYLE_ITALIC;
        return 1;
    case EL_U:
        lay.style |= STYLE_UNDERLINE;
        return 1;
    case EL_INPUT:
        layout_input(node);
        return 0;
    case EL_SELECT:
        layout_select(node);
        return 0;
    case EL_IMG:
        layout_img(node);
        return 0;
    case EL_DO:
        if (lay.pass == 0 && !lay.measure)
            collect_do(node);
        return 0;
    case EL_ONEVENT:
    case EL_TIMER:
    case EL_SETVAR:
    case EL_POSTFIELD:
    case EL_GO:
    case EL_PREV:
    case EL_REFRESH:
    case EL_NOOP:
        return 0;
    default:
        return 1;
    }
}

static void element_end(node_t node, const saved_t *saved)
{
    switch (dom.node[node].type)
    {
    case EL_P:
    case EL_PRE:
    case EL_FIELDSET:
        line_flush();
        break;
    case EL_A:
    case EL_ANCHOR:
        link_end();
        break;
    default:
        break;
    }
    lay.style = saved->style;
    lay.align = saved->align;
}

/* ---- Tables (WML 1.3: 11.8.5) ---- */

static void table_rule(int left, int col_w, int cols, int y, int y_next)
{
    if (lay.pass != 1 || lay.measure)
        return;
    int row = y - lay.scroll + VIEW_TOP;
    gfx_hline(left, row, cols * col_w + 1);
    for (int col = 0; col <= cols; col++)
        gfx_fill(left + col * col_w, row, 1, y_next - y + 1, 1);
}

/* A cell's 'C' or 'R' in the table's align, else 'L' */
static char cell_align(const char *align, int col)
{
    if (!align || col >= (int)strlen(align))
        return 'L';
    if (align[col] == 'C' || align[col] == 'R')
        return align[col];
    return 'L';
}

/* The width of a cell's content, laid out without a trace */
static int measure_cell(node_t cell, int depth, int col_w)
{
    int cx = lay.cx, cy = lay.cy;
    uint8_t pass = lay.pass;
    int focus_at = lay.focus_at;
    lay.cx = lay.x0;
    lay.pass = 0;
    lay.measure = 1;
    line_start();
    walk(cell, depth);
    int width = lay.ink - lay.x0;
    if (lay.cy != cy)
        width = col_w;                  /* it wrapped */
    lay.measure = 0;
    lay.cx = cx;
    lay.cy = cy;
    lay.pass = pass;
    lay.focus_at = focus_at;
    line_start();
    return width;
}

typedef struct {
    int16_t left, col_w;
    uint8_t cols;
    const char *align;
} table_t;

/* One cell: placed in its column (the last one takes the cells past
 * it), aligned; its height */
static int table_cell(const table_t *table, node_t cell, int col, int cells, int text_y,
                      int depth)
{
    int joined = cells > table->cols && col >= table->cols - 1;
    int column = joined ? table->cols - 1 : col;
    int left = table->left + column * table->col_w + 2;
    lay.x0 = (int16_t)left;
    lay.right = (int16_t)(table->left + (column + 1) * table->col_w);
    gfx_clip_x(left - 1, lay.right);
    if (!joined)
    {
        char align = cell_align(table->align, col);
        lay.cy = text_y;
        line_start();
        lay.cx = left;
        if (align != 'L')
        {
            int room = table->col_w - 2;
            int width = measure_cell(cell, depth, table->col_w);
            int offset = align == 'C' ? (room - width) / 2 : room - width;
            lay.cx = left + (offset > 0 ? offset : 0);
        }
    }
    else if (col == table->cols - 1)
    {
        lay.cx = left;
    }
    else
    {
        lay.cx += CHAR_WIDTH;
    }
    walk(cell, depth);
    if (lay.cx > lay.x0)
        return lay.cy - text_y + lay.line_h;
    return lay.cy > text_y ? lay.cy - text_y : 0;
}

static int count_cells(node_t row)
{
    int count = 0;
    for (node_t kid = dom.node[row].child; kid; kid = dom.node[kid].next)
        count += dom.node[kid].type == EL_TD;
    return count;
}

/* The grid: rows of cells, ruled */
WAP_NOINLINE
static void layout_table(node_t node, int depth)
{
    const char *columns = attr(node, AT_COLUMNS);
    int cols = columns ? atoi(columns) : 2;
    int fit = (lay.right - lay.x0) / CHAR_WIDTH;
    table_t table;
    if (cols > fit)
        cols = fit;
    if (cols < 1)
        cols = 1;
    line_flush();
    table.left = lay.x0 > 0 ? (int16_t)(lay.x0 - 1) : lay.x0;
    table.col_w = (int16_t)((lay.right - 2 - table.left) / cols);
    table.cols = (uint8_t)cols;
    table.align = attr(node, AT_ALIGN);
    int16_t x0 = lay.x0, right = lay.right;
    int top = lay.cy;
    lay.flat = 1;
    line_start();
    for (node_t row = dom.node[node].child; row; row = dom.node[row].next)
    {
        if (dom.node[row].type != EL_TR)
            continue;
        int cells = count_cells(row);
        int row_y = lay.cy;
        int row_h = CHAR_HEIGHT;
        int col = 0;
        for (node_t cell = dom.node[row].child; cell; cell = dom.node[cell].next)
        {
            if (dom.node[cell].type != EL_TD)
                continue;
            int h = table_cell(&table, cell, col++, cells, row_y + 1, depth);
            if (h > row_h)
                row_h = h;
        }
        lay.x0 = x0;
        lay.right = right;
        lay.cx = x0;
        lay.cy = row_y + 1 + row_h;
        gfx_clip_x(0, SCREEN_WIDTH);
        table_rule(table.left, table.col_w, cols, row_y, lay.cy);
        line_start();
    }
    if (lay.cy > top)
    {
        table_rule(table.left, table.col_w, cols, lay.cy, lay.cy);
        lay.cy = top + (lay.cy - top + 2 + CHAR_HEIGHT - 1) / CHAR_HEIGHT * CHAR_HEIGHT;
    }
    lay.flat = 0;
    line_start();
}

/* Is a node within the depth cap?  A <pre>'s own text and line breaks
 * always are: they are its content, not elements in it */
static int within_depth(node_t node, int level)
{
    uint8_t type = dom.node[node].type;
    int pre_content = (type == EL_TEXT || type == EL_BR) &&
                      dom.node[dom.node[node].parent].type == EL_PRE;
    return level < RENDER_MAX_DEPTH || pre_content;
}

/* The children of `parent` and all within them, in document order;
 * `depth` the elements open above them (none past RENDER_MAX_DEPTH) */
static void walk(node_t parent, int depth)
{
    saved_t saved[RENDER_MAX_DEPTH + 1];
    node_t node = dom.node[parent].child;
    int level = depth;
    while (node)
    {
        int into = 0;
        int inside = within_depth(node, level);
        if (inside && dom.node[node].type == EL_TABLE && !lay.flat)
            layout_table(node, level + 1);
        else if (inside)
            into = element_begin(node, &saved[level - depth]);
        if (into && dom.node[node].child)
        {
            level++;
            node = dom.node[node].child;
            continue;
        }
        if (into)
            element_end(node, &saved[level - depth]);
        while (node && !dom.node[node].next)
        {
            node = dom.node[node].parent;
            if (node == parent)
                return;
            level--;
            element_end(node, &saved[level - depth]);
        }
        node = dom.node[node].next;
    }
}

/* ---- The card ---- */

static void collect_template_dos(node_t card)
{
    node_t tmpl = dom_find(EL_TEMPLATE);
    if (!tmpl)
        return;
    for (node_t kid = dom.node[tmpl].child; kid; kid = dom.node[kid].next)
    {
        if (dom.node[kid].type != EL_DO || !attr(kid, AT_TYPE))
            continue;
        if (!card_shadows(card, do_name(kid)))
            collect_do(kid);
    }
}

static void begin_pass(int pass)
{
    lay.cx = lay.x0;
    lay.cy = 0;
    lay.style = STYLE_NORMAL;
    lay.pass = (uint8_t)pass;
    lay.focus_at = 0;
    line_start();
}

/* The soft keys: the one <do>'s label (or its type's word), "Options"
 * for more; the prev <do>'s, else "Back" */
static void soft_keys(const layout_result_t *res, wml_var_fn get_var)
{
    static const char words[] = "OK\0" "Back\0" "Menu\0" "Help\0" "Reset\0" "Delete\0" "Select\0";
    const char *left = NULL;
    const char *right = NULL;
    if (res->do_total > 1)
        left = "Options";
    if (res->do_total == 1)
        left = attr(res->do_list[0], AT_LABEL);
    if (res->do_total == 1 && !left)
    {
        int type = do_type_of(res->do_list[0]);
        left = names_at(words, type < 0 ? 6 : type);
    }
    if (res->do_type[DO_PREV])
        right = attr(res->do_type[DO_PREV], AT_LABEL);
    if (!right)
        right = "Back";
    browser_footer(layout_vdata(left, 0, get_var), NULL, layout_vdata(right, VDATA_2, get_var));
}

void layout_card(const layout_view_t *view, layout_result_t *result)
{
    gfx_clear();
    if (!view->card)
        return;
    memset(result, 0, sizeof(*result));
    memset(&lay, 0, sizeof(lay));
    lay.view = view;
    lay.result = result;
    lay.scroll = (int16_t)view->scroll;
    lay.focus = view->focus;
    lay.x0 = VIEW_X0;
    lay.right = VIEW_RIGHT;
#if FEATURE_WAP_NETWORK
    images.layout++;
#endif
    begin_pass(0);
    walk(view->card, 0);
    if (lay.cx > lay.x0)
        line_record();
    if (lay.cx > lay.x0)
        result->content_height = lay.cy + lay.line_h;
    else
        result->content_height = lay.cy;
    collect_template_dos(view->card);
    begin_pass(1);
    gfx_clip_y(VIEW_TOP, VIEW_BOTTOM);
    walk(view->card, 0);
    pill_close();
    gfx_clip_reset();
    const char *title = attr(view->card, AT_TITLE);
    browser_header(layout_vdata(title ? title : "WAP", 0, view->get_var), NULL);
    soft_keys(result, view->get_var);
    browser_scrollbar(VIEW_TOP, VIEW_BOTTOM - 2, result->content_height, VIEW_H, view->scroll);
}
