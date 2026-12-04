/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - The start screen's places: recent pages and bookmarks
 *
 * Recent pages, newest first, are "title\0url\0" pairs in one pool; the
 * host keeps them as one blob ("R", version 1, the count, the pairs),
 * saved a little after the list last changed.  Bookmarks are the host's
 * (hooks), or a fixed list it gave.
 */
#include <stdio.h>
#include <string.h>
#include "browser/state.h"
#include "host.h"
#include "text/utf8.h"
#include "wap.h"

/* text[0..len) (len < 0: all) into out, whole characters */
static void copy_text(char *out, int cap, const char *text, int len)
{
    if (len < 0)
        len = (int)strlen(text);
    int fit = utf8_fit(text, len < cap - 1 ? len : cap - 1);
    memcpy(out, text, (size_t)fit);
    out[fit] = '\0';
}

#if WAP_RECENT_MAX > 0
#define TITLE_MAX 24
#define BLOB_HEAD 3
#define SAVE_MS   2000                  /* a burst of loads: one write */

static struct {
    char     blob[BLOB_HEAD + WAP_RECENT_POOL];
    uint16_t used;
    uint8_t  count, dirty;
    uint32_t changed_at;
} recent;

#define POOL (recent.blob + BLOB_HEAD)

static const char *entry(int idx)
{
    const char *at = POOL;
    for (; idx > 0; idx--)
    {
        at += strlen(at) + 1;
        at += strlen(at) + 1;
    }
    return at;
}

int recent_count(void)
{
    return recent.count;
}

const char *recent_title(int idx)
{
    return entry(idx);
}

const char *recent_url(int idx)
{
    const char *title = entry(idx);
    return title + strlen(title) + 1;
}

int recent_dirty(void)
{
    return recent.dirty;
}

WAP_NOINLINE
static void changed(void)
{
    recent.dirty = 1;
    recent.changed_at = wap_millis();
}

static void drop(int idx)
{
    char *title = (char *)entry(idx);
    char *url = title + strlen(title) + 1;
    char *end = url + strlen(url) + 1;
    memmove(title, end, (size_t)(POOL + recent.used - end));
    recent.used = (uint16_t)(recent.used - (end - title));
    recent.count--;
}

void recent_note(const char *url, const char *title)
{
    if (!url || !url[0])
        return;
    if (!title)
        title = "";
    int title_len = utf8_fit(title, TITLE_MAX);
    int url_len = (int)strlen(url);
    int need = title_len + 1 + url_len + 1;
    if (need > WAP_RECENT_POOL)
        return;
    if (recent.count && !strcmp(recent_url(0), url))
    {
        const char *first = recent_title(0);
        if ((int)strlen(first) == title_len && !strncmp(first, title, (size_t)title_len))
            return;                     /* already the newest */
    }
    for (int idx = 0; idx < recent.count; idx++)
    {
        if (!strcmp(recent_url(idx), url))
        {
            drop(idx);
            break;
        }
    }
    while (recent.count && (recent.count >= WAP_RECENT_MAX ||
                            recent.used + need > WAP_RECENT_POOL))
        drop(recent.count - 1);
    memmove(POOL + need, POOL, recent.used);
    memcpy(POOL, title, (size_t)title_len);
    POOL[title_len] = '\0';
    memcpy(POOL + title_len + 1, url, (size_t)url_len + 1);
    recent.used = (uint16_t)(recent.used + need);
    recent.count++;
    changed();
}

void recent_remove(int idx)
{
    if (idx < 0 || idx >= recent.count)
        return;
    drop(idx);
    changed();
}

void recent_load(void)
{
    recent.used = 0;
    recent.count = 0;
    recent.dirty = 0;
    int len = host_store_load("recent", recent.blob, (int)sizeof(recent.blob));
    if (len < BLOB_HEAD || len > (int)sizeof(recent.blob) || recent.blob[0] != 'R' ||
        recent.blob[1] != 1)
        return;
    int stored = (uint8_t)recent.blob[2];
    int used = len - BLOB_HEAD;
    int at = 0, count = 0;
    while (count < stored && count < WAP_RECENT_MAX)
    {
        int end = at, nuls = 0;
        while (end < used && nuls < 2)
            nuls += POOL[end++] == '\0';
        if (nuls < 2)
            break;
        at = end;
        count++;
    }
    recent.used = (uint16_t)at;
    recent.count = (uint8_t)count;
}

void recent_flush(void)
{
    if (!recent.dirty || (uint32_t)(wap_millis() - recent.changed_at) < SAVE_MS)
        return;
    recent.dirty = 0;
    recent.blob[0] = 'R';
    recent.blob[1] = 1;
    recent.blob[2] = (char)recent.count;
    host_store_save("recent", recent.blob, BLOB_HEAD + recent.used);
}
#endif /* WAP_RECENT_MAX > 0 */

/* ---- Bookmarks ---- */

#if FEATURE_BOOKMARKS
/* The host's hooks, else the fixed list it gave */
static const wap_bookmark_t *fixed_list;
static int                   fixed_count;

void places_set_list(const wap_bookmark_t *list, int count)
{
    fixed_list = list;
    fixed_count = list ? count : 0;
}

int bookmarks_count(void)
{
    if (!host_bm_hooked())
        return fixed_count;
    int count = host_bm_count();
    return count < 0 ? 0 : count;
}

int bookmarks_get(int idx, char *url, int url_cap, char *title, int title_cap)
{
    url[0] = '\0';
    title[0] = '\0';
    if (host_bm_hooked())
        return host_bm_get(idx, url, url_cap, title, title_cap);
    if (idx < 0 || idx >= fixed_count)
        return -1;
    const wap_bookmark_t *mark = &fixed_list[idx];
    snprintf(url, (size_t)url_cap, "%s", mark->url ? mark->url : "");
    copy_text(title, title_cap, mark->title ? mark->title : "", -1);
    return 0;
}

int bookmarks_writable(void)
{
    return host_bm_writable();
}

int bookmarks_add(const char *url, const char *title)
{
    if (!bookmarks_writable())
        return -1;
    return host_bm_add(url, title ? title : "");
}

int bookmarks_remove(int idx)
{
    if (!bookmarks_writable())
        return -1;
    return host_bm_remove(idx);
}
#endif

/* ---- Bookmark files: "url title" a line ---- */

static int is_blank(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

int wap_bookmark_parse_line(const char *line, char *url, int url_cap, char *title,
                            int title_cap)
{
    const char *at = line;
    while (*at == ' ' || *at == '\t')
        at++;
    if (!*at || *at == '#' || is_blank(*at))
        return 0;
    const char *start = at;
    while (*at && !is_blank(*at))
        at++;
    int url_len = (int)(at - start);
    while (*at == ' ' || *at == '\t')
        at++;
    const char *end = at + strlen(at);
    while (end > at && is_blank(end[-1]))
        end--;
    snprintf(url, (size_t)url_cap, "%.*s", url_len, start);
    copy_text(title, title_cap, at, (int)(end - at));
    return 1;
}

int wap_bookmark_format_line(char *out, int cap, const char *url, const char *title)
{
    int len = 0;
    if (!url || !url[0] || cap < 2)
        return -1;
    for (; *url && !is_blank(*url) && len < cap - 1; url++)
        out[len++] = *url;
    if (title && title[0] && len < cap - 1)
    {
        out[len++] = ' ';
        for (; *title && len < cap - 1; title++)
            out[len++] = is_blank(*title) ? ' ' : *title;
    }
    if (len >= cap - 1)
        return -1;
    out[len++] = '\n';
    out[len] = '\0';
    return len;
}
