/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - The screens: the card, the menus and pickers, the
 * editors, the dialogs and the splash
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "browser/state.h"
#include "host.h"
#include "ime/ime.h"
#include "text/utf8.h"
#include "ui/browser.h"

#define POSITION_LEN 12
#define COUNT_LEN    16
#define TEXTBUF      (2 * SCREEN_COLS + 1)

const char special_chars[] = ".,:;!?'\"@#$%&*+-=/<>()[]{}|\\^~`_";

void screen_clamp(int *scroll, int selected, int visible)
{
    if (selected < *scroll)
        *scroll = selected;
    else if (selected >= *scroll + visible)
        *scroll = selected - visible + 1;
}

static void title_bar(const char *title)
{
    gfx_clear();
    browser_header(title, NULL);
}

/* "k/n" (none for a list of one) */
WAP_NOINLINE
static const char *position_label(char *buf, int cap, int pos, int count)
{
    if (count <= 1)
        return NULL;
    snprintf(buf, (size_t)cap, "%d/%d", pos, count);
    return buf;
}

static const char *mode_status(const char *label)
{
    return label && label[0] ? label : NULL;
}

/* ---- The main menu (the start screen's Options) ---- */

typedef struct {
    uint8_t     item;
    const char *label;
} menu_entry_t;

static const menu_entry_t main_menu[] = {
#if FEATURE_BOOKMARKS
    { MAIN_ADD_BM, "Add bookmark" },
    { MAIN_DEL_BM, "Delete bookmark" },
#endif
#if WAP_RECENT_MAX > 0
    { MAIN_REMOVE, "Remove from list" },
#endif
#if FEATURE_WAP_NETWORK
    { MAIN_URL, "URL" },
#endif
#if FEATURE_WSP_GATEWAY
    { MAIN_PROTOCOL, "Protocol" },
#endif
    { MAIN_ABOUT, "About" },
};
#define MAIN_MENU_SIZE ((int)WAP_ARRAY_LEN(main_menu))

static int main_shown(int item)
{
    return item >= MAIN_URL || home_menu_has(item);
}

int screen_main_count(void)
{
    int count = 0;
    for (int idx = 0; idx < MAIN_MENU_SIZE; idx++)
        count += main_shown(main_menu[idx].item);
    return count;
}

static const menu_entry_t *main_entry(int index)
{
    for (int idx = 0; idx < MAIN_MENU_SIZE; idx++)
        if (main_shown(main_menu[idx].item) && index-- == 0)
            return &main_menu[idx];
    return NULL;
}

int screen_main_item(int index)
{
    const menu_entry_t *entry = main_entry(index);
    return entry ? entry->item : MAIN_NONE;
}

int screen_main_index(int item)
{
    int index = 0;
    for (int idx = 0; idx < MAIN_MENU_SIZE; idx++)
    {
        if (!main_shown(main_menu[idx].item))
            continue;
        if (main_menu[idx].item == item)
            return index;
        index++;
    }
    return 0;
}

static void draw_main_menu(void)
{
    title_bar("Options");
    int total = screen_main_count();
    screen_clamp(&browser.menu_scroll, browser.menu_selected, LIST_VISIBLE);
    for (int row = 0; row < LIST_VISIBLE && browser.menu_scroll + row < total; row++)
    {
        int idx = browser.menu_scroll + row;
        browser_list_row(row, idx == browser.menu_selected, idx + 1, -1,
                         main_entry(idx)->label, NULL);
    }
    browser_footer("Select", NULL, "Back");
}

/* ---- The card's Options (its <do>s) ---- */

static const char *do_label(int idx)
{
    node_t node = browser.page.do_list[idx];
    const char *label = dom_attr(node, AT_LABEL);
    if (!label)
        label = dom_attr(node, AT_TYPE);
    return layout_vdata(label ? label : "?", 0, var_get);
}

static void draw_options_menu(void)
{
    char pos[POSITION_LEN];
    int total = browser.page.do_total;
    title_bar("Options");
    screen_clamp(&browser.menu_scroll, browser.menu_selected, LIST_VISIBLE);
    for (int row = 0; row < LIST_VISIBLE && browser.menu_scroll + row < total; row++)
    {
        int idx = browser.menu_scroll + row;
        browser_list_row(row, idx == browser.menu_selected, idx < 10 ? idx + 1 : 0, -1,
                         do_label(idx), NULL);
    }
    browser_list_scrollbar(total, browser.menu_scroll, LIST_VISIBLE);
    browser_footer("Select", position_label(pos, sizeof(pos), browser.menu_selected + 1, total),
                   "Back");
}

/* ---- The card ---- */

void screen_focus_visible(void)
{
    if (browser.focus < 0 || browser.focus >= browser.page.focus_count)
        return;
    int y = browser.page.focus[browser.focus].y;
    if (y < browser.scroll)
        browser.scroll = y;
    else if (y + CHAR_HEIGHT > browser.scroll + VIEW_H)
        browser.scroll = y + CHAR_HEIGHT - VIEW_H;
    if (browser.scroll < 0)
        browser.scroll = 0;
}

