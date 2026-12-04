/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - WBXML decks
 *
 * WBXML 1.3 with the WML 1.3 tokens (chapter 14), into the same DOM a
 * text deck makes (WBXML 1.3: 6.4): the builder in dom.c sees the same
 * elements, attributes and characters either way.  One pass, no
 * recursion.
 */
#include <string.h>
#include "text/dom.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "wap_scratch.h"
#define WAP_WML_TABLES
#include "text/wml_data.h"

/* WBXML 1.3: 5.8.4 Global Tokens */
enum {
    WB_SWITCH_PAGE = 0x00,
    WB_END         = 0x01,
    WB_ENTITY      = 0x02,
    WB_STR_I       = 0x03,
    WB_LITERAL     = 0x04,
    WB_EXT_I_0     = 0x40,          /* .. 0x42 */
    WB_PI          = 0x43,
    WB_LITERAL_C   = 0x44,
    WB_EXT_T_0     = 0x80,          /* .. 0x82 */
    WB_STR_T       = 0x83,
    WB_LITERAL_A   = 0x84,
    WB_EXT_0       = 0xC0,          /* .. 0xC2 */
    WB_OPAQUE      = 0xC3,
    WB_LITERAL_AC  = 0xC4,
};
#define WB_HAS_ATTRS   0x80         /* tag bits (WBXML 1.3: 5.8.2) */
#define WB_HAS_CONTENT 0x40

/* The document being read */
static struct {
    const uint8_t *src;
    int            len;
    int            pos;
    const char    *table;           /* the string table */
    int            table_len;
    uint8_t        cs;
    uint8_t        tag_page;        /* each state has its own code page */
    uint8_t        attr_page;
} wb;

/* Where an extension's or string's characters go */
enum {
    TO_TEXT,                        /* the text run */
    TO_ATTR,                        /* the attribute value being read */
    TO_NOWHERE                      /* a processing instruction's: dropped */
};
typedef struct {
    int target;
    int len;                        /* bytes in the attribute value */
} sink_t;

static int at_end(void)
{
    return wb.pos >= wb.len;
}

static uint8_t next_byte(void)
{
    if (at_end())
        return 0;
    return wb.src[wb.pos++];
}

/* WBXML 1.3: 5.1 Multi-byte Integers (a value cut by the end is 0) */
static uint32_t read_mb(void)
{
    uint32_t val = 0;
    for (int count = 0; count < 5 && !at_end(); count++)
    {
        uint8_t byte = wb.src[wb.pos++];
        val = (val << 7) | (byte & 0x7F);
        if (!(byte & 0x80))
            return val;
    }
    wb.pos = wb.len;
    return 0;
}

/* The NUL-terminated string at offset `at` of the string table, or NULL
 * (an offset past it, or no NUL before its end) */
static const char *table_string(uint32_t at)
{
    if (at >= (uint32_t)wb.table_len)
        return NULL;
    const char *str = wb.table + at;
    if (!memchr(str, '\0', (size_t)wb.table_len - at))
        return NULL;
    return str;
}

/* An inline string: its start, the read position past its NUL */
static const char *inline_string(int *len)
{
    const char *str = (const char *)wb.src + wb.pos;
    int left = wb.len - wb.pos;
    const char *nul = memchr(str, '\0', (size_t)left);
    *len = nul ? (int)(nul - str) : left;
    wb.pos += *len + (nul ? 1 : 0);
    return str;
}

/* ---- Characters ---- */

static void put_cp(sink_t *sink, uint32_t cp)
{
    if (sink->target == TO_TEXT)
    {
        dom_char(cp);
    }
    else if (sink->target == TO_ATTR)
    {
        char *val = wap_scratch.parse.run;
        sink->len += utf8_put(val, sink->len, WML_ATTR_MAX - 1, cp);
    }
}

/* A character of a string or entity: a '$' is literal, "$$" in the DOM
 * (WML 1.3: 10.3.1), as variables come as extension tokens */
static void put_char(sink_t *sink, uint32_t cp)
{
    put_cp(sink, cp);
    if (cp == '$')
        put_cp(sink, '$');
}

static void put_ascii(sink_t *sink, const char *str)
{
    while (*str)
        put_cp(sink, (uint8_t)*str++);
}

