/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - The deck in memory, and the builder the parsers share
 */
#include <string.h>
#include "text/dom.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "wap_scratch.h"
#define WAP_WML_TABLES
#include "text/wml_data.h"

dom_t dom;
wap_scratch_t wap_scratch;

/* The parse in progress */
static struct {
    const char *base;       /* same-site links are kept relative to it */
    uint8_t     charset;    /* named outside the deck, CS_NONE if not */
    uint8_t     depth;      /* elements open */
    uint8_t     skip;       /* nesting inside a dropped element */
    uint8_t     pre;        /* <pre> elements open */
    uint8_t     listed;     /* the element just opened has an attribute list */
    int         run_len;    /* bytes in wap_scratch.parse.run */
    node_t      open[WML_MAX_PARSE_DEPTH + 1];  /* [0] = 0: the document */
    node_t      last[WML_MAX_PARSE_DEPTH + 1];  /* the last child of each */
} build;

/* The next parse's base URL and charset, until it begins */
static const char *next_base;
static uint8_t     next_charset;

/* ---- Packed name lists ---- */

int names_find(const char *list, const char *name, int len)
{
    for (int idx = 0; *list; idx++)
    {
        int size = (int)strlen(list);
        if (size == len && !memcmp(list, name, (size_t)len))
            return idx;
        list += size + 1;
    }
    return -1;
}

const char *names_at(const char *list, int idx)
{
    /* entries may be empty (a list with gaps): count NULs, not names */
    while (idx-- > 0)
        list += strlen(list) + 1;
    return list;
}

uint8_t dom_element_by_name(const char *name, int len)
{
    int idx = names_find(wml_el_names, name, len);
    if (idx < 0)
        return EL_UNKNOWN;
    return (uint8_t)(EL_WML + idx);
}

const char *dom_element_name(uint8_t type)
{
    if (type < EL_WML || type >= EL_TEXT)
        return "";
    return names_at(wml_el_names, type - EL_WML);
}

uint8_t dom_attribute_by_name(const char *name, int len)
{
    return (uint8_t)(names_find(wml_at_names, name, len) + 1);
}

const char *dom_attribute_name(uint8_t attr)
{
    if (attr == AT_NONE || attr >= AT_COUNT)
        return "";
    return names_at(wml_at_names, attr - 1);
}

/* WML 1.3: 6.2 Character Entities */
uint32_t wml_entity(const char *name, int len)
{
    int idx = names_find(wml_ent_xml, name, len);
    if (idx >= 0)
        return wml_ent_xml_cp[idx];
    idx = names_find(wml_ent_latin1, name, len);
    if (idx >= 0)
        return 0xA0 + (uint32_t)idx;
#if FEATURE_HTML_ENTITIES
    idx = names_find(wml_ent_other, name, len);
    if (idx >= 0)
        return wml_ent_other_cp[idx];
#endif
    return 0;
}

/* ---- Reading the deck ---- */

const char *dom_text(node_t node)
{
    return dom.bytes + dom.node[node].data;
}

const char *dom_attr(node_t node, uint8_t attr)
{
    const dom_node_t *nd = &dom.node[node];
    if (nd->type == EL_TEXT || nd->data == 0)
        return NULL;
    /* (attribute, value, NUL) entries up to an AT_NONE */
    for (const char *at = dom.bytes + nd->data; *at; )
    {
        if ((uint8_t)*at == attr)
            return at + 1;
        at += strlen(at + 1) + 2;
    }
    return NULL;
}

node_t dom_find(uint8_t type)
{
    for (node_t node = 1; node <= dom.count; node++)
        if (dom.node[node].type == type)
            return node;
    return 0;
}

/* ---- The arena ---- */

/* Bytes the nodes take with `extra` more of them */
static size_t nodes_end(int extra)
{
    return (size_t)(dom.count + 1 + extra) * sizeof(dom_node_t);
}

/* Room for `bytes` more string bytes and `nodes` more nodes? */
static int room_for(int bytes, int nodes)
{
    if (nodes && dom.count + nodes > (int)DOM_NODE_MAX)
        return 0;
    return nodes_end(nodes) + (size_t)bytes <= dom.low;
}

/* Bytes pushed below the strings; their offset (the caller checked room) */
static uint16_t push_bytes(const void *src, int len)
{
    dom.low = (uint16_t)(dom.low - len);
    memcpy(dom.bytes + dom.low, src, (size_t)len);
    return dom.low;
}