static void draw_card(void)
{
    layout_view_t view = { browser.card, browser.scroll, browser.focus, var_get, browser.url,
#if FEATURE_WAP_NETWORK
                           &page_reply
#else
                           NULL
#endif
    };
    layout_card(&view, &browser.page);
    /* A card come back to may be shorter now (fetched again, its
     * variables changed): the view no lower than Down takes it, the
     * focus only on an item in view */
    int end = browser.page.content_height - VIEW_H;
    if (browser.scroll > 0 && browser.scroll - CHAR_HEIGHT >= end)
    {
        browser.scroll = view.scroll = end > 0 ? end : 0;
        layout_card(&view, &browser.page);
    }
    int focus = browser.focus;
    if (focus >= browser.page.focus_count ||
        (focus >= 0 && (browser.page.focus[focus].y + CHAR_HEIGHT <= browser.scroll ||
                        browser.page.focus[focus].y >= browser.scroll + VIEW_H)))
        browser.focus = -1;
    nav_text_scrollbar();
#if WAP_SECURE_FETCH
    if (nav_secure())
        browser_header_lock();
#endif
}

/* ---- Editors ---- */

const char *screen_mode_label(void)
{
#if FEATURE_T9
    if (ime_word_active())
    {
        static char label[12];
        int count = ime_word_count();
        if (count > 0)
            snprintf(label, sizeof(label), "T9 %d/%d", ime_word_index() + 1, count);
        else
            snprintf(label, sizeof(label), "T9 ?");
        return label;
    }
    return names_at("T9\0" "Abc\0" "abc\0" "ABC\0" "123\0", browser.input_mode);
#else
    return "";
#endif
}

/* What an editor shows: its text, the cursor, a word being composed
 * (T9), the letter being tapped (hot), masked (a password) */
typedef struct {
    const char *buf;
    int         len, cursor;
    const char *comp;
    int         comp_len;
    int         hot;                    /* a byte offset, -1 none */
    int         masked;
} editor_view_t;

/* The character in cell `cell`: *hot when it is drawn inverted */
static uint32_t editor_char(const editor_view_t *view, int cell, int caret, int hot_cell,
                            int *hot)
{
    *hot = 0;
    if (cell >= caret && cell < caret + view->comp_len)
    {
        *hot = 1;
        return (uint8_t)view->comp[cell - caret];
    }
    int idx = cell < caret ? cell : cell - view->comp_len;
    *hot = idx == hot_cell;
    if (view->masked && !*hot)
        return '*';
    const char *at = view->buf + utf8_offset(view->buf, idx);
    return utf8_get(&at);
}

static int editor_rows(void)
{
    int rows = (VIEW_H - FIELD_BELOW) / CHAR_HEIGHT;
    if (rows < 1)
        return 1;
    return rows > FIELD_ROWS_MAX ? FIELD_ROWS_MAX : rows;
}

/* One row of the field: the hot run in a pill */
static void editor_row(const editor_view_t *view, int row, int first, int counts[3])
{
    int caret_at = counts[0], hot_cell = counts[1], total = counts[2];
    int y = VIEW_TOP + row * CHAR_HEIGHT;
    int run_x = -1, run_w = 0;
    for (int col = 0; col < FIELD_COLS; col++)
    {
        int cell = (first + row) * FIELD_COLS + col;
        if (cell >= total)
            break;
        int hot;
        uint32_t ch = editor_char(view, cell, caret_at, hot_cell, &hot);
        int x = FIELD_X + col * CHAR_WIDTH;
        if (!hot)
        {
            gfx_char(x, y, ch, STYLE_NORMAL);
            continue;
        }
        if (run_x < 0)
        {
            run_x = x;
            gfx_fill(x - 1, y, 1, CHAR_HEIGHT, 1);
        }
        run_w = x + CHAR_WIDTH - run_x;
        gfx_char(x, y, ch, STYLE_INVERT);
    }
    if (run_x >= 0)
        gfx_round(run_x - 1, y, run_w + 1, CHAR_HEIGHT);
}

/* The field: the text wrapped in FIELD_COLS cells, the caret's row in
 * view, the underline with its ticks; the row below it */
static int draw_editor_field(const editor_view_t *view)
{
    int rows = editor_rows();
    int caret_at = utf8_count(view->buf, view->cursor);
    int hot_cell = view->hot >= 0 ? utf8_count(view->buf, view->hot) : -1;
    int total = utf8_count(view->buf, view->len) + view->comp_len;
    int caret = caret_at + view->comp_len;
    int first = 0;
    if (caret / FIELD_COLS >= rows)
        first = caret / FIELD_COLS - rows + 1;
    int counts[3] = { caret_at, hot_cell, total };
    for (int row = 0; row < rows; row++)
        editor_row(view, row, first, counts);
    if (view->comp_len == 0 && view->hot < 0)
    {
        int row = caret / FIELD_COLS - first;
        if (row >= 0 && row < rows)
            gfx_fill(FIELD_X - 1 + (caret % FIELD_COLS) * CHAR_WIDTH,
                     VIEW_TOP + row * CHAR_HEIGHT, 1, FONT_HEIGHT, 1);
    }
    int line_y = VIEW_TOP + rows * CHAR_HEIGHT;
    gfx_hline(0, line_y, SCREEN_WIDTH);
    gfx_fill(0, line_y - (TICK_H - 1), 1, TICK_H, 1);
    gfx_fill(SCREEN_WIDTH - 1, line_y - (TICK_H - 1), 1, TICK_H, 1);
    return line_y + TICK_H;
}

#if FEATURE_T9
#define TAP_CELL_W 10
#define TAP_BOX_H  12

