/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 03-Jul-2026
 *
 * MicroWAP Browser - URLs (RFC 2396, RFC 3986) and variable references
 */
#include <string.h>
#include "text/url.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "wap_config.h"

static uint8_t out_cs;              /* the charset of text sent back */

void url_set_charset(uint8_t cs)
{
    out_cs = cs;
}

static int is_alpha(uint8_t ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

static int is_digit(uint8_t ch)
{
    return ch >= '0' && ch <= '9';
}

static int is_alnum(uint8_t ch)
{
    return is_alpha(ch) || is_digit(ch);
}

static int to_lower(int ch)
{
    if (ch >= 'A' && ch <= 'Z')
        return ch + 32;
    return ch;
}

static int hex_value(char ch)
{
    if (is_digit((uint8_t)ch))
        return ch - '0';
    int lower = to_lower((uint8_t)ch);
    if (lower >= 'a' && lower <= 'f')
        return lower - 'a' + 10;
    return -1;
}

int url_pct_byte(const char *str)
{
    if (str[0] != '%')
        return -1;
    int high = hex_value(str[1]);
    if (high < 0)
        return -1;
    int low = hex_value(str[2]);
    if (low < 0)
        return -1;
    return high << 4 | low;
}

int ascii_case_equal(const char *str_a, const char *str_b, int len)
{
    for (int pos = 0; pos < len; pos++)
        if (to_lower((uint8_t)str_a[pos]) != to_lower((uint8_t)str_b[pos]))
            return 0;
    return 1;
}

/* out[0..len) and then str, cut at cap - 1 bytes; the new length */
static int append(char *out, int len, int cap, const char *str, int str_len)
{
    if (str_len > cap - 1 - len)
        str_len = cap - 1 - len;
    if (str_len > 0)
    {
        memmove(out + len, str, (size_t)str_len);
        len += str_len;
    }
    out[len] = '\0';
    return len;
}

/* out = head[0..head_len) + tail, cut at cap - 1 bytes */
static void join(char *out, int cap, const char *head, int head_len, const char *tail)
{
    int len = append(out, 0, cap, head, head_len);
    append(out, len, cap, tail, (int)strlen(tail));
}

/* ---- Escaping ---- */

/* The next character of str as bytes of the outgoing charset (bytes: 4);
 * their count.  A character the charset lacks is '?'. */
static int next_out_char(const char **str, char *bytes)
{
    uint8_t ch = (uint8_t)**str;
    if (ch < 0x80)
    {
        (*str)++;
        bytes[0] = (char)ch;
        return 1;
    }
    int count = cs_enc(out_cs, utf8_get(str), bytes);
    if (count == 0)
    {
        bytes[0] = '?';
        count = 1;
    }
    return count;
}

static int put_pct(char *out, int len, uint8_t byte, const char *hex)
{
    out[len++] = '%';
    out[len++] = hex[byte >> 4];
    out[len++] = hex[byte & 0x0F];
    return len;
}

/* str with every byte outside letters, digits and `keep` as %xx; `form`:
 * upper-case hex and space as '+' */
static int pct_encode(const char *str, char *out, int cap, const char *keep, int form)
{
    const char *hex = "0123456789abcdef";
    if (form)
        hex = "0123456789ABCDEF";
    int len = 0;
    while (*str && len < cap - 1)
    {
        char bytes[4];
        int count = next_out_char(&str, bytes);
        uint8_t first = (uint8_t)bytes[0];
        if (count == 1 && (is_alnum(first) || strchr(keep, first)))
        {
            out[len++] = (char)first;
            continue;
        }
        if (count == 1 && form && first == ' ')
        {
            out[len++] = '+';
            continue;
        }
        if (len + 3 * count > cap - 1)
            break;
        for (int idx = 0; idx < count; idx++)
            len = put_pct(out, len, (uint8_t)bytes[idx], hex);
    }
    out[len] = '\0';
    return len;
}

int url_escape(const char *str, char *out, int cap)
{
    return pct_encode(str, out, cap, "-_.!~*'()", 0);
}

int url_form_encode(const char *str, char *out, int cap)
{
    return pct_encode(str, out, cap, "-_.~", 1);
}

int url_to_uri(const char *str, char *out, int cap)
{
    int len = 0;
    for (; *str && len < cap - 1; str++)
    {
        uint8_t ch = (uint8_t)*str;
        if (ch > 0x20 && ch < 0x7F)
        {
            out[len++] = (char)ch;
            continue;
        }
        if (len + 3 > cap - 1)
            break;
        len = put_pct(out, len, ch, "0123456789ABCDEF");
    }
    out[len] = '\0';
    return len;
}

/* The byte at *str (a %XX or a plain one), advancing past it */
static char next_byte(const char **str)
{
    int byte = url_pct_byte(*str);
    if (byte < 0)
        return *(*str)++;
    *str += 3;
    return (char)byte;
}

/* Is out[0..len) valid UTF-8 (no stray high byte)? */
static int is_utf8(const char *out, int len)
{
    for (int pos = 0; pos < len; )
    {
        uint32_t cp;
        int seq = utf8_dec(out + pos, len - pos, &cp);
        if (seq == 1 && cp >= 0x80)
            return 0;
        pos += seq;
    }
    return 1;
}

int url_unescape(const char *str, char *out, int cap)
{
    const char *src = str;
    int len = 0;
    while (*src && len < cap - 1)
        out[len++] = next_byte(&src);
    out[len] = '\0';
    if (is_utf8(out, len))
        return len;
    /* bytes of the outgoing charset: each read as one character, which
     * can make the text longer */
    len = 0;
    for (src = str; *src; )
    {
        char byte = next_byte(&src);
        uint32_t cp;
        cs_dec(out_cs, &byte, 1, &cp);
        if (cp == 0)
            cp = '?';
        int count = utf8_put(out, len, cap - 1, utf8_c1(cp));
        if (count == 0)
            break;
        len += count;
    }
    out[len] = '\0';
    return len;
}

/* ---- References ---- */

int url_scheme_len(const char *str)
{
    if (!is_alpha((uint8_t)str[0]))
        return 0;
    int len = 1;
    while (is_alnum((uint8_t)str[len]) || str[len] == '+' || str[len] == '-' ||
           str[len] == '.')
        len++;
    if (str[len] != ':')
        return 0;
    return len + 1;
}

void url_remove_dots(char *path)
{
    /* the input moves to the output a segment at a time (RFC 3986: 5.2.4) */
    char *end = path + strcspn(path, "?#");
    char *rd = path, *wr = path;
    while (rd < end)
    {
        long left = (long)(end - rd);
        if (left >= 3 && !strncmp(rd, "../", 3))
        {
            rd += 3;                                    /* A */
        }
        else if (left >= 2 && !strncmp(rd, "./", 2))
        {
            rd += 2;                                    /* A */
        }
        else if (left >= 3 && !strncmp(rd, "/./", 3))
        {
            rd += 2;                                    /* B: "/./x" -> "/x" */
        }
        else if (left == 2 && !strncmp(rd, "/.", 2))
        {
            *wr++ = '/';                                /* B: "/." -> "/" */
            rd = end;
        }
        else if (left >= 3 && !strncmp(rd, "/..", 3) && (left == 3 || rd[3] == '/'))
        {
            while (wr > path && *--wr != '/')
                ;                                       /* C: drop a segment */
            if (left == 3)
            {
                *wr++ = '/';
                rd = end;
            }
            else
            {
                rd += 3;
            }
        }
        else if (left == 1 && rd[0] == '.')
        {
            rd = end;                                   /* D */
        }
        else if (left == 2 && !strncmp(rd, "..", 2))
        {
            rd = end;                                   /* D */
        }
        else
        {
            if (*rd == '/')                             /* E: one segment */
                *wr++ = *rd++;
            while (rd < end && *rd != '/')
                *wr++ = *rd++;
        }
    }
    memmove(wr, end, strlen(end) + 1);
}

/* A base without an authority (a local file): ref joins its directory */
static void resolve_local(const char *base, const char *ref, char *out, int cap)
{
    const char *slash = strrchr(base, '/');
    int dir = 0;
    if (slash && ref[0] != '/')
        dir = (int)(slash - base) + 1;
    join(out, cap, base, dir, ref);
}

void url_resolve(const char *base, const char *ref, char *out, int cap)
{
    if (cap <= 0)
        return;
    if (url_scheme_len(ref))
    {
        join(out, cap, ref, 0, ref);                    /* absolute */
        return;
    }
    int scheme = url_scheme_len(base);
    if (!scheme || base[scheme] != '/' || base[scheme + 1] != '/')
    {
        resolve_local(base, ref, out, cap);
        return;
    }
    const char *auth = base + scheme + 2;
    const char *path = auth + strcspn(auth, "/?#");     /* past the authority */
    const char *query = path + strcspn(path, "?#");     /* past the path */
    const char *frag = query + strcspn(query, "#");     /* past the query */
    int origin = (int)(path - base);                    /* "scheme://host" */
    int fix = origin;                                   /* where dots go */
    if (ref[0] == '/' && ref[1] == '/')
    {
        join(out, cap, base, scheme, ref);              /* network path */
        fix = scheme + 2;
        fix += (int)strcspn(out + fix, "/?#");
    }
    else if (ref[0] == '/')
    {
        join(out, cap, base, origin, ref);              /* absolute path */
    }
    else if (ref[0] == '\0' || ref[0] == '#')
    {
        join(out, cap, base, (int)(frag - base), ref);  /* same document */
        return;
    }
    else if (ref[0] == '?')
    {
        join(out, cap, base, (int)(query - base), ref); /* same path */
        return;
    }
    else
    {
        /* merge (RFC 3986: 5.2.3): the base's directory, "/" without one */
        const char *dir = query;
        while (dir > path && dir[-1] != '/')
            dir--;
        if (dir == path)
        {
            int len = append(out, 0, cap, base, origin);
            len = append(out, len, cap, "/", 1);
            append(out, len, cap, ref, (int)strlen(ref));
        }
        else
        {
            join(out, cap, base, (int)(dir - base), ref);
        }
    }
    if (fix < (int)strlen(out))
        url_remove_dots(out + fix);
}

/* The length of "scheme://authority" at url, -1 without one */
static int origin_len(const char *url)
{
    const char *sep = strstr(url, "://");
    if (!sep)
        return -1;
    return (int)(sep + 3 + strcspn(sep + 3, "/?#") - url);
}

/* Could tail be read as having a scheme (a ':' before any '/' or '?')? */
static int looks_absolute(const char *tail)
{
    return strcspn(tail, ":") < strcspn(tail, "/?");
}

const char *url_relative(const char *ref, const char *base, char *out, int cap)
{
    int origin = origin_len(ref);
    if (origin < 0 || origin != origin_len(base))
        return ref;
    if (strncmp(ref, base, (size_t)origin) || ref[origin] != '/')
        return ref;
    /* the last '/' both paths share */
    int pos = origin, dir = origin;
    while (ref[pos] && ref[pos] == base[pos] && ref[pos] != '?')
    {
        if (ref[pos] == '/')
            dir = pos;
        pos++;
    }
    /* the directories of base below it */
    int ups = 0;
    const char *at = base + dir;
    if (*at == '/')
        at++;
    for (; *at && *at != '?' && *at != '#'; at++)
        ups += *at == '/';
    const char *tail = ref + dir + 1;
    const char *path = ref + origin;
    if (!ups && (!tail[0] || looks_absolute(tail)))
        return path;
    if (3 * ups + (int)strlen(tail) >= (int)strlen(path))
        return path;                    /* no shorter than the path */
    int len = 0;
    out[0] = '\0';
    for (; ups > 0; ups--)
        len = append(out, len, cap, "../", 3);
    append(out, len, cap, tail, (int)strlen(tail));
    return out;
}

/* ---- Variables ---- */

int wml_var_name_ok(const char *name)
{
    if (!name[0] || is_digit((uint8_t)name[0]))
        return 0;
    for (const char *at = name; *at; at++)
        if (!is_alnum((uint8_t)*at) && *at != '_')
            return 0;
    return 1;
}

/* WML 1.3: 10.3.1 Variable Substitution
 *
 * The conversion conv[0..len) names: "noesc", "escape", "unesc", in any
 * case, or the start of one (the deprecated "e", "E", "N", "u" ...);
 * another leaves the context's */
static int conversion(const char *conv, int len, int conv_default)
{
    static const char words[] = "noesc\0" "escape\0" "unesc\0";
    const char *word = words;
    for (int kind = 0; kind < 3; kind++)
    {
        int pos = 0;
        while (pos < len && word[pos] && to_lower((uint8_t)conv[pos]) == word[pos])
            pos++;
        if (len > 0 && pos == len)
            return kind;
        word += strlen(word) + 1;
    }
    return conv_default;
}

/* At a '$' reference (after the '$'): its name into name, its
 * conversion; *at moves past it */
static int read_reference(const char **at, char *name, int conv_default)
{
    const char *src = *at;
    int paren = *src == '(';
    if (paren)
        src++;
    int len = 0;
    while (*src && len < MAX_VAR_NAME - 1)
    {
        if (paren && (*src == ')' || *src == ':'))
            break;
        if (!paren && !is_alnum((uint8_t)*src) && *src != '_')
            break;
        name[len++] = *src++;
    }
    name[len] = '\0';
    int conv = conv_default;
    if (paren && *src == ':')
    {
        src++;
        int conv_len = (int)strcspn(src, ")");
        conv = conversion(src, conv_len, conv_default);
        src += conv_len;
    }
    if (paren && *src == ')')
        src++;
    *at = src;
    return conv;
}

int wml_subst(const char *in, char *out, int cap, int default_conv, wml_var_fn get)
{
    const char *src = in ? in : "";
    int len = 0;
    while (*src && len < cap - 1)
    {
        if (*src != '$')
        {
            out[len++] = *src++;
            continue;
        }
        src++;
        if (*src == '$')
        {
            out[len++] = '$';                   /* "$$" is a '$' */
            src++;
            continue;
        }
        char name[MAX_VAR_NAME];
        int conv = read_reference(&src, name, default_conv);
        const char *val = get ? get(name) : NULL;
        if (!val)
            continue;
        if (conv == CONV_ESCAPE)
            len += url_escape(val, out + len, cap - len);
        else if (conv == CONV_UNESC)
            len += url_unescape(val, out + len, cap - len);
        else
            len = append(out, len, cap, val, (int)strlen(val));
    }
    if (len >= cap - 1)
        len = utf8_trim(out, len);              /* cut: whole characters */
    out[len] = '\0';
    return len;
}
