/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - The framebuffer and what draws on it
 */
#include <string.h>
#include "text/utf8.h"
#include "ui/font.h"
#include "ui/gfx.h"

uint8_t gfx_fb[FB_SIZE];

#if FEATURE_CANVAS_TRACE
static const gfx_trace_t *trace;
static void              *trace_user;

void gfx_set_trace(const gfx_trace_t *hooks, void *user)
{
    trace = hooks;
    trace_user = user;
}

#define TRACE(fn, ...) \
    do { if (trace && trace->fn) trace->fn(trace_user, __VA_ARGS__); } while (0)
#define TRACE_CLEAR() \
    do { if (trace && trace->clear) trace->clear(trace_user); } while (0)
#else
#define TRACE(fn, ...) do { } while (0)
#define TRACE_CLEAR()  do { } while (0)
#endif

/* ---- Pixels ---- */

static int16_t clip_top, clip_bottom = SCREEN_HEIGHT;
static int16_t clip_left, clip_right = SCREEN_WIDTH;

void gfx_clip_y(int top, int bottom)
{
    clip_top = (int16_t)(top < 0 ? 0 : top);
    clip_bottom = (int16_t)(bottom > SCREEN_HEIGHT ? SCREEN_HEIGHT : bottom);
}

void gfx_clip_x(int left, int right)
{
    clip_left = (int16_t)(left < 0 ? 0 : left);
    clip_right = (int16_t)(right > SCREEN_WIDTH ? SCREEN_WIDTH : right);
}

void gfx_clip_reset(void)
{
    gfx_clip_y(0, SCREEN_HEIGHT);
    gfx_clip_x(0, SCREEN_WIDTH);
}

void gfx_clear(void)
{
    memset(gfx_fb, 0, FB_SIZE);
    TRACE_CLEAR();
}

void gfx_plot(int x, int y, int color)
{
    if (x < clip_left || x >= clip_right || y < clip_top || y >= clip_bottom)
        return;
    uint8_t *byte = &gfx_fb[y * FB_STRIDE + (x >> 3)];
    uint8_t mask = (uint8_t)(0x80 >> (x & 7));
    if (color)
        *byte |= mask;
    else
        *byte &= (uint8_t) ~mask;
}

int gfx_pixel(int x, int y)
{
    if ((unsigned)x >= SCREEN_WIDTH || (unsigned)y >= SCREEN_HEIGHT)
        return 0;
    return gfx_fb[y * FB_STRIDE + (x >> 3)] >> (7 - (x & 7)) & 1;
}

void gfx_fill(int x, int y, int w, int h, int color)
{
    for (int row = y; row < y + h; row++)
        for (int col = x; col < x + w; col++)
            gfx_plot(col, row, color);
    TRACE(fill_rect, x, y, w, h, color);
}

void gfx_hline(int x, int y, int w)
{
    for (int col = x; col < x + w; col++)
        gfx_plot(col, y, 1);
}

void gfx_round(int x, int y, int w, int h)
{
    gfx_plot(x, y, 0);
    gfx_plot(x + w - 1, y, 0);
    gfx_plot(x, y + h - 1, 0);
    gfx_plot(x + w - 1, y + h - 1, 0);
}

void gfx_bitmap(int x, int y, const uint8_t *bits, int w, int h, int color)
{
    int stride = (w + 7) / 8;
    for (int row = 0; row < h; row++)
        for (int col = 0; col < w; col++)
            if (bits[row * stride + (col >> 3)] & (0x80 >> (col & 7)))
                gfx_plot(x + col, y + row, color);
}

