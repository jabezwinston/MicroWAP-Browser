/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - UTF-8 (RFC 3629)
 */
#include <string.h>
#include "text/utf8.h"

/* Bytes of the sequence a lead byte starts */
static int seq_len_of_lead(uint32_t lead)
{
    if (lead >= 0xF0)
        return 4;
    if (lead >= 0xE0)
        return 3;
    if (lead >= 0xC0)
        return 2;
    return 1;
}

/* Bytes of the sequence that encodes cp */
static int seq_len_of_cp(uint32_t cp)
{
    if (cp < 0x80)
        return 1;
    if (cp < 0x800)
        return 2;
    if (cp < 0x10000)
        return 3;
    return 4;
}

int utf8_dec(const char *str, int len, uint32_t *cp)
{
    const uint8_t *in = (const uint8_t *)str;
    uint32_t lead = in[0];
    int seq = seq_len_of_lead(lead);
    /* the smallest value a sequence of each length may encode */
    static const uint32_t least[] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (seq > 1 && seq <= len)
    {
        uint32_t val = lead & (0x3F >> (seq - 1));
        int pos;
        for (pos = 1; pos < seq && (in[pos] & 0xC0) == 0x80; pos++)
            val = (val << 6) | (in[pos] & 0x3F);
        int whole = pos == seq;
        int shortest = val >= least[seq];
        int scalar = val <= 0x10FFFF && (val < 0xD800 || val > 0xDFFF);
        if (whole && shortest && scalar)
        {
            *cp = val;
            return seq;
        }
    }
    *cp = lead;
    return 1;
}

uint32_t utf8_get(const char **str)
{
    uint32_t cp = 0;
    int len = 0;
    while (len < 4 && (*str)[len])      /* never past the NUL */
        len++;
    if (len)
        *str += utf8_dec(*str, len, &cp);
    return cp;
}

int utf8_put(char *buf, int pos, int cap, uint32_t cp)
{
    int len = seq_len_of_cp(cp);
    if (pos + len > cap)
        return 0;
    if (len == 1)
    {
        buf[pos] = (char)cp;
        return 1;
    }
    for (int at = len - 1; at > 0; at--)
    {
        buf[pos + at] = (char)(0x80 | (cp & 0x3F));
        cp >>= 6;
    }
    static const uint8_t lead_bits[] = { 0, 0, 0xC0, 0xE0, 0xF0 };
    buf[pos] = (char)(lead_bits[len] | cp);
    return len;
}

int utf8_count(const char *str, int len)
{
    int count = 0;
    uint32_t cp;
    if (len < 0)
        len = (int)strlen(str);
    for (int pos = 0; pos < len; count++)
        pos += utf8_dec(str + pos, len - pos, &cp);
    return count;
}

int utf8_offset(const char *str, int nth)
{
    int pos = 0, len = (int)strlen(str);
    uint32_t cp;
    while (nth-- > 0 && pos < len)
        pos += utf8_dec(str + pos, len - pos, &cp);
    return pos;
}

int utf8_prev(const char *str, int pos)
{
    /* the start of the last whole character before pos */
    int at = 0, last = 0;
    uint32_t cp;
    while (at < pos)
    {
        last = at;
        at += utf8_dec(str + at, pos - at, &cp);
    }
    return last;
}

int utf8_fit(const char *str, int max)
{
    int pos = 0, len = (int)strlen(str);
    uint32_t cp;
    while (pos < len)
    {
        int seq = utf8_dec(str + pos, len - pos, &cp);
        if (pos + seq > max)
            break;
        pos += seq;
    }
    return pos;
}

int utf8_trim(const char *str, int len)
{
    /* back over continuation bytes to the last lead byte */
    int lead = len;
    while (lead > 0 && len - lead < 4 && ((uint8_t)str[lead - 1] & 0xC0) == 0x80)
        lead--;
    if (lead == 0)
        return len;
    lead--;
    if ((uint8_t)str[lead] < 0xC0)
        return len;                     /* ends in ASCII or a stray byte */
    uint32_t cp;
    int tail = len - lead;              /* the lead byte and what follows */
    if (utf8_dec(str + lead, tail, &cp) == tail)
        return len;                     /* a whole sequence */
    return lead;
}

uint32_t utf8_c1(uint32_t cp)
{
    /* Windows-1252 0x80-0x9F; 0 where it leaves the byte undefined */
    static const uint16_t c1[32] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
        0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
    };
    if (cp >= 0x80 && cp < 0xA0 && c1[cp - 0x80])
        return c1[cp - 0x80];
    return cp;
}
