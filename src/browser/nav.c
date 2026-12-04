/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - Navigation: loading decks, the history, tasks, events
 * and timers (WML 1.3: 9 Tasks, 12 User Agent Semantics)
 *
 * Every navigation (a go, a prev, a script's) goes into one pending
 * slot, and nav_run runs the slot until it is empty: a navigation begun
 * during another (an onenterforward's go) replaces it rather than
 * nesting it, and the hops one key makes are capped (12.5).
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "browser/state.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "ui/browser.h"
#include "ui/gfx.h"

browser_t browser;

#if FEATURE_WAP_NETWORK
wap_response_t page_reply;
static uint8_t page_body[WAP_MAX_BODY + 1];
#endif

#define FRAGMENT_LEN 64

static char resolved[WAP_MAX_URL];      /* the URL a navigation goes to */
static char fragment[FRAGMENT_LEN];     /* its card */

#define POSTFIELDS_MAX (WAP_MAX_URL * 2)

/* The href a navigation is pending for, or a go's postfields while it
 * sends them: never both, as no key is taken while a fetch runs and a
 * script's go comes after the fields are done with */
static union {
    char href[WAP_MAX_URL];
    char fields[POSTFIELDS_MAX];
} pending_text;

enum { NAV_NONE, NAV_TASK, NAV_HREF, NAV_PREV, NAV_FAIL };

static struct {
    uint8_t busy;                       /* nav_run is running: the hops */
    uint8_t kind;
    node_t  task;
} pending;

static void go_now(const char *body, int len, uint8_t flags);
static void refresh_now(node_t task);
#if FEATURE_WAP_NETWORK
static void restore_now(void);
#endif

/* ---- Cards ---- */

/* The card of that id, else the deck's first */
static node_t find_card(const char *id)
{
    node_t first = 0;
    for (node_t node = 1; node <= dom.count; node++)
    {
        if (dom.node[node].type != EL_CARD)
            continue;
        const char *own = dom_attr(node, AT_ID);
        if (id && own && !strcmp(own, id))
            return node;
        if (!first)
            first = node;
    }
    return first;
}

static node_t child_of_type(node_t parent, uint8_t type)
{
    if (!parent)
        return 0;
    for (node_t kid = dom.node[parent].child; kid; kid = dom.node[kid].next)
        if (dom.node[kid].type == type)
            return kid;
    return 0;
}

static int is_task(uint8_t type)
{
    return type == EL_GO || type == EL_PREV || type == EL_REFRESH || type == EL_NOOP;
}

#if FEATURE_WAP_NETWORK
static int is_network_url(const char *url)
{
    return !strncmp(url, "http://", 7) || !strncmp(url, "https://", 8);
}
#endif

const char *nav_resolve(const char *href, char *out, int cap)
{
    url_resolve(browser.url, href, out, cap);
    return out;
}

/* ---- Loading (FEATURE_WAP_NETWORK) ---- */

#if FEATURE_WAP_NETWORK
static uint8_t  load_fail;
static uint16_t load_status;
static uint8_t  deck_secure;
static char     current_post[HISTORY_POST_MAX];
static int      current_post_len;

int nav_secure(void)
{
    return deck_secure;
}

void nav_set_fail(int why, int status)
{
    load_fail = (uint8_t)why;
    load_status = (uint16_t)status;
}

/* Over the page (the spinner) unless from the URL bar or the start screen */
static int over_page(void)
{
    return browser.mode != MODE_URL_BAR && browser.mode != MODE_HOME;
}

int nav_over_page(void)
{
    return over_page();
}

/* Is the reply a deck: 1 yes, -1 no, 0 maybe (look at its text) */
static int reply_is_deck(const wap_response_t *resp)
{
    uint8_t type = resp->content_type;
    const char *name = resp->content_type_str;
    if (type == WSP_CT_TEXT_WML || type == WSP_CT_APP_WMLC)
        return 1;
    if (type == WSP_CT_TEXT_HTML || type == WSP_CT_APP_WMLSC || !strncmp(name, "image/", 6) ||
        !strncmp(name, "audio/", 6) || !strncmp(name, "video/", 6))
        return -1;
    const uint8_t *body = resp->body;
    int len = resp->body_len, at = 0;
    if (len >= 4 && body[0] <= 0x03)
        return 1;                       /* a WBXML version */
    if (len >= 3 && body[0] == 0xEF && body[1] == 0xBB && body[2] == 0xBF)
        at = 3;
    while (at < len && at < 1024)
    {
        if (isspace(body[at]))
        {
            at++;
            continue;
        }
        if (body[at] != '<' || at + 1 >= len)
            return 0;
        if (body[at + 1] != '?' && body[at + 1] != '!')
            return len - at >= 4 && !strncmp((const char *)body + at + 1, "wml", 3);
        while (at < len && body[at] != '>')
            at++;
        at++;
    }
    return 0;
}

static int reply_is_wbmp(const wap_response_t *resp)
{
    const char *name = resp->content_type_str;
    if (resp->content_type == WSP_CT_IMG_WBMP || strstr(name, "vnd.wap.wbmp"))
        return 1;
    if (resp->content_type || !strncmp(name, "image/", 6))
        return 0;
    const char *url = wap_last_url();
    int len = (int)strcspn(url, "?#");
    return len >= 5 && ascii_case_equal(url + len - 5, ".wbmp", 5);
}

/* text[0..len) into the synthesized deck at `at` (escaped for WML when
 * esc): the new end, -1 when it does not fit */
static int deck_put(char *deck, int at, const char *text, int len, int esc)
{
    for (int idx = 0; idx < len && at >= 0; idx++)
    {
        const char *entity = NULL;
        if (esc && text[idx] == '&')
            entity = "&amp;";
        else if (esc && text[idx] == '<')
            entity = "&lt;";
        else if (esc && text[idx] == '"')
            entity = "&quot;";
        else if (esc && text[idx] == '$')
            entity = "$$";
        int put = entity ? (int)strlen(entity) : 1;
        if (at + put >= WAP_MAX_PDU)
            return -1;
        memcpy(deck + at, entity ? entity : text + idx, (size_t)put);
        at += put;
    }
    return at;
}

#define DECK_PUT(deck, at, lit) deck_put(deck, at, lit, (int)sizeof(lit) - 1, 0)

/* An image or a text page: a deck of one card, titled with the file's
 * name, made in the image buffer (free: the cache is dropped) */
static int take_page(const wap_response_t *resp, int image)
{
    char *deck = (char *)layout_images;
    const char *url = wap_last_url();
    const char *scheme = strstr(url, "://");
    int end = (int)strcspn(url, "?#"), name = end;
    while (name > 0 && url[name - 1] != '/')
        name--;
    if (!scheme || name <= scheme + 3 - url)
        name = end;
    int at = DECK_PUT(deck, 0, "<wml><card title=\"");
    if (name < end)
        at = deck_put(deck, at, url + name, end - name, 1);
    else if (image)
        at = DECK_PUT(deck, at, "Image");
    else
        at = DECK_PUT(deck, at, "Text");
    if (image)
    {
        at = DECK_PUT(deck, at, "\"><p align=\"center\"><img src=\"");
        at = deck_put(deck, at, url, (int)strlen(url), 1);
        at = DECK_PUT(deck, at, "\" alt=\"[image]\"/></p></card></wml>");
    }
    else
    {
        at = DECK_PUT(deck, at, "\"><pre/></card></wml>");
    }
    if (at < 0)
        return -1;
    deck[at] = '\0';
    layout_drop_images();
    deck_secure = resp->secure;
    snprintf(browser.url, sizeof(browser.url), "%s", url);
    wml_parse_base(browser.url);
    browser.timer_active = 0;
    if (wml_parse(deck, at) != 0 || !find_card(NULL))
    {
        load_fail = LOAD_NOCARD;
        browser.url[0] = '\0';
        return -1;
    }
    layout_hold_image(image ? browser.url : NULL, resp->body, resp->body_len);
    load_fail = LOAD_OK;
    return 0;
}

static int take_wbmp(wap_response_t *resp)
{
    int w, h;
    load_fail = LOAD_BADIMG;
    if (!gfx_wbmp_size(resp->body, resp->body_len, &w, &h))
        return -1;
    return take_page(resp, 1);
}

/* ---- Text pages: a window of the file at a time (Range) ---- */

#if FEATURE_TEXT_PAGES
#define TEXT_SNIFF 512
#define TEXT_NODE  4                    /* wml, card, pre, the text */

/* The window shown: where it starts in the file, where the next one
 * forward and back would start (0: none), the file's size, the bytes
 * taken, the lines kept from the window before */
static struct {
    uint32_t at, next, head, size;
    uint16_t len;
    uint8_t  kept_forward, kept_back;
} text;

static int reply_is_text(const wap_response_t *resp)
{
    static const char kinds[] = "text/\0" "octet-stream\0" "json\0" "javascript\0";
    uint8_t type = resp->content_type;
    const char *name = resp->content_type_str;
    int ok = type == WSP_CT_TEXT_PLAIN || type == WSP_CT_APP_OCTET || !(type | *name);
    for (const char *kind = kinds; !type && !strstr(name, "html") && *kind && !ok;
         kind += strlen(kind) + 1)
        ok = strstr(name, kind) != NULL;
    if (!ok)
        return 0;
    for (int idx = 0; idx < resp->body_len && idx < TEXT_SNIFF; idx++)
    {
        uint8_t byte = resp->body[idx];
        if (byte < ' ' && (byte < '\t' || byte > '\r') && byte != 0x1B)
            return 0;
    }
    return 1;
}

static int is_text_page(void)
{
    const dom_node_t *nd = &dom.node[TEXT_NODE];
    return dom.count == TEXT_NODE && nd->type == EL_TEXT && (nd->flags & F_RAW);
}

/* The rows the page keeps when it moves a window: one less than the view */
static int text_keep(void)
{
    return VIEW_H / CHAR_HEIGHT - 1;
}

/* The screen rows of a line (a terminal's control sequences take none) */
WAP_NOINLINE
static int line_rows(const char *line, int from, int to)
{
    int cells = 0;
    for (; from < to; from++)
    {
        if (line[from] == 0x1B)
        {
            for (from++; from + 1 < to && (uint8_t)(line[from + 1] - 0x40) > 0x3E; from++)
                ;
            continue;
        }
        cells += line[from] != '\r' && ((uint8_t)line[from] & 0xC0) != 0x80;
    }
    return cells ? (cells - 1) / (SCREEN_WIDTH / CHAR_WIDTH) + 1 : 1;
}

/* The rows of the first `lines` lines (< 0: from the end), laid out */
static int text_rows(int lines)
{
    char *start = dom.bytes + dom.node[TEXT_NODE].data;
    char *end = start;
    if (lines <= 0)
        for (const char *at = start; *at; at++)
            lines += *at == '\n';
    while (*end && lines > 0)
        lines -= *end++ == '\n';
    char saved = *end;
    *end = '\0';
    redraw();
    *end = saved;
    return browser.page.content_height / CHAR_HEIGHT;
}

/* Lines from the window's end back up the kept rows: the next window's start */
static uint32_t forward_mark(const char *src, int from, int len, uint32_t at, int *lines)
{
    int rows = text_keep();
    int pos = from + len - 1, line_end = pos;
    for (; pos > from; pos--)
    {
        if (src[pos - 1] != '\n')
            continue;
        (*lines)++;
        rows -= line_rows(src, pos, line_end);
        if (rows <= 0)
            break;
        line_end = pos - 1;
    }
    if (rows > 0 || pos <= from)
        return at + (uint32_t)len;
    return at + (uint32_t)(pos - from);
}

/* Lines from the window's start down the kept rows: the window back's end */
static uint32_t back_mark(const char *src, int from, int len, uint32_t at, int *lines)
{
    int rows = text_keep();
    int pos = from, line_start = from;
    while (rows > 0 && pos < from + len)
    {
        if (src[pos++] != '\n')
            continue;
        (*lines)++;
        rows -= line_rows(src, line_start, pos - 1);
        line_start = pos;
    }
    if (rows <= 0 && pos < from + len)
        return at + (uint32_t)(pos - from);
    return at;
}

/* A text reply as the page (kind 0 a new page, 1 the window forward,
 * 2 the window back, at its offset in the file) */
static int take_text(wap_response_t *resp, uint8_t cs, uint32_t at, int kind)
{
    const char *src = (const char *)resp->body;
    int len = resp->body_len, skip = 0, took;
    uint32_t size = resp->size;
    int more = size ? at + (uint32_t)len < size : len >= wap_range_window();
    if (!cs)
        cs = cs_undeclared(src, len);
    if (!kind && at > 3)
        more = at = size = 0;           /* a whole file after its BOM */
    more |= kind == 2;
    uint32_t old_at = text.at;
    for (int flat = 0; kind == 2 && at; flat = 1)
    {
        /* the window back: from its first whole line, up to the old one */
        for (skip = 0; skip < len && src[skip] != '\n'; skip++)
            ;
        skip = skip < len ? skip + 1 : 0;
        if (flat || at + (uint32_t)skip < old_at || old_at <= at)
            break;
        len = (int)(old_at - at);
    }
    for (;;)
    {
        if (take_page(resp, 0) != 0)
            return -1;
        took = dom_text_page(TEXT_NODE - 1, src + skip, len - skip, cs, more);
        if (kind != 2 || skip + took >= len)
            break;
        skip = len - took;              /* the end did not fit: from later */
        while (skip < len && src[skip++] != '\n')
            ;
    }
    more |= skip + took < len;
    at += (uint32_t)skip;
    int lines_forward = 0, lines_back = 0;
    text.next = 0;
    text.head = 0;
    if (more && took)
        text.next = forward_mark(src, skip, took, at, &lines_forward);
    if (kind && at)
        text.head = back_mark(src, skip, took, at, &lines_back);
    text.at = at;
    text.size = size;
    text.len = (uint16_t)took;
    text.kept_forward = (uint8_t)lines_forward;
    text.kept_back = (uint8_t)lines_back;
    return 0;
}

void nav_text_scrollbar(void)
{
    int content = browser.page.content_height;
    if (!is_text_page() || !text.size || !content || (!text.at && !text.next))
        return;
    uint32_t len = (uint32_t)strlen(dom_text(TEXT_NODE));
    uint32_t pos = text.size;
    if (text.next || browser.scroll + VIEW_H < content)
        pos = text.at + (len ? browser.page.text_top * (uint32_t)text.len / len : 0);
    int cells = VIEW_H / CHAR_HEIGHT * (SCREEN_WIDTH / CHAR_WIDTH);
    browser_scrollbar(VIEW_TOP, VIEW_TOP + VIEW_H - 2, (int)(text.size >> 4), cells >> 4,
                      (int)(pos >> 4));
}

/* Up at the top, down at the bottom: the window back or forward */
void nav_text_page(int back)
{
    uint32_t mark = back ? text.head : text.next;
    uint32_t first, last;
    if (!is_text_page() || !mark)
        return;
    int lines = 0;
    if (back ? mark > text.at : mark < text.at + text.len)
        lines = back ? text.kept_back : text.kept_forward;
    wap_set_range(back ? mark | WAP_RANGE_BACK : mark);
    loading_begin(browser.url, 1);
    int status = wap_get(browser.url, &page_reply);
    loading_end();
    wap_req_range(&first, &last);
    wap_set_range(0);
    int code = status ? 0 : page_reply.status;
    load_fail = status ? LOAD_NET : LOAD_STATUS;
    load_status = (uint16_t)code;
    if (code == 206 && page_reply.body_len > 0)
    {
        if (take_text(&page_reply, dom.charset, first, back + 1) == 0)
        {
            if (back && text.at + text.len != last + 1)
                lines = 0;              /* the window did not end at the old one */
            int keep = text_keep();
            int rows = text_rows(back ? -lines : lines);
            browser.focus = -1;
            if (back)
                rows = rows - 1 - (lines ? 0 : keep);
            else
                rows = lines ? rows - keep : 0;
            browser.scroll = rows > 0 ? rows * CHAR_HEIGHT : 0;
            return;
        }
    }
    else if (code == 416 || code / 100 == 2)
    {
        if (back)
            text.head = 0;              /* the server will not page */
        else
            text.next = 0;
        return;
    }
    nav_report_error();
}
#else
void nav_text_scrollbar(void)
{
}

void nav_text_page(int back)
{
    (void)back;
}
#endif /* FEATURE_TEXT_PAGES */

/* The reply as the deck: 0, or -1 (load_fail says why) */
static int take_deck(int status)
{
    wap_response_t *resp = &page_reply;
    load_fail = LOAD_NET;
    if (status < 0)
        return -1;
    if (resp->status != 200)
    {
        load_fail = LOAD_STATUS;
        load_status = (uint16_t)resp->status;
        return -1;
    }
    if (resp->body_len > 0 && reply_is_wbmp(resp))
        return take_wbmp(resp);
    load_fail = LOAD_SCRIPT;
    if (FEATURE_WMLS && (resp->content_type == WSP_CT_TEXT_WMLS ||
                         resp->content_type == WSP_CT_APP_WMLSC))
        return -1;
    load_fail = LOAD_TYPE;
    uint8_t cs = resp->charset;
#if FEATURE_TEXT_PAGES
    int whole = resp->body_len;
#endif
    if (resp->body_len > 0 && resp->content_type != WSP_CT_APP_WMLC)
        cs = cs_prepare(resp->body, &resp->body_len, cs);
    int deck = resp->body_len > 0 ? reply_is_deck(resp) : -1;
#if FEATURE_TEXT_PAGES
    if (!deck && reply_is_text(resp))
        return take_text(resp, cs, (uint32_t)(whole - resp->body_len), 0);
#endif
    if (deck <= 0)
        return -1;
    layout_hold_image(NULL, NULL, 0);
    resp->body[resp->body_len] = '\0';
    snprintf(browser.url, sizeof(browser.url), "%s", wap_last_url());
    wml_parse_base(browser.url);
    wml_parse_charset(cs);
    deck_secure = resp->secure;
    browser.timer_active = 0;
    int parsed = -1;
    if (resp->body[0] > 0x03)
        parsed = wml_parse((const char *)resp->body, resp->body_len);
#if FEATURE_WML_BINARY
    else
        parsed = wml_parse_wbxml(resp->body, resp->body_len);
#endif
    url_set_charset(dom.charset);
    if (parsed != 0 || !find_card(NULL))
    {
        load_fail = LOAD_NOCARD;
        browser.url[0] = '\0';
        return -1;
    }
    load_fail = LOAD_OK;
    return 0;
}

/* A GET (body NULL) or a POST of a deck; url is the caller's, kept
 * while it loads (the loading screen shows it) */
static int load(const char *url, const char *body, int body_len)
{
    if (!net_is_active())
        return -1;
    if (body_len < 0)
        body_len = 0;
    loading_begin(url, over_page());
    int status;
    if (body)
        status = wap_post(url, body, body_len, &page_reply);
    else
        status = wap_get(url, &page_reply);
    loading_end();
    if (take_deck(status) != 0)
        return -1;
    current_post_len = 0;
    if (body && status == 0 && body_len <= HISTORY_POST_MAX)
    {
        memcpy(current_post, body, (size_t)body_len);
        current_post_len = body_len;
    }
#if WAP_RECENT_MAX > 0
    if (!body)
    {
        node_t card = find_card(NULL);
        recent_note(browser.url, card ? dom_attr(card, AT_TITLE) : NULL);
    }
#endif
    return 0;
}

const char *nav_error(void)
{
    static char message[32];
    const char *what;
    switch (load_fail)
    {
    case LOAD_STATUS:
        what = "Request failed";
        if (load_status == 404)
            what = "Page not found";
        else if (load_status == 401 || load_status == 403)
            what = "Access denied";
        else if (load_status >= 500)
            what = "Server error";
        snprintf(message, sizeof(message), "%s (%u)", what, (unsigned)load_status);
        return message;
    case LOAD_TYPE:
    case LOAD_SCRIPT:
        return "Can't display this content";
    case LOAD_NOCARD:
        return "Not a WML page";
    case LOAD_BADIMG:
        return "Invalid WBMP image";
    case LOAD_ACCESS:
        return "Access denied";
    default:
        break;
    }
    switch (wap_last_error())
    {
    case WAP_ERR_CANCELLED:
        return "Cancelled";
    case WAP_ERR_HTTPS:
        return "https:// not supported";
    case WAP_ERR_TIMEOUT:
        return "No response";
    case WAP_ERR_REDIRECTS:
        return "Too many redirects";
    case WAP_ERR_PROTOCOL:
        return "Bad address or reply";
    case WAP_ERR_SECURITY:
        if (WAP_SECURE_FETCH)
            return "Secure connection failed";
        return "Can't connect";
    default:
        return "Can't connect";
    }
}

int nav_cancelled(void)
{
    return load_fail == LOAD_NET && wap_last_error() == WAP_ERR_CANCELLED;
}

/* The loading screen off, then why (a cancel: nothing) */
void nav_report_error(void)
{
    if (loading_dirty())
    {
        if (browser.url[0] || browser.mode != MODE_WML_VIEW)
        {
            redraw();
        }
        else
        {
            gfx_clear();
            loading_clean();
        }
    }
    if (nav_cancelled())
        return;
    dialog_message("Error", nav_error());
}

static void load_failed(void)
{
    var_stage_drop();
    nav_report_error();
    restore_now();
}

/* A deck and its card (url#card): 0, -1 not loaded, -2 no such card */
int nav_open(const char *url)
{
    int len = (int)strcspn(url, "#");
    snprintf(fragment, sizeof(fragment), "%s", url + len + (url[len] != 0));
    snprintf(resolved, sizeof(resolved), "%.*s", len, url);
    if (load(resolved, NULL, 0) != 0)
        return -1;
    node_t card = find_card(fragment);
    if (!card)
        return -2;
    var_clear();
    history_reset();
    browser.mode = MODE_WML_VIEW;
    nav_enter(card);
    return 0;
}
#else
int nav_secure(void)
{
    return 0;
}

const char *nav_error(void)
{
    return "Can't connect";
}

int nav_cancelled(void)
{
    return 0;
}

void nav_report_error(void)
{
}

int nav_open(const char *url)
{
    (void)url;
    return -1;
}

void nav_text_scrollbar(void)
{
}

void nav_text_page(int back)
{
    (void)back;
}
#endif /* FEATURE_WAP_NETWORK */

/* ---- Events (WML 1.3: 9.10 The Onevent Element) ---- */

/* The task of parent's onevent for this event, or 0 */
node_t nav_event_task(node_t parent, const char *event)
{
    for (node_t kid = dom.node[parent].child; kid; kid = dom.node[kid].next)
    {
        if (dom.node[kid].type != EL_ONEVENT)
            continue;
        const char *type = dom_attr(kid, AT_TYPE);
        if (!type || strcmp(type, event))
            continue;
        for (node_t task = dom.node[kid].child; task; task = dom.node[task].next)
            if (is_task(dom.node[task].type))
                return task;
    }
    return 0;
}

static void run_event(node_t parent, const char *event)
{
    node_t task = nav_event_task(parent, event);
    uint8_t type = dom.node[task].type;
    if (type == EL_REFRESH)
        refresh_now(task);
    else if (task && type != EL_NOOP)
        nav_task(task);
}

/* The card's event: its onevent, else its attribute (the shorthand),
 * else the template's (11.4) */
void nav_card_event(node_t card, int event)
{
    static const char names[] = "onenterforward\0" "onenterbackward\0" "ontimer\0";
    static const uint8_t attrs[] = { AT_ONENTERFORWARD, AT_ONENTERBACKWARD, AT_ONTIMER };
    const char *name = names_at(names, event);
    node_t at = card;
    if (!nav_event_task(card, name))
    {
        const char *href = dom_attr(card, attrs[event]);
        node_t tmpl = href ? 0 : dom_find(EL_TEMPLATE);
        if (tmpl)
            href = dom_attr(tmpl, attrs[event]);
        if (href)
        {
            nav_href(href);
            return;
        }
        at = tmpl;
    }
    if (at)
        run_event(at, name);
}

/* ---- Access control (WML 1.3: 11.3.1) ---- */

static const char *host_of(const char *url, int *len)
{
    const char *host = url;
    const char *scheme = strstr(url, "://");
    if (scheme)
        host = scheme + 3;
    *len = (int)strcspn(host, "/:?#");
    return host;
}

static const char *path_of(const char *url)
{
    int len;
    const char *at = host_of(url, &len) + len;
    if (*at == ':')
        at += strcspn(at, "/?#");
    return *at == '/' ? at : "/";
}

/* The access domain is the host or ends it at a label */
static int domain_match(const char *domain, const char *host, int host_len)
{
    int len = (int)strlen(domain);
    if (!len)
        return 1;
    if (len > host_len || !ascii_case_equal(domain, host + host_len - len, len))
        return 0;
    return host_len == len || host[host_len - len - 1] == '.';
}

/* The access path is a prefix of the path, whole segments */
static int path_match(const char *prefix, const char *path)
{
    for (;;)
    {
        while (*prefix == '/')
            prefix++;
        while (*path == '/')
            path++;
        int prefix_len = (int)strcspn(prefix, "/?#");
        int path_len = (int)strcspn(path, "/?#");
        if (!prefix_len)
            return 1;
        if (!path_len)
            return 0;
        if (prefix_len != path_len || memcmp(prefix, path, (size_t)path_len))
            return 0;
        prefix += prefix_len;
        path += path_len;
    }
}

/* May the referrer reach dest, under (domain, path) (NULL: dest's host, "/")? */
WAP_NOINLINE
int nav_access_allows(const char *domain, const char *path, const char *dest,
                      const char *referrer)
{
    if (!referrer || !referrer[0])
        return 1;
    char own_domain[WAP_MAX_HOST];
    char own_path[WAP_MAX_URL];
    if (!domain)
    {
        int len;
        const char *host = host_of(dest, &len);
        if (len > (int)sizeof(own_domain) - 1)
            len = (int)sizeof(own_domain) - 1;
        memcpy(own_domain, host, (size_t)len);
        own_domain[len] = '\0';
        domain = own_domain;
    }
    if (!path)
        path = "/";
    if (path[0] != '/')
    {
        url_resolve(dest, path, own_path, sizeof(own_path));
        path = path_of(own_path);
    }
    int ref_len;
    const char *ref_host = host_of(referrer, &ref_len);
    return domain_match(domain, ref_host, ref_len) && path_match(path, path_of(referrer));
}

#if FEATURE_WAP_NETWORK
static int access_allowed(const char *referrer)
{
    node_t head = dom_find(EL_HEAD);
    node_t access = child_of_type(head, EL_ACCESS);
    if (!access)
        return 1;
    return nav_access_allows(dom_attr(access, AT_DOMAIN), dom_attr(access, AT_PATH),
                             browser.url, referrer);
}
#endif

/* ---- Variables of tasks, timers ---- */

/* The task's <setvar>s staged (12.5), after the timer's value */
static void stage_setvars(node_t task)
{
    nav_timer_save();
    for (node_t kid = dom.node[task].child; kid; kid = dom.node[kid].next)
    {
        if (dom.node[kid].type != EL_SETVAR)
            continue;
        const char *name = dom_attr(kid, AT_NAME);
        if (name)
            var_stage(name, dom_attr(kid, AT_VALUE));
    }
}

/* 9.5.1 accept-charset: the first charset of the list we know */
static uint8_t go_charset(const char *list)
{
    while (list && *list)
    {
        list += strspn(list, ", \t");
        int len = (int)strcspn(list, ", \t");
        uint8_t cs = len ? cs_by_name(list, len) : CS_NONE;
        if (cs)
            return cs;
        list += len;
    }
    return dom.charset;
}

/* 9.5.1: name=value&... of the go's <postfield>s */
WAP_NOINLINE
static int postfields(node_t go, char *out, int cap)
{
    int len = 0;
    for (node_t kid = dom.node[go].child; kid; kid = dom.node[kid].next)
    {
        if (dom.node[kid].type != EL_POSTFIELD)
            continue;
        const char *name = dom_attr(kid, AT_NAME);
        if (!name)
            continue;
        char value[MAX_VAR_VALUE];
        if (len > 0 && len < cap - 1)
            out[len++] = '&';
        wml_subst(name, value, sizeof(value), CONV_NOESC, var_get);
        len += url_form_encode(value, out + len, cap - len);
        if (len < cap - 1)
            out[len++] = '=';
        wml_subst(dom_attr(kid, AT_VALUE), value, sizeof(value), CONV_NOESC, var_get);
        len += url_form_encode(value, out + len, cap - len);
    }
    out[len] = '\0';
    return len;
}

/* The timer's ticks left into its variable, staged (11.7) */
void nav_timer_save(void)
{
    var_stage_begin();
    if (!browser.timer_active || !browser.card)
        return;
    node_t timer = child_of_type(browser.card, EL_TIMER);
    const char *name = timer ? dom_attr(timer, AT_NAME) : NULL;
    if (!name)
        return;
    char ticks[12];
    snprintf(ticks, sizeof(ticks), "%d", browser.timer_ticks > 0 ? browser.timer_ticks : 0);
    var_stage(name, ticks);
}

/* 11.7: from its variable, else its value (which the variable takes) */
static void timer_start(node_t card)
{
    node_t timer = child_of_type(card, EL_TIMER);
    if (!timer)
        return;
    const char *name = dom_attr(timer, AT_NAME);
    const char *value = var_get(name);
    if (!value || !value[0])
    {
        wml_subst(dom_attr(timer, AT_VALUE), fragment, sizeof(fragment), CONV_NOESC, var_get);
        value = fragment;
    }
    const char *at = value;
    int ticks = 0;
    while (*at >= '0' && *at <= '9')
        ticks = ticks * 10 + *at++ - '0';
    if (at == value || *at)
        return;
    if (value == fragment)
        var_set(name, value);
    if (name || !browser.timer_active)
    {
        browser.timer_ticks = ticks;
        browser.timer_active = ticks > 0;
    }
}

WAP_NOINLINE
static void refresh_now(node_t task)
{
    stage_setvars(task);
    var_stage_commit();
    timer_start(browser.card);
}

/* ---- The history (WML 1.3: 9.6, 12.2) ---- */

/* An entry: the card left and where its view was (Back comes back
 * there); a POST body follows its URL's NUL in the pool */
typedef struct {
    uint16_t url;                       /* pool offset */
    uint16_t scroll;
    node_t   card;
    uint8_t  post_len;
    int8_t   focus;
} history_entry_t;

_Static_assert(HISTORY_POST_MAX <= UINT8_MAX && MAX_FOCUS_ITEMS <= INT8_MAX,
               "a history entry's post_len and focus are 8-bit");

static struct {
    char            pool[HISTORY_POOL_SIZE];
    int             top;
    history_entry_t entry[MAX_HISTORY];
    int             count;
} history;

int nav_history_count(void)
{
    return history.count;
}

void history_reset(void)
{
    history.count = 0;
    history.top = 0;
}

/* The oldest entry out, the pool packed */
static void history_drop_oldest(void)
{
    memmove(history.entry, history.entry + 1, sizeof(history.entry[0]) * (MAX_HISTORY - 1));
    history.count = MAX_HISTORY - 1;
    if (!history.count)
    {
        history.top = 0;
        return;
    }
    int base = history.entry[0].url;
    if (base <= 0)
        return;
    memmove(history.pool, history.pool + base, (size_t)(history.top - base));
    for (int idx = 0; idx < history.count; idx++)
        history.entry[idx].url = (uint16_t)(history.entry[idx].url - base);
    history.top -= base;
}

void nav_push_history(void)
{
    int url_len = (int)strlen(browser.url) + 1;
#if FEATURE_WAP_NETWORK
    int post_len = current_post_len;
#else
    int post_len = 0;
#endif
    if (history.count >= MAX_HISTORY)
        history_drop_oldest();
    if (history.top + url_len + post_len > HISTORY_POOL_SIZE)
    {
        post_len = 0;
        if (history.top + url_len > HISTORY_POOL_SIZE)
            history_reset();
    }
    history_entry_t *entry = &history.entry[history.count++];
    entry->url = (uint16_t)history.top;
    entry->scroll = (uint16_t)browser.scroll;
    entry->card = browser.card;
    entry->post_len = (uint8_t)post_len;
    entry->focus = (int8_t)browser.focus;
    memcpy(history.pool + history.top, browser.url, (size_t)url_len);
#if FEATURE_WAP_NETWORK
    memcpy(history.pool + history.top + url_len, current_post, (size_t)post_len);
#endif
    history.top += url_len + post_len;
}

/* The previous entry: its card (its deck loaded again if another), with
 * the view where it was left; 0 none, -1 its deck failed to load */
static int history_pop(void)
{
    if (!history.count)
        return 0;
    history_entry_t *entry = &history.entry[--history.count];
    const char *url = history.pool + entry->url;
    if (strcmp(url, browser.url))
    {
        int loaded = 0;
#if FEATURE_WAP_NETWORK
        if (is_network_url(url))
        {
            const char *post = entry->post_len ? url + strlen(url) + 1 : NULL;
            loaded = load(url, post, entry->post_len) == 0 ? 1 : -1;
        }
#endif
        if (loaded <= 0)
        {
            history.count++;
            return loaded;
        }
    }
    history.top = entry->url;
    browser.scroll = entry->scroll;
    browser.focus = entry->focus;
    return entry->card;
}

/* ---- Entering a card (WML 1.3: 12.5.1, 12.5.2) ---- */

static void enter_card(node_t card, int forward)
{
    if (!card)
        return;
    var_stage_commit();
    if (forward && (dom.node[card].flags & F_NEWCONTEXT))
    {
        var_clear();
        history_reset();
    }
    browser.card = card;
    if (forward)
    {
        browser.scroll = 0;             /* Back keeps the view history_pop gave */
        browser.focus = -1;
    }
    browser.timer_active = 0;
    nav_card_event(card, forward ? EVENT_FORWARD : EVENT_BACKWARD);
    if (browser.card != card || pending.kind)
        return;                         /* the event navigated */
    timer_start(card);
    form_init_card(card);
}

void nav_enter(node_t card)
{
    enter_card(card, 1);
}

static void back_now(void)
{
    int card = history_pop();
    if (card > 0)
    {
        enter_card((node_t)card, 0);
        return;
    }
#if FEATURE_WAP_NETWORK
    if (card < 0)
    {
        nav_report_error();
        redraw();
    }
#endif
}

#if FEATURE_WAP_NETWORK
/* After a failed link: back to the card it left */
static void restore_now(void)
{
    int card = history_pop();
    if (card < 0)
        nav_report_error();
    if (card > 0)
    {
        browser.card = (node_t)card;
        browser.timer_active = browser.timer_ticks > 0 && child_of_type(card, EL_TIMER);
    }
    redraw();
}

static void enter_fetched(const char *card)
{
    const char *from = history.count ? history.pool + history.entry[history.count - 1].url
                                     : NULL;
    if (from && !access_allowed(from))
    {
        load_fail = LOAD_ACCESS;
        browser.url[0] = '\0';
        pending.kind = NAV_FAIL;
        return;
    }
    browser.mode = MODE_WML_VIEW;
    nav_enter(find_card(card));
}
#endif

/* ---- Tasks (WML 1.3: 9.5) ---- */

static void go_task(node_t task)
{
    char *fields = pending_text.fields;
    stage_setvars(task);
    const char *href = dom_attr(task, AT_HREF);
    if (!href)
        return;
    uint8_t cs = go_charset(dom_attr(task, AT_ACCEPT_CHARSET));
    url_set_charset(cs);
    int fields_len = postfields(task, fields, POSTFIELDS_MAX);
    url_set_charset(dom.charset);
#if FEATURE_WAP_NETWORK
    int unicode = cs == CS_NONE || (cs >= CS_UTF16BE && cs <= CS_UCS4LE);
    wap_set_req_opts(unicode ? CS_UTF8 : cs);
#endif
    const char *method = dom_attr(task, AT_METHOD);
    int is_post = method && (method[0] | 0x20) == 'p';
    wml_subst(href, resolved, sizeof(resolved), CONV_ESCAPE, var_get);
    if (resolved[0] == '#' && !(dom.node[task].flags & F_NOCACHE))
        is_post = fields_len = 0;       /* a card of this deck */
#if FEATURE_WAP_NETWORK
    if (fields_len && !is_post)
    {
        /* a GET carries them in its query */
        char *url = (char *)layout_images;
        int end = (int)strcspn(resolved, "#");
        char join = memchr(resolved, '?', (size_t)end) ? '&' : '?';
        snprintf(url, WAP_MAX_PDU, "%.*s%c%s%s", end, resolved, join, fields, resolved + end);
        snprintf(resolved, sizeof(resolved), "%s", url);
    }
#endif
    go_now(is_post ? fields : NULL, fields_len, dom.node[task].flags);
}

static void task_now(node_t task)
{
    if (!task)
        return;
    switch (dom.node[task].type)
    {
    case EL_GO:
        go_task(task);
        break;
    case EL_PREV:
        stage_setvars(task);
        back_now();
        break;
    case EL_REFRESH:
        refresh_now(task);
        redraw();
        break;
    default:
        break;
    }
}

#if FEATURE_WMLS
/* An href to script.wmls#func(args): runs it; 0 when it is not one
 * (fetched: the deck's fetch turned out to be a script) */
WAP_NOINLINE
static int script_href(char *url, int fetched)
{
    char *hash = strchr(url, '#');
    if (!hash)
        return 0;
    int len = (int)(hash - url);
    int is_script = fetched;
    if (FEATURE_WMLS_TEXT && len > 5 && !strncmp(url + len - 5, ".wmls", 5))
        is_script = 1;
    if (FEATURE_WMLS_BINARY && len > 6 && !strncmp(url + len - 6, ".wmlsc", 6))
        is_script = 1;
    if (!is_script)
        return 0;
    script_call(url, hash, fetched);
    return 1;
}
#endif

#if FEATURE_WAP_NETWORK
/* A link that failed: a script's fetch runs it, else back */
static void link_failed(void)
{
#if FEATURE_WMLS
    if (load_fail == LOAD_SCRIPT && fragment[0])
    {
        history.count--;
        history.top = history.entry[history.count].url;
        resolved[strlen(resolved)] = '#';
        script_href(resolved, 1);
        return;
    }
#endif
    load_failed();
}
#endif

/* The URL and the referer a load reads from the image buffer stay clear
 * of the screen a dialog saves at its end (screens.c) */
#if FEATURE_WAP_NETWORK && FB_SIZE <= WAP_MAX_PDU
_Static_assert(2 * WAP_MAX_URL <= WAP_MAX_PDU - FB_SIZE, "a load's URLs fit the image buffer");
#endif

/* 12.5.1: to the URL in resolved */
static void go_now(const char *body, int len, uint8_t flags)
{
    int absolute = 0;
#if FEATURE_WAP_NETWORK
    absolute = net_is_active() && is_network_url(resolved);
#endif
#if FEATURE_WMLS
    if (!absolute && script_href(resolved, 0))
        return;
#endif
    char *hash = strchr(resolved, '#');
    fragment[0] = '\0';
    if (hash)
    {
        snprintf(fragment, sizeof(fragment), "%s", hash + 1);
        *hash = '\0';
    }
    if (!resolved[0] && !(flags & F_NOCACHE))
    {
        nav_push_history();
        nav_enter(find_card(fragment));
        return;
    }
#if FEATURE_WAP_NETWORK
    if (!absolute && !(net_is_active() && is_network_url(browser.url)))
        return;
    char *url = (char *)layout_images;
    url_resolve(browser.url, resolved, url, WAP_MAX_URL);
    nav_push_history();
    const char *referer = NULL;
    if (flags & F_SENDREFERER)
        referer = url_relative(browser.url, url, url + WAP_MAX_URL, WAP_MAX_URL);
    wap_set_referer(referer);
    uint8_t opts = wap_req_opts() & WAP_REQ_CS;
    wap_set_req_opts(opts | ((flags & F_NOCACHE) ? WAP_REQ_NOCACHE : 0));
    int status = load(url, body, len);
    wap_set_req_opts(opts);
    if (status == 0)
        enter_fetched(fragment);
    else
        pending.kind = NAV_FAIL;
#else
    (void)body;
    (void)len;
#endif
}

static void href_now(const char *href)
{
    wml_subst(href, resolved, sizeof(resolved), CONV_ESCAPE, var_get);
    go_now(NULL, 0, 0);
}

/* The pending slot, run until it is empty */
WAP_NOINLINE
static void nav_run(uint8_t kind, node_t task, const char *href)
{
    pending.kind = kind;
    pending.task = task;
    if (href)
        snprintf(pending_text.href, sizeof(pending_text.href), "%s", href);
    if (pending.busy)
        return;
    for (pending.busy = 1; (kind = pending.kind) != NAV_NONE; pending.busy++)
    {
        pending.kind = NAV_NONE;
#if FEATURE_WAP_NETWORK
        if (kind == NAV_FAIL)
        {
            link_failed();
            var_stage_drop();
            continue;
        }
#endif
        if (pending.busy > MAX_NAVIGATE_HOPS)
        {
            dialog_message("Error", "Too many redirects");
            break;
        }
        if (kind == NAV_TASK)
        {
            task_now(pending.task);
        }
        else
        {
            nav_timer_save();
            if (kind == NAV_HREF)
                href_now(pending_text.href);
            else
                back_now();
        }
        var_stage_drop();
    }
    pending.busy = 0;
}

void nav_href(const char *href)
{
    if (href)
        nav_run(NAV_HREF, 0, href);
}

void nav_back(void)
{
    nav_run(NAV_PREV, 0, NULL);
}

void nav_task(node_t task)
{
    nav_run(NAV_TASK, task, NULL);
}

void nav_cancel(void)
{
    pending.kind = NAV_NONE;
}

void nav_new_context(void)
{
    var_clear();
    history_reset();
    if (pending.kind == NAV_PREV)
        pending.kind = NAV_NONE;
}

void nav_do(node_t node)
{
    if (!node)
        return;
    for (node_t task = dom.node[node].child; task; task = dom.node[task].next)
    {
        if (is_task(dom.node[task].type))
        {
            nav_task(task);
            return;
        }
    }
}

void nav_init(void)
{
#if FEATURE_WAP_NETWORK
    page_reply.body = page_body;
#endif
    history_reset();
}