/* str[0..len), in the document's charset */
static void put_string(sink_t *sink, const char *str, int len)
{
    for (int pos = 0; pos < len; )
    {
        uint32_t cp;
        pos += cs_dec(wb.cs, str + pos, len - pos, &cp);
        put_char(sink, cp);
    }
}

/* WML 1.3: 14.1.1 Global Extension Tokens
 *
 * A variable reference: EXT_x_0 escaped, EXT_x_1 unescaped, EXT_x_2 as
 * it is: written out as $(name:conversion); in an attribute value the
 * last is noesc, since a URL attribute's default is escape */
static void put_variable(sink_t *sink, int kind, const char *name, int len)
{
    static const char *const content_conv[] = { ":escape)", ":unesc)", ")" };
    static const char *const attr_conv[] = { ":escape)", ":unesc)", ":noesc)" };
    put_ascii(sink, "$(");
    for (int pos = 0; pos < len; pos++)
        put_cp(sink, (uint8_t)name[pos]);
    if (sink->target == TO_ATTR)
        put_ascii(sink, attr_conv[kind]);
    else
        put_ascii(sink, content_conv[kind]);
}

/* A global token that carries characters (strings, entities,
 * extensions) or nothing (OPAQUE, EXT_n): handled into sink.  0: it is
 * not one of those. */
static int global_chars(uint8_t tok, sink_t *sink)
{
    if (tok == WB_STR_I)
    {
        int len;
        const char *str = inline_string(&len);
        put_string(sink, str, len);
    }
    else if (tok == WB_STR_T)
    {
        const char *str = table_string(read_mb());
        if (str)
            put_string(sink, str, (int)strlen(str));
    }
    else if (tok == WB_ENTITY)
    {
        put_char(sink, read_mb());
    }
    else if (tok >= WB_EXT_I_0 && tok <= WB_EXT_I_0 + 2)
    {
        int len;
        const char *name = inline_string(&len);
        put_variable(sink, tok - WB_EXT_I_0, name, len);
    }
    else if (tok >= WB_EXT_T_0 && tok <= WB_EXT_T_0 + 2)
    {
        const char *name = table_string(read_mb());
        if (name)
            put_variable(sink, tok - WB_EXT_T_0, name, (int)strlen(name));
    }
    else if (tok == WB_OPAQUE)
    {
        uint32_t len = read_mb();
        if (len > (uint32_t)(wb.len - wb.pos))
            len = (uint32_t)(wb.len - wb.pos);      /* stops at the end */
        wb.pos += (int)len;
    }
    else if (tok >= WB_EXT_0 && tok <= WB_EXT_0 + 2)
    {
        /* single-byte extensions carry nothing in WML */
    }
    else
    {
        return 0;
    }
    return 1;
}

/* ---- Attributes ---- */

/* Is tok a global token?  They are 0x00-0x04 of each quarter of the
 * token space (WBXML 1.3: 5.8.4); in the attribute state the rest are
 * ATTRSTART (< 0x80) and ATTRVALUE (>= 0x80) tokens */
static int is_global(uint8_t tok)
{
    return (tok & 0x3F) <= 0x04;
}

/* The attribute value collected so far goes to the element */
static void attr_done(uint8_t attr, sink_t *sink)
{
    if (attr == AT_NONE)
        return;
    wap_scratch.parse.run[sink->len] = '\0';
    dom_attribute(attr, wap_scratch.parse.run, sink->len);
}

/* An ATTRSTART token on attribute page 0: its attribute, its value prefix
 * into the value */
static uint8_t attr_start(uint8_t tok, sink_t *sink)
{
    if (wb.attr_page != 0 || tok < WML_AT_START_FIRST || tok > WML_AT_START_LAST)
        return AT_NONE;
    const uint8_t *row = wml_at_start[tok - WML_AT_START_FIRST];
    if (row[1])
        put_ascii(sink, names_at(wml_values, row[1] - 1));
    return row[0];
}

/* An ATTRVALUE token (WML 1.3: 14.3.4) into the value */
static void attr_value(uint8_t tok, sink_t *sink)
{
    if (wb.attr_page != 0 || tok < WML_VALUE_FIRST || tok > WML_VALUE_LAST)
        return;
    put_ascii(sink, names_at(wml_values, tok - WML_VALUE_FIRST));
}

