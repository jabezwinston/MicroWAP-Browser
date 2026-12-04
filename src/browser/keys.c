/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - Keys: what each one does on each screen
 *
 * One entry point, wap_key; each key changes the state for the screen
 * it is on, and one repaint follows.  The editors share the text
 * operations: an input's buffer with its format mask, or a plain buffer
 * with a cursor (the URL bar, a setting).
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "browser/state.h"
#include "ime/ime.h"
#include "text/utf8.h"
#include "ui/browser.h"
#include "wap_scratch.h"

#define GATEWAY_ROWS (3 + FEATURE_WTLS)

/* ---- The input's buffer ---- */

static int input_pos(void)
{
    return utf8_count(browser.input, browser.input_len);
}

static int input_room(void)
{
    return input_pos() < browser.input_max && browser.input_len < (int)sizeof(browser.input) - 1;
}

static void input_put(uint32_t cp)
{
    browser.input_len += utf8_put(browser.input, browser.input_len,
                                  (int)sizeof(browser.input) - 1, cp);
    browser.input[browser.input_len] = '\0';
}

static void input_unput(void)
{
    browser.input_len = utf8_prev(browser.input, browser.input_len);
    browser.input[browser.input_len] = '\0';
}

static const char *input_format(void)
{
    return dom_attr(browser.input_node, AT_FORMAT);
}

/* The mask's literals at the cursor go in by themselves */
static void input_put_literals(const char *fmt)
{
    int spec;
    while (input_room() && ((spec = format_at(fmt, input_pos())) & FMT_LIT))
    {
        int before = browser.input_len;
        input_put(FMT_LIT_CP(spec));
        if (browser.input_len == before)
            break;
    }
}

/* A typed character through the mask */
static void input_typed(char ch)
{
    const char *fmt = input_format();
    input_put_literals(fmt);
    int spec = format_at(fmt, input_pos());
    if (spec && format_code_accepts((char)spec, ch, &ch) && input_room())
        input_put((uint8_t)ch);
}

/* ---- Activating the focused item ---- */

static void activate(int item)
{
    if (item < 0 || item >= browser.page.focus_count)
        return;
    node_t node = browser.page.focus[item].node;
    switch (dom.node[node].type)
    {
    case EL_A:
        nav_href(dom_attr(node, AT_HREF));
        break;
    case EL_ANCHOR:
        for (node_t kid = dom.node[node].child; kid; kid = dom.node[kid].next)
        {
            uint8_t type = dom.node[kid].type;
            if (type == EL_GO || type == EL_PREV || type == EL_REFRESH || type == EL_NOOP)
            {
                nav_task(kid);
                return;
            }
        }
        break;
    case EL_INPUT:
        form_open_input(node);
        break;
    case EL_SELECT:
        form_open_select(node);
        break;
    default:
        break;
    }
}

/* ---- T9 and multitap ---- */

#if FEATURE_T9
/* The positions ahead the mask leaves for letters (a T9 word's room) */
static int letters_left(void)
{
    const char *fmt = input_format();
    int count = 0;
    for (int pos = input_pos(); ; pos++)
    {
        int spec = format_at(fmt, pos);
        if (!spec)
            break;
        if (spec & FMT_LIT)
            continue;
        if (!strchr("AaXxMm", (char)spec) || ++count > IME_WORD_MAX)
            break;
    }
    return count;
}
#endif

/* A letter in the input mode's case (Abc: capital at a word's start) */
char keys_apply_case(char ch)
{
#if FEATURE_T9
    if (browser.input_mode == INPUT_ABC_UPPER)
        return (char)toupper((uint8_t)ch);
    if (browser.input_mode != INPUT_ABC_INIT)
        return ch;
    int before = ime_char_active() ? browser.input_len - 2 : browser.input_len - 1;
    if (before < 0 || browser.input[before] == ' ')
        return (char)toupper((uint8_t)ch);
#endif
    return ch;
}

/* A plain buffer (the URL bar, a setting): its text, length, cursor */
static int plain_buffer(char **buf, int **len, int **cursor, int *cap)
{
#if FEATURE_WAP_NETWORK
    if (browser.mode == MODE_URL_BAR)
    {
        *buf = browser.address;
        *len = &browser.address_len;
        *cursor = &browser.cursor;
        *cap = WAP_MAX_URL;
        return 1;
    }
#if FEATURE_WSP_GATEWAY
    if (browser.mode == MODE_SETTINGS_INPUT)
    {
        *buf = browser.input;
        *len = &browser.input_len;
        *cursor = &browser.cursor;
        *cap = MAX_VAR_VALUE;
        return 1;
    }
#endif
#endif
    (void)buf;
    (void)len;
    (void)cursor;
    (void)cap;
    return 0;
}

