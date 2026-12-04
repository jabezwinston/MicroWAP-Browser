/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 22-Oct-2026
 *
 * MicroWAP Browser - The browser around a page
 */
#include <string.h>
#include "host.h"
#include "net/net.h"
#include "text/utf8.h"
#include "ui/browser.h"
#include "wap.h"

#define BADGE_PAD    6
#define SOFT_KEY_GAP 3
#define ROW_X        3
#define ROW_NUMBER_W 7
#define ROW_GAP      3
#define ROW_PAD_R    2
#define ROW_TEXT_DY  1
#define ROW_MICRO_DY 2
#define THUMB_MIN    5

void browser_text_fit(int x, int y, const char *text, int max_cols, uint8_t style)
{
    if (max_cols <= 0)
        return;
    if (gfx_count_cells(text) <= max_cols)
    {
        gfx_text(x, y, text, style);
        return;
    }
    gfx_text_cells(x, y, text, max_cols - 1, style);
    int end_x = x + (max_cols - 1) * CHAR_WIDTH;
    gfx_char(end_x, y, ' ', style);
    gfx_icon(end_x, y, ICON_ELL, (style & STYLE_INVERT) ? 0 : 1);
}

/* ---- The signal icon (wap_set_net_status) ---- */

#define NET_W       7
#define NET_BARS    4
#define NET_LEVEL   0x07                /* the level + 1, 0 hidden */
#define NET_CHANGED 0x80

static uint8_t net_state;

void wap_set_net_status(int level)
{
    int stored = level + 1;
    if (level < 0)
        stored = 0;
    if (level > NET_BARS)
        stored = NET_BARS + 1;
    if ((net_state & NET_LEVEL) != stored)
        net_state = (uint8_t)(stored | NET_CHANGED);
}

int wap_net_status(void)
{
    return (net_state & NET_LEVEL) - 1;
}

int browser_net_changed(void)
{
    int changed = net_state & NET_CHANGED;
    net_state &= NET_LEVEL;
    return changed;
}

/* The room the icon takes in the title bar */
static int net_shift(void)
{
    return (net_state & NET_LEVEL) ? NET_W + 2 : 0;
}

/* Bars of 2, 3, 5, 7 px for the level (offline: a cross over 1 px bars) */
static void net_draw(void)
{
    int level = (net_state & NET_LEVEL) - 1;
    if (level < 0)
        return;
    gfx_fill(BAR_INSET, 1, NET_W, ICON_H, 1);
    for (int bar = 0; bar < NET_BARS; bar++)
    {
        int h = 1;
        if (bar < level)
            h = bar ? 2 * bar + 1 : 2;
        gfx_fill(BAR_INSET + 2 * bar, 1 + ICON_H - h, 1, h, 0);
    }
    if (level > 0)
        return;
    for (int step = 0; step < 3; step++)
    {
        gfx_fill(BAR_INSET + step, 1 + step, 1, 1, 0);
        gfx_fill(BAR_INSET + 2 - step, 1 + step, 1, 1, 0);
    }
}

/* ---- The bars ---- */

void browser_header(const char *title, const char *badge)
{
    int badge_w = 0;
    if (badge && badge[0])
        badge_w = gfx_micro_width(badge) + BADGE_PAD;
    int shift = net_shift();
    gfx_fill(0, 0, SCREEN_WIDTH, BAR_H, 1);
    net_draw();
    int cols = (SCREEN_WIDTH - BAR_INSET - 1 - badge_w - shift) / CHAR_WIDTH;
    browser_text_fit(BAR_INSET + shift, 1, title ? title : "", cols, STYLE_INVERT);
    if (badge_w)
        gfx_micro(SCREEN_WIDTH - BAR_INSET - gfx_micro_width(badge),
                  (BAR_H - MICRO_HEIGHT) / 2, badge, -1, 0);
}

#if WAP_SECURE_FETCH
#define LOCK_W 5