static const struct {
    uint8_t w, h, rows[7];
} icons[ICON_COUNT] = {
    { 5, 3, { 0xf8, 0x70, 0x20, 0x00, 0x00, 0x00, 0x00 } },  /* DD      */
    { 7, 7, { 0xfe, 0x82, 0x82, 0x82, 0x82, 0x82, 0xfe } },  /* BOX     */
    { 7, 7, { 0xfe, 0x86, 0x8a, 0xd2, 0xa2, 0x82, 0xfe } },  /* BOXON   */
    { 7, 7, { 0x38, 0x44, 0x82, 0x82, 0x82, 0x44, 0x38 } },  /* RADIO   */
    { 7, 7, { 0x38, 0x44, 0xba, 0xba, 0xba, 0x44, 0x38 } },  /* RADIOON */
    { 5, 7, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa8 } },  /* ELL     */
    { 5, 7, { 0xf8, 0x88, 0x50, 0x20, 0x50, 0xa8, 0xf8 } },  /* HOUR    */
    { 7, 7, { 0x38, 0x54, 0x92, 0x92, 0x82, 0x54, 0x38 } },  /* ALERT   */
#if WAP_SECURE_FETCH
    { 5, 7, { 0x70, 0x88, 0x88, 0xf8, 0xd8, 0xd8, 0xf8 } },  /* LOCK    */
#endif
};

void gfx_icon(int x, int y, int icon, int color)
{
    if (icon >= 0 && icon < ICON_COUNT)
        gfx_bitmap(x, y, icons[icon].rows, icons[icon].w, icons[icon].h, color);
}

int gfx_icon_width(int icon)
{
    if (icon < 0 || icon >= ICON_COUNT)
        return 0;
    return icons[icon].w;
}

/* ---- Text ---- */

int gfx_cells(uint32_t cp, const char **standin, char *tmp)
{
    cp = utf8_c1(cp);
    if (font_glyph(cp))
    {
        *standin = NULL;
        return 1;
    }
    *standin = font_standin(cp, tmp);
    return (int)strlen(*standin);
}

WAP_NOINLINE
static char standin_first(uint32_t cp)
{
    char tmp[5];
    return font_standin(cp, tmp)[0];
}

/* Is pixel (col, row) of a cell lit, in this style? */
static int cell_pixel(const uint8_t *glyph, int col, int row, int x, uint8_t style)
{
    int src = col;
    int lit = 0;
    if (style & STYLE_ITALIC)
        src = col - (FONT_HEIGHT - 1 - row) / 3;
    if (row < FONT_HEIGHT && src >= 0 && src < FONT_WIDTH)
        lit = glyph[src] >> row & 1;
    if ((style & STYLE_BOLD) && row < FONT_HEIGHT && src > 0 && src <= FONT_WIDTH)
        lit |= glyph[src - 1] >> row & 1;
    if ((style & STYLE_UNDERLINE) && row == FONT_HEIGHT)
        lit = (style & STYLE_DOT) ? !((x + col) & 1) : 1;
    if (style & STYLE_INVERT)
        lit = !lit;
    return lit;
}

void gfx_char(int x, int y, uint32_t cp, uint8_t style)
{
    cp = utf8_c1(cp);
    const uint8_t *glyph = font_glyph(cp);
    if (!glyph)
    {
        cp = (uint8_t)standin_first(cp);
        if (!cp)
            cp = ' ';
        glyph = font_glyph(cp);
    }
    /* the whole cell the layout advances: bold and italic each a column
     * wider, so an inverted pill and an underline have no gaps */
    int width = CHAR_WIDTH + ((style & STYLE_ITALIC) ? 1 : 0) + ((style & STYLE_BOLD) ? 1 : 0);
    for (int col = 0; col < width; col++)
        for (int row = 0; row < CHAR_HEIGHT; row++)
            gfx_plot(x + col, y + row, cell_pixel(glyph, col, row, x, style));
    TRACE(draw_char, x, y, cp, style);
}

void gfx_text_cells(int x, int y, const char *text, int max_cells, uint8_t style)
{
    uint32_t cp;
    while (max_cells > 0 && (cp = utf8_get(&text)) != 0)
    {
        const char *standin;
        char tmp[5];
        int count = gfx_cells(cp, &standin, tmp);
        for (int idx = 0; idx < count && max_cells > 0; idx++)
        {
            uint32_t shown = cp;
            if (standin)
                shown = (uint8_t)standin[idx];
            gfx_char(x, y, shown, style);
            x += CHAR_WIDTH;
            max_cells--;
        }
    }
}