/* The tapped key's letters in a box, the current one in a pill */
static int draw_tap_strip(int y)
{
    int key = ime_char_key();
    if (key < 0)
        return 0;
    const char *letters = ime_char_group(key);
    int count = (int)strlen(letters);
    int box_w = count * TAP_CELL_W + 5;
    gfx_hline(2, y, box_w - 2);
    gfx_hline(2, y + TAP_BOX_H, box_w - 2);
    gfx_fill(1, y + 1, 1, TAP_BOX_H - 1, 1);
    gfx_fill(box_w, y + 1, 1, TAP_BOX_H - 1, 1);
    for (int idx = 0; idx < count; idx++)
    {
        int x = 5 + idx * TAP_CELL_W;
        char ch = keys_apply_case(letters[idx]);
        if (ch == ' ')
            ch = '_';
        if (idx != ime_char_index())
        {
            gfx_char(x, y + 3, (uint8_t)ch, STYLE_NORMAL);
            continue;
        }
        gfx_fill(x - 2, y + 2, PILL_H, PILL_H, 1);
        gfx_char(x, y + 3, (uint8_t)ch, STYLE_INVERT);
        gfx_round(x - 2, y + 2, PILL_H, PILL_H);
    }
    return 1;
}

#define WORD_X   3
#define WORD_GAP 9

static void word_pill(int x, int y, const char *word)
{
    int w = (int)strlen(word) * CHAR_WIDTH;
    gfx_fill(x - 2, y, w + 3, PILL_H, 1);
    gfx_text(x, y + 1, word, STYLE_INVERT);
    gfx_round(x - 2, y, w + 3, PILL_H);
}

/* The T9 words, the current one in a pill, scrolled to show it */
static int draw_word_row(int y)
{
    if (!ime_word_active())
        return 0;
    int count = ime_word_count(), current = ime_word_index();
    if (count == 0)
    {
        word_pill(WORD_X, y, ime_word_default());
        return 1;
    }
    int start = 0, x = WORD_X;
    for (int idx = 0; idx <= current; idx++)
    {
        x += (int)strlen(ime_word_at(idx)) * CHAR_WIDTH + WORD_GAP;
        while (x > SCREEN_WIDTH && start < current)
        {
            x -= (int)strlen(ime_word_at(start)) * CHAR_WIDTH + WORD_GAP;
            start++;
        }
    }
    x = WORD_X;
    for (int idx = start; idx < count; idx++)
    {
        const char *word = ime_word_at(idx);
        int w = (int)strlen(word) * CHAR_WIDTH;
        if (x + w > SCREEN_WIDTH)
            break;
        if (idx == current)
            word_pill(x, y, ime_word_at(idx));
        else
            gfx_text(x, y + 1, word, STYLE_NORMAL);
        x += w + WORD_GAP;
    }
    return 1;
}
#endif

#define AUX_ROW_DY 16

/* Below the field: the tap strip or the words, then a status line (its
 * icon) or REQUIRED and the count */
static void draw_editor_extras(int y, const char *count, const char *status, int icon)
{
    int aux = 0;
#if FEATURE_T9
    aux = draw_tap_strip(y) || draw_word_row(y);
#endif
    int line_y = y + (aux ? AUX_ROW_DY : 1);
    if (status && status[0])
    {
        if (icon >= 0)
            gfx_icon(1, line_y, icon, 1);
        gfx_text(icon >= 0 ? STATUS_TEXT_X : 1, line_y, status, STYLE_NORMAL);
        return;
    }
    if (browser.key_note == KEY_NOTE_REQUIRED && browser.mode == MODE_TEXT_INPUT)
        gfx_micro(1, line_y, "REQUIRED", -1, 1);
    if (count)
        gfx_micro(SCREEN_WIDTH - 1 - gfx_micro_width(count), line_y, count, -1, 1);
}

#if FEATURE_T9
/* The T9 word as the input's format takes it */
static int formatted_word(const char *fmt, char *out)
{
    const char *word = ime_word_candidate();
    int len = 0;
    int pos = utf8_count(browser.input, browser.input_len);
    if (!word)
        word = ime_word_default();
    for (int idx = 0; word[idx] && len < IME_WORD_MAX; idx++, pos++)
    {
        while (format_at(fmt, pos) & FMT_LIT)
            pos++;
        int spec = format_at(fmt, pos);
        if (!spec)
            break;
        char shown;
        if (!format_code_accepts((char)spec, word[idx], &shown))
            shown = word[idx];
        out[len++] = shown;
    }
    out[len] = '\0';
    return len;
}
#endif

static void draw_text_input(void)
{
    node_t input = browser.input_node;
    const char *fmt = dom_attr(input, AT_FORMAT);
    const char *title = dom_attr(input, AT_TITLE);
    if ((!title || !title[0]) && browser.card)
        title = dom_attr(browser.card, AT_TITLE);
    if (!title || !title[0])
        title = "Input";
    title_bar(layout_vdata(title, 0, var_get));
    editor_view_t view = { browser.input, browser.input_len, browser.input_len, NULL, 0, -1,
                           (dom.node[input].flags & F_PASSWORD) != 0 };
#if FEATURE_T9
    char word[IME_WORD_MAX + 1];
    if (ime_word_active())
    {
        view.comp = word;
        view.comp_len = formatted_word(fmt, word);
    }
    else if (ime_char_active() && browser.input_len > 0)
    {
        view.hot = browser.input_len - 1;
    }
#endif
    int y = draw_editor_field(&view);
    char count[COUNT_LEN];
    int pos = utf8_count(browser.input, browser.input_len);
    const char *shown_count = NULL;
    if (browser.input_max < MAX_VAR_VALUE - 1)
    {
        snprintf(count, sizeof(count), "%d/%d", pos, browser.input_max);
        shown_count = count;
    }
    draw_editor_extras(y, shown_count, NULL, -1);
    int spec = format_at(fmt, pos);
    const char *label = format_mode_label(spec);
#if FEATURE_T9
    if (!spec || (spec & FMT_LIT) || spec == 'M' || spec == 'm')
        label = screen_mode_label();
#endif
    browser_footer("OK", mode_status(label), browser.input_len ? "Clear" : "Back");
}