void browser_header_lock(void)
{
    int x = SCREEN_WIDTH - BAR_INSET - LOCK_W;
    gfx_fill(x - 1, 0, LOCK_W + 3, BAR_H, 1);
    gfx_icon(x, 1, ICON_LOCK, 0);
}
#endif

/* The footer's free middle, between the soft keys (the spinner's) */
static int16_t slot_left = 1, slot_right = SCREEN_WIDTH - 1;

/* At most half the line, from the left or the right */
static int soft_key_chars(const char *label)
{
    int count = utf8_count(label, -1);
    int half = (SCREEN_WIDTH / 2 - 2) / MICRO_ADVANCE;
    return count < half ? count : half;
}

static void footer_center(const char *center, int left, int right)
{
    int count = utf8_count(center, -1);
    int room = (right - left + 1) / MICRO_ADVANCE;
    if (count > room)
        count = room;
    if (count <= 0)
        return;
    int width = count * MICRO_ADVANCE - 1;
    int x = (SCREEN_WIDTH - width) / 2;
    if (x < left)
        x = left;
    if (x + width > right)
        x = right - width;
    gfx_micro(x, FOOTER_Y, center, count, 1 | MICRO_KEEP_CASE);
}

void browser_footer(const char *left, const char *center, const char *right)
{
    int left_end = 1, right_start = SCREEN_WIDTH - 1;
    gfx_fill(0, FOOTER_Y - 1, SCREEN_WIDTH, MICRO_HEIGHT + 1, 0);
    if (left && left[0])
        left_end = gfx_micro(1, FOOTER_Y, left, soft_key_chars(left), 1) + SOFT_KEY_GAP;
    if (right && right[0])
    {
        int count = soft_key_chars(right);
        right_start = SCREEN_WIDTH - 1 - (count * MICRO_ADVANCE - 1);
        gfx_micro(right_start, FOOTER_Y, right, count, 1);
        right_start -= SOFT_KEY_GAP + 1;
    }
    slot_left = (int16_t)left_end;
    slot_right = (int16_t)right_start;
    if (center && center[0])
        footer_center(center, left_end, right_start);
}

/* A dotted track, the thumb solid */
void browser_scrollbar(int top, int bottom, int content_h, int view_h, int scroll)
{
    if (content_h <= view_h || bottom <= top)
        return;
    int x = SCREEN_WIDTH - SCROLLBAR_W;
    int h = bottom - top + 1;
    gfx_fill(x, top, SCROLLBAR_W, h, 0);
    for (int y = top; y <= bottom; y += 2)
        gfx_plot(SCREEN_WIDTH - 1, y, 1);
    int thumb = h * view_h / content_h;
    if (thumb < THUMB_MIN)
        thumb = THUMB_MIN;
    if (thumb > h)
        thumb = h;
    int max_scroll = content_h - view_h;
    if (scroll > max_scroll)
        scroll = max_scroll;
    if (scroll < 0)
        scroll = 0;
    gfx_fill(x, top + (h - thumb) * scroll / max_scroll, SCROLLBAR_W, thumb, 1);
}

/* ---- Lists ---- */

void browser_list_row(int row, int selected, int number, int icon, const char *label,
                      const char *value)
{
    int y = VIEW_TOP + row * LIST_ROW_H;
    int right = SCREEN_WIDTH - 1 - SCROLLBAR_W;
    uint8_t style = selected ? STYLE_INVERT : STYLE_NORMAL;
    int ink = !selected;
    int x = ROW_X;
    if (selected)
        gfx_fill(0, y, right, LIST_ROW_H, 1);
    if (number > 0)
    {
        char digit[2] = { (char)('0' + number % 10), '\0' };
        gfx_micro(x, y + ROW_MICRO_DY, digit, 1, ink);
        x += ROW_NUMBER_W;
    }
    if (icon >= 0)
    {
        gfx_icon(x, y + ROW_TEXT_DY, icon, ink);
        x += gfx_icon_width(icon) + ROW_GAP;
    }
    int value_w = value ? gfx_text_width(value) : 0;
    int avail = right - ROW_PAD_R - x;
    if (value_w)
        avail -= value_w + CHAR_WIDTH;
    browser_text_fit(x, y + ROW_TEXT_DY, label ? label : "", avail / CHAR_WIDTH, style);
    if (value_w)
        gfx_text(right - ROW_PAD_R - value_w, y + ROW_TEXT_DY, value, style);
    if (selected)
        gfx_round(0, y, right, LIST_ROW_H);
}

