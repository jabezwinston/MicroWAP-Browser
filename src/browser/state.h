/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - What the browser's parts share: the screen it is on,
 * the card, the editors and pickers, and the calls between the parts
 */
#ifndef WAP_BROWSER_STATE_H
#define WAP_BROWSER_STATE_H

#include "net/net.h"
#include "text/dom.h"
#include "ui/layout.h"
#include "wap.h"

/* snprintf into a fixed buffer stops at the buffer on purpose: the
 * buffer is the limit (the PC build passes -Wno-format-truncation) */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif

/* The screens */
enum {
    MODE_HOME, MODE_MAIN_MENU, MODE_PROTOCOL_MENU, MODE_WML_VIEW, MODE_TEXT_INPUT,
    MODE_SELECT_MENU, MODE_OPTIONS_MENU, MODE_SPECIAL_CHARS, MODE_URL_BAR,
    MODE_GATEWAY_MENU, MODE_SETTINGS_INPUT, MODE_SPLASH
};

/* An editor's input mode */
enum { INPUT_T9, INPUT_ABC_INIT, INPUT_ABC_LOWER, INPUT_ABC_UPPER, INPUT_123 };

/* The note under an editor: REQUIRED after a refused OK; CLEAR (armed
 * by the right soft key) lets its long press clear the field */
enum { KEY_NOTE_NONE, KEY_NOTE_REQUIRED, KEY_NOTE_CLEAR, KEY_NOTE_ARM = 4 };

/* The gateway settings' fields */
enum { FIELD_GW_HOST, FIELD_GW_PORT, FIELD_GW_CO_PORT };

/* A picker row: an option (its 1-based number) or an optgroup (0) */
typedef struct {
    node_t  node;
    uint8_t ord;
} pick_row_t;

#define URL_STATUS_LEN 64

typedef struct {
    uint8_t mode;
    uint8_t boot_pending;
    uint8_t key_note;
    uint8_t input_mode;
    node_t  card;
    int     scroll, focus;              /* focus: an item of page, -1 none */
    layout_result_t page;
    char    url[WAP_MAX_URL];           /* the deck's */
    /* WML 1.3: 11.7 The Timer Element */
    uint8_t timer_active;
    int     timer_ticks;
    /* the text editor (an input) */
    node_t  input_node;
    char    input[MAX_VAR_VALUE];
    int     input_len, input_max;
    /* the picker (a select) */
    node_t  select_node;
    pick_row_t rows[MAX_DIR_ENTRIES];
    int     row_count, row_selected, row_scroll;
    uint8_t multi;
    uint8_t marked[(MAX_DIR_ENTRIES + 7) / 8];
    /* the lists */
    int     menu_selected, menu_scroll;
    int     char_selected, char_scroll;
    uint8_t char_back;                  /* the editor the characters go to */
#if FEATURE_WAP_NETWORK
    char    address[WAP_MAX_URL];       /* the URL bar */
    int     address_len, cursor;
    char    address_status[URL_STATUS_LEN];
    uint8_t field;                      /* FIELD_* being edited */
    uint8_t address_back;               /* the screen the URL bar returns to */
#endif
} browser_t;

extern browser_t browser;

/* The reply buffer: decks, scripts, images */
extern wap_response_t page_reply;

/* ---- vars.c: the browser context's variables (WML 1.3: 10) ---- */
const char *var_get(const char *name);
void var_set(const char *name, const char *value);
void var_set_vdata(const char *name, const char *value);   /* $(var)s substituted */
void var_clear(void);
/* A task's <setvar>s go in together (12.5): staged, then committed */
void var_stage_begin(void);
void var_stage(const char *name, const char *value);
void var_stage_commit(void);
void var_stage_drop(void);
int  var_pool_used(void);

/* ---- form.c: input and select (WML 1.3: 11.6) ---- */
#define FMT_LIT 0x200000                /* format_at: a literal character */
#define FMT_LIT_CP(spec) ((uint32_t)(spec) & (FMT_LIT - 1))
int  format_at(const char *fmt, int pos);
int  format_accepts(const char *fmt, const char *value);
int  format_code_accepts(char code, char ch, char *out);
const char *format_mode_label(int spec);
#define SELECT_GROUP_DEPTH 4
int  select_flatten(node_t select, node_t *out, int max);
int  select_parse_indices(const char *text, int count, uint8_t *picked, int max);
int  select_values_to_indices(const char *raw, const node_t *options, int count, int multi,
                              uint8_t *picked, int max);
