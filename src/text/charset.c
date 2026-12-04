/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - Character encodings (IANA Character Sets, WML 1.3: 6.1)
 */
#include <string.h>
#include "text/charset.h"
#include "text/utf8.h"
#define WAP_CHARSET_TABLES
#include "text/charset_data.h"

static uint8_t cs_default;

static int to_lower(int ch)
{
    return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
}

static int is_xml_space(int ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

uint8_t cs_by_name(const char *name, int len)
{
    /* compared as lower-case letters and digits */
    char key[16];
    int klen = 0;
    for (int pos = 0; pos < len && name[pos]; pos++)
    {
        int ch = to_lower((uint8_t)name[pos]);
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
        {
            if (klen == (int)sizeof(key) - 1)
                return CS_NONE;
            key[klen++] = (char)ch;
        }
    }
    /* each alias is followed by its id, a byte below '0' */
    for (const char *alias = cs_aliases; *alias; )
    {
        int pos = 0;
        while (alias[pos] >= '0' && pos < klen && alias[pos] == key[pos])
            pos++;
        if (pos == klen && alias[pos] < '0')
            return (uint8_t)alias[pos];
        while (*alias >= '0')
            alias++;
        alias++;
    }
    return CS_NONE;
}

uint8_t cs_by_mib(uint32_t mib)
{
    for (int idx = 0; idx < CS_MIB_COUNT; idx++)
        if (cs_mib_values[idx] == mib)
            return cs_mib_ids[idx];
    return CS_NONE;
}

uint16_t cs_mib(uint8_t cs)
{
    for (int idx = 0; idx < CS_MIB_COUNT; idx++)
        if (cs_mib_ids[idx] == cs)
            return cs_mib_values[idx];
    return CS_MIB_UTF8;
}

int cs_name(uint8_t cs, char *out)
{
    /* the names are in id order from CS_UTF8, which CS_NONE also uses */
    int skip = 0;
    if (cs > CS_NONE && cs < CS_COUNT)
        skip = cs - 1;
    const char *name = cs_preferred;
    for (; skip > 0; skip--)
        name += strlen(name) + 1;
    int len = (int)strlen(name);
    memcpy(out, name, (size_t)len + 1);
    return len;
}

uint8_t cs_from_content_type(const char *type)
{
    /* RFC 2045 parameters: ";" name "=" value, quoted or not */
    for (const char *par = type; par && (par = strchr(par, ';')) != NULL; )
    {
        while (*++par == ' ' || *par == ';')
            ;
        static const char key[] = "charset=";
        int pos = 0;
        while (key[pos] && to_lower((uint8_t)par[pos]) == key[pos])
            pos++;
        if (key[pos])
            continue;
        par += pos;
        const char *stops = "; \t";
        if (*par == '"')
        {
            par++;
            stops = "\"";
        }
        return cs_by_name(par, (int)strcspn(par, stops));
    }
    return CS_NONE;
}

int cs_set_default(const char *name)
{
    uint8_t cs = name ? cs_by_name(name, (int)strlen(name)) : CS_NONE;
    if (name && name[0] && !cs)
        return -1;                      /* not one we know: kept */
    cs_default = cs;
    return 0;
}

/* ---- Reading ---- */

/* XML 1.0 App. F: the first bytes of a document give its width and byte
 * order.  Each row: what it means (width | SIG_BIG | the bytes to drop
 * << 4), how many bytes to compare, the bytes. */
#define SIG_BIG    0x01
#define SIG_WIDTH  0x06
static const uint8_t cs_sig[][6] = {
    { 4 | SIG_BIG | 4 << 4, 4, 0x00, 0x00, 0xFE, 0xFF },
    { 4 | 4 << 4,           4, 0xFF, 0xFE, 0x00, 0x00 },
    { 2 | SIG_BIG | 2 << 4, 2, 0xFE, 0xFF },
    { 2 | 2 << 4,           2, 0xFF, 0xFE },
    { 3 << 4,               3, 0xEF, 0xBB, 0xBF },       /* UTF-8 BOM */
    { 4 | SIG_BIG,          4, 0x00, 0x00, 0x00, '<' },
    { 4,                    4, '<', 0x00, 0x00, 0x00 },
    { 2 | SIG_BIG,          4, 0x00, '<', 0x00, '?' },
    { 2,                    4, '<', 0x00, '?', 0x00 },
};
/* With no signature, the width and order the charset named outside says,
 * CS_UTF16BE..CS_UCS4LE */
static const uint8_t cs_wide[] = { 2 | SIG_BIG, 2, 2 | SIG_BIG, 4 | SIG_BIG, 4 };

/* UTF-16 / UCS-4 in buf[0..len) to UTF-8 in place; a character that
 * would overtake what is still to read is '?'.  Returns the new length. */
static int wide_to_utf8(uint8_t *buf, int len, int width, int big)
{
    int rd = 0, wr = 0;
    while (rd + width <= len)
    {
        uint32_t val = 0;
        for (int pos = 0; pos < width; pos++)
            val |= (uint32_t)buf[rd + pos] << (8 * (big ? width - 1 - pos : pos));
        rd += width;
        if (width == 2 && val >= 0xD800 && val < 0xDC00 && rd + 2 <= len)
        {
            uint32_t low = big ? (uint32_t)buf[rd] << 8 | buf[rd + 1]
                               : (uint32_t)buf[rd + 1] << 8 | buf[rd];
            if (low >= 0xDC00 && low <= 0xDFFF)
            {
                val = 0x10000 + ((val - 0xD800) << 10) + (low - 0xDC00);
                rd += 2;
            }
        }
        int surrogate = val >= 0xD800 && val <= 0xDFFF;
        if (val == 0 || surrogate || val > 0x10FFFF)
            val = '?';
        char seq[4];
        int seq_len = utf8_put(seq, 0, 4, val);
        if (wr + seq_len > rd)
        {
            seq[0] = '?';
            seq_len = 1;
        }
        memcpy(buf + wr, seq, (size_t)seq_len);
        wr += seq_len;
    }
    return wr;
}

/* ISO-2022-JP (RFC 1468): the escapes go, each two-byte or kana
 * character becomes '?'; what is left is ASCII */
static int iso2022jp_strip(uint8_t *buf, int len)
{
    int rd = 0, wr = 0, mode = 0;            /* 0 ASCII, 1 two-byte, 2 kana */
    while (rd < len)
    {
        if (buf[rd] == 0x1B && rd + 2 < len)
        {
            if (buf[rd + 1] == '$' && (buf[rd + 2] == 'B' || buf[rd + 2] == '@'))
                mode = 1;
            else if (buf[rd + 1] == '(')
                mode = buf[rd + 2] == 'I' ? 2 : 0;
            rd += 3;
        }
        else if (mode == 0 || buf[rd] < 0x21 || buf[rd] > 0x7E)
        {
            buf[wr++] = buf[rd++];
        }
        else
        {
            buf[wr++] = '?';
            rd++;
            if (mode == 1 && rd < len)
                rd++;                           /* the second byte */
        }
    }
    return wr;
}

uint8_t cs_prepare(uint8_t *buf, int *len, uint8_t cs)
{
    int size = *len, sig = 0;
    for (unsigned row = 0; !sig && row < WAP_ARRAY_LEN(cs_sig); row++)
        if (size >= cs_sig[row][1] && !memcmp(buf, cs_sig[row] + 2, cs_sig[row][1]))
            sig = cs_sig[row][0];
    if (!sig && cs >= CS_UTF16BE && cs <= CS_UCS4LE)
        sig = cs_wide[cs - CS_UTF16BE];
    if (sig)
    {
        size -= sig >> 4;
        memmove(buf, buf + (sig >> 4), (size_t)size);
        if (sig & SIG_WIDTH)
            size = wide_to_utf8(buf, size, sig & SIG_WIDTH, sig & SIG_BIG);
        *len = size;
        return CS_UTF8;
    }
    if (cs == CS_ISO2022JP)
    {
        *len = iso2022jp_strip(buf, size);
        return CS_UTF8;
    }
    return cs;
}

uint8_t cs_declared(const char *str, int len)
{
    /* <?xml version="1.0" encoding="name"?> */
    const char *end = str + len;
    if (len < 6 || memcmp(str, "<?xml", 5) || !is_xml_space(str[5]))
        return CS_NONE;
    for (const char *at = str + 5; at + 8 < end && !(at[0] == '?' && at[1] == '>'); at++)
    {
        if (memcmp(at, "encoding", 8))
            continue;
        for (at += 8; at < end && is_xml_space(*at); at++)
            ;
        if (at >= end || *at++ != '=')
            return CS_NONE;
        while (at < end && is_xml_space(*at))
            at++;
        if (at >= end || (*at != '"' && *at != '\''))
            return CS_NONE;
        const char *name = ++at;
        while (at < end && *at != name[-1])
            at++;
        return cs_by_name(name, (int)(at - name));
    }
    return CS_NONE;
}

#if FEATURE_CHARSETS
/* Code page tokens (charset_data.h): a head byte, then data */
#define TOK_LIST   0x80        /* 1nnnnnnn: n+1 code points follow */
#define TOK_RUN    0x40        /* 01nnnnnn: n+1 consecutive from the next */
                               /* 00nnnnnn: n+1 as page_ref() reads them */

static uint32_t be16(const uint8_t *at)
{
    return (uint32_t)at[0] << 8 | at[1];
}

/* A byte the table leaves as it is: Windows-1252 for windows-125x
 * pages, else ISO-8859-1 */
static uint32_t page_ref(uint8_t cs, int byte)
{
    if (cs >= CS_CP1250 && cs <= CS_CP1258)
        return utf8_c1((uint32_t)byte);
    return (uint32_t)byte;
}

/* Byte (0x80-0xFF) of single-byte code page cs */
static uint32_t page_cp(uint8_t cs, int byte)
{
    const uint8_t *tok = cs_pages + cs_page_at[cs - CS_FIRST_PAGE];
    int at = 0x80;              /* the first byte the token maps */
    for (;;)
    {
        int head = *tok++;
        int run, data;
        if (head & TOK_LIST)
        {
            run = (head & 0x7F) + 1;
            data = 2 * run;
        }
        else
        {
            run = (head & 0x3F) + 1;
            data = head & TOK_RUN ? 2 : 0;
        }
        if (byte < at + run)
        {
            int nth = byte - at;
            if (head & TOK_LIST)
                return be16(tok + 2 * nth);
            if (head & TOK_RUN)
                return be16(tok) + (uint32_t)nth;
            return page_ref(cs, byte);
        }
        tok += data;
        at += run;
    }
}
#endif

/* Shift_JIS halfwidth katakana: one byte each */
static int is_sjis_kana(uint8_t byte)
{
    return byte >= 0xA1 && byte <= 0xDF;
}

/* Bytes of the CJK character led by in[0], by its encoding's lead bytes:
 * two, but one for Shift_JIS kana, three for EUC-JP's 0x8F (JIS X 0212),
 * four for GB18030 with a digit second */
static int cjk_len(uint8_t cs, const uint8_t *in, int len)
{
    int seq = 2;
    if (cs == CS_SJIS && is_sjis_kana(in[0]))
        seq = 1;
    else if (cs == CS_EUCJP && in[0] == 0x8F)
        seq = 3;
    else if (cs == CS_GB && len >= 2 && in[1] >= '0' && in[1] <= '9')
        seq = 4;
    if (seq > len)
        seq = len;
    return seq;
}

int cs_dec(uint8_t cs, const char *str, int len, uint32_t *cp)
{
    const uint8_t *in = (const uint8_t *)str;
    int seq = 1;
    if (in[0] < 0x80)
    {
        *cp = in[0];
        return 1;
    }
    if (cs == CS_NONE || cs == CS_UTF8)
    {
        seq = utf8_dec(str, len, cp);
    }
    else if (cs >= CS_SJIS && cs <= CS_EUCKR)
    {
        /* no CJK glyphs: '?', but Shift_JIS halfwidth katakana are kept */
        *cp = '?';
        if (cs == CS_SJIS && is_sjis_kana(in[0]))
            *cp = 0xFF61 + in[0] - 0xA1;
        return cjk_len(cs, in, len);
    }
#if FEATURE_CHARSETS
    else if (cs >= CS_FIRST_PAGE)
    {
        *cp = page_cp(cs, in[0]);
        return 1;
    }
#endif
    else
    {
        *cp = in[0];
    }
    *cp = utf8_c1(*cp);
    return seq;
}

uint8_t cs_undeclared(const char *str, int len)
{
    /* UTF-8 when its sequences outnumber the stray bytes */
    int valid = 0, stray = 0;
    for (int pos = 0; pos < len; )
    {
        uint32_t cp;
        int seq = utf8_dec(str + pos, len - pos, &cp);
        if (cp >= 0x80)
        {
            if (seq > 1)
                valid++;
            else
                stray++;
        }
        pos += seq;
    }
    if (!stray || valid > stray)
        return CS_NONE;
    if (cs_default)
        return cs_default;
#if FEATURE_CHARSETS
    /* as single bytes: Cyrillic fills whole words, Latin-1 accents sit one
     * or two to a word; lower case is 0xE0-0xFF in Windows-1251, 0xC0-0xDF
     * in KOI8-R */
    int high = 0, in_runs = 0, run = 0, top = 0, mid = 0;
    for (int pos = 0; pos <= len; pos++)
    {
        uint8_t ch = pos < len ? (uint8_t)str[pos] : 0;
        if (ch >= 0x80)
        {
            high++;
            run++;
            top += ch >= 0xE0;
            mid += ch >= 0xC0 && ch < 0xE0;
            continue;
        }
        if (run >= 3)
            in_runs += run;
        run = 0;
    }
    if (in_runs * 2 > high)
        return top >= mid ? CS_CP1251 : CS_KOI8_R;
#endif
    return CS_LATIN1;
}

/* Is cs one byte per character, ASCII below 0x80? */
static int is_single_byte(uint8_t cs)
{
#if FEATURE_CHARSETS
    if (cs >= CS_FIRST_PAGE)
        return 1;
#endif
    return cs == CS_LATIN1;
}

/* What byte (0x80-0xFF) of single-byte charset cs reads as */
static uint32_t single_byte_cp(uint8_t cs, int byte)
{
#if FEATURE_CHARSETS
    if (cs != CS_LATIN1)
        return page_cp(cs, byte);
#else
    (void)cs;
#endif
    return utf8_c1((uint32_t)byte);
}

int cs_enc(uint8_t cs, uint32_t cp, char *out)
{
    if (cp < 0x80)
    {
        out[0] = (char)cp;
        return 1;
    }
    if (cs >= CS_SJIS && cs <= CS_EUCKR)
        return 0;                       /* CJK: ASCII only */
    if (!is_single_byte(cs))
        return utf8_put(out, 0, 4, cp);
    for (int byte = 0x80; byte < 0x100; byte++)
    {
        if (single_byte_cp(cs, byte) == cp)
        {
            out[0] = (char)byte;
            return 1;
        }
    }
    return 0;
}