static void clear_status(void)
{
#if FEATURE_WAP_NETWORK
    if (browser.mode == MODE_URL_BAR)
        browser.address_status[0] = '\0';
#endif
}

#if FEATURE_WAP_NETWORK || FEATURE_T9
static int buf_insert(char *buf, int *len, int *cursor, int cap, char ch)
{
    if (*len >= cap - 1)
        return 0;
    memmove(buf + *cursor + 1, buf + *cursor, (size_t)(*len - *cursor));
    buf[(*cursor)++] = ch;
    buf[++*len] = '\0';
    return 1;
}

static int buf_backspace(char *buf, int *len, int *cursor)
{
    if (*cursor == 0)
        return 0;
    int from = utf8_prev(buf, *cursor);
    memmove(buf + from, buf + *cursor, (size_t)(*len - *cursor));
    *len -= *cursor - from;
    *cursor = from;
    buf[*len] = '\0';
    return 1;
}
#endif

#if FEATURE_T9
/* The T9 word into the editor, through the input's mask */
static void confirm_word(void)
{
    char *buf;
    int *len, *cursor, cap;
    const char *word = ime_word_candidate();
    if (!word)
        word = ime_word_default();
    if (plain_buffer(&buf, &len, &cursor, &cap))
    {
        for (int idx = 0; word[idx]; idx++)
            buf_insert(buf, len, cursor, cap, word[idx]);
        ime_word_reset();
        return;
    }
    const char *fmt = input_format();
    for (int idx = 0; word[idx] && input_room(); idx++)
    {
        char shown = word[idx];
        if (!fmt || !fmt[0])
        {
            input_put((uint8_t)shown);
            continue;
        }
        input_put_literals(fmt);
        int spec = format_at(fmt, input_pos());
        if (!spec || !input_room() || !format_code_accepts((char)spec, word[idx], &shown))
            break;
        input_put((uint8_t)shown);
    }
    ime_word_reset();
}

/* The letter pending and the word composed go in: 1 for a word */
static int ime_flush(void)
{
    if (ime_char_active())
        ime_char_commit();
    if (!ime_word_active())
        return 0;
    confirm_word();
    return 1;
}

static void plain_letter(char ch, int cycle)
{
    char *buf;
    int *len, *cursor, cap;
    if (!plain_buffer(&buf, &len, &cursor, &cap))
        return;
    if (!cycle)
        buf_insert(buf, len, cursor, cap, ch);
    else if (*cursor > 0)
        buf[*cursor - 1] = ch;
    clear_status();
}
#endif

/* ---- Lists, the card ---- */

static void list_prev(int *selected)
{
    if (*selected > 0)
        (*selected)--;
}

WAP_NOINLINE
static void list_next(int *selected, int total)
{
    if (*selected < total - 1)
        (*selected)++;
}

static void picker_move(int dir)
{
    int row = browser.row_selected;
    do
    {
        row += dir;
    }
    while (row >= 0 && row < browser.row_count && !browser.rows[row].ord);
    if (row >= 0 && row < browser.row_count && browser.rows[row].ord)
        browser.row_selected = row;
}

/* Focus order (WML 1.3: 11.6.1 tabindex): by tabindex (none last), then
 * by place */
static long focus_key(int item)
{
    int tab = browser.page.focus[item].tabindex;
    return (long)(tab ? tab : 0x7fff) << 16 | (long)item;
}

static int focus_step(int from, int forward)
{
    long from_key = forward ? -1L : 0x7fffffffL;
    int best = -1;
    long best_key = 0;
    if (from >= 0)
        from_key = focus_key(from);
    for (int item = 0; item < browser.page.focus_count; item++)
    {
        long key = focus_key(item);
        int beyond = forward ? key > from_key : key < from_key;
        int closer = best < 0 || (forward ? key < best_key : key > best_key);
        if (item != from && beyond && closer)
        {
            best = item;
            best_key = key;
        }
    }
    return best;
}

static int focus_y(int item)
{
    return browser.page.focus[item].y;
}