void select_commit(node_t select, const uint8_t *picked, int count);
void form_init_card(node_t card);
void form_open_input(node_t node);
void form_open_select(node_t node);
void form_pick(void);                   /* the picker's Select */

/* ---- nav.c: decks, history, tasks (WML 1.3: 9, 12) ---- */
void nav_href(const char *href);
void nav_back(void);
void nav_task(node_t task);
void nav_do(node_t node);               /* a <do>'s task */
void nav_cancel(void);
void nav_new_context(void);
void nav_enter(node_t card);
void nav_card_event(node_t card, int event);
enum { EVENT_FORWARD, EVENT_BACKWARD, EVENT_TIMER };
node_t nav_event_task(node_t parent, const char *event);
void nav_timer_save(void);
int  nav_history_count(void);
int  nav_open(const char *url);         /* 0, -1 not loaded, -2 no such card */
const char *nav_error(void);
int  nav_cancelled(void);
void nav_report_error(void);
int  nav_secure(void);
void nav_text_page(int back);
void nav_text_scrollbar(void);
const char *nav_resolve(const char *href, char *out, int cap);
void nav_init(void);
void history_reset(void);
void nav_push_history(void);
void nav_set_fail(int why, int status);
int  nav_over_page(void);
int  nav_access_allows(const char *domain, const char *path, const char *dest,
                       const char *referrer);
enum { LOAD_OK, LOAD_NET, LOAD_STATUS, LOAD_TYPE, LOAD_NOCARD, LOAD_BADIMG, LOAD_SCRIPT,
       LOAD_ACCESS };

/* ---- script.c: WMLScript in the browser ---- */
/* url#func(args) (hash: its '#'): the script fetched (fetched: it is in
 * page_reply) and run.  url is a WAP_MAX_URL buffer the call takes for
 * the unit's URL while the script runs. */
void script_call(char *url, char *hash, int fetched);
void script_init(void);

/* ---- screens.c ---- */
void redraw(void);
void screen_focus_visible(void);
void screen_clamp(int *scroll, int selected, int visible);
int  screen_main_count(void);
enum { MAIN_ADD_BM, MAIN_DEL_BM, MAIN_REMOVE, MAIN_URL, MAIN_PROTOCOL, MAIN_ABOUT, MAIN_NONE };
int  screen_main_item(int index);
int  screen_main_index(int item);
const char *screen_mode_label(void);
#define SPECIAL_CHAR_COUNT 32
#define SPECIAL_CHAR_COLS  8
extern const char special_chars[];
void dialog_message(const char *title, const char *message);
int  dialog_confirm(const char *message, const char *ok, const char *cancel);
void dialog_prompt(const char *message, const char *initial, char *out, int cap);
int  splash_up(void);
void splash_drop(void);
uint32_t splash_since(void);
int  splash_progress(void);
int  splash_min_ms(void);
void splash_set(const wap_splash_t *splash);
void splash_raise(void);

/* ---- home.c: the start screen ---- */
void home_reset(void);
int  home_selected(void);
void home_move(int dir);
void home_select(void);
void home_menu_open(void);
int  home_menu_has(int item);
void home_menu_do(int item);
void home_draw(void);
const char *home_url(void);

/* ---- keys.c ---- */
void keys_open_address(int back);
void keys_set_hash_address(int on);
char keys_apply_case(char ch);
void boot_finish(void);

/* ---- places.c: bookmarks and recent pages ---- */
void        recent_load(void);
void        recent_note(const char *url, const char *title);
int         recent_count(void);
const char *recent_url(int idx);
const char *recent_title(int idx);
void        recent_remove(int idx);
void        recent_flush(void);
int         recent_dirty(void);
int  bookmarks_count(void);
int  bookmarks_get(int idx, char *url, int url_cap, char *title, int title_cap);
int  bookmarks_writable(void);
int  bookmarks_add(const char *url, const char *title);
int  bookmarks_remove(int idx);
void places_set_list(const wap_bookmark_t *list, int count);

#endif /* WAP_BROWSER_STATE_H */