void browser_list_heading(int row, const char *label)
{
    int y = VIEW_TOP + row * LIST_ROW_H;
    int x = gfx_micro(ROW_X, y + ROW_MICRO_DY, label ? label : "", 20, 1) + ROW_GAP;
    for (; x < SCREEN_WIDTH - ROW_X - SCROLLBAR_W; x += 2)
        gfx_plot(x, y + ROW_MICRO_DY + MICRO_HEIGHT / 2, 1);
}

void browser_list_scrollbar(int total, int first, int visible)
{
    if (total <= visible)
        return;
    browser_scrollbar(VIEW_TOP, VIEW_TOP + visible * LIST_ROW_H - 1, total * LIST_ROW_H,
                      visible * LIST_ROW_H, first * LIST_ROW_H);
}

void wap_browser_rows(int *header_h, int *footer_y)
{
    if (header_h)
        *header_h = BAR_H;
    if (footer_y)
        *footer_y = FOOTER_Y;
}

/* ---- Loading ---- */

#define LOAD_STEP_MS 350                /* the dots of "Loading..." */
#define SPIN_STEP_MS 100
#define SPIN_STEPS   12
#define SPIN_CELL    5
#define SPIN_ARC     4

/* The spinner's ring in a 5x5 cell: x << 4 | y */
static const uint8_t spin_ring[SPIN_STEPS] = {
    0x10, 0x20, 0x30, 0x41, 0x42, 0x43, 0x34, 0x24, 0x14, 0x03, 0x02, 0x01
};

static struct {
    const char *url;
    uint32_t    begun, step_at;
    uint8_t     shown, dirty, step, over_page, polling;
} load;

static const char *load_address(void)
{
    const char *url = load.url ? load.url : "";
    return strncmp(url, "http://", 7) ? url : url + 7;
}

static void spin_draw(void)
{
    if (slot_right - slot_left < SPIN_CELL - 1)
        return;
    int x = (SCREEN_WIDTH - SPIN_CELL) / 2;
    if (x < slot_left)
        x = slot_left;
    if (x + SPIN_CELL - 1 > slot_right)
        x = slot_right - (SPIN_CELL - 1);
    gfx_fill(slot_left, FOOTER_Y - 1, slot_right - slot_left + 1, MICRO_HEIGHT + 1, 0);
    for (int arc = 0; arc < SPIN_ARC; arc++)
    {
        uint8_t dot = spin_ring[(load.step + SPIN_STEPS - arc) % SPIN_STEPS];
        gfx_plot(x + (dot >> 4), FOOTER_Y + (dot & 15), 1);
    }
}

static void draw_over_page(void)
{
    browser_header(load_address(), NULL);
    browser_footer(NULL, NULL, "Cancel");
    spin_draw();
    load.dirty = 1;
    host_show(1);
}

/* The address's rows on the loading screen */
static int address_rows(void)
{
    int rows = (VIEW_H - FIELD_BELOW) / CHAR_HEIGHT;
    if (rows < 1)
        return 1;
    return rows > FIELD_ROWS_MAX ? FIELD_ROWS_MAX : rows;
}

