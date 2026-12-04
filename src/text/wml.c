/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - WML text decks
 *
 * One pass over the deck, no recursion: the builder (dom.c) keeps the
 * open elements.  Real-world decks are read the way their authors meant:
 * a bare '&' is literal, any end tag closes the element open, element
 * and attribute names are matched in lower case.
 */
#include <string.h>
#include "text/dom.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "wap_scratch.h"

#define NAME_MAX_LEN 32             /* element and attribute names */
#define ENTITY_MAX_LEN 11           /* "&name;" names, "#x10FFFF" */

/* The deck being read */
static struct {
    const char *src;
    int         len;
    int         pos;
    uint8_t     cs;
} rd;

static int at_end(void)
{
    return rd.pos >= rd.len;
}

static char peek(void)
{
    if (at_end())
        return '\0';
    return rd.src[rd.pos];
}

static int starts(const char *text)
{
    int len = (int)strlen(text);
    return rd.len - rd.pos >= len && !memcmp(rd.src + rd.pos, text, (size_t)len);
}

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static int is_alpha(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static void skip_space(void)
{
    while (!at_end() && is_space(peek()))
        rd.pos++;
}

/* Past the next `end`, or to the end of the deck */
static void skip_past(const char *end)
{
    while (!at_end() && !starts(end))
        rd.pos++;
    if (!at_end())
        rd.pos += (int)strlen(end);
}

/* The character at the read position, in the deck's charset */
static uint32_t read_char(void)
{
    uint32_t cp;
    rd.pos += cs_dec(rd.cs, rd.src + rd.pos, rd.len - rd.pos, &cp);
    return cp;
}

/* "#233", "#xE9" or a name: its code point, '?' when there is none */
static uint32_t reference_cp(const char *name, int len)
{
    if (name[0] != '#')
    {
        uint32_t cp = wml_entity(name, len);
        return cp ? cp : '?';
    }
    int base = 10, pos = 1;
    if (name[1] == 'x' || name[1] == 'X')
    {
        base = 16;
        pos = 2;
    }
    uint32_t cp = 0;
    for (; pos < len; pos++)
    {
        int ch = name[pos] | 0x20;          /* hex digits in lower case */
        int digit = is_digit(name[pos]) ? name[pos] - '0' : ch - 'a' + 10;
        if (digit < 0 || digit >= base)
            return '?';
        cp = cp * (uint32_t)base + (uint32_t)digit;
        if (cp > 0x10FFFF)
            return '?';
    }
    if (cp == 0)
        return '?';
    /* &#150; on a real page means Windows-1252's en dash */
    return utf8_c1(cp);
}

/* WML 1.3: 6.2 Character Entities
 *
 * At '&': a reference ends in ';' within ENTITY_MAX_LEN characters,
 * else the '&' is literal (real-world query strings) */
static uint32_t read_reference(void)
{
    int start = rd.pos + 1, end = start;
    while (end < rd.len && end - start < ENTITY_MAX_LEN)
    {
        char ch = rd.src[end];
        int first_hash = end == start && ch == '#';
        if (!first_hash && !is_alpha(ch) && !is_digit(ch))
            break;
        end++;
    }
    if (end == start || end >= rd.len || rd.src[end] != ';')
    {
        rd.pos++;
        return '&';
    }
#if !FEATURE_HTML_ENTITIES
    /* a name this build does not know is shown as written */
    if (rd.src[start] != '#' && !wml_entity(rd.src + start, end - start))
    {
        rd.pos++;
        return '&';
    }
#endif
    rd.pos = end + 1;
    return reference_cp(rd.src + start, end - start);
}

/* A name ([A-Za-z_:][A-Za-z0-9._:-]*) in lower case into out; its length */
static int read_name(char *out)
{
    int len = 0;
    while (!at_end())
    {
        char ch = peek();
        int name_char = is_alpha(ch) || ch == '_' || ch == ':' ||
                        (len > 0 && (is_digit(ch) || ch == '-' || ch == '.'));
        if (!name_char)
            break;
        if (len < NAME_MAX_LEN - 1)
            out[len++] = (char)(ch | (is_alpha(ch) ? 0x20 : 0));
        rd.pos++;
    }
    out[len] = '\0';
    return len;
}

/* A quoted attribute value, references and characters decoded, into the
 * run buffer (cut at WML_ATTR_MAX - 1 bytes, read to its end); its length */
static int read_value(char quote)
{
    char *val = wap_scratch.parse.run;
    int len = 0;
    while (!at_end() && peek() != quote)
    {
        uint32_t cp;
        if (peek() == '&')
            cp = read_reference();
        else
            cp = read_char();
        len += utf8_put(val, len, WML_ATTR_MAX - 1, cp);
    }
    val[len] = '\0';
    if (!at_end())
        rd.pos++;                   /* the closing quote */
    return len;
}

/* An unquoted value (HTML habit): skipped */
static void skip_unquoted(void)
{
    while (!at_end() && !is_space(peek()) && peek() != '>' && !starts("/>"))
        rd.pos++;
}

/* The attributes of a start tag, up to its '>' or "/>" */
static void read_attributes(void)
{
    char name[NAME_MAX_LEN];
    for (;;)
    {
        skip_space();
        char ch = peek();
        if (ch == '>' || ch == '/' || ch == '\0')
            return;
        int name_len = read_name(name);
        if (name_len == 0)
        {
            rd.pos++;               /* not a name: step over it */
            continue;
        }
        skip_space();
        if (peek() != '=')
            continue;               /* a name without a value */
        rd.pos++;
        skip_space();
        char quote = peek();
        if (quote != '"' && quote != '\'')
        {
            skip_unquoted();
            continue;
        }
        rd.pos++;
        int len = read_value(quote);
        uint8_t attr = dom_attribute_by_name(name, name_len);
        if (attr != AT_NONE)
            dom_attribute(attr, wap_scratch.parse.run, len);
    }
}

/* Does a name start right after the '<' at the read position? */
static int name_follows(void)
{
    if (rd.len - rd.pos < 2)
        return 0;
    char ch = rd.src[rd.pos + 1];
    return is_alpha(ch) || ch == '_' || ch == ':';
}

/* At "<name": the element, its attributes, and for "/>" its end */
static void start_tag(void)
{
    char name[NAME_MAX_LEN];
    rd.pos++;
    int len = read_name(name);
    uint8_t type = dom_element_by_name(name, len);
    dom_text_end(type);
    dom_open(type);
    read_attributes();
    if (starts("/>"))
    {
        rd.pos += 2;
        dom_close();
    }
    else if (peek() == '>')
    {
        rd.pos++;
    }
}

/* At "</": it ends the element open, whatever its name */
static void end_tag(void)
{
    dom_text_end(EL_NONE);
    skip_past(">");
    dom_close();
}

/* WML 1.3: 7.7 CDATA Section: its characters, as text */
static void cdata(void)
{
    rd.pos += 9;                    /* "<![CDATA[" */
    while (!at_end() && !starts("]]>"))
        dom_char(read_char());
    skip_past("]]>");
}

/* At '<': a tag, or markup that leaves the text run open
 * WML 1.3:
 *  - 7.4 Comments
 *  - 7.7 CDATA Section
 *  - 7.8 Processing Instructions */
static void markup(void)
{
    if (starts("<!--"))
        skip_past("-->");
    else if (starts("<![CDATA["))
        cdata();
    else if (starts("<?"))
        skip_past("?>");
    else if (starts("<!"))
        skip_past(">");             /* <!DOCTYPE ...> */
    else if (starts("</"))
        end_tag();
    else if (name_follows())
        start_tag();
    else
        dom_char((uint8_t)rd.src[rd.pos++]);    /* a bare '<' in text */
}

/* WML 1.3: 6.1 Reference Processing Model
 *
 * The charset named outside the deck, else its XML declaration's, else
 * the one its bytes suggest */
static uint8_t deck_charset(const char *src, int len)
{
    uint8_t cs = dom_ext_charset();
    if (cs == CS_NONE)
        cs = cs_declared(src, len);
    if (cs == CS_NONE)
        cs = cs_undeclared(src, len);
    return cs;
}

int wml_parse(const char *src, int len)
{
    dom_begin();
    rd.src = src;
    rd.len = len;
    rd.pos = 0;
    rd.cs = deck_charset(src, len);
    dom.charset = rd.cs ? rd.cs : CS_UTF8;
    while (!at_end())
    {
        char ch = peek();
        if (ch == '<')
            markup();
        else if (ch == '&')
            dom_char(read_reference());
        else
            dom_char(read_char());
    }
    dom_text_end(DOM_END_DECK);
    return dom.count > 0 ? 0 : -1;
}