/* Up: the previous item in view (a line above), else a line up, else the
 * text page's window back */
static void card_up(void)
{
    int prev = browser.focus >= 0 ? focus_step(browser.focus, 0) : -1;
    if (prev >= 0 && focus_y(prev) >= browser.scroll - CHAR_HEIGHT)
    {
        browser.focus = prev;
        screen_focus_visible();
        return;
    }
    if (browser.scroll <= 0)
    {
        nav_text_page(1);
        return;
    }
    browser.scroll -= CHAR_HEIGHT;
    if (browser.scroll < 0)
        browser.scroll = 0;
    if (browser.focus >= 0 && focus_y(browser.focus) >= browser.scroll + VIEW_H)
        browser.focus = -1;
}

static void card_down(void)
{
    int can_scroll = browser.scroll + VIEW_H < browser.page.content_height;
    int next = focus_step(browser.focus, 1);
    while (browser.focus < 0 && next >= 0 && focus_y(next) + CHAR_HEIGHT <= browser.scroll)
        next = focus_step(next, 1);
    if (next >= 0 && (focus_y(next) + CHAR_HEIGHT <= browser.scroll + VIEW_H + CHAR_HEIGHT ||
                      !can_scroll))
    {
        browser.focus = next;
        screen_focus_visible();
        return;
    }
    if (!can_scroll)
    {
        nav_text_page(0);
        return;
    }
    browser.scroll += CHAR_HEIGHT;
    if (browser.focus >= 0 && focus_y(browser.focus) + CHAR_HEIGHT <= browser.scroll)
        browser.focus = -1;
}

#if FEATURE_WAP_NETWORK
static void cursor_move(int dir)
{
    char *buf;
    int *len, *cursor, cap;
#if FEATURE_T9
    ime_flush();
#endif
    if (!plain_buffer(&buf, &len, &cursor, &cap))
        return;
    if (dir < 0)
    {
        *cursor = utf8_prev(buf, *cursor);
        return;
    }
    if (*cursor < *len)
    {
        uint32_t cp;
        *cursor += utf8_dec(buf + *cursor, *len - *cursor, &cp);
    }
}
#endif

static int in_editor(void)
{
    uint8_t mode = browser.mode;
    return mode == MODE_TEXT_INPUT || mode == MODE_URL_BAR || mode == MODE_SETTINGS_INPUT;
}

/* A key's start: none while loading; the splash goes on any key */
static int key_ignored(void)
{
    if (wap_loading_active())
        return 1;
    browser.key_note = (uint8_t)((browser.key_note & KEY_NOTE_ARM) >> 1);
    if (browser.mode != MODE_SPLASH)
        return 0;
    boot_finish();
    return 1;
}

/* ---- Up and down ---- */

static void key_vertical(int dir)
{
    switch (browser.mode)
    {
    case MODE_HOME:
        home_move(dir);
        break;
    case MODE_MAIN_MENU:
        if (dir < 0)
            list_prev(&browser.menu_selected);
        else
            list_next(&browser.menu_selected, screen_main_count());
        break;
    case MODE_WML_VIEW:
        if (dir < 0)
            card_up();
        else
            card_down();
        break;
    case MODE_SELECT_MENU:
        picker_move(dir);
        break;
    case MODE_OPTIONS_MENU:
        if (dir < 0)
            list_prev(&browser.menu_selected);
        else
            list_next(&browser.menu_selected, browser.page.do_total);
        break;
#if FEATURE_T9
    case MODE_SPECIAL_CHARS:
        if (dir < 0)
            list_prev(&browser.char_selected);
        else
            list_next(&browser.char_selected, SPECIAL_CHAR_COUNT);
        break;
#endif
#if FEATURE_WSP_GATEWAY
    case MODE_PROTOCOL_MENU:
    case MODE_GATEWAY_MENU:
        if (dir < 0)
            list_prev(&browser.menu_selected);
        else
            list_next(&browser.menu_selected,
                      browser.mode == MODE_PROTOCOL_MENU ? 2 : GATEWAY_ROWS);
        break;
    case MODE_SETTINGS_INPUT:
#endif
#if FEATURE_WAP_NETWORK
    case MODE_URL_BAR:
        cursor_move(dir);
        break;
#endif
    default:
        break;
    }
}

/* ---- Select (the left soft key's on most screens) ---- */

