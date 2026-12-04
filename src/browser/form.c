/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - Forms (WML 1.3: 11.6 Control Elements): the input's
 * format mask, the select's options and its variables
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "browser/state.h"
#include "ime/ime.h"
#include "text/utf8.h"
#include "wap_scratch.h"

/* ---- 11.6.3 The Input Element: format ---- */

static const char codes[] = "AaNnXxMm";

/* A mask's fixed length: its entries before an n or * entry (which can
 * only end it); -1 when it is not a mask */
static int mask_fixed(const char *fmt)
{
    int count = 0;
    for (const char *at = fmt; *at; count++)
    {
        if (at[0] == '\\' && at[1])
        {
            at++;
            utf8_get(&at);
            continue;
        }
        int counted = at[0] == '*' || (at[0] >= '1' && at[0] <= '9');
        if (counted && at[1] && strchr(codes, at[1]))
            return at[2] ? -1 : count;
        if (!strchr(codes, *at))
            return -1;
        at++;
    }
    return count;
}

/* What position pos takes: a code, FMT_LIT | a literal, 0 nothing (the
 * mask is full); 'M' for no mask */
int format_at(const char *fmt, int pos)
{
    if (!fmt || !fmt[0] || mask_fixed(fmt) < 0)
        return 'M';
    int cur = 0;
    for (const char *at = fmt; *at; )
    {
        if (at[0] == '\\' && at[1])
        {
            at++;
            uint32_t cp = utf8_get(&at);
            if (cur == pos)
                return (int)(cp | FMT_LIT);
            cur++;
            continue;
        }
        if (*at == '*')
            return at[1];
        if (isdigit((uint8_t)*at))
            return pos < cur + (*at - '0') ? at[1] : 0;
        if (cur == pos)
            return *at;
        cur++;
        at++;
    }
    return 0;
}

/* Does the code take ch?  *out is ch as the code shows it (its case) */
int format_code_accepts(char code, char ch, char *out)
{
    uint8_t byte = (uint8_t)ch;
    int ok;
    switch (code)
    {
    case 'A':
    case 'a':
        ok = isalpha(byte) || ispunct(byte);
        break;
    case 'N':
        ok = isdigit(byte);
        break;
    case 'n':
        ok = isdigit(byte) || ispunct(byte);
        break;
    case 'X':
    case 'x':
        ok = isgraph(byte);
        break;
    case 'M':
    case 'm':
        ok = isprint(byte);
        break;
    default:
        return 0;
    }
    if (!ok)
        return 0;
    *out = ch;
    if ((code | 0x20) != 'm' && isalpha(byte))
        *out = (char)((code & 0x20) ? tolower(byte) : toupper(byte));
    return 1;
}

static int position_accepts(int spec, uint32_t cp)
{
    char out;
    if (spec & FMT_LIT)
        return FMT_LIT_CP(spec) == cp;
    if (!spec)
        return 0;
    if (cp >= 0x80)
        return (spec | 0x20) != 'n';
    return format_code_accepts((char)spec, (char)cp, &out) && out == (char)cp;
}

/* Does the value fit the mask (its fixed part filled)? */
int format_accepts(const char *fmt, const char *value)
{
    int fixed = fmt && fmt[0] ? mask_fixed(fmt) : -1;
    if (fixed < 0)
        return 1;
    if (!*value)
        return fmt[0] == '*';
    int pos = 0;
    for (const char *at = value; *at; pos++)
        if (!position_accepts(format_at(fmt, pos), utf8_get(&at)))
            return 0;
    return pos >= fixed;
}

const char *format_mode_label(int spec)
{
    static const char labels[] = "ABC\0abc\0" "123\0#+-\0" "AB1\0ab1\0" "Abc\0abc";
    if (spec & FMT_LIT)
        return "lit";
    const char *code = spec ? strchr(codes, spec) : NULL;
    return code ? labels + 4 * (code - codes) : "";
}

/* ---- 11.6.2 The Select Element ---- */

/* The options, the optgroups' too (to SELECT_GROUP_DEPTH), in order */
int select_flatten(node_t select, node_t *out, int max)
{
    int count = 0, depth = 0;
    node_t node = dom.node[select].child;
    while (node && count < max)
    {
        uint8_t type = dom.node[node].type;
        if (type == EL_OPTION)
            out[count++] = node;
        if (type == EL_OPTGROUP && depth < SELECT_GROUP_DEPTH && dom.node[node].child)
        {
            depth++;
            node = dom.node[node].child;
            continue;
        }
        while (node != select && !dom.node[node].next)
        {
            node = dom.node[node].parent;
            depth--;
        }
        node = node == select ? 0 : dom.node[node].next;
    }
    return count;
}

