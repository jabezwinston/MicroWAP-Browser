/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - The start screen: "Go to address", the bookmarks, the
 * recent pages; its Options act on the row selected
 */
#include <stdio.h>
#include <string.h>
#include "browser/state.h"
#include "ui/browser.h"
#include "wap_scratch.h"

#if FEATURE_WAP_NETWORK

enum { ROW_GO, ROW_BM_HEAD, ROW_BM, ROW_REC_HEAD, ROW_REC, ROW_NONE };

typedef struct {
    int bookmarks, recent;
} counts_t;

static struct {
    int16_t selected, scroll;
    uint8_t menu_kind;                  /* the row the Options act on */
    uint8_t menu_idx;
} home = { 0, 0, ROW_GO, 0 };

static counts_t counts(void)
{
    counts_t found = { 0, 0 };
#if FEATURE_BOOKMARKS
    found.bookmarks = bookmarks_count();
#endif
#if WAP_RECENT_MAX > 0
    found.recent = recent_count();
#endif
    return found;
}

static int total_rows(counts_t found)
{
    int total = 1;
    if (found.bookmarks)
        total += found.bookmarks + 1;
    if (found.recent)
        total += found.recent + 1;
    return total;
}

/* What row `row` is, *idx its bookmark or recent page */
static int row_kind(counts_t found, int row, int *idx)
{
    *idx = 0;
    if (row == 0)
        return ROW_GO;
    row--;
    if (found.bookmarks)
    {
        if (row == 0)
            return ROW_BM_HEAD;
        if (row <= found.bookmarks)
        {
            *idx = row - 1;
            return ROW_BM;
        }
        row -= found.bookmarks + 1;
    }
    if (found.recent)
    {
        if (row == 0)
            return ROW_REC_HEAD;
        if (row <= found.recent)
        {
            *idx = row - 1;
            return ROW_REC;
        }
    }
    return ROW_NONE;
}

static int is_heading(int kind)
{
    return kind == ROW_BM_HEAD || kind == ROW_REC_HEAD;
}

static int heading_at(counts_t found, int row)
{
    int idx;
    return is_heading(row_kind(found, row, &idx));
}

static void clamp(counts_t found)
{
    int total = total_rows(found);
    if (home.selected >= total)
        home.selected = (int16_t)(total - 1);
    if (home.selected < 0)
        home.selected = 0;
    while (home.selected > 0 && heading_at(found, home.selected))
        home.selected--;
}

void home_reset(void)
{
    home.selected = 0;
    home.scroll = 0;
}

int home_selected(void)
{
    return home.selected;
}

void home_move(int dir)
{
    counts_t found = counts();
    int total = total_rows(found), row = home.selected;
    do
    {
        row += dir;
    }
    while (row > 0 && row < total && heading_at(found, row));
    if (row >= 0 && row < total && !heading_at(found, row))
        home.selected = (int16_t)row;
}

#if FEATURE_BOOKMARKS || WAP_RECENT_MAX > 0
WAP_NOINLINE
static const char *shown_url(const char *url)
{
    return strncmp(url, "http://", 7) ? url : url + 7;
}
#endif

static const char *transport_badge(void)
{
    if (!net_is_active())
        return "OFFLINE";
#if FEATURE_HTTP_CLIENT
    if (net_transport() == WAP_TRANSPORT_DIRECT_HTTP)
        return "HTTP";
#endif
    return "WSP";
}

/* The rows that can be selected, and the selected one's place among them */
static void selectable(counts_t found, int *count, int *place)
{
    *count = 0;
    *place = 0;
    for (int row = 0; row < total_rows(found); row++)
    {
        if (heading_at(found, row))
            continue;
        (*count)++;
        if (row == home.selected)
            *place = *count;
    }
}

static const char *row_label(int kind, int idx)
{
#if FEATURE_BOOKMARKS
    if (kind == ROW_BM)
    {
        static char title[32];
        char *url = wap_scratch.layout.url;
        bookmarks_get(idx, url, WAP_MAX_URL, title, (int)sizeof(title));
        return title[0] ? title : shown_url(url);
    }
#endif
#if WAP_RECENT_MAX > 0
    if (kind == ROW_REC)
    {
        const char *title = recent_title(idx);
        return title[0] ? title : shown_url(recent_url(idx));
    }
#endif
    (void)idx;
    return kind == ROW_GO ? "Go to address" : "";
}