#if FEATURE_WAP_NETWORK
/* A plain editor (the URL bar, a setting): buf with the shared cursor */
static int draw_plain_editor(const char *buf, int len)
{
    editor_view_t view = { buf, len, browser.cursor, NULL, 0, -1, 0 };
#if FEATURE_T9
    if (ime_word_active())
    {
        const char *word = ime_word_candidate();
        view.comp = word ? word : ime_word_default();
        view.comp_len = (int)strlen(view.comp);
    }
    else if (ime_char_active() && browser.cursor > 0)
    {
        view.hot = browser.cursor - 1;
    }
#endif
    return draw_editor_field(&view);
}

static void draw_url_bar(void)
{
    const char *title = "Go to URL";
#if FEATURE_HTTP_CLIENT
    title = net_transport() == WAP_TRANSPORT_DIRECT_HTTP ? "URL (HTTP)" : "URL (WSP)";
#endif
    title_bar(title);
    int y = draw_plain_editor(browser.address, browser.address_len);
    char count[COUNT_LEN];
    snprintf(count, sizeof(count), "%d/%d", browser.address_len, WAP_MAX_URL - 1);
    int icon = -1;
    if (browser.address_status[0])
        icon = strncmp(browser.address_status, "Loading", 7) ? ICON_ALERT : ICON_HOUR;
    draw_editor_extras(y, count, browser.address_status, icon);
    browser_footer("Go", mode_status(screen_mode_label()),
                   browser.address_len ? "Clear" : "Back");
}
#endif

/* ---- The picker ---- */

/* Text with its white space folded, the start trimmed (cap counts the NUL) */
static int copy_collapsed(char *buf, int len, int cap, const char *src)
{
    while (*src && isspace((uint8_t)*src))
        src++;
    while (*src)
    {
        uint32_t cp = ' ';
        if (isspace((uint8_t)*src))
        {
            while (*src && isspace((uint8_t)*src))
                src++;
        }
        else
        {
            cp = utf8_get(&src);
        }
        int put = utf8_put(buf, len, cap - 1, cp);
        if (!put)
            break;
        len += put;
    }
    buf[len] = '\0';
    return len;
}

/* An option's title, else its text; an optgroup's title */
static void option_display(node_t node, int is_group, char *buf, int cap)
{
    const char *shown = dom_attr(node, AT_TITLE);
    if (is_group && !shown)
        shown = "---";
    for (node_t kid = dom.node[node].child; !is_group && !shown && kid; kid = dom.node[kid].next)
        if (dom.node[kid].type == EL_TEXT)
            shown = dom_text(kid);
    if (!shown)
        shown = "?";
    copy_collapsed(buf, 0, cap, layout_vdata(shown, 0, var_get));
}

static int row_marked(int ord)
{
    return browser.marked[(ord - 1) >> 3] >> ((ord - 1) & 7) & 1;
}

static const char *picker_left(void)
{
    if (!browser.multi)
        return "Select";
    int ord = browser.rows[browser.row_selected].ord;
    return ord && row_marked(ord) ? "Unmark" : "Mark";
}

static void draw_select_menu(void)
{
    const char *title = dom_attr(browser.select_node, AT_TITLE);
    if (!title && browser.card)
        title = dom_attr(browser.card, AT_TITLE);
    title_bar(title ? layout_vdata(title, 0, var_get) : "Select");
    screen_clamp(&browser.row_scroll, browser.row_selected, LIST_VISIBLE);
    int options = 0, current = 0;
    for (int idx = 0; idx < browser.row_count; idx++)
    {
        options += browser.rows[idx].ord != 0;
        if (idx == browser.row_selected)
            current = browser.rows[idx].ord;
    }
    for (int row = 0; row < LIST_VISIBLE && browser.row_scroll + row < browser.row_count; row++)
    {
        int idx = browser.row_scroll + row;
        int ord = browser.rows[idx].ord;
        char buf[TEXTBUF];
        option_display(browser.rows[idx].node, ord == 0, buf, sizeof(buf));
        if (!ord)
        {
            browser_list_heading(row, buf);
            continue;
        }
        int icon = row_marked(ord) ? ICON_RADIOON : ICON_RADIO;
        if (browser.multi)
            icon = row_marked(ord) ? ICON_BOXON : ICON_BOX;
        browser_list_row(row, idx == browser.row_selected, ord <= 10 ? ord : 0, icon, buf, NULL);
    }
    browser_list_scrollbar(browser.row_count, browser.row_scroll, LIST_VISIBLE);
    char pos[POSITION_LEN];
    browser_footer(picker_left(), position_label(pos, sizeof(pos), current, options),
                   browser.multi ? "Done" : "Back");
}