static int add_once(uint8_t *picked, int count, int ord)
{
    for (int idx = 0; idx < count; idx++)
        if (picked[idx] == ord)
            return count;
    picked[count] = (uint8_t)ord;
    return count + 1;
}

/* "2;4": option numbers (11.6.2.1 iname, ivalue) */
int select_parse_indices(const char *text, int count, uint8_t *picked, int max)
{
    int found = 0;
    while (*text && found < max)
    {
        while (*text == ';' || *text == ' ' || *text == '\t')
            text++;
        if (!*text)
            break;
        int val = 0, digits = 0;
        for (; *text >= '0' && *text <= '9'; text++, digits++)
            val = val * 10 + (*text - '0');
        while (*text == ' ' || *text == '\t')
            text++;
        int whole = digits > 0 && (*text == '\0' || *text == ';');
        if (whole && val >= 1 && val <= count)
            found = add_once(picked, found, val);
        while (*text && *text != ';')
            text++;
    }
    return found;
}

/* The option (its number) whose value, substituted, is text[0..len) */
static int option_of_value(const node_t *options, int count, const char *text, int len)
{
    for (int idx = 0; idx < count; idx++)
    {
        const char *value = dom_attr(options[idx], AT_VALUE);
        char expanded[MAX_VAR_VALUE];
        if (value && strchr(value, '$'))
        {
            wml_subst(value, expanded, sizeof(expanded), CONV_NOESC, var_get);
            value = expanded;
        }
        if (value && (int)strlen(value) == len && !strncmp(value, text, (size_t)len))
            return idx + 1;
    }
    return 0;
}

/* Values ("a;b" when multiple) to option numbers (11.6.2.1 name, value) */
int select_values_to_indices(const char *raw, const node_t *options, int count, int multi,
                             uint8_t *picked, int max)
{
    int found = 0;
    if (!multi)
    {
        int ord = option_of_value(options, count, raw, (int)strlen(raw));
        if (ord)
            picked[found++] = (uint8_t)ord;
        return found;
    }
    for (const char *at = raw; *at && found < max; )
    {
        const char *start = at;
        while (*at && *at != ';')
            at++;
        int ord = option_of_value(options, count, start, (int)(at - start));
        if (*at == ';')
            at++;
        if (ord)
            found = add_once(picked, found, ord);
    }
    return found;
}

/* name: the options' values, ';' between; iname: their numbers ("0" none) */
void select_commit(node_t select, const uint8_t *picked, int count)
{
    const char *name = dom_attr(select, AT_NAME);
    const char *iname = dom_attr(select, AT_INAME);
    int multi = (dom.node[select].flags & F_MULTIPLE) != 0;
    node_t options[MAX_DIR_ENTRIES];
    int total = select_flatten(select, options, MAX_DIR_ENTRIES);
    if (name)
    {
        char buf[MAX_VAR_VALUE];
        int len = 0;
        for (int idx = 0; idx < count; idx++)
        {
            if (picked[idx] < 1 || picked[idx] > total)
                continue;
            const char *value = dom_attr(options[picked[idx] - 1], AT_VALUE);
            int at = len + (len > 0);
            if (value && at < (int)sizeof(buf) - 1)
            {
                int got = wml_subst(value, buf + at, (int)sizeof(buf) - at, CONV_NOESC,
                                    var_get);
                if (got && len)
                    buf[len] = ';';
                if (got)
                    len = at + got;
            }
            if (!multi)
                break;
        }
        buf[len] = '\0';
        var_set(name, buf);
    }
    if (iname)
    {
        char buf[64];
        int len = 0;
        for (int idx = 0; idx < count && len < (int)sizeof(buf) - 8; idx++)
            len += snprintf(buf + len, sizeof(buf) - (size_t)len, "%s%d", len ? ";" : "",
                            picked[idx]);
        if (!len)
            buf[len++] = '0';
        buf[len] = '\0';
        var_set(iname, buf);
    }
}

/* ---- Entering a card (WML 1.3: 11.6.2.1, 11.6.3) ---- */