#if FEATURE_WSP_GATEWAY
static void restart_gateway(void)
{
    net_shutdown();
    net_init(wap_gateway_host(), wap_gateway_cl_port(), wap_gateway_co_port());
}

static void edit_setting(uint8_t field)
{
    browser.field = field;
    if (field == FIELD_GW_HOST)
    {
        snprintf(browser.input, sizeof(browser.input), "%s", wap_gateway_host());
    }
    else
    {
        int port = field == FIELD_GW_PORT ? wap_gateway_cl_port() : wap_gateway_co_port();
        snprintf(browser.input, sizeof(browser.input), "%d", port);
    }
    browser.input_len = (int)strlen(browser.input);
    browser.cursor = browser.input_len;
#if FEATURE_T9
    ime_word_reset();
    browser.input_mode = field == FIELD_GW_HOST ? INPUT_ABC_LOWER : INPUT_123;
#endif
    browser.mode = MODE_SETTINGS_INPUT;
}

static void select_protocol(void)
{
    if (browser.menu_selected == 0)
    {
        restart_gateway();
        browser.menu_selected = 0;
        browser.menu_scroll = 0;
        browser.mode = MODE_GATEWAY_MENU;
        return;
    }
#if FEATURE_HTTP_CLIENT
    net_shutdown();
    net_init_direct();
#endif
    browser.menu_selected = screen_main_index(MAIN_PROTOCOL);
    browser.mode = MODE_MAIN_MENU;
}

static void commit_setting(void)
{
    int port = atoi(browser.input);
    int ok = port > 0 && port <= 65535;
    if (browser.field == FIELD_GW_HOST)
    {
        wap_set_gateway(browser.input, wap_gateway_cl_port());
        ok = 1;
    }
    else if (ok && browser.field == FIELD_GW_PORT)
    {
        wap_set_gateway(wap_gateway_host(), (uint16_t)port);
    }
    else if (ok)
    {
        wap_set_gateway_co_port((uint16_t)port);
    }
    if (ok)
        restart_gateway();
    browser.menu_selected = browser.field;
    browser.mode = MODE_GATEWAY_MENU;
}
#endif

#if FEATURE_WAP_NETWORK
void keys_open_address(int back)
{
    browser.address_back = (uint8_t)back;
    browser.address_status[0] = '\0';
    if (browser.address_len == 0)
    {
        snprintf(browser.address, WAP_MAX_URL, "http://");
        browser.address_len = 7;
    }
    browser.cursor = browser.address_len;
#if FEATURE_T9
    ime_word_reset();
    browser.input_mode = INPUT_ABC_LOWER;
#endif
    browser.mode = MODE_URL_BAR;
}

/* Go: the address (http:// put in front of a bare one) */
static void go_address(void)
{
#if FEATURE_T9
    if (ime_word_active())
        confirm_word();
#endif
    if (browser.address_len <= 0)
        return;
    char *url = wap_scratch.layout.url;
    int bare = strncmp(browser.address, "http://", 7) && strncmp(browser.address, "https://", 8);
    snprintf(url, WAP_MAX_URL, "%s%s", bare ? "http://" : "", browser.address);
    int status = nav_open(url);
    char *line = browser.address_status;
    if (status == -2)
        snprintf(line, URL_STATUS_LEN, "No WML cards");
    else if (status != 0 && nav_cancelled())
        line[0] = '\0';
    else if (status != 0)
        snprintf(line, URL_STATUS_LEN, "%s", nav_error());
}
#else
void keys_open_address(int back)
{
    (void)back;
}
#endif

/* OK on an input: its value, if its format and emptyok allow it */
static void commit_input(void)
{
#if FEATURE_T9
    if (ime_flush())
        return;
#endif
    node_t input = browser.input_node;
    uint8_t empty = 0;
    if (!browser.input[0])
        empty = dom.node[input].flags & (F_EMPTYOK | F_EMPTYNO);
    int refused = empty ? empty == F_EMPTYNO : !format_accepts(input_format(), browser.input);
    if (refused)
    {
        browser.key_note = KEY_NOTE_REQUIRED;
        return;
    }
    const char *name = dom_attr(input, AT_NAME);
    if (name)
        var_set(name, browser.input);
    browser.mode = MODE_WML_VIEW;
}