/* ---- Special characters ---- */

#if FEATURE_T9
#define CHAR_ROW_H  (PILL_H + 1)
#define CHAR_HEAD_H 7

static void draw_special_chars(void)
{
    int cell_w = SCREEN_WIDTH / SPECIAL_CHAR_COLS;
    title_bar("Special chars");
    for (int col = 0; col < SPECIAL_CHAR_COLS; col++)
    {
        char digit[2] = { (char)('1' + col), '\0' };
        gfx_micro(col * cell_w + (cell_w - MICRO_WIDTH) / 2, VIEW_TOP, digit, 1, 1);
    }
    int visible = (VIEW_H - CHAR_HEAD_H) / CHAR_ROW_H;
    if (visible < 1)
        visible = 1;
    int total = (SPECIAL_CHAR_COUNT + SPECIAL_CHAR_COLS - 1) / SPECIAL_CHAR_COLS;
    screen_clamp(&browser.char_scroll, browser.char_selected / SPECIAL_CHAR_COLS, visible);
    for (int row = 0; row < visible && browser.char_scroll + row < total; row++)
    {
        int y = VIEW_TOP + CHAR_HEAD_H + row * CHAR_ROW_H;
        for (int col = 0; col < SPECIAL_CHAR_COLS; col++)
        {
            int idx = (browser.char_scroll + row) * SPECIAL_CHAR_COLS + col;
            if (idx >= SPECIAL_CHAR_COUNT)
                break;
            int x = col * cell_w;
            int glyph_x = x + (cell_w - FONT_WIDTH) / 2;
            uint8_t ch = (uint8_t)special_chars[idx];
            if (idx != browser.char_selected)
            {
                gfx_char(glyph_x, y + 1, ch, STYLE_NORMAL);
                continue;
            }
            gfx_fill(x + 1, y, cell_w - 2, CHAR_ROW_H - 1, 1);
            gfx_char(glyph_x, y + 1, ch, STYLE_INVERT);
            gfx_round(x + 1, y, cell_w - 2, CHAR_ROW_H - 1);
        }
    }
    char pos[POSITION_LEN];
    browser_footer("Use", position_label(pos, sizeof(pos), browser.char_selected + 1,
                                         SPECIAL_CHAR_COUNT), "Back");
}
#endif

/* ---- The gateway's settings ---- */

#if FEATURE_WSP_GATEWAY
#define GATEWAY_ROWS (3 + FEATURE_WTLS)

static void draw_protocol_menu(void)
{
    static const char *const items[] = { "WSP", "HTTP" };
    int current = 0;
#if FEATURE_HTTP_CLIENT
    current = net_transport() == WAP_TRANSPORT_DIRECT_HTTP;
#endif
    title_bar("Protocol");
    for (int idx = 0; idx < 2; idx++)
        browser_list_row(idx, idx == browser.menu_selected, idx + 1,
                         idx == current ? ICON_RADIOON : ICON_RADIO, items[idx], NULL);
    browser_footer("Select", NULL, "Back");
}

static void draw_gateway_menu(void)
{
    static const char labels[] = "Host\0" "CL Port\0" "CO Port\0" "Security\0";
    char value[16];
    title_bar("WAP Gateway");
    screen_clamp(&browser.menu_scroll, browser.menu_selected, LIST_VISIBLE);
    for (int row = 0; row < LIST_VISIBLE && browser.menu_scroll + row < GATEWAY_ROWS; row++)
    {
        int idx = browser.menu_scroll + row;
        const char *shown = wap_gateway_host();
        if (idx == 1 || idx == 2)
        {
            int port = idx == 1 ? wap_gateway_cl_port() : wap_gateway_co_port();
            snprintf(value, sizeof(value), "%d", port);
            shown = value;
        }
        if (idx == 3)
            shown = wap_gateway_secure() ? "On" : "Off";
        browser_list_row(row, idx == browser.menu_selected, idx + 1, -1, names_at(labels, idx),
                         shown);
    }
    browser_footer("Edit", NULL, "Back");
}

static void draw_settings_input(void)
{
    title_bar(names_at("Gateway Host\0" "Gateway CL Port\0" "Gateway CO Port\0", browser.field));
    int y = draw_plain_editor(browser.input, browser.input_len);
    draw_editor_extras(y, NULL, NULL, -1);
    browser_footer("OK", mode_status(screen_mode_label()), browser.input_len ? "Clear" : "Back");
}
#endif

/* ---- Dialogs (WMLScript Libraries: 11 Dialogs) ---- */

#define DLG_X       2
#define DLG_Y       2
#define DLG_W       (SCREEN_WIDTH - 4)
#define DLG_H       (SCREEN_HEIGHT - 4 - (MICRO_HEIGHT + 1))
#define DLG_TEXT_X  (DLG_X + 4)
#define DLG_TEXT_X2 (DLG_X + DLG_W - 4)
#define DLG_TEXT_END (DLG_Y + DLG_H - 2 - CHAR_HEIGHT)
#define DLG_BAR_Y   (DLG_Y + 2)
#define DLG_TEXT_Y  (DLG_BAR_Y + BAR_H + 2)

/* What was under the dialog, kept in the image buffer's end */
#if FEATURE_WAP_NETWORK && FB_SIZE <= WAP_MAX_PDU
#define SAVED_FB (layout_images + WAP_MAX_PDU - FB_SIZE)
#else
static uint8_t saved_fb_buf[FB_SIZE];
#define SAVED_FB saved_fb_buf
#endif

