/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAPFile — start-screen bookmarks kept in a file (ESP32 / ESP8266)
 *
 * A separate header so the filesystem library links in only for sketches
 * that use it.  Include it in one source file:
 *
 *   #include <LittleFS.h>
 *   #include <MicroWAPFile.h>
 *   ...
 *   LittleFS.begin(true);
 *   cfg.bookmark_source = wapBookmarkFile(LittleFS, "/bookmarks.txt");
 *
 * The file holds one bookmark per line, "URL title" (title optional);
 * blank lines and lines starting with '#' are skipped.  Options -> Add
 * bookmark appends a line; Delete bookmark writes every other line to
 * PATH.tmp and renames it over the file, and a read adopts a PATH.tmp
 * that a power cut left between those two steps.
 */
#ifndef MICROWAP_FILE_HPP
#define MICROWAP_FILE_HPP

#include <FS.h>
#include "MicroWAP.h"

extern "C" {
#include "wap_config.h"
}

namespace wap_bm_file {
#define WAP_BM_LINE (WAP_MAX_URL + 64)
#define TMP_PATH_LEN 64             /* the list's path + ".tmp" */

    static fs::FS     *g_fs;
    static const char *g_path;

    static void tmpPath(char *out, size_t cap)
    {
        snprintf(out, cap, "%s.tmp", g_path);
    }

    static fs::File openRead()
    {
        if (!g_fs->exists(g_path))
        {
            char tmp[TMP_PATH_LEN];
            tmpPath(tmp, sizeof(tmp));
            if (g_fs->exists(tmp))
                g_fs->rename(tmp, g_path);
        }
        return g_fs->open(g_path, "r");
    }

/* One whole line (cut to cap); false at end of file */
    static bool readLine(fs::File &f, char *buf, int cap)
    {
        int n = 0, c = -1;
        while ((c = f.read()) >= 0 && c != '\n')
            if (n < cap - 1)
                buf[n++] = (char)c;
        buf[n] = '\0';
        return n > 0 || c >= 0;
    }

    static int count(void *)
    {
        fs::File f = openRead();
        if (!f)
            return 0;
        char line[WAP_BM_LINE], u[8], t[8];
        int n = 0;
        while (readLine(f, line, sizeof(line)))
            n += wap_bookmark_parse_line(line, u, sizeof(u), t, sizeof(t));
        f.close();
        return n;
    }

    static int get(int i, char *url, int url_cap, char *title, int title_cap,
                   void *)
    {
        fs::File f = openRead();
        if (!f)
            return -1;
        char line[WAP_BM_LINE];
        int k = 0, rc = -1;
        while (readLine(f, line, sizeof(line)))
        {
            if (!wap_bookmark_parse_line(line, url, url_cap, title, title_cap))
                continue;
            if (k++ == i)
            {
                rc = 0;
                break;
            }
        }
        f.close();
        return rc;
    }

    static int add(const char *url, const char *title, void *)
    {
        char line[WAP_BM_LINE];
        int n = wap_bookmark_format_line(line, sizeof(line), url, title);
        if (n < 0)
            return -1;
        fs::File f = g_fs->open(g_path, "a");
        if (!f)
            return -1;
        bool ok = f.write((const uint8_t *)line, (size_t)n) == (size_t)n;
        f.close();
        return ok ? 0 : -1;
    }

/* Copy every line except the i-th entry (comments stay) */
    static int remove(int i, void *)
    {
        char tmp[TMP_PATH_LEN];
        tmpPath(tmp, sizeof(tmp));
        fs::File in = openRead();
        if (!in)
            return -1;
        fs::File out = g_fs->open(tmp, "w");
        if (!out)
        {
            in.close();
            return -1;
        }
        char line[WAP_BM_LINE], u[8], t[8];
        int k = 0;
        bool found = false, ok = true;
        while (readLine(in, line, sizeof(line)))
        {
            if (wap_bookmark_parse_line(line, u, sizeof(u), t, sizeof(t)) &&
                k++ == i)
            {
                found = true;
                continue;
            }
            size_t len = strlen(line);
            ok = ok && out.write((const uint8_t *)line, len) == len &&
                 out.write((uint8_t)'\n') == 1;
        }
        in.close();
        out.close();
        if (!found || !ok)
        {
            g_fs->remove(tmp);
            return -1;
        }
        g_fs->remove(g_path);
        return g_fs->rename(tmp, g_path) ? 0 : -1;
    }

    static const wap_bookmarks_t hooks = { count, get, add, remove, nullptr };
} /* namespace wap_bm_file */

/* Bookmarks in `path` on `fs`, for MicroWAP::Config::bookmark_source.
 * `path` must stay valid (a literal). */
static inline const wap_bookmarks_t *wapBookmarkFile(fs::FS &fs,
                                                     const char *path)
{
    wap_bm_file::g_fs   = &fs;
    wap_bm_file::g_path = path;
    return &wap_bm_file::hooks;
}

#endif /* MICROWAP_FILE_HPP */