static void select_main_item(void)
{
    int item = screen_main_item(browser.menu_selected);
#if FEATURE_WAP_NETWORK
    if (item == MAIN_URL)
        keys_open_address(MODE_MAIN_MENU);
    if (item == MAIN_ADD_BM || item == MAIN_DEL_BM || item == MAIN_REMOVE)
        home_menu_do(item);
#endif
#if FEATURE_WSP_GATEWAY
    if (item == MAIN_PROTOCOL)
    {
        browser.menu_selected = 0;
        browser.menu_scroll = 0;
        browser.mode = MODE_PROTOCOL_MENU;
    }
#endif
    if (item == MAIN_ABOUT)
        dialog_message(WAP_PRODUCT_NAME, "Version " WAP_VERSION "\n" WAP_COPYRIGHT "\n"
                       WAP_LICENSE);
}

static void key_char(char ch);

static void key_select(void)
{
    switch (browser.mode)
    {
    case MODE_HOME:
        home_select();
        break;
    case MODE_MAIN_MENU:
        select_main_item();
        break;
#if FEATURE_WSP_GATEWAY
    case MODE_PROTOCOL_MENU:
        select_protocol();
        break;
    case MODE_GATEWAY_MENU:
        if (FEATURE_WTLS && browser.menu_selected == 3)
        {
            wap_set_gateway_secure(!wap_gateway_secure());
            break;
        }
        edit_setting((uint8_t)(browser.menu_selected <= FIELD_GW_CO_PORT
                               ? browser.menu_selected : FIELD_GW_HOST));
        break;
    case MODE_SETTINGS_INPUT:
#if FEATURE_T9
        if (ime_flush())
            break;
#endif
        commit_setting();
        break;
#endif
    case MODE_WML_VIEW:
        if (browser.focus >= 0 && browser.focus < browser.page.focus_count)
            activate(browser.focus);
        else if (browser.page.do_type[DO_ACCEPT])
            nav_do(browser.page.do_type[DO_ACCEPT]);
        break;
    case MODE_TEXT_INPUT:
        commit_input();
        break;
    case MODE_SELECT_MENU:
        form_pick();
        break;
    case MODE_OPTIONS_MENU:
        if (browser.menu_selected >= 0 && browser.menu_selected < browser.page.do_total)
        {
            browser.mode = MODE_WML_VIEW;
            nav_do(browser.page.do_list[browser.menu_selected]);
        }
        break;
#if FEATURE_T9
    case MODE_SPECIAL_CHARS:
        browser.mode = browser.char_back;
        if (browser.char_selected >= 0 && browser.char_selected < SPECIAL_CHAR_COUNT)
            key_char(special_chars[browser.char_selected]);
        break;
#endif
#if FEATURE_WAP_NETWORK
    case MODE_URL_BAR:
        go_address();
        break;
#endif
    default:
        break;
    }
}

static void key_left_soft(void)
{
    if (browser.mode == MODE_HOME)
    {
        home_menu_open();
        browser.menu_selected = 0;
        browser.menu_scroll = 0;
        browser.mode = MODE_MAIN_MENU;
        return;
    }
    if (browser.mode != MODE_WML_VIEW)
    {
        key_select();
        return;
    }
    if (browser.page.do_total == 1)
    {
        nav_do(browser.page.do_list[0]);
    }
    else if (browser.page.do_total > 1)
    {
        browser.menu_selected = 0;
        browser.menu_scroll = 0;
        browser.mode = MODE_OPTIONS_MENU;
    }
}

/* ---- Back (the right soft key's on most screens) ---- */

/* Back in an editor: the pending letter or the word's last key, else
 * the character before the cursor, else out */
static void back_input(void)
{
#if FEATURE_T9
    if (ime_char_active())
    {
        if (browser.input_len > 0)
            input_unput();
        ime_char_commit();
        return;
    }
    if (ime_word_active())
    {
        ime_word_backspace();
        return;
    }
#endif
    if (browser.input_len <= 0)
    {
        browser.mode = MODE_WML_VIEW;
        return;
    }
    const char *fmt = input_format();
    input_unput();
    while (browser.input_len > 0 && (format_at(fmt, input_pos() - 1) & FMT_LIT))
        input_unput();
}

