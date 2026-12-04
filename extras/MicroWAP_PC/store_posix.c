/*
 * MicroWAP Browser — simulator persistence (stdio)
 *
 * Store: each key in DIR/<key>.bin, replaced atomically (write a .tmp,
 * rename).  Bookmarks: a text file of "URL title" lines (wap.h), read a
 * line at a time; add appends a line, delete rewrites the file through
 * PATH.tmp, which a later read adopts if the rename never happened.
 */
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <string.h>
#include "wap.h"
#include "store_posix.h"

/* rename() over an existing file: Windows' fails, so MoveFileEx there */
static int replace_file(const char *from, const char *to)
{
#ifdef _WIN32
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING))
        return 0;
    return -1;
#else
    return rename(from, to);
#endif
}

/* ================================================================
 *  Store
 * ================================================================ */
static char g_dir[512];

static void key_path(char *out, int cap, const char *key, const char *ext)
{
    snprintf(out, (size_t)cap, "%s/%s%s", g_dir, key, ext);
}

static int st_load(const char *key, void *buf, int cap, void *user)
{
    (void)user;
    char path[600];
    key_path(path, sizeof(path), key, ".bin");
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    int n = (int)fread(buf, 1, (size_t)cap, f);
    fclose(f);
    return n;
}

static int st_save(const char *key, const void *buf, int len, void *user)
{
    (void)user;
    char path[600], tmp[610];
    key_path(path, sizeof(path), key, ".bin");
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    int ok = fwrite(buf, 1, (size_t)len, f) == (size_t)len;
    ok = (fclose(f) == 0) && ok;
    return (ok && replace_file(tmp, path) == 0) ? 0 : -1;
}

void store_posix_set_dir(const char *dir)
{
    snprintf(g_dir, sizeof(g_dir), "%s", dir ? dir : "");
}

/* ================================================================
 *  Bookmarks file
 * ================================================================ */
static char g_bm_path[512];

#define BM_LINE 640

/* One whole line (cut to cap); 0 at end of file */
static int read_line(FILE *f, char *buf, int cap)
{
    int n = 0, c;
    while ((c = fgetc(f)) != EOF && c != '\n')
        if (n < cap - 1)
            buf[n++] = (char)c;
    buf[n] = '\0';
    return n > 0 || c != EOF;
}

static FILE *bm_open_read(void)
{
    FILE *f = fopen(g_bm_path, "r");
    if (!f)
    {
        char tmp[520];
        snprintf(tmp, sizeof(tmp), "%s.tmp", g_bm_path);
        if (replace_file(tmp, g_bm_path) == 0)    /* a delete cut short */
            f = fopen(g_bm_path, "r");
    }
    return f;
}

static int bm_count(void *user)
{
    (void)user;
    FILE *f = bm_open_read();
    if (!f)
        return 0;
    char line[BM_LINE], u[8], t[8];
    int n = 0;
    while (read_line(f, line, sizeof(line)))
        n += wap_bookmark_parse_line(line, u, sizeof(u), t, sizeof(t));
    fclose(f);
    return n;
}

static int bm_get(int i, char *url, int url_cap, char *title, int title_cap,
                  void *user)
{
    (void)user;
    FILE *f = bm_open_read();
    if (!f)
        return -1;
    char line[BM_LINE];
    int k = 0, rc = -1;
    while (read_line(f, line, sizeof(line)))
    {
        if (!wap_bookmark_parse_line(line, url, url_cap, title, title_cap))
            continue;
        if (k++ == i)
        {
            rc = 0;
            break;
        }
    }
    fclose(f);
    return rc;
}

static int bm_add(const char *url, const char *title, void *user)
{
    (void)user;
    char line[BM_LINE];
    int n = wap_bookmark_format_line(line, sizeof(line), url, title);
    if (n < 0)
        return -1;
    FILE *f = fopen(g_bm_path, "a");
    if (!f)
        return -1;
    int ok = fwrite(line, 1, (size_t)n, f) == (size_t)n;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}

/* Copy every line except the i-th entry (comments stay) */
static int bm_remove(int i, void *user)
{
    (void)user;
    char tmp[520];
    snprintf(tmp, sizeof(tmp), "%s.tmp", g_bm_path);
    FILE *in = bm_open_read();
    if (!in)
        return -1;
    FILE *out = fopen(tmp, "w");
    if (!out)
    {
        fclose(in);
        return -1;
    }
    char line[BM_LINE], u[8], t[8];
    int k = 0, found = 0;
    while (read_line(in, line, sizeof(line)))
    {
        if (wap_bookmark_parse_line(line, u, sizeof(u), t, sizeof(t)) &&
            k++ == i)
        {
            found = 1;
            continue;
        }
        fprintf(out, "%s\n", line);
    }
    fclose(in);
    if (fclose(out) != 0 || !found)
    {
        remove(tmp);
        return -1;
    }
    remove(g_bm_path);
    return replace_file(tmp, g_bm_path) == 0 ? 0 : -1;
}

void store_posix_set_bookmarks(const char *path)
{
    snprintf(g_bm_path, sizeof(g_bm_path), "%s", path ? path : "");
}

/* The host's hooks for what is set: the store's, the bookmark file's */
void store_posix_hooks(wap_host_t *host)
{
    host->load = g_dir[0] ? st_load : NULL;
    host->save = g_dir[0] ? st_save : NULL;
    host->bookmark_count = g_bm_path[0] ? bm_count : NULL;
    host->bookmark_get = g_bm_path[0] ? bm_get : NULL;
    host->bookmark_add = g_bm_path[0] ? bm_add : NULL;
    host->bookmark_remove = g_bm_path[0] ? bm_remove : NULL;
}