/* A node under the element open at the current depth */
static node_t node_new(uint8_t type)
{
    node_t node = ++dom.count;
    dom_node_t *nd = &dom.node[node];
    memset(nd, 0, sizeof(*nd));
    nd->type = type;
    nd->parent = build.open[build.depth];
    node_t prev = build.last[build.depth];
    if (prev)
        dom.node[prev].next = node;
    else if (nd->parent)
        dom.node[nd->parent].child = node;
    build.last[build.depth] = node;
    return node;
}

/* ---- The builder ---- */

void wml_parse_base(const char *base)
{
    next_base = base;
}

void wml_parse_charset(uint8_t cs)
{
    next_charset = cs;
}

uint8_t dom_ext_charset(void)
{
    return build.charset;
}

void dom_begin(void)
{
    memset(&build, 0, sizeof(build));
    build.base = next_base;
    build.charset = next_charset;
    next_base = NULL;
    next_charset = 0;
    dom.count = 0;
    dom.charset = 0;
    dom.low = DOM_ARENA_SIZE;
}

int dom_skipping(void)
{
    return build.skip != 0;
}

node_t dom_open(uint8_t type)
{
    if (build.skip)
    {
        build.skip++;
        return 0;
    }
    if (build.depth >= WML_MAX_PARSE_DEPTH || !room_for(0, 1))
    {
        build.skip = 1;             /* this element and its content go */
        return 0;
    }
    node_t node = node_new(type);
    build.depth++;
    build.open[build.depth] = node;
    build.last[build.depth] = 0;
    build.listed = 0;
    if (type == EL_PRE)
        build.pre++;
    return node;
}

void dom_close(void)
{
    if (build.skip)
    {
        build.skip--;
        return;
    }
    if (build.depth == 0)
        return;                     /* an end tag with nothing open */
    if (dom.node[build.open[build.depth]].type == EL_PRE)
        build.pre--;
    build.depth--;
}

/* ---- Attributes ---- */

/* Is attr one an element of this type keeps (wml_el_kept)? */
static int keeps(uint8_t type, uint8_t attr)
{
    if (attr == AT_ACCESSKEY)
        return 1;
    if (type < EL_WML || type >= EL_TEXT)
        return 0;
    const uint8_t *list = wml_el_kept;
    for (int skip = type - EL_WML; skip > 0; skip--)
    {
        while (*list)
            list++;
        list++;
    }
    for (; *list; list++)
        if (*list == attr)
            return 1;
    return 0;
}

/* Same-site links are kept short: in a deck from http://h/w.py?t=A,
 * "http://h/w.py?t=B" is stored as "?t=B" and "http://h/x/y" as "/x/y".
 * Both are tails of the link (nothing is copied) and resolve back to it
 * exactly against the same base: the scheme and authority match it byte
 * for byte, a "?" tail only when the path does too, a "/" tail only
 * without dot segments (resolving would remove them).  A link with '#'
 * (a card, a script call) or '$' (a variable) is kept whole: navigation
 * reads those as written.  Returns how many leading bytes to drop. */
static int same_site_skip(const char *base, const char *val, int len)
{
    if (!base || strncmp(base, "http://", 7))
        return 0;
    int auth = 7 + (int)strcspn(base + 7, "/?#");   /* "http://host[:port]" */
    if (len <= auth + 1 || strncmp(val, base, (size_t)auth))
        return 0;
    if (val[auth] != '/' || val[auth + 1] == '/')
        return 0;
    if (memchr(val, '#', (size_t)len) || memchr(val, '$', (size_t)len))
        return 0;
    const char *query = memchr(val + auth, '?', (size_t)(len - auth));
    int path = (int)strcspn(base + auth, "?#");
    int same_path = query && query - (val + auth) == path &&
                    !strncmp(val + auth, base + auth, (size_t)path);
    if (same_path)
        return auth + path;                         /* "?query" */
    for (int pos = auth; pos < len - 1; pos++)
        if (val[pos] == '/' && val[pos + 1] == '.')
            return 0;
    return auth;                                    /* "/path?query" */
}

/* The boolean attributes, each set by "true" (WML 1.3: 9.5.1, 9.7, 10.2,
 * 11.3.2, 11.6.2.1, 11.6.3) */
static const uint8_t flag_attr[] = {
    AT_NEWCONTEXT, AT_OPTIONAL, AT_MULTIPLE, AT_SENDREFERER, AT_EMPTYOK, AT_FORUA
};
static const uint8_t flag_bit[] = {
    F_NEWCONTEXT, F_OPTIONAL, F_MULTIPLE, F_SENDREFERER, F_EMPTYOK, F_FORUA
};