#if FEATURE_WAP_NETWORK
static void back_plain(void)
{
    char *buf;
    int *len, *cursor, cap;
    if (!plain_buffer(&buf, &len, &cursor, &cap))
        return;
#if FEATURE_T9
    if (ime_char_active())
    {
        buf_backspace(buf, len, cursor);
        ime_char_commit();
        clear_status();
        return;
    }
    if (ime_word_active())
    {
        ime_word_backspace();
        clear_status();
        return;
    }
#endif
    if (*len > 0)
    {
        buf_backspace(buf, len, cursor);
        clear_status();
        return;
    }
    if (browser.mode == MODE_URL_BAR)
    {
        browser.mode = browser.address_back;
        if (browser.mode == MODE_MAIN_MENU)
            browser.menu_selected = screen_main_index(MAIN_URL);
        return;
    }
#if FEATURE_WSP_GATEWAY
    browser.menu_selected = browser.field;
    browser.mode = MODE_GATEWAY_MENU;
#endif
}
#endif

static void key_back(void)
{
    switch (browser.mode)
    {
    case MODE_MAIN_MENU:
        browser.mode = MODE_HOME;
        break;
    case MODE_WML_VIEW:
        if (nav_history_count() > 0)
        {
            nav_back();
            break;
        }
        home_reset();
        browser.mode = MODE_HOME;
        break;
    case MODE_TEXT_INPUT:
        back_input();
        break;
    case MODE_SELECT_MENU:
    case MODE_OPTIONS_MENU:
        browser.mode = MODE_WML_VIEW;
        break;
    case MODE_SPECIAL_CHARS:
        browser.mode = FEATURE_T9 ? browser.char_back : MODE_TEXT_INPUT;
        break;
#if FEATURE_WAP_NETWORK
    case MODE_SETTINGS_INPUT:
    case MODE_URL_BAR:
        back_plain();
        break;
#endif
#if FEATURE_WSP_GATEWAY
    case MODE_PROTOCOL_MENU:
    case MODE_GATEWAY_MENU:
        browser.menu_selected = screen_main_index(MAIN_PROTOCOL);
        browser.mode = MODE_MAIN_MENU;
        break;
#endif
    default:
        break;
    }
}

/* Back: a fetch's Cancel while loading */
static int back_pressed(void)
{
    if (wap_loading_active())
    {
        loading_cancel();
        return 0;
    }
    if (key_ignored())
        return 0;
    key_back();
    return 1;
}

/* The right soft key: the card's prev <do>, else Back (armed for a long
 * press to clear an editor) */
static int key_right_soft(void)
{
    if (!wap_loading_active() && browser.mode == MODE_WML_VIEW && browser.page.do_type[DO_PREV])
    {
        nav_do(browser.page.do_type[DO_PREV]);
        return 1;
    }
    if (!wap_loading_active() && in_editor())
        browser.key_note = KEY_NOTE_ARM;
    return back_pressed();
}

/* Held after a press that armed it: the editor cleared */
static int key_right_soft_long(void)
{
    char *buf;
    int *len, *cursor, cap;
    if (browser.key_note != KEY_NOTE_CLEAR)
        return 0;
    if (!plain_buffer(&buf, &len, &cursor, &cap))
    {
        if (browser.mode != MODE_TEXT_INPUT)
            return 0;
        buf = browser.input;
        len = cursor = &browser.input_len;
    }
#if FEATURE_T9
    ime_word_reset();
#endif
    buf[0] = '\0';
    *len = *cursor = 0;
    return 1;
}

/* ---- Characters and digits ---- */

static void key_char(char ch)
{
#if FEATURE_T9
    if (ch == '*' && browser.input_mode == INPUT_123)
        ch = '.';
#endif
    if (browser.mode == MODE_TEXT_INPUT)
    {
#if FEATURE_T9
        if (ime_flush() && ch == ' ')
        {
            /* a space confirms the word, then goes in itself */
            int spec = format_at(input_format(), input_pos());
            if (spec && format_code_accepts((char)spec, ch, &ch) && input_room())
                input_put((uint8_t)ch);
            return;
        }
#endif
        input_typed(ch);
        return;
    }
#if FEATURE_WAP_NETWORK
    char *buf;
    int *len, *cursor, cap;
    if (!plain_buffer(&buf, &len, &cursor, &cap))
        return;
#if FEATURE_T9
    if (ime_flush() && ch == ' ')
    {
        buf_insert(buf, len, cursor, cap, ' ');
        clear_status();
        return;
    }
#endif
    if (buf_insert(buf, len, cursor, cap, ch))
        clear_status();
#endif
}

