/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Apr-2026
 *
 * MicroWAP Browser - The Arduino front end: an Adafruit_GFX display, an
 * Arduino Client (HTTP) and UDP (the WAP gateway), the keys
 *
 *   MicroWAP browser;
 *   MicroWAP::Config cfg;
 *   cfg.gfx = &display;  cfg.http_client = &wifi;  cfg.udp = &udp;
 *   browser.begin(cfg);
 *   loop(): browser.loop(); keys: browser.keyUp() ...
 */
#ifndef MICROWAP_HPP
#define MICROWAP_HPP

#include <stdint.h>
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Client.h>
#include <Udp.h>

extern "C" {
#include "wap.h"
}

/* https:// (MicroWAPHttps.h): the TLS client and its connect */
struct wap_https_t {
    Client *client;
    int   (*connect)(const char *host, uint16_t port, int timeout_ms, int verify);
};

/* Where the recent pages are kept (default on ESP32: Preferences / NVS) */
struct wap_store_t {
    int  (*load)(const char *key, void *buf, int cap, void *user);
    int  (*save)(const char *key, const void *buf, int len, void *user);
    void  *user;
};

/* Bookmarks the sketch keeps (MicroWAPFile.h: a file) */
struct wap_bookmarks_t {
    int  (*count)(void *user);
    int  (*get)(int idx, char *url, int url_cap, char *title, int title_cap, void *user);
    int  (*add)(const char *url, const char *title, void *user);
    int  (*remove)(int idx, void *user);
    void  *user;
};

class MicroWAP {
public:
    struct Config {
        Adafruit_GFX *gfx      = nullptr;
        uint16_t      fg_color = 0xFFFF;
        uint16_t      bg_color = 0x0000;
        Client       *http_client = nullptr;
        UDP          *udp         = nullptr;
        const wap_https_t *https  = nullptr;
        const char   *gateway_host    = "127.0.0.1";
        uint16_t      gateway_cl_port = 9200;
        uint16_t      gateway_co_port = 9201;
        uint16_t      gateway_secure_cl_port = 9202;
        uint16_t      gateway_secure_co_port = 9203;
        bool          gateway_secure         = false;
        const wap_wtls_ca_t *wtls_cas        = nullptr;
        int           wtls_ca_count          = 0;
        void        (*present)() = nullptr;     /* push a buffered display */
        void        (*poll)()    = nullptr;     /* the keys, during a fetch / dialog */
        bool          hash_opens_address = true;
        uint16_t      accent_color = 0;         /* the title bar and soft keys' */
        uint8_t       scale        = 1;
        wap_splash_t  splash = { nullptr, 0, 0, nullptr, nullptr, WAP_SPLASH_CENTER, 0 };
        const char   *home_url = nullptr;
        const wap_bookmark_t  *bookmarks       = nullptr;
        int                    bookmark_count  = 0;
        const wap_bookmarks_t *bookmark_source = nullptr;
        bool               keep_recent = true;
        const wap_store_t *store       = nullptr;
        const char        *default_charset = nullptr;
    };

    void splash(const Config &cfg);     /* before begin: a slow start-up */
    void splashStatus(const char *text);
    void splashProgress(int pct);
    bool begin(const Config &cfg);
    bool loop();
    void requestBlit();
    void setNetStatus(int level);
    static int rssiBars(int rssi);

    void keyUp();
    void keyDown();
    void keySelect();
    void keyLeftSoft();
    void keyRightSoft();
    void keyRightSoftLong();
    void keyBack();
    void keyChar(char c);
    void keyDigit(int d);
    void keyDigitLong(int d);
    void keyModeCycle();                /* # */
    void keyModeNumeric();              /* # held */
    void keyT9Next();                   /* * */
    void keyGoToAddress();
    void onConsole(void (*fn)(const char *s, int newline));

private:
    Config cfg_;
    void applyConfig(const Config &cfg);
};

#endif /* MICROWAP_HPP */