static void save_screen(void)
{
    loading_wipe();
    memcpy(SAVED_FB, gfx_fb, FB_SIZE);
}

static void restore_screen(void)
{
    memcpy(gfx_fb, SAVED_FB, FB_SIZE);
}

/* A word's cells */
static int word_cells(const char *word, int len)
{
    int cells = 0;
    for (const char *at = word; at < word + len; )
    {
        uint32_t cp;
        const char *standin;
        char tmp[5];
        at += utf8_dec(at, (int)(word + len - at), &cp);
        cells += gfx_cells(cp, &standin, tmp);
    }
    return cells;
}

/* The message wrapped at words between x and x_end: the row past it */
static int draw_message(const char *message, int x_start, int x_end, int y, int y_end)
{
    int x = x_start;
    const char *at = message;
    while (*at && y < y_end)
    {
        if (*at == '\r' || *at == '\n' || *at == ' ' || *at == '\t')
        {
            int newline = *at == '\n';
            if (!newline && *at != '\r' && x > x_start)
                x += CHAR_WIDTH;
            if (newline || x >= x_end)
            {
                x = x_start;
                y += CHAR_HEIGHT;
            }
            at++;
            continue;
        }
        int len = (int)strcspn(at, " \t\n\r");
        if (x > x_start && x + word_cells(at, len) * CHAR_WIDTH > x_end)
        {
            y += CHAR_HEIGHT;
            x = x_start;
        }
        for (const char *end = at + len; at < end && y < y_end; )
        {
            uint32_t cp;
            const char *standin;
            char tmp[5];
            at += utf8_dec(at, (int)(end - at), &cp);
            int cells = gfx_cells(cp, &standin, tmp);
            for (int idx = 0; idx < cells && y < y_end; idx++)
            {
                gfx_char(x, y, standin ? (uint8_t)standin[idx] : cp, STYLE_NORMAL);
                x += CHAR_WIDTH;
                if (x < x_end)
                    continue;
                x = x_start;
                y += CHAR_HEIGHT;
            }
        }
    }
    return y + CHAR_HEIGHT;
}

/* The box: a frame, the title in a rounded bar */
static void dialog_frame(const char *title)
{
    gfx_fill(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0);
    gfx_hline(DLG_X + 1, DLG_Y, DLG_W - 2);
    gfx_hline(DLG_X + 1, DLG_Y + DLG_H - 1, DLG_W - 2);
    gfx_fill(DLG_X, DLG_Y + 1, 1, DLG_H - 2, 1);
    gfx_fill(DLG_X + DLG_W - 1, DLG_Y + 1, 1, DLG_H - 2, 1);
    int bar_x = DLG_X + 2, bar_w = DLG_W - 4;
    gfx_fill(bar_x, DLG_BAR_Y, bar_w, BAR_H, 1);
    int x = bar_x + (bar_w - (gfx_text_width(title) - 1)) / 2;
    if (x < bar_x + 2)
        x = bar_x + 2;
    gfx_text(x, DLG_BAR_Y + 1, title, STYLE_INVERT);
    gfx_round(bar_x, DLG_BAR_Y, bar_w, BAR_H);
}

static int dialog_text(const char *message)
{
    return draw_message(message ? message : "", DLG_TEXT_X, DLG_TEXT_X2, DLG_TEXT_Y,
                        DLG_TEXT_END);
}

/* Shown until OK or Cancel: 1 for OK */
static int dialog_wait(void)
{
    int key;
    host_show(0);
    do
    {
        key = host_await_key(NULL);
    }
    while (key != WAP_KEY_OK && key != WAP_KEY_CANCEL);
    restore_screen();
    host_show(0);
    return key == WAP_KEY_OK;
}

void dialog_message(const char *title, const char *message)
{
    save_screen();
    dialog_frame(title);
    dialog_text(message);
    browser_footer("OK", NULL, NULL);
    dialog_wait();
}

int dialog_confirm(const char *message, const char *ok, const char *cancel)
{
    save_screen();
    dialog_frame("Confirm");
    dialog_text(message);
    browser_footer(ok && ok[0] ? ok : "OK", NULL, cancel && cancel[0] ? cancel : "No");
    return dialog_wait();
}

/* The prompt's field: the text's end in view, a block cursor */
static void prompt_field(int y, const char *buf, int len)
{
    int cols = (DLG_TEXT_X2 - DLG_TEXT_X - 2 * FIELD_PAD) / CHAR_WIDTH - 1;
    int count = utf8_count(buf, len);
    const char *at = buf + utf8_offset(buf, count > cols ? count - cols : 0);
    int x = DLG_TEXT_X + FIELD_PAD;
    for (uint32_t cp; (cp = utf8_get(&at)) != 0; x += CHAR_WIDTH)
        gfx_char(x, y, cp, STYLE_NORMAL);
    gfx_fill(x, y, FONT_WIDTH, FONT_HEIGHT, 1);
    gfx_hline(DLG_TEXT_X, y + CHAR_HEIGHT - 1, DLG_TEXT_X2 - DLG_TEXT_X);
    gfx_fill(DLG_TEXT_X, y + CHAR_HEIGHT - TICK_H, 1, TICK_H, 1);
    gfx_fill(DLG_TEXT_X2 - 1, y + CHAR_HEIGHT - TICK_H, 1, TICK_H, 1);
}