void gfx_text(int x, int y, const char *text, uint8_t style)
{
    gfx_text_cells(x, y, text, (SCREEN_WIDTH - x) / CHAR_WIDTH, style);
}

int gfx_count_cells(const char *text)
{
    int count = 0;
    uint32_t cp;
    while ((cp = utf8_get(&text)) != 0)
    {
        const char *standin;
        char tmp[5];
        count += gfx_cells(cp, &standin, tmp);
    }
    return count;
}

int gfx_text_width(const char *text)
{
    return gfx_count_cells(text) * CHAR_WIDTH;
}

void gfx_text_scaled(int x, int y, const char *text, int scale, int color)
{
    uint32_t cp;
    while ((cp = utf8_get(&text)) != 0)
    {
        const uint8_t *glyph = font_glyph(utf8_c1(cp));
        if (!glyph)
            glyph = font_glyph('?');
        for (int col = 0; col < FONT_WIDTH; col++)
            for (int row = 0; row < FONT_HEIGHT; row++)
                if (glyph[col] >> row & 1)
                    gfx_fill(x + col * scale, y + row * scale, scale, scale, color);
        x += CHAR_WIDTH * scale;
    }
}

/* ---- Micro text: 3x5, upper case ---- */

/* ' '..'_', a bit per pixel from 0x4000, row by row */
static const uint16_t micro_font[64] = {
    0x0000, 0x2482, 0x5a00, 0x5f7d, 0x3c9e, 0x52a5, 0x2aab, 0x2400,  /*  !"#$%&' */
    0x1491, 0x4494, 0x0aa8, 0x05d0, 0x0014, 0x01c0, 0x0002, 0x12a4,  /* ()*+,-./ */
    0x7b6f, 0x2c97, 0x62a7, 0x628e, 0x5bc9, 0x798e, 0x39ef, 0x7292,  /* 01234567 */
    0x7bef, 0x7bce, 0x0410, 0x0414, 0x1511, 0x0e38, 0x4454, 0x6282,  /* 89:;<=>? */
    0x2be3, 0x2bed, 0x6bae, 0x3923, 0x6b6e, 0x79a7, 0x79a4, 0x396b,  /* @ABCDEFG */
    0x5bed, 0x7497, 0x126a, 0x5bad, 0x4927, 0x5fed, 0x6b6d, 0x2b6a,  /* HIJKLMNO */
    0x6ba4, 0x2b7b, 0x6bad, 0x388e, 0x7492, 0x5b6f, 0x5b6a, 0x5bfd,  /* PQRSTUVW */
    0x5aad, 0x5a92, 0x72a7, 0x6926, 0x4889, 0x324b, 0x2a00, 0x0007,  /* XYZ[\]^_ */
};
/* the small a, b, c of the input mode label ("abc") */
static const uint16_t micro_lower[3] = { 0x076b, 0x4d6e, 0x0723 };

/* The micro character that shows cp */
static char micro_fold(uint32_t cp, int keep_case)
{
    if (keep_case && cp >= 'a' && cp <= 'c')
        return (char)cp;
    if (cp >= 'a' && cp <= 'z')
        return (char)(cp - 32);
    if (cp == 0xB7)
        return '-';                     /* the middle dot */
    if (cp >= 0x80)
    {
        cp = (uint8_t)standin_first(utf8_c1(cp));
        if (cp >= 'a' && cp <= 'z')
            return (char)(cp - 32);
    }
    if (cp < 32 || cp > 95)
        return '?';
    return (char)cp;
}