/* The bits an attribute value sets on an element of this type */
static uint8_t flags_of(uint8_t type, uint8_t attr, const char *val)
{
    for (unsigned idx = 0; idx < sizeof(flag_attr); idx++)
    {
        if (flag_attr[idx] != attr)
            continue;
        if (!strcmp(val, "true"))
            return flag_bit[idx];
        if (type == EL_INPUT && attr == AT_EMPTYOK && !strcmp(val, "false"))
            return F_EMPTYNO;
        return 0;
    }
    if (type == EL_GO && attr == AT_CACHE_CONTROL && !strcmp(val, "no-cache"))
        return F_NOCACHE;
    if (type == EL_INPUT && attr == AT_TYPE && !strcmp(val, "password"))
        return F_PASSWORD;
    if (type == EL_IMG && attr == AT_ALIGN && !strcmp(val, "top"))
        return F_IMG_TOP;
    if (type == EL_IMG && attr == AT_ALIGN && !strcmp(val, "middle"))
        return F_IMG_MIDDLE;
    return 0;
}

/* WML 1.3: 11.6.1 The Tabindex Attribute (1-254; others: none) */
static uint8_t tabindex_of(const char *val)
{
    int num = 0;
    while (*val >= '0' && *val <= '9' && num < 1000)
        num = num * 10 + (*val++ - '0');
    if (num < 1 || num > 254)
        return 0;
    return (uint8_t)num;
}

/* Add (attr, val[0..len)) to the list of the element just opened */
static void list_add(dom_node_t *nd, uint8_t attr, const char *val, int len)
{
    int ending = build.listed ? 0 : 1;      /* the list's AT_NONE, once */
    if (!room_for(len + 2 + ending, 0))
        return;
    if (ending)
    {
        push_bytes("", 1);
        build.listed = 1;
    }
    /* pushed downwards: the latest is found first, as the last one written
     * wins */
    push_bytes("", 1);
    push_bytes(val, len);
    nd->data = push_bytes(&attr, 1);
}

void dom_attribute(uint8_t attr, const char *val, int len)
{
    if (build.skip || build.depth == 0)
        return;
    dom_node_t *nd = &dom.node[build.open[build.depth]];
    nd->flags |= flags_of(nd->type, attr, val);
    if (attr == AT_TABINDEX)
        nd->tabindex = tabindex_of(val);
    if (!keeps(nd->type, attr))
        return;
    int skip = 0;
    if (AT_IS_URL(attr))
        skip = same_site_skip(build.base, val, len);
    list_add(nd, attr, val + skip, len - skip);
}

/* ---- Text ---- */

static int is_space(uint32_t cp)
{
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r';
}

/* Elements whose text children are shown */
static int shows_text(uint8_t type)
{
    switch (type)
    {
    case EL_P:
    case EL_CARD:
    case EL_FIELDSET:
    case EL_TD:
    case EL_A:
    case EL_ANCHOR:
    case EL_OPTION:
    case EL_UNKNOWN:
        return 1;
    default:
        return type >= EL_EM && type <= EL_SMALL;
    }
}

/* Elements that start a new line (break the text around them) */
static int is_block(uint8_t type)
{
    return type == EL_BR || type == EL_P || type == EL_PRE ||
           type == EL_TABLE || type == EL_FIELDSET;
}

/* Blocks whose edges end a line: white space there shows nothing */
static int is_flow(uint8_t type)
{
    return type == EL_P || type == EL_CARD || type == EL_FIELDSET || type == EL_TD;
}

/* WML 1.3: 11.8.1 White Space
 *
 * Can a run of white space before `next` be dropped?  Layout skips white
 * space at the start and end of a line, so a run next to a line break,
 * at a block's edge, or inside an element that shows no text would only
 * spend a node.  Kept: anything in <pre>, and runs between inline
 * siblings, which are the space between two words or links. */
static int space_droppable(uint8_t next)
{
    if (build.pre)
        return 0;
    node_t parent = build.open[build.depth];
    uint8_t ptype = parent ? dom.node[parent].type : EL_NONE;
    if (!shows_text(ptype))
        return 1;
    if (next == DOM_END_DECK)
        return 1;
    if (next == EL_NONE && is_flow(ptype))
        return 1;                   /* before the end of a block */
    if (next != EL_NONE && is_block(next))
        return 1;                   /* before a line break or block */
    node_t prev = build.last[build.depth];
    if (!prev)
        return is_flow(ptype) && ptype != EL_TD;    /* a block's start */
    return is_block(dom.node[prev].type);           /* after a break */
}