/* The default option(s): iname's variable, ivalue, name's variable,
 * value, else the first */
WAP_NOINLINE
static void init_select(node_t select)
{
    const char *name = dom_attr(select, AT_NAME);
    const char *value = dom_attr(select, AT_VALUE);
    const char *iname = dom_attr(select, AT_INAME);
    const char *ivalue = dom_attr(select, AT_IVALUE);
    int multi = (dom.node[select].flags & F_MULTIPLE) != 0;
    node_t options[MAX_DIR_ENTRIES];
    int total = select_flatten(select, options, MAX_DIR_ENTRIES);
    if (!total)
        return;
    uint8_t picked[MAX_DIR_ENTRIES];
    char expanded[MAX_VAR_VALUE];
    int count = 0;
    const char *own = iname ? var_get(iname) : NULL;
    if (own && own[0])
        count = select_parse_indices(own, total, picked, MAX_DIR_ENTRIES);
    if (!count && ivalue && ivalue[0])
    {
        wml_subst(ivalue, expanded, sizeof(expanded), CONV_NOESC, var_get);
        count = select_parse_indices(expanded, total, picked, MAX_DIR_ENTRIES);
    }
    own = name ? var_get(name) : NULL;
    if (!count && own && own[0])
        count = select_values_to_indices(own, options, total, multi, picked, MAX_DIR_ENTRIES);
    if (!count && value && value[0])
    {
        wml_subst(value, expanded, sizeof(expanded), CONV_NOESC, var_get);
        count = select_values_to_indices(expanded, options, total, multi, picked,
                                         MAX_DIR_ENTRIES);
    }
    if (!count && !multi)
    {
        picked[0] = 1;
        count = 1;
    }
    if (!multi && count > 1)
        count = 1;
    select_commit(select, picked, count);
}

/* A value its format refuses is cleared; none: the value attribute */
WAP_NOINLINE
static void init_input(node_t input)
{
    const char *name = dom_attr(input, AT_NAME);
    const char *fmt = dom_attr(input, AT_FORMAT);
    const char *initial = dom_attr(input, AT_VALUE);
    const char *own = var_get(name);
    if (!name)
        return;
    if (own && own[0])
    {
        if (format_accepts(fmt, own))
            return;
        var_set(name, "");
    }
    if (!initial)
        return;
    var_set_vdata(name, initial);
    if (!format_accepts(fmt, var_get(name)))
        var_set(name, "");
}

void form_init_card(node_t card)
{
    for (node_t node = dom.node[card].child; node; )
    {
        uint8_t type = dom.node[node].type;
        if (type == EL_INPUT)
            init_input(node);
        else if (type == EL_SELECT)
            init_select(node);
        if (dom.node[node].child)
        {
            node = dom.node[node].child;
            continue;
        }
        while (node != card && !dom.node[node].next)
            node = dom.node[node].parent;
        node = node == card ? 0 : dom.node[node].next;
    }
}

/* ---- The editor and the picker ---- */

void form_open_input(node_t node)
{
    const char *name = dom_attr(node, AT_NAME);
    const char *value = name ? var_get(name) : NULL;
    const char *maxlength = dom_attr(node, AT_MAXLENGTH);
    int limit = maxlength ? atoi(maxlength) : 0;
    browser.input_node = node;
    browser.input_len = value ? utf8_fit(value, (int)sizeof(browser.input) - 1) : 0;
    memcpy(browser.input, value ? value : "", (size_t)browser.input_len);
    browser.input[browser.input_len] = '\0';
    browser.input_max = limit > 0 ? limit : MAX_VAR_VALUE - 1;
    if (browser.input_max > MAX_VAR_VALUE - 1)
        browser.input_max = MAX_VAR_VALUE - 1;
#if FEATURE_T9
    ime_word_reset();
    const char *fmt = dom_attr(node, AT_FORMAT);
    int pos = 0;
    while (format_at(fmt, pos) & FMT_LIT)
        pos++;
    browser.input_mode = format_at(fmt, pos) == 'N' ? INPUT_123 : INPUT_ABC_INIT;
#endif
    browser.key_note = KEY_NOTE_NONE;
    browser.mode = MODE_TEXT_INPUT;
}

static int is_marked(int ord)
{
    return browser.marked[(ord - 1) >> 3] >> ((ord - 1) & 7) & 1;
}

