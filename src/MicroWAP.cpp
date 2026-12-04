/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Apr-2026
 *
 * MicroWAP Browser - The Arduino front end
 */
#include "MicroWAP.h"

extern "C" {
#include "wap_config.h"
}

#if defined(ESP32)
#include <Preferences.h>
#include <esp_random.h>
#include <time.h>
#endif

#define TLS_HANDLE 1                    /* the socket of the https client */

static MicroWAP::Config *s_cfg;
static void (*s_console)(const char *s, int newline);
static wap_host_t    s_host;
static wap_options_t s_options;

/* A dialog waiting for a key: the key the sketch's handler feeds */
static volatile bool s_awaiting;
static volatile int  s_await_key;
static volatile char s_await_ch;

/* ---- The display ---- */

/* Runs of a row's pixels as rectangles, the bars in the accent colour */
static void display(int status_only, void *)
{
    if (!s_cfg || !s_cfg->gfx)
        return;
    Adafruit_GFX &gfx = *s_cfg->gfx;
    int scale = s_cfg->scale ? s_cfg->scale : 1;
    int left = (gfx.width() - SCREEN_WIDTH * scale) / 2;
    int top = (gfx.height() - SCREEN_HEIGHT * scale) / 2;
    int head = 0, foot = SCREEN_HEIGHT;
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;
    if (s_cfg->accent_color)
        wap_browser_rows(&head, &foot);
    gfx.startWrite();
    for (int y = 0; y < SCREEN_HEIGHT; y++)
    {
        int in_bar = s_cfg->accent_color && (y < head || y >= foot);
        uint16_t ink = in_bar ? s_cfg->accent_color : s_cfg->fg_color;
        for (int x = 0; x < SCREEN_WIDTH; )
        {
            int on = wap_pixel(x, y);
            int end = x + 1;
            while (end < SCREEN_WIDTH && wap_pixel(end, y) == on)
                end++;
            gfx.writeFillRect(left + x * scale, top + y * scale, (end - x) * scale, scale,
                              on ? ink : s_cfg->bg_color);
            x = end;
        }
    }
    gfx.endWrite();
    if (status_only && s_cfg->present)
        s_cfg->present();
}

static void sketch_poll(void *)
{
    if (s_cfg && s_cfg->poll)
        s_cfg->poll();
}

/* A dialog: the sketch's poll runs until a key is fed */
static int dialog_key(char *ch, void *)
{
    if (ch)
        *ch = 0;
    if (!s_cfg || !s_cfg->poll || s_awaiting)
        return WAP_KEY_CANCEL;
    if (s_cfg->present)
        s_cfg->present();
    s_await_key = 0;
    s_awaiting = true;
    while (!s_await_key)
    {
        s_cfg->poll();
        delay(5);
    }
    s_awaiting = false;
    if (ch)
        *ch = s_await_ch;
    return s_await_key;
}

/* A key while a dialog waits goes to it */
static bool feed(int key, char ch = 0)
{
    if (!s_awaiting)
        return false;
    if (!s_await_key)
    {
        s_await_ch = ch;
        s_await_key = key;
    }
    return true;
}

/* The sketch's console (none: standard output) */
static void console(const char *text, int newline, void *)
{
    s_console(text, newline);
}

/* ---- The store and the bookmarks ---- */

#if defined(ESP32)
static Preferences s_prefs;
static bool        s_prefs_open;

static bool prefs_open()
{
    if (!s_prefs_open)
        s_prefs_open = s_prefs.begin("wapbrowser", false);
    return s_prefs_open;
}

static int nvs_load(const char *key, void *buf, int cap, void *)
{
    if (!prefs_open() || !s_prefs.isKey(key))
        return 0;
    return (int)s_prefs.getBytes(key, buf, (size_t)cap);
}

static int nvs_save(const char *key, const void *buf, int len, void *)
{
    if (!prefs_open())
        return -1;
    return s_prefs.putBytes(key, buf, (size_t)len) == (size_t)len ? 0 : -1;
}

static const wap_store_t s_nvs = { nvs_load, nvs_save, nullptr };
#endif

static const wap_store_t *s_store;
static const wap_bookmarks_t *s_marks;

static int store_load(const char *key, void *buf, int cap, void *)
{
    return s_store->load ? s_store->load(key, buf, cap, s_store->user) : 0;
}

static int store_save(const char *key, const void *buf, int len, void *)
{
    return s_store->save ? s_store->save(key, buf, len, s_store->user) : -1;
}

static int marks_count(void *)
{
    return s_marks->count(s_marks->user);
}

static int marks_get(int idx, char *url, int url_cap, char *title, int title_cap, void *)
{
    return s_marks->get(idx, url, url_cap, title, title_cap, s_marks->user);
}