/* WBXML 1.3: 5.8.3 Attribute Code Space (ATTRSTART and ATTRVALUE)
 *
 * The attribute list of the element just opened, up to its END; with
 * `keep` 0 (a processing instruction) it is read and dropped: text
 * around it is still in the run buffer */
static void read_attributes(int keep)
{
    sink_t sink = { keep ? TO_ATTR : TO_NOWHERE, 0 };
    uint8_t attr = AT_NONE;
    while (!at_end())
    {
        uint8_t tok = next_byte();
        if (tok == WB_END)
            break;
        if (tok == WB_SWITCH_PAGE)
        {
            wb.attr_page = next_byte();
            continue;
        }
        if (tok == WB_LITERAL || (tok < 0x80 && !is_global(tok)))
        {
            /* a new attribute: the last one is complete */
            if (keep)
                attr_done(attr, &sink);
            sink.len = 0;
            if (tok == WB_LITERAL)
            {
                const char *name = table_string(read_mb());
                attr = name ? dom_attribute_by_name(name, (int)strlen(name)) : AT_NONE;
            }
            else
            {
                attr = attr_start(tok, &sink);
            }
            continue;
        }
        if (!global_chars(tok, &sink))
            attr_value(tok, &sink);
    }
    if (keep)
        attr_done(attr, &sink);
}

/* ---- Elements ---- */

/* The element of tag token `tok` (or of a literal name) opens */
static void element(uint8_t tok)
{
    uint8_t type = EL_UNKNOWN;
    uint8_t code = tok & 0x3F;
    if (code == WB_LITERAL)
    {
        const char *name = table_string(read_mb());
        if (name)
            type = dom_element_by_name(name, (int)strlen(name));
    }
    else if (wb.tag_page == 0)
    {
        /* WML 1.3: 14.3.2 Tag Tokens */
        for (uint8_t el = EL_WML; el < EL_TEXT; el++)
            if (wml_el_token[el - EL_WML] == code)
                type = el;
    }
    dom_text_end(type);
    dom_open(type);
    if (tok & WB_HAS_ATTRS)
        read_attributes(1);
    if (!(tok & WB_HAS_CONTENT))
        dom_close();
}

/* WBXML 1.3: 5.8.4.4 Processing Instruction: skipped */
static void processing_instruction(void)
{
    read_attributes(0);
}

/* WBXML 1.3: 5.3 BNF for Document Structure
 *
 * version, public id (a string-table index when 0), charset, string
 * table; 0 when the header is whole */
static int read_header(void)
{
    next_byte();                                 /* version */
    if (read_mb() == 0)
        read_mb();                               /* the public id's index */
    if (at_end())
        return -1;
    uint32_t mib = read_mb();
    if (at_end())
        return -1;
    uint32_t table_len = read_mb();
    if (table_len > (uint32_t)(wb.len - wb.pos))
        return -1;
    wb.table = (const char *)wb.src + wb.pos;
    wb.table_len = (int)table_len;
    wb.pos += (int)table_len;
    /* WBXML 1.3: 5.6 Charset: 0 is unknown, the one named outside */
    if (mib)
        wb.cs = cs_by_mib(mib);
    else
        wb.cs = dom_ext_charset();
    return 0;
}

int wml_parse_wbxml(const uint8_t *src, int len)
{
    dom_begin();
    memset(&wb, 0, sizeof(wb));
    wb.src = src;
    wb.len = len;
    if (read_header() != 0)
        return -1;
    dom.charset = wb.cs ? wb.cs : CS_UTF8;
    sink_t text = { TO_TEXT, 0 };
    while (!at_end())
    {
        uint8_t tok = next_byte();
        if (tok == WB_SWITCH_PAGE)
        {
            wb.tag_page = next_byte();
        }
        else if (tok == WB_END)
        {
            dom_text_end(EL_NONE);
            dom_close();
        }
        else if (tok == WB_PI)
        {
            processing_instruction();
        }
        else if (!global_chars(tok, &text))
        {
            element(tok);
        }
    }
    dom_text_end(DOM_END_DECK);
    return dom.count > 0 ? 0 : -1;
}