static void toggle_mark(int ord)
{
    browser.marked[(ord - 1) >> 3] ^= (uint8_t)(1 << ((ord - 1) & 7));
}

/* The picker's rows: the options and, as headings, the optgroups */
static void add_rows(node_t select)
{
    int ord = 0, depth = 0;
    node_t node = dom.node[select].child;
    while (node && browser.row_count < MAX_DIR_ENTRIES)
    {
        uint8_t type = dom.node[node].type;
        int into = 0;
        if (type == EL_OPTION)
        {
            browser.rows[browser.row_count].node = node;
            browser.rows[browser.row_count++].ord = (uint8_t)++ ord;
        }
        else if (type == EL_OPTGROUP && depth < SELECT_GROUP_DEPTH)
        {
            browser.rows[browser.row_count].node = node;
            browser.rows[browser.row_count++].ord = 0;
            into = dom.node[node].child != 0;
        }
        if (into)
        {
            depth++;
            node = dom.node[node].child;
            continue;
        }
        while (node != select && !dom.node[node].next)
        {
            node = dom.node[node].parent;
            depth--;
        }
        node = node == select ? 0 : dom.node[node].next;
    }
}

/* The marks from iname's variable, else name's */
static int current_picks(node_t select, uint8_t *picked)
{
    const char *iname = dom_attr(select, AT_INAME);
    const char *own = iname ? var_get(iname) : NULL;
    int options = 0;
    for (int idx = 0; idx < browser.row_count; idx++)
        options += browser.rows[idx].ord != 0;
    if (own && own[0])
    {
        int count = select_parse_indices(own, options, picked, MAX_DIR_ENTRIES);
        if (count)
            return count;
    }
    const char *name = dom_attr(select, AT_NAME);
    own = name ? var_get(name) : NULL;
    if (!own || !own[0])
        return 0;
    node_t flat[MAX_DIR_ENTRIES];
    int total = select_flatten(select, flat, MAX_DIR_ENTRIES);
    return select_values_to_indices(own, flat, total, browser.multi, picked, MAX_DIR_ENTRIES);
}

void form_open_select(node_t node)
{
    uint8_t *picked = wap_scratch.picks;
    browser.select_node = node;
    browser.row_count = 0;
    browser.row_selected = 0;
    browser.row_scroll = 0;
    browser.multi = (dom.node[node].flags & F_MULTIPLE) != 0;
    memset(browser.marked, 0, sizeof(browser.marked));
    add_rows(node);
    int count = current_picks(node, picked);
    int first = -1;
    for (int pick = 0; pick < count; pick++)
    {
        for (int idx = 0; idx < browser.row_count; idx++)
        {
            if (browser.rows[idx].ord != picked[pick])
                continue;
            if (browser.multi || first < 0)
                toggle_mark(picked[pick]);
            if (first < 0)
                first = idx;
            break;
        }
    }
    for (int idx = 0; first < 0 && idx < browser.row_count; idx++)
        if (browser.rows[idx].ord)
            first = idx;
    browser.row_selected = first < 0 ? 0 : first;
    browser.mode = MODE_SELECT_MENU;
}

/* Select on a row: a single select picks it and closes; a multiple one
 * toggles its mark.  Then the option's onpick (11.6.2.2). */
void form_pick(void)
{
    int row = browser.row_selected;
    if (row < 0 || row >= browser.row_count || !browser.rows[row].ord)
        return;
    node_t option = browser.rows[row].node;
    const char *onpick = dom_attr(option, AT_ONPICK);
    node_t task = onpick ? 0 : nav_event_task(option, "onpick");
    uint8_t picked[MAX_DIR_ENTRIES];
    int count = 0;
    if (browser.multi)
    {
        toggle_mark(browser.rows[row].ord);
        for (int idx = 0; idx < browser.row_count && count < MAX_DIR_ENTRIES; idx++)
        {
            int ord = browser.rows[idx].ord;
            if (ord && is_marked(ord))
                picked[count++] = (uint8_t)ord;
        }
        select_commit(browser.select_node, picked, count);
    }
    else
    {
        picked[0] = browser.rows[row].ord;
        select_commit(browser.select_node, picked, 1);
        browser.mode = MODE_WML_VIEW;
    }
    if (!onpick && !task)
        return;
    browser.mode = MODE_WML_VIEW;
    if (onpick)
        nav_href(onpick);
    else
        nav_task(task);
}