void dialog_prompt(const char *message, const char *initial, char *out, int cap)
{
    int len = initial && initial[0] ? utf8_fit(initial, cap - 1) : 0;
    memcpy(out, initial ? initial : "", (size_t)len);
    out[len] = '\0';
    save_screen();
    for (;;)
    {
        restore_screen();
        dialog_frame("Prompt");
        int y = dialog_text(message);
        if (y > DLG_TEXT_END)
            y = DLG_TEXT_END;
        prompt_field(y, out, len);
        browser_footer("OK", NULL, "Cancel");
        host_show(0);
        char ch = 0;
        int key = host_await_key(&ch);
        if (key == WAP_KEY_OK || key == WAP_KEY_CANCEL)
        {
            if (key == WAP_KEY_CANCEL)
                out[0] = '\0';
            restore_screen();
            host_show(0);
            return;
        }
        if (key == WAP_KEY_BACKSPACE && len > 0)
        {
            len = utf8_prev(out, len);
            out[len] = '\0';
        }
        if (key == WAP_KEY_CHAR && ch >= 32 && ch < 127 && len < cap - 1)
        {
            out[len++] = ch;
            out[len] = '\0';
        }
    }
}

/* ---- The splash ---- */

#if FEATURE_SPLASH
/* The built-in mark: the MicroWAP icon's satellite (14 x 14) */
static const uint8_t splash_mark[] = {
    0x00, 0x00, 0x60, 0x00, 0x70, 0x00, 0x38, 0x00, 0x18, 0x00, 0x03, 0x00,
    0x07, 0x80, 0x07, 0x80, 0x03, 0x00, 0x14, 0x60, 0x08, 0x70, 0x04, 0x38,
    0x00, 0x18, 0x00, 0x00,
};
#define MARK_W     14
#define MARK_H     14
#define EDGE       2
#define GAP        6
#define STATUS_H   18
#define BAR_W      60
#define BAR_DY     8
#define SEGMENT_W  12
#define SEGMENT_MS 60
#endif

static struct {
    const wap_splash_t *splash;
    const char         *status;
    int8_t              progress;
    uint8_t             up;
    uint32_t            since;
} splash = { NULL, NULL, WAP_SPLASH_HIDE, 0, 0 };

int splash_up(void)
{
    return splash.up;
}

void splash_drop(void)
{
    splash.up = 0;
}

uint32_t splash_since(void)
{
    return splash.since;
}

int splash_progress(void)
{
    return splash.progress;
}

int splash_min_ms(void)
{
    return splash.splash ? splash.splash->min_ms : 0;
}

void splash_set(const wap_splash_t *shown)
{
    splash.splash = shown;
}

void splash_raise(void)
{
    if (splash.up)
        return;
    splash.up = 1;
    splash.since = wap_millis();
}

#if FEATURE_SPLASH
/* The status line and the progress bar (busy: a moving segment) */
static void splash_status(int x, int w, int y, int ink)
{
    if (splash.status && splash.status[0])
    {
        int text_w = gfx_micro_width(splash.status);
        gfx_micro(w < 0 ? x : x + (w - text_w) / 2, y, splash.status, -1, ink);
    }
    if (splash.progress < WAP_SPLASH_BUSY)
        return;
    int bar_x = w < 0 ? x : x + (w - BAR_W) / 2;
    int bar_y = y + BAR_DY;
    for (int step = 0; step < BAR_W; step += 2)
        gfx_plot(bar_x + step, bar_y, ink);
    if (splash.progress >= 0)
    {
        gfx_fill(bar_x, bar_y, BAR_W * splash.progress / 100, 1, ink);
        return;
    }
    int segment = (int)(wap_millis() / SEGMENT_MS % (uint32_t)(BAR_W - SEGMENT_W));
    gfx_fill(bar_x + segment, bar_y, SEGMENT_W, 1, ink);
}

/* The title as large as it fits, inverted on a black screen */
static void splash_wordmark(const wap_splash_t *shown, const char *title)
{
    int len = (int)strlen(title);
    int scale = 1;
    if (len * CHAR_WIDTH * 2 <= SCREEN_WIDTH - 2 * EDGE)
        scale = 2;
    if (len * CHAR_WIDTH * 3 <= SCREEN_WIDTH - 2 * EDGE)
        scale = 3;
    gfx_fill(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 1);
    int width = len * CHAR_WIDTH * scale - scale;
    int y = (SCREEN_HEIGHT - STATUS_H - FONT_HEIGHT * scale) / 2;
    if (y < EDGE)
        y = EDGE;
    gfx_text_scaled((SCREEN_WIDTH - width) / 2, y, title, scale, 0);
    y += FONT_HEIGHT * scale + GAP;
    if (shown->subtitle)
        gfx_micro((SCREEN_WIDTH - gfx_micro_width(shown->subtitle)) / 2, y, shown->subtitle,
                  -1, 0);
    splash_status(0, SCREEN_WIDTH, SCREEN_HEIGHT - 14, 0);
}