static int marks_add(const char *url, const char *title, void *)
{
    return s_marks->add(url, title, s_marks->user);
}

static int marks_remove(int idx, void *)
{
    return s_marks->remove(idx, s_marks->user);
}

/* ---- The network: the sketch's UDP and Client ---- */

static Client *client_for(int sock)
{
    if (!s_cfg)
        return nullptr;
    if (sock == TLS_HANDLE)
        return s_cfg->https ? s_cfg->https->client : nullptr;
    return sock == 0 ? s_cfg->http_client : nullptr;
}

static int udp_open(uint16_t local_port)
{
    if (!s_cfg || !s_cfg->udp || !s_cfg->udp->begin(local_port))
        return -1;
    return 0;
}

static int udp_send(int, const char *host, uint16_t port, const uint8_t *buf, int len)
{
    if (!s_cfg || !s_cfg->udp)
        return -1;
    UDP &udp = *s_cfg->udp;
    if (!udp.beginPacket(host, port))
        return -1;
    int sent = (int)udp.write(buf, (size_t)len);
    return udp.endPacket() ? sent : -1;
}

/* A datagram, the loading screen kept going while it is awaited */
static int udp_recv(int, uint8_t *buf, int max, int timeout_ms)
{
    if (!s_cfg || !s_cfg->udp)
        return -1;
    UDP &udp = *s_cfg->udp;
    uint32_t deadline = millis() + (uint32_t)timeout_ms;
    while ((int32_t)(deadline - millis()) > 0 && !wap_loading_cancelled())
    {
        int size = udp.parsePacket();
        if (size > 0)
        {
            int got = udp.read(buf, max < size ? max : size);
            return got < 0 ? -1 : got;
        }
        wap_loading_tick();
        delay(5);
    }
    return 0;
}

static void udp_close(int)
{
    if (s_cfg && s_cfg->udp)
        s_cfg->udp->stop();
}

static int tcp_connect(const char *host, uint16_t port, int timeout_ms)
{
    if (!s_cfg || !s_cfg->http_client)
        return -1;
    Client &client = *s_cfg->http_client;
    client.setTimeout(timeout_ms / 1000);
    return client.connect(host, port) ? 0 : -1;
}

static int tcp_send(int sock, const uint8_t *buf, int len)
{
    Client *client = client_for(sock);
    return client ? (int)client->write(buf, (size_t)len) : -1;
}

static int tcp_recv(int sock, uint8_t *buf, int max, int timeout_ms)
{
    Client *client = client_for(sock);
    if (!client)
        return -1;
    uint32_t deadline = millis() + (uint32_t)timeout_ms;
    while (client->connected() && !client->available() && !wap_loading_cancelled() &&
           (int32_t)(deadline - millis()) > 0)
    {
        wap_loading_tick();
        delay(5);
    }
    int got = 0;
    while (got < max && client->available())
    {
        int byte = client->read();
        if (byte < 0)
            break;
        buf[got++] = (uint8_t)byte;
    }
    return got;
}

static void tcp_close(int sock)
{
    Client *client = client_for(sock);
    if (client)
        client->stop();
}

static int tls_connect(const char *host, uint16_t port, int timeout_ms, int verify)
{
    if (!s_cfg || !s_cfg->https)
        return -1;
    int status = s_cfg->https->connect(host, port, timeout_ms, verify);
    return status == 0 ? TLS_HANDLE : status;
}

static int rand_bytes(uint8_t *buf, int len)
{
#if defined(ESP32)
    esp_fill_random(buf, (size_t)len);
    return 0;
#else
    (void)buf;
    (void)len;
    return -1;                          /* no source: no WTLS */
#endif
}

/* The time, once NTP has set it */
static uint32_t unix_time()
{
#if defined(ESP32)
    time_t now = time(nullptr);
    return now > 1600000000 ? (uint32_t)now : 0;
#else
    return 0;
#endif
}

static wap_net_t s_net = {
    udp_open, udp_send, udp_recv, udp_close, tcp_connect, tcp_send, tcp_recv, tcp_close,
    rand_bytes, unix_time, nullptr,
};

/* ---- The class ---- */

