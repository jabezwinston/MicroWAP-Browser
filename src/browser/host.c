/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Apr-2026
 *
 * MicroWAP Browser - The host: what it handed to wap_begin, the clock's
 * ticks, the start
 */
#include <stdio.h>
#include <string.h>
#include "browser/state.h"
#include "host.h"
#include "ime/ime.h"
#include "text/charset.h"
#include "ui/browser.h"

static const wap_host_t *host;
static const char       *home;

/* ---- The hooks ---- */

void host_set(const wap_host_t *hooks)
{
    host = hooks;
}

void host_show(int status_only)
{
    if (host && host->show)
        host->show(status_only, host->user);
}

void host_poll(void)
{
    if (host && host->poll)
        host->poll(host->user);
}

int host_await_key(char *ch)
{
    if (ch)
        *ch = 0;
    if (!host || !host->await_key)
        return WAP_KEY_CANCEL;
    return host->await_key(ch, host->user);
}

#if FEATURE_WMLS_CONSOLE
void host_console(const char *text, int newline)
{
    if (host && host->console)
    {
        host->console(text, newline, host->user);
        return;
    }
    fputs(text, stdout);
    if (newline)
        fputc('\n', stdout);
}
#endif

int host_store_load(const char *key, void *buf, int cap)
{
    if (!host || !host->load)
        return 0;
    return host->load(key, buf, cap, host->user);
}

int host_store_save(const char *key, const void *buf, int len)
{
    if (!host || !host->save)
        return -1;
    return host->save(key, buf, len, host->user);
}

int host_bm_hooked(void)
{
    return host && host->bookmark_count && host->bookmark_get;
}

int host_bm_writable(void)
{
    return host_bm_hooked() && host->bookmark_add && host->bookmark_remove;
}

int host_bm_count(void)
{
    return host_bm_hooked() ? host->bookmark_count(host->user) : 0;
}

int host_bm_get(int idx, char *url, int url_cap, char *title, int title_cap)
{
    if (!host_bm_hooked())
        return -1;
    return host->bookmark_get(idx, url, url_cap, title, title_cap, host->user);
}

int host_bm_add(const char *url, const char *title)
{
    return host_bm_writable() ? host->bookmark_add(url, title, host->user) : -1;
}

int host_bm_remove(int idx)
{
    return host_bm_writable() ? host->bookmark_remove(idx, host->user) : -1;
}

/* ---- The start ---- */

#if WAP_SECURE_FETCH
/* A secure server not trusted: the user's word */
static int certificate_prompt(const char *message)
{
    return dialog_confirm(message, "Accept", "Cancel");
}
#endif

void wap_begin(const wap_host_t *hooks, const wap_options_t *options)
{
    static const wap_options_t none;
    if (!options)
        options = &none;
    host_set(hooks);
    home = options->home;
    memset(&browser, 0, sizeof(browser));
    browser.focus = -1;
    browser.input_mode = INPUT_ABC_INIT;
    browser.char_back = MODE_TEXT_INPUT;
    browser.mode = MODE_HOME;
    keys_set_hash_address(!options->no_hash_address);
    cs_set_default(options->charset);
#if FEATURE_BOOKMARKS
    places_set_list(options->bookmarks, options->bookmark_count);
#endif
    splash_set(options->splash);
    home_reset();
#if WAP_RECENT_MAX > 0
    recent_load();
#endif
    var_clear();
    nav_init();
#if FEATURE_WAP_NETWORK
    wap_set_net(hooks ? hooks->net : NULL);
#if WAP_SECURE_FETCH
    wap_set_cert_prompt(certificate_prompt);
#endif
    /* HTTP straight to the server; WSP through the gateway when
     * Options > Protocol picks it, or when it is the only way */
#if FEATURE_WSP_GATEWAY && !FEATURE_HTTP_CLIENT
    net_init(wap_gateway_host(), wap_gateway_cl_port(), wap_gateway_co_port());
#else
    net_init_direct();
#endif
#endif
    script_init();
#if FEATURE_SPLASH
    if (splash_min_ms() > 0)
    {
        browser.mode = MODE_SPLASH;
        splash_raise();
        browser.boot_pending = 1;
    }
#endif
    if (FEATURE_WAP_NETWORK && home && home[0])
        browser.boot_pending = 1;
    redraw();
}

const char *home_url(void)
{
    return home;
}

/* The splash's end: the home page, else the start screen */
void boot_finish(void)
{
    browser.boot_pending = 0;
    splash_drop();
    browser.mode = MODE_HOME;
#if FEATURE_WAP_NETWORK
    if (home && home[0])
    {
        redraw();
        int status = nav_open(home);
        if (status == -2)
        {
            browser.mode = MODE_HOME;
            redraw();
            dialog_message("Error", "Not a WML page");
        }
        else if (status != 0)
        {
            browser.mode = MODE_HOME;
            nav_report_error();
        }
    }
#endif
    redraw();
}

/* ---- The clock ---- */

/* One WAP_TICK_MS tick: 1 when it repainted */
static int tick(void)
{
#if WAP_RECENT_MAX > 0
    recent_flush();
#endif
    if (loading_dirty() | browser_net_changed())
    {
        redraw();
        return 1;
    }
    if (browser.boot_pending)
    {
        int elapsed = (uint32_t)(wap_millis() - splash_since()) >= (uint32_t)splash_min_ms();
        if (browser.mode != MODE_SPLASH || !splash_min_ms() || elapsed)
        {
            boot_finish();
            return 1;
        }
        if (splash_progress() == WAP_SPLASH_BUSY)
        {
            redraw();
            return 1;
        }
        return 0;
    }
    int changed = 0;
#if FEATURE_T9
    if (ime_char_tick())
    {
        redraw();
        changed = 1;
    }
#endif
    if (!browser.timer_active)
        return changed;
    if (--browser.timer_ticks > 0)
        return changed;
    /* WML 1.3: 11.7 The Timer Element: it expired, the card's ontimer */
    nav_timer_save();
    var_stage_commit();
    browser.timer_active = 0;
    nav_card_event(browser.card, EVENT_TIMER);
    redraw();
    return 1;
}

int wap_loop(void)
{
    static uint32_t last_tick;
    if (wap_loading_active())
        return 0;
    uint32_t now = wap_millis();
    if (now - last_tick < WAP_TICK_MS)
        return 0;
    last_tick = now;
    return tick();
}

/* ---- What the host may read ---- */

const char *wap_var(const char *name)
{
    return var_get(name);
}

int wap_pixel(int x, int y)
{
    return gfx_pixel(x, y);
}