/* The logo at the left, the title's first word large beside it */
static void splash_side(const wap_splash_t *shown, const char *title, const uint8_t *logo,
                        int logo_w, int logo_h)
{
    int logo_y = (SCREEN_HEIGHT - 16 - logo_h) / 2;
    if (logo_y < EDGE)
        logo_y = EDGE;
    gfx_bitmap(GAP, logo_y, logo, logo_w, logo_h, 1);
    int x = GAP + logo_w + 8;
    int y = logo_y - 2 < EDGE ? EDGE : logo_y - 2;
    const char *space = strchr(title, ' ');
    int first_len = space ? (int)(space - title) : (int)strlen(title);
    char word[24];
    snprintf(word, sizeof(word), "%.*s", first_len, title);
    if (x + first_len * CHAR_WIDTH * 2 <= SCREEN_WIDTH - EDGE)
    {
        gfx_text_scaled(x, y, word, 2, 1);
        y += FONT_HEIGHT * 2 + 5;
        if (space)
        {
            gfx_text(x, y, space + 1, STYLE_NORMAL);
            y += CHAR_HEIGHT + 3;
        }
    }
    else
    {
        gfx_text(x, y, title, STYLE_NORMAL);
        y += CHAR_HEIGHT + 3;
    }
    if (shown->subtitle)
        gfx_micro(x, y, shown->subtitle, -1, 1);
    splash_status(x, -1, SCREEN_HEIGHT - 10, 1);
}

/* The logo above the title, centred */
static void splash_center(const wap_splash_t *shown, const char *title, const uint8_t *logo,
                          int logo_w, int logo_h)
{
    int block = logo_h + GAP + FONT_HEIGHT + (shown->subtitle ? 4 + MICRO_HEIGHT : 0);
    int y = (SCREEN_HEIGHT - STATUS_H - block) / 2;
    if (y < EDGE)
        y = EDGE;
    gfx_bitmap((SCREEN_WIDTH - logo_w) / 2, y, logo, logo_w, logo_h, 1);
    y += logo_h + GAP;
    gfx_text((SCREEN_WIDTH - ((int)strlen(title) * CHAR_WIDTH - 1)) / 2, y, title,
             STYLE_NORMAL);
    y += FONT_HEIGHT + 4;
    if (shown->subtitle)
        gfx_micro((SCREEN_WIDTH - gfx_micro_width(shown->subtitle)) / 2, y, shown->subtitle,
                  -1, 1);
    splash_status(0, SCREEN_WIDTH, SCREEN_HEIGHT - 16, 1);
}

static void draw_splash(void)
{
    const wap_splash_t *shown = splash.splash;
    gfx_clear();
    if (!shown)
        return;
    const char *title = shown->title ? shown->title : WAP_PRODUCT_NAME;
    const uint8_t *logo = shown->logo ? shown->logo : splash_mark;
    int logo_w = shown->logo ? shown->logo_w : MARK_W;
    int logo_h = shown->logo ? shown->logo_h : MARK_H;
    if (logo_w > SCREEN_WIDTH)
        logo_w = SCREEN_WIDTH;
    if (logo_h > SCREEN_HEIGHT / 2)
        logo_h = SCREEN_HEIGHT / 2;
    if (shown->layout == WAP_SPLASH_WORDMARK)
        splash_wordmark(shown, title);
    else if (shown->layout == WAP_SPLASH_SIDE)
        splash_side(shown, title, logo, logo_w, logo_h);
    else
        splash_center(shown, title, logo, logo_w, logo_h);
}

void wap_splash_show(const wap_host_t *hooks, const wap_splash_t *shown)
{
    host_set(hooks);
    splash.splash = shown;
    if (!shown || !shown->min_ms)
        return;
    splash_raise();
    draw_splash();
    host_show(1);
}

void wap_splash_status(const char *text)
{
    splash.status = text;
    if (!splash.up)
        return;
    draw_splash();
    host_show(1);
}

void wap_splash_progress(int pct)
{
    if (pct > 100)
        pct = 100;
    if (pct < WAP_SPLASH_HIDE)
        pct = WAP_SPLASH_HIDE;
    splash.progress = (int8_t)pct;
    if (!splash.up)
        return;
    draw_splash();
    host_show(1);
}
#else
void wap_splash_show(const wap_host_t *hooks, const wap_splash_t *shown)
{
    host_set(hooks);
    splash.splash = shown;
}

void wap_splash_status(const char *text)
{
    splash.status = text;
}

void wap_splash_progress(int pct)
{
    splash.progress = (int8_t)pct;
}
#endif

/* ---- One repaint ---- */

void redraw(void)
{
    loading_clean();
    switch (browser.mode)
    {
    case MODE_HOME:
        home_draw();
        break;
    case MODE_MAIN_MENU:
        draw_main_menu();
        break;
    case MODE_WML_VIEW:
        draw_card();
        break;
    case MODE_TEXT_INPUT:
        draw_text_input();
        break;
    case MODE_SELECT_MENU:
        draw_select_menu();
        break;
    case MODE_OPTIONS_MENU:
        draw_options_menu();
        break;
#if FEATURE_T9
    case MODE_SPECIAL_CHARS:
        draw_special_chars();
        break;
#endif
#if FEATURE_WAP_NETWORK
    case MODE_URL_BAR:
        draw_url_bar();
        break;
#endif
#if FEATURE_WSP_GATEWAY
    case MODE_PROTOCOL_MENU:
        draw_protocol_menu();
        break;
    case MODE_GATEWAY_MENU:
        draw_gateway_menu();
        break;
    case MODE_SETTINGS_INPUT:
        draw_settings_input();
        break;
#endif
#if FEATURE_SPLASH
    case MODE_SPLASH:
        draw_splash();
        break;
#endif
    default:
        break;
    }
    host_show(0);
}