static void draw_status(const char *text, int dots)
{
    char line[16];
    int len = (int)strlen(text);
    memcpy(line, text, (size_t)len + 1);
    memcpy(line + len, "...", (size_t)dots);
    line[len + dots] = '\0';
    int y = VIEW_TOP + address_rows() * CHAR_HEIGHT + TICK_H + 1;
    gfx_fill(0, y - 1, SCREEN_WIDTH, ICON_H, 0);
    gfx_icon(FIELD_X, y - 1, ICON_HOUR, 1);
    gfx_micro(STATUS_TEXT_X, y, line, -1, 1);
    host_show(1);
}

/* The address in a field, wrapped, cut on its last row */
static void draw_screen(void)
{
    int rows = address_rows();
    const char *url = load_address();
    gfx_clear();
    browser_header("Loading", NULL);
    for (int row = 0; row < rows && *url; row++)
    {
        int y = VIEW_TOP + row * CHAR_HEIGHT;
        if (row == rows - 1)
        {
            browser_text_fit(FIELD_X, y, url, FIELD_COLS, STYLE_NORMAL);
            break;
        }
        for (int col = 0; col < FIELD_COLS && *url; col++)
            gfx_char(FIELD_X + col * CHAR_WIDTH, y, utf8_get(&url), STYLE_NORMAL);
    }
    int line_y = VIEW_TOP + rows * CHAR_HEIGHT;
    gfx_hline(0, line_y, SCREEN_WIDTH);
    gfx_fill(0, line_y - (TICK_H - 1), 1, TICK_H, 1);
    gfx_fill(SCREEN_WIDTH - 1, line_y - (TICK_H - 1), 1, TICK_H, 1);
    browser_footer(NULL, NULL, "Cancel");
    load.dirty = 1;
    draw_status("Loading", load.step);
}

void loading_begin(const char *url, int over_page)
{
    wap_loading_set(1);
    load.url = url;
    load.over_page = (uint8_t)(over_page != 0);
    load.shown = 0;
    load.begun = wap_millis();
}

void loading_end(void)
{
    wap_loading_set(0);
}

void loading_cancel(void)
{
    if (!wap_loading_active() || wap_loading_cancelled())
        return;
    wap_loading_cancel();
    if (load.shown && !load.over_page)
        draw_status("CANCELLING", 0);
}

int loading_dirty(void)
{
    return load.dirty;
}

void loading_clean(void)
{
    load.dirty = 0;
}

void loading_wipe(void)
{
    if (!load.dirty)
        return;
    if (load.over_page)
        browser_footer(NULL, NULL, NULL);
    else
        gfx_clear();
    load.dirty = 0;
}

int loading_poll(void)
{
    if (!load.polling)
    {
        load.polling = 1;               /* the host's poll may draw */
        host_poll();
        load.polling = 0;
    }
    return wap_loading_cancelled();
}

/* The first frame once the fetch is older than the delay */
static void loading_show(uint32_t now)
{
    load.shown = 1;
    load.step_at = now;
    if (load.over_page)
    {
        load.step = 0;
        draw_over_page();
        return;
    }
    load.step = 1;
    draw_screen();
}

void wap_loading_tick(void)
{
    if (!wap_loading_active() || load.polling)
        return;
    loading_poll();
    if (wap_loading_cancelled())
        return;
    uint32_t now = wap_millis();
    if (!load.shown)
    {
        if ((uint32_t)(now - load.begun) >= WAP_LOADING_DELAY_MS)
            loading_show(now);
        return;
    }
    uint32_t step_ms = load.over_page ? SPIN_STEP_MS : LOAD_STEP_MS;
    if ((uint32_t)(now - load.step_at) < step_ms)
        return;
    load.step_at = now;
    if (load.over_page)
    {
        load.step = (uint8_t)((load.step + 1) % SPIN_STEPS);
        spin_draw();
        host_show(1);
        return;
    }
    load.step = (uint8_t)(load.step % 3 + 1);
    draw_status("Loading", load.step);
}