void home_draw(void)
{
    gfx_clear();
    browser_header(WAP_PRODUCT_SHORT, transport_badge());
    counts_t found = counts();
    clamp(found);
    int total = total_rows(found);
    int scroll = home.scroll;
    screen_clamp(&scroll, home.selected, LIST_VISIBLE);
    /* a heading stays in view above its first row */
    if (home.selected > 0 && scroll == home.selected && LIST_VISIBLE > 1 &&
        heading_at(found, home.selected - 1))
        scroll = home.selected - 1;
    home.scroll = (int16_t)scroll;
    for (int line = 0; line < LIST_VISIBLE && home.scroll + line < total; line++)
    {
        int row = home.scroll + line, idx;
        int kind = row_kind(found, row, &idx);
        if (kind == ROW_BM_HEAD)
            browser_list_heading(line, "BOOKMARKS");
        else if (kind == ROW_REC_HEAD)
            browser_list_heading(line, "RECENT");
        else
            browser_list_row(line, row == home.selected, 0, -1, row_label(kind, idx), NULL);
    }
    browser_list_scrollbar(total, home.scroll, LIST_VISIBLE);
    int count, place;
    selectable(found, &count, &place);
    char pos[12];
    const char *center = NULL;
    if (count > 1)
    {
        snprintf(pos, sizeof(pos), "%d/%d", place, count);
        center = pos;
    }
    browser_footer("Options", center, NULL);
}

#if FEATURE_BOOKMARKS || WAP_RECENT_MAX > 0
static void open_place(const char *url)
{
    int status = nav_open(url);
    if (status == 0)
        return;
    browser.mode = MODE_HOME;
    if (status == -2)
    {
        redraw();
        dialog_message("Error", "Not a WML page");
        return;
    }
    nav_report_error();
}
#endif

void home_select(void)
{
    int idx;
    switch (row_kind(counts(), home.selected, &idx))
    {
    case ROW_GO:
        keys_open_address(MODE_HOME);
        break;
#if FEATURE_BOOKMARKS
    case ROW_BM:
    {
        char title[8];
        char *url = wap_scratch.layout.url;
        if (bookmarks_get(idx, url, WAP_MAX_URL, title, (int)sizeof(title)) == 0)
            open_place(url);
        break;
    }
#endif
#if WAP_RECENT_MAX > 0
    case ROW_REC:
        open_place(recent_url(idx));
        break;
#endif
    default:
        break;
    }
}

void home_menu_open(void)
{
    int idx = 0;
    home.menu_kind = (uint8_t)row_kind(counts(), home.selected, &idx);
    home.menu_idx = (uint8_t)idx;
}

int home_menu_has(int item)
{
    switch (item)
    {
#if FEATURE_BOOKMARKS
    case MAIN_ADD_BM:
        return home.menu_kind == ROW_REC && bookmarks_writable();
    case MAIN_DEL_BM:
        return home.menu_kind == ROW_BM && bookmarks_writable();
#endif
#if WAP_RECENT_MAX > 0
    case MAIN_REMOVE:
        return home.menu_kind == ROW_REC;
#endif
    default:
        return 0;
    }
}

#if FEATURE_BOOKMARKS && WAP_RECENT_MAX > 0
/* A recent page as a bookmark (selected; once) */
static void add_bookmark(int rec)
{
    const char *url = recent_url(rec);
    char *have = wap_scratch.layout.url;
    char title[8];
    int count = bookmarks_count(), at = -1;
    for (int idx = 0; idx < count && at < 0; idx++)
        if (bookmarks_get(idx, have, WAP_MAX_URL, title, (int)sizeof(title)) == 0 &&
            !strcmp(have, url))
            at = idx;
    if (at < 0)
    {
        if (bookmarks_add(url, recent_title(rec)) != 0)
        {
            redraw();
            dialog_message("Error", "Can't save bookmark");
            return;
        }
        at = bookmarks_count() - 1;
    }
    home.selected = (int16_t)(2 + at);
}
#endif

void home_menu_do(int item)
{
    browser.mode = MODE_HOME;
    switch (item)
    {
#if FEATURE_BOOKMARKS && WAP_RECENT_MAX > 0
    case MAIN_ADD_BM:
        add_bookmark(home.menu_idx);
        break;
#endif
#if FEATURE_BOOKMARKS
    case MAIN_DEL_BM:
        if (dialog_confirm("Delete this bookmark?", "Delete", "Keep") &&
            bookmarks_remove(home.menu_idx) != 0)
        {
            redraw();
            dialog_message("Error", "Can't delete bookmark");
        }
        break;
#endif
#if WAP_RECENT_MAX > 0
    case MAIN_REMOVE:
        recent_remove(home.menu_idx);
        break;
#endif
    default:
        break;
    }
    clamp(counts());
}

#else /* no network: the title and Options */

void home_draw(void)
{
    gfx_clear();
    browser_header(WAP_PRODUCT_SHORT, NULL);
    browser_footer("Options", NULL, NULL);
}

void home_reset(void)
{
}

void home_move(int dir)
{
    (void)dir;
}

void home_select(void)
{
}

int home_selected(void)
{
    return 0;
}

void home_menu_open(void)
{
}

int home_menu_has(int item)
{
    (void)item;
    return 0;
}

void home_menu_do(int item)
{
    (void)item;
}
#endif