void MicroWAP::applyConfig(const Config &cfg)
{
    cfg_ = cfg;
    s_cfg = &cfg_;
    s_host.show = display;
    s_host.poll = cfg_.poll ? sketch_poll : nullptr;
    s_host.await_key = dialog_key;
    s_host.console = s_console ? console : nullptr;
    s_host.net = &s_net;
    s_store = cfg_.store;
#if defined(ESP32)
    if (!s_store && cfg_.keep_recent)
        s_store = &s_nvs;
#endif
    s_host.load = s_store ? store_load : nullptr;
    s_host.save = s_store ? store_save : nullptr;
    s_marks = cfg_.bookmark_source;
    s_host.bookmark_count = s_marks && s_marks->count ? marks_count : nullptr;
    s_host.bookmark_get = s_marks && s_marks->get ? marks_get : nullptr;
    s_host.bookmark_add = s_marks && s_marks->add ? marks_add : nullptr;
    s_host.bookmark_remove = s_marks && s_marks->remove ? marks_remove : nullptr;
    s_options.home = cfg_.home_url;
    s_options.splash = cfg_.splash.min_ms ? &cfg_.splash : nullptr;
    s_options.bookmarks = cfg_.bookmarks;
    s_options.bookmark_count = cfg_.bookmark_count;
    s_options.charset = cfg_.default_charset;
    s_options.no_hash_address = !cfg_.hash_opens_address;
}

void MicroWAP::splash(const Config &cfg)
{
    applyConfig(cfg);
    wap_splash_show(&s_host, s_options.splash);
}

void MicroWAP::splashStatus(const char *text)
{
    wap_splash_status(text);
}

void MicroWAP::splashProgress(int pct)
{
    wap_splash_progress(pct);
}

bool MicroWAP::begin(const Config &cfg)
{
    applyConfig(cfg);
    s_net.tls_connect = cfg_.https ? tls_connect : nullptr;
    wap_set_gateway(cfg_.gateway_host, cfg_.gateway_cl_port);
    wap_set_gateway_co_port(cfg_.gateway_co_port);
#if FEATURE_WTLS
    wap_set_gateway_secure_ports(cfg_.gateway_secure_cl_port, cfg_.gateway_secure_co_port);
    wap_set_gateway_secure(cfg_.gateway_secure);
    wap_set_wtls_cas(cfg_.wtls_cas, cfg_.wtls_ca_count);
#endif
    wap_begin(&s_host, &s_options);
    return true;
}

bool MicroWAP::loop()
{
    return wap_loop() != 0;
}

void MicroWAP::requestBlit()
{
    display(0, nullptr);
}

void MicroWAP::setNetStatus(int level)
{
    wap_set_net_status(level);
}

int MicroWAP::rssiBars(int rssi)
{
    if (rssi >= -60)
        return 4;
    if (rssi >= -70)
        return 3;
    return rssi >= -80 ? 2 : 1;
}

void MicroWAP::keyUp()
{
    if (!feed(WAP_KEY_UP))
        wap_key(WAP_UP);
}

void MicroWAP::keyDown()
{
    if (!feed(WAP_KEY_DOWN))
        wap_key(WAP_DOWN);
}

void MicroWAP::keySelect()
{
    if (!feed(WAP_KEY_OK))
        wap_key(WAP_SELECT);
}

void MicroWAP::keyLeftSoft()
{
    if (!feed(WAP_KEY_OK))
        wap_key(WAP_SOFT_LEFT);
}

void MicroWAP::keyRightSoft()
{
    if (!feed(WAP_KEY_CANCEL))
        wap_key(WAP_SOFT_RIGHT);
}

void MicroWAP::keyRightSoftLong()
{
    wap_key(WAP_SOFT_RIGHT_LONG);
}

void MicroWAP::keyBack()
{
    if (!feed(WAP_KEY_CANCEL))
        wap_key(WAP_BACK);
}

void MicroWAP::keyChar(char c)
{
    int key = WAP_KEY_CHAR;
    if (c == '\b')
        key = WAP_KEY_BACKSPACE;
    else if (c == '\n' || c == '\r')
        key = WAP_KEY_OK;
    if (!feed(key, c))
        wap_key((uint8_t)c);
}

void MicroWAP::keyDigit(int d)
{
    if (!feed(WAP_KEY_CHAR, (char)('0' + d)))
        wap_key(WAP_DIGIT + d);
}

void MicroWAP::keyDigitLong(int d)
{
    if (!feed(WAP_KEY_CHAR, (char)('0' + d)))
        wap_key(WAP_DIGIT_LONG + d);
}

void MicroWAP::keyModeCycle()
{
    if (!s_awaiting)
        wap_key(WAP_HASH);
}

void MicroWAP::keyModeNumeric()
{
    if (!s_awaiting)
        wap_key(WAP_HASH_LONG);
}

void MicroWAP::keyT9Next()
{
    if (!s_awaiting)
        wap_key(WAP_STAR);
}

void MicroWAP::keyGoToAddress()
{
    if (!s_awaiting)
        wap_key(WAP_ADDRESS);
}

void MicroWAP::onConsole(void (*fn)(const char *s, int newline))
{
    s_console = fn;
    s_host.console = fn ? console : nullptr;
}