/* A digit picks a list's numbered row: 1 when the screen is a list */
static int list_digit(int digit)
{
    int number = digit ? digit : 10;
    int total;
#if FEATURE_T9
    if (browser.mode == MODE_SPECIAL_CHARS)
    {
        int idx = browser.char_selected / SPECIAL_CHAR_COLS * SPECIAL_CHAR_COLS + digit - 1;
        if (digit >= 1 && digit <= SPECIAL_CHAR_COLS && idx < SPECIAL_CHAR_COUNT)
        {
            browser.char_selected = idx;
            key_select();
        }
        return 1;
    }
#endif
    switch (browser.mode)
    {
    case MODE_MAIN_MENU:
        total = screen_main_count();
        break;
    case MODE_OPTIONS_MENU:
        total = browser.page.do_total;
        break;
#if FEATURE_WSP_GATEWAY
    case MODE_PROTOCOL_MENU:
        total = 2;
        break;
    case MODE_GATEWAY_MENU:
        total = GATEWAY_ROWS;
        break;
#endif
    case MODE_SELECT_MENU:
        for (int row = 0; row < browser.row_count; row++)
        {
            if (browser.rows[row].ord == number)
            {
                browser.row_selected = row;
                key_select();
                break;
            }
        }
        return 1;
    default:
        return 0;
    }
    if (number <= total)
    {
        browser.menu_selected = number - 1;
        key_select();
    }
    return 1;
}

#if FEATURE_T9
/* A keypad digit in an editor: a T9 key, a multitap letter, or the digit */
static int editor_digit(int digit)
{
    int plain = browser.mode != MODE_TEXT_INPUT;
    if (browser.input_mode == INPUT_T9 && digit >= 2 && digit <= 9)
    {
        if (ime_char_active())
            ime_char_commit();
        int keys = ime_word_active() ? (int)strlen(ime_word_digits()) : 0;
        if (plain || keys < letters_left())
        {
            ime_word_press(digit);
            return 1;
        }
    }
    if (ime_word_active())
        confirm_word();
    int abc = browser.input_mode == INPUT_ABC_INIT || browser.input_mode == INPUT_ABC_LOWER ||
              browser.input_mode == INPUT_ABC_UPPER;
    if (!abc)
        return 0;
    int cycle;
    char raw = ime_char_press(digit, &cycle);
    if (!raw)
        return 0;
    char ch = keys_apply_case(raw);
    if (plain)
    {
        plain_letter(ch, cycle);
        return 1;
    }
    if (cycle)
    {
        if (browser.input_len > 0)
            browser.input[browser.input_len - 1] = ch;
        return 1;
    }
    const char *fmt = input_format();
    input_put_literals(fmt);
    int spec = format_at(fmt, input_pos());
    if (spec && format_code_accepts((char)spec, ch, &ch))
    {
        if (input_room())
            input_put((uint8_t)ch);
    }
    else
    {
        ime_char_commit();
    }
    return 1;
}
#endif

static void key_digit(int digit)
{
    if (in_editor())
    {
#if FEATURE_T9
        if (editor_digit(digit))
            return;
#endif
        key_char((char)('0' + digit));
        return;
    }
    if (list_digit(digit) || browser.mode != MODE_WML_VIEW)
        return;
    /* the accesskey of an a or an anchor (WML 1.3: 9.8, 9.9) */
    for (int item = 0; item < browser.page.focus_count; item++)
    {
        const char *key = dom_attr(browser.page.focus[item].node, AT_ACCESSKEY);
        if (key && key[0] == '0' + digit)
        {
            browser.focus = item;
            screen_focus_visible();
            activate(item);
            return;
        }
    }
}

/* Held: the digit itself, in place of the letter or the word */
static int key_digit_long(int digit)
{
    if (digit < 0 || digit > 9 || !in_editor())
        return 0;
#if FEATURE_T9
    char ch = (char)('0' + digit);
    if (ime_char_active())
    {
        char *buf;
        int *len, *cursor, cap;
        if (browser.mode == MODE_TEXT_INPUT)
        {
            if (browser.input_len > 0)
                input_unput();
            ime_char_commit();
            if (input_room())
                input_put((uint8_t)ch);
            return 1;
        }
        if (!plain_buffer(&buf, &len, &cursor, &cap))
            return 0;
        buf_backspace(buf, len, cursor);
        ime_char_commit();
        buf_insert(buf, len, cursor, cap, ch);
        clear_status();
        return 1;
    }
    if (ime_word_active())
    {
        ime_word_reset();
        key_char(ch);
        return 1;
    }
#endif
    return 0;
}