/* Store run[0..len) as a TEXT node */
static void text_node(const char *run, int len)
{
    if (!room_for(len + 1, 1))
        return;
    node_t node = node_new(EL_TEXT);
    push_bytes("", 1);
    dom.node[node].data = push_bytes(run, len);
}

/* Where a full run is split: after its last space in the second half,
 * else (one long word) at its end */
static int run_cut(const char *run, int len)
{
    int cut = len;
    while (cut > len / 2 && !is_space((uint8_t)run[cut - 1]))
        cut--;
    if (cut <= len / 2)
        return len;
    return cut;
}

/* WML 1.3:
 *  - 11.8.1 White Space
 *  - 11.8.9 The Pre Element
 *
 * Outside <pre>, a run of white space is kept as one space: layout
 * collapses it anyway, and source indentation would fill the arena.  A
 * run that fills the buffer is stored up to its last space and goes on
 * in a new node: long paragraphs are split, not cut off. */
void dom_char(uint32_t cp)
{
    if (build.skip)
        return;
    char *run = wap_scratch.parse.run;
    if (!build.pre && is_space(cp))
    {
        if (build.run_len > 0 && run[build.run_len - 1] == ' ')
            return;
        cp = ' ';
    }
    if (build.run_len >= MAX_VAR_VALUE - 6)
    {
        int cut = run_cut(run, build.run_len);
        text_node(run, cut);
        build.run_len -= cut;
        memmove(run, run + cut, (size_t)build.run_len);
    }
    build.run_len += utf8_put(run, build.run_len, MAX_VAR_VALUE, cp);
}

void dom_text_end(uint8_t next)
{
    int len = build.run_len;
    if (len == 0)
        return;
    build.run_len = 0;
    const char *run = wap_scratch.parse.run;
    int spaces = 0;
    while (spaces < len && is_space((uint8_t)run[spaces]))
        spaces++;
    if (spaces == len && space_droppable(next))
        return;
    text_node(run, len);
}

#if FEATURE_TEXT_PAGES
/* The text of a plain-text page, a TEXT node under parent written
 * between the nodes and the strings (the arena's last use).  A control
 * character other than a line end or a tab shows as a space; a
 * byte-order mark and a terminal's control sequence not at all. */
int dom_text_page(node_t parent, const char *src, int len, uint8_t cs, int cut)
{
    if (dom.count >= DOM_NODE_MAX)
        return 0;
    node_t node = ++dom.count;
    dom_node_t *nd = &dom.node[node];
    memset(nd, 0, sizeof(*nd));
    nd->type = EL_TEXT;
    nd->flags = F_RAW;
    nd->parent = parent;
    node_t last = dom.node[parent].child;
    while (last && dom.node[last].next)
        last = dom.node[last].next;
    if (last)
        dom.node[last].next = node;
    else
        dom.node[parent].child = node;
    int start = (dom.count + 1) * (int)sizeof(dom_node_t);
    int out = start, pos = 0, cut_pos = 0, cut_out = start;
    while (pos < len)
    {
        uint32_t cp;
        int used = cs_dec(cs, src + pos, len - pos, &cp);
        if (cp == 0x1B && pos + 1 < len && src[pos + 1] == '[')
        {
            /* ECMA-48: 5.4 Control sequences: ESC [, parameters and
             * intermediates, a final byte */
            for (pos += 2; pos < len && (uint8_t)(src[pos] - 0x20) < 0x20; pos++)
                ;
            pos += pos < len;
            continue;
        }
        if (cp && cp < ' ' && cp != '\t' && cp != '\n' && cp != '\r')
            cp = ' ';
        if (cp != 0xFEFF)
        {
            int put = utf8_put(dom.bytes, out, dom.low - 1, cp);
            if (!put)
                break;                  /* the arena is full */
            out += put;
        }
        pos += used;
        if (cp == '\n')
        {
            cut_pos = pos;
            cut_out = out;
        }
    }
    if (cut_pos && (cut || pos < len))
    {
        pos = cut_pos;
        out = cut_out;
    }
    dom.bytes[out] = '\0';
    nd->data = (uint16_t)start;
    dom.low = (uint16_t)start;
    dom.charset = cs;
    return pos;
}
#endif
