/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - The deck in memory
 *
 * One deck at a time, in one arena: nodes fill it from the bottom,
 * strings from the top, so a text-heavy page can use the room a
 * markup-heavy one would spend on nodes.  An element keeps the attributes
 * the browser reads (text/wml_data.h): its booleans as flags, the rest as
 * a list of (attribute, value) strings.
 */
#ifndef WAP_DOM_H
#define WAP_DOM_H

#include <stdint.h>
#include "wap_config.h"
#include "text/wml_data.h"         /* EL_*, AT_* */

#if MAX_NODES > 255
typedef uint16_t node_t;            /* 0 = none */
#else
typedef uint8_t  node_t;
#endif

/* Element flags: the boolean attributes (WML 1.3: 9.5.1, 9.7, 10.2,
 * 11.3.2, 11.6.2.1, 11.6.3), and two values kept as bits */
#define F_NEWCONTEXT   0x01         /* card newcontext="true" */
#define F_EMPTYNO      0x02         /* input emptyok="false" */
#define F_NOCACHE      0x02         /* go cache-control="no-cache" */
#define F_OPTIONAL     0x04         /* do optional="true" */
#define F_MULTIPLE     0x08         /* select multiple="true" */
#define F_SENDREFERER  0x10         /* go sendreferer="true" */
#define F_EMPTYOK      0x20         /* input emptyok="true" */
#define F_PASSWORD     0x40         /* input type="password" */
#define F_FORUA        0x80         /* meta forua="true" */
#define F_IMG_TOP      0x01         /* img align="top" (WML 1.3: 11.9) */
#define F_IMG_MIDDLE   0x02         /* img align="middle" */
#define F_RAW          0x01         /* a TEXT node of a plain-text page */

typedef struct {
    uint8_t  type;                  /* EL_* */
    uint8_t  flags;                 /* F_* */
    node_t   parent, child, next;   /* first child, next sibling */
    uint8_t  tabindex;              /* 0 = none (WML 1.3: 11.6.1) */
    uint16_t data;                  /* arena offset: a TEXT node's string,
                                       an element's attribute list (0: none) */
} dom_node_t;

/* The arena: MAX_NODES nodes of the size they once took plus
 * MAX_STR_POOL bytes; offsets are 16-bit */
#define DOM_ARENA_SIZE (MAX_NODES * (MAX_NODES > 255 ? 20 : 16) + MAX_STR_POOL)
#define DOM_ARENA_NODES (DOM_ARENA_SIZE / sizeof(dom_node_t))
/* The highest node index; one below what node_t holds, so that
 * `for (node_t n = 1; n <= dom.count; n++)` ends */
#define DOM_NODE_LIMIT ((node_t)~0 - 1)
#define DOM_NODE_MAX (DOM_ARENA_NODES - 1 < DOM_NODE_LIMIT ? \
                      DOM_ARENA_NODES - 1 : DOM_NODE_LIMIT)
_Static_assert(DOM_ARENA_SIZE < 0xFFFF, "arena offsets are 16-bit");

typedef struct {
    union {
        dom_node_t node[DOM_ARENA_NODES];   /* node[0] is unused */
        char       bytes[DOM_ARENA_SIZE];
    };
    node_t   count;                 /* nodes in use */
    uint8_t  charset;               /* the deck's (charset.h): text sent back */
    uint16_t low;                   /* strings use [low, DOM_ARENA_SIZE) */
} dom_t;

extern dom_t dom;

/* An element's attribute, or NULL */
const char *dom_attr(node_t node, uint8_t attr);
/* A TEXT node's text */
const char *dom_text(node_t node);
/* The first element of a type in document order, or 0 */
node_t dom_find(uint8_t type);

/* Names: "card" <-> EL_CARD, "href" <-> AT_HREF (EL_UNKNOWN, AT_NONE
 * when not WML's; names compared as written) */
uint8_t     dom_element_by_name(const char *name, int len);
const char *dom_element_name(uint8_t type);
uint8_t     dom_attribute_by_name(const char *name, int len);
const char *dom_attribute_name(uint8_t attr);

/* A named character entity (WML 1.3: 6.2; HTML 4 with
 * FEATURE_HTML_ENTITIES), or 0 */
uint32_t wml_entity(const char *name, int len);

/* ---- Parsing (wml.c, wbxml.c) ----
 * The deck replaces the one in dom.  The next parse only: links to the
 * site of `base` are kept as the short tail that resolves back to them
 * against it; `cs` is the charset named outside the deck (HTTP / WSP
 * Content-Type).  Both return 0 for a deck, nonzero when there is none. */
void wml_parse_base(const char *base);
void wml_parse_charset(uint8_t cs);
int  wml_parse(const char *src, int len);
int  wml_parse_wbxml(const uint8_t *src, int len);

/* ---- The builder both parsers drive (dom.c) ---- */
void dom_begin(void);
/* Open an element under the current one; 0 when it is dropped (too deep,
 * or no room), and so is all it contains */
node_t dom_open(uint8_t type);
/* An attribute of the element just opened */
void dom_attribute(uint8_t attr, const char *val, int len);
void dom_close(void);
/* Character data; markup that does not end the text (a comment, CDATA)
 * leaves the run open */
void dom_char(uint32_t cp);
/* What follows the text run: an element about to open, EL_NONE for an
 * end tag, DOM_END_DECK for the end of the deck */
#define DOM_END_DECK EL_COUNT
void dom_text_end(uint8_t next);
/* The charset named outside the deck for this parse (CS_NONE if none) */
uint8_t dom_ext_charset(void);
/* Is the builder inside a dropped element (its content is skipped)? */
int  dom_skipping(void);

/* A plain-text page's text (FEATURE_TEXT_PAGES): src[0..len) in charset
 * cs, a TEXT node (F_RAW) under parent, cut after its last whole line
 * when cut or when it does not all fit; the bytes of src it took */
int dom_text_page(node_t parent, const char *src, int len, uint8_t cs, int cut);

/* Packed name lists: "name\0name\0...\0"; the index of a name, -1;
 * the name at an index (in range: entries may be empty) */
int         names_find(const char *list, const char *name, int len);
const char *names_at(const char *list, int idx);

#endif /* WAP_DOM_H */