/* ---- # and * ---- */

static uint8_t hash_address = 1;

void keys_set_hash_address(int on)
{
    hash_address = (uint8_t)(on != 0);
}

/* The URL bar, from a screen that has one */
static int key_address(void)
{
#if FEATURE_WAP_NETWORK
    switch (browser.mode)
    {
    case MODE_WML_VIEW:
    case MODE_HOME:
    case MODE_MAIN_MENU:
        keys_open_address(browser.mode);
        return 1;
    case MODE_OPTIONS_MENU:
        keys_open_address(MODE_WML_VIEW);
        return 1;
    default:
        return 0;
    }
#else
    return 0;
#endif
}

/* # held: 123 in an editor, else the URL bar */
static int key_hash_long(void)
{
    if (!in_editor())
        return hash_address ? key_address() : 0;
#if FEATURE_T9
    ime_flush();
    browser.input_mode = INPUT_123;
    return 1;
#else
    return 0;
#endif
}

/* #: the next input mode; the row above on the characters */
static int key_hash(void)
{
#if FEATURE_T9
    if (browser.mode == MODE_SPECIAL_CHARS)
    {
        if (browser.char_selected >= SPECIAL_CHAR_COLS)
            browser.char_selected -= SPECIAL_CHAR_COLS;
        return 1;
    }
    if (!in_editor())
    {
#if PLATFORM_ESP32
        key_select();
        return 1;
#else
        return 0;
#endif
    }
    ime_flush();
    browser.input_mode = browser.input_mode == INPUT_123 ? INPUT_T9 : browser.input_mode + 1;
    return 1;
#else
    return 0;
#endif
}

/* *: the next T9 word, '.' in 123, else the special characters */
static int key_star(void)
{
#if FEATURE_T9
    if (browser.mode == MODE_SPECIAL_CHARS)
    {
        if (browser.char_selected + SPECIAL_CHAR_COLS < SPECIAL_CHAR_COUNT)
            browser.char_selected += SPECIAL_CHAR_COLS;
        else if (browser.char_selected < SPECIAL_CHAR_COUNT - 1)
            browser.char_selected = SPECIAL_CHAR_COUNT - 1;
        return 1;
    }
    if (!in_editor())
        return 0;
    if (browser.input_mode == INPUT_T9 && ime_word_active())
    {
        ime_word_next();
        return 1;
    }
    if (browser.input_mode == INPUT_123)
    {
        key_char('.');
        return 1;
    }
    ime_flush();
    browser.char_selected = 0;
    browser.char_scroll = 0;
    browser.char_back = browser.mode;
    browser.mode = MODE_SPECIAL_CHARS;
    return 1;
#else
    return 0;
#endif
}

/* ---- The entry point ---- */

void wap_key(int key)
{
    int repaint = 1;
    switch (key)
    {
    case WAP_BACK:
        repaint = back_pressed();
        break;
    case WAP_SOFT_RIGHT:
        repaint = key_right_soft();
        break;
    case WAP_SOFT_RIGHT_LONG:
        repaint = key_right_soft_long();
        break;
    default:
        if (key_ignored())
            return;
        if (key == WAP_UP || key == WAP_DOWN)
            key_vertical(key == WAP_UP ? -1 : 1);
        else if (key == WAP_SELECT)
            key_select();
        else if (key == WAP_SOFT_LEFT)
            key_left_soft();
        else if (key == WAP_HASH)
            repaint = key_hash();
        else if (key == WAP_HASH_LONG)
            repaint = key_hash_long();
        else if (key == WAP_STAR)
            repaint = key_star();
        else if (key == WAP_ADDRESS)
            repaint = key_address();
        else if (key >= WAP_DIGIT && key <= WAP_DIGIT + 9)
            key_digit(key - WAP_DIGIT);
        else if (key >= WAP_DIGIT_LONG && key <= WAP_DIGIT_LONG + 9)
            repaint = key_digit_long(key - WAP_DIGIT_LONG);
        else if (key > 0 && key < 0x100)
            key_char((char)key);
        break;
    }
    if (repaint)
        redraw();
}