int gfx_micro(int x, int y, const char *text, int max_chars, int color)
{
#if FEATURE_CANVAS_TRACE
    char shown[48];
    int shown_len = 0;
#endif
    int keep_case = (color & MICRO_KEEP_CASE) != 0;
    uint32_t cp;
    color &= 1;
    for (int count = 0; max_chars < 0 || count < max_chars; count++)
    {
        cp = utf8_get(&text);
        if (!cp)
            break;
        char ch = micro_fold(cp, keep_case);
        uint16_t bits;
        if (ch >= 'a')
            bits = micro_lower[ch - 'a'];
        else
            bits = micro_font[(uint8_t)ch - 32];
        for (int row = 0; row < MICRO_HEIGHT; row++)
            for (int col = 0; col < MICRO_WIDTH; col++)
                if (bits & (0x4000 >> (row * 3 + col)))
                    gfx_plot(x + col, y + row, color);
#if FEATURE_CANVAS_TRACE
        if (shown_len < (int)sizeof(shown) - 1)
            shown[shown_len++] = ch;
#endif
        x += MICRO_ADVANCE;
    }
#if FEATURE_CANVAS_TRACE
    shown[shown_len] = '\0';
    TRACE(draw_micro, x - shown_len * MICRO_ADVANCE, y, shown, color);
#endif
    return x;
}

int gfx_micro_width(const char *text)
{
    int count = utf8_count(text, -1);
    return count ? count * MICRO_ADVANCE - 1 : 0;
}

/* ---- WBMP (WAE Media Types: 4 Wireless Bitmap Format) ---- */

/* A multi-byte integer, or -1 */
static int wbmp_uint(const uint8_t **at, const uint8_t *end)
{
    int val = 0;
    while (*at < end)
    {
        uint8_t byte = *(*at)++;
        if (val > UINT16_MAX)
            return -1;
        val = val << 7 | (byte & 0x7F);
        if (!(byte & 0x80))         /* the last byte */
            return val;
    }
    return -1;
}

/* Type 0's header: its pixels (the rows that are there), or NULL */
static const uint8_t *wbmp_header(const uint8_t *data, int len, int *width, int *height)
{
    const uint8_t *at = data;
    const uint8_t *end = data + len;
    if (wbmp_uint(&at, end) != 0 || at >= end)
        return NULL;
    at++;                               /* FixHeaderField */
    int w = wbmp_uint(&at, end);
    int h = wbmp_uint(&at, end);
    if (w <= 0 || h <= 0 || w > 0x7FFF || h > 0x7FFF)
        return NULL;
    int rows = (int)((end - at) / ((w + 7) / 8));
    if (h > rows)
        h = rows;
    if (h <= 0)
        return NULL;
    *width = w;
    *height = h;
    return at;
}

int gfx_wbmp_size(const uint8_t *data, int len, int *width, int *height)
{
    return wbmp_header(data, len, width, height) != NULL;
}

/* The source pixel a scaled one shows: the ends kept, the rest by
 * the centre of the cell */
static int wbmp_source(int dst, int dst_len, int src_len)
{
    if (dst_len == src_len || dst == 0)
        return dst;
    if (dst == dst_len - 1)
        return src_len - 1;
    return (int)((2 * (int64_t)dst + 1) * src_len / (2 * (int64_t)dst_len));
}

int gfx_wbmp(int x, int y, const uint8_t *data, int len, int dst_w, int dst_h)
{
    int src_w, src_h;
    const uint8_t *pixels = wbmp_header(data, len, &src_w, &src_h);
    if (!pixels)
        return 0;
    int stride = (src_w + 7) / 8;
    int rows = (int)((data + len - pixels) / stride);
    if (dst_w <= 0)
        dst_w = src_w;
    if (dst_h <= 0)
        dst_h = src_h;
    for (int dy = 0; dy < dst_h; dy++)
    {
        int sy = wbmp_source(dy, dst_h, src_h);
        if (sy >= rows)
            break;
        const uint8_t *row = pixels + sy * stride;
        for (int dx = 0; dx < dst_w; dx++)
        {
            int sx = wbmp_source(dx, dst_w, src_w);
            if (!(row[sx >> 3] >> (7 - (sx & 7)) & 1))
                gfx_plot(x + dx, y + dy, 1);    /* 0 is black */
        }
    }
    return 1;
}
