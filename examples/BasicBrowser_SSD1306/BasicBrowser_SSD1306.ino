/*
 * BasicBrowser_SSD1306 — minimal WAP browser example.
 *
 *   Display:  SSD1306 128x64 I2C OLED
 *   Input:    4x4 matrix keypad
 *   Network:  WiFiClient (HTTP) + WiFiClientSecure (https://) +
 *             WiFiUDP (WAP gateway)
 *
 * Wiring: pins.h, for the ESP32, ESP32-S3, ESP32-C3 and ESP32-C6.
 *
 *   Keypad layout:    1  2  3  A(UP)
 *                     4  5  6  B(DOWN)
 *                     7  8  9  C(short=SELECT, long=LEFT_SOFT)
 *                     *  0  #  D(short=BACK,   long=RIGHT_SOFT)
 *   D held on ~1 s: a held Clear empties a text field.
 *   # short: input mode (on a page: SELECT); long: 123 mode in a text
 *   field, else the URL bar (cfg.hash_opens_address).  A spare key could
 *   call wap.keyGoToAddress() instead.
 *
 * Configure WiFi creds + WAP gateway in the constants below.
 *
 * Look & start-up (all optional, see MicroWAP::Config):
 *   - a splash covers the Wi-Fi join (splash() before begin());
 *   - cfg.home_url opens a page when the splash ends;
 *   - the start screen lists bookmarks (a list in the program, or a
 *     "URL title" file on LittleFS/SD that the browser can add to) and
 *     recent pages, which ESP32 NVS keeps across reboots;
 *   - the look is set at build time (see the build flags in setup()):
 *     the title bar (default) or a band for yellow/blue two-tone OLEDs,
 *     the original look, link underlines and line spacing.
 */
#include <MicroWAP.h>
#include "pins.h"

/* ESP32: Wi-Fi, TLS and the browser outgrow the default 1.2 MB app
 * partition, so stop here rather than at the link */
#if defined(ARDUINO_PARTITION_default) || defined(ARDUINO_PARTITION_default_ffat)
#error "Select Tools > Partition Scheme > Huge APP (3MB No OTA/1MB SPIFFS)"
#endif
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#if defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif
#include <WiFiClient.h>
#include <WiFiUdp.h>
#if defined(ESP32)
#include <WiFiClientSecure.h>
#include <MicroWAPHttps.h>     /* https:// (ESP32 only) */
#endif

/* ---- Build-time WiFi credentials ---- */
#ifndef WIFI_SSID
#define WIFI_SSID  "Wokwi-GUEST"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS  ""
#endif

#define OLED_W 128
#define OLED_H 64

Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
WiFiClient       httpClient;
#if defined(ESP32)
WiFiClientSecure httpsClient;
#endif
WiFiUDP          wapUdp;
MicroWAP       wap;

#if defined(ESP32)
/* https://: PEM text of the CA certificates that sign your servers.
 * nullptr: every https:// server gets an Accept / Cancel prompt. */
static const char *const HTTPS_CA = nullptr;
#endif

/* Start-screen bookmarks (read-only).  For ones the user can add and
 * delete on the device, use a file instead — see setup(). */
static const wap_bookmark_t bookmarks[] = {
    { "http://gtrxac.fi/wap/",               "gtrxac.fi" },
    { "http://192.168.1.20:8077/index.wml",  "Local test server" },
};

/* ---- 4x4 matrix keypad ---- */
static const int kpRows[4] = { KP_ROW_PINS };
static const int kpCols[4] = { KP_COL_PINS };

#define KP_C    11      /* short=SELECT, long=LEFT_SOFT */
#define KP_D    15      /* short=BACK,   long=RIGHT_SOFT */
#define KP_A     3      /* UP   */
#define KP_B     7      /* DOWN */
#define KP_STAR 12
#define KP_HASH 14      /* short=mode,   long=123 / URL bar */

static const int kpDigit[16] = {
    1, 2, 3, -1,
    4, 5, 6, -1,
    7, 8, 9, -1,
    -1, 0, -1, -1
};

#define KP_DEBOUNCE_MS         20
#define KP_LONG_PRESS_MS      350
#define KP_REPEAT_DELAY_MS    400
#define KP_REPEAT_INTERVAL_MS 100
#define KP_CLEAR_HOLD_MS      700     /* D still down after RIGHT_SOFT */

static int  kpStable     = -1;
static unsigned long kpLockoutMs;
static unsigned long kpPressMs;
static int  kpLongFired  = 0;   /* 1: long press, 2: then held Clear */
static unsigned long kpRepeatMs;

static void keypadInit(void)
{
    for (int r = 0; r < 4; r++)
    {
        pinMode(kpRows[r], OUTPUT);
        digitalWrite(kpRows[r], HIGH);
    }
    for (int c = 0; c < 4; c++)
        pinMode(kpCols[c], INPUT_PULLUP);
}

static int keypadScan(void)
{
    for (int r = 0; r < 4; r++)
    {
        digitalWrite(kpRows[r], LOW);
        delayMicroseconds(10);
        for (int c = 0; c < 4; c++)
        {
            if (digitalRead(kpCols[c]) == LOW)
            {
                digitalWrite(kpRows[r], HIGH);
                return r * 4 + c;
            }
        }
        digitalWrite(kpRows[r], HIGH);
    }
    return -1;
}

/* Poll the matrix and dispatch to wap.keyXxx().  Returns true if any
 * event was raised this slice. */
static bool keypadPoll(void)
{
    int raw = keypadScan();
    bool dispatched = false;
    unsigned long now = millis();

    if (now - kpLockoutMs < KP_DEBOUNCE_MS)
        return false;

    if (raw != kpStable)
    {
        int oldKey = kpStable;
        kpStable    = raw;
        kpLockoutMs = now;

        /* Short-press release of C/D/# fires SELECT/BACK/mode: their
         * long press does something else, which must not follow it */
        if (oldKey >= 0 && raw != oldKey && !kpLongFired)
        {
            if (oldKey == KP_C)
            {
                wap.keySelect();
                dispatched = true;
            }
            else if (oldKey == KP_D)
            {
                wap.keyBack();
                dispatched = true;
            }
            else if (oldKey == KP_HASH)
            {
                wap.keyModeCycle();
                dispatched = true;
            }
        }

        /* New press: instant dispatch for everything except C/D/# */
        if (raw >= 0 && raw != oldKey)
        {
            kpPressMs   = now;
            kpLongFired = 0;
            kpRepeatMs  = now + KP_REPEAT_DELAY_MS;
            if (raw != KP_C && raw != KP_D && raw != KP_HASH)
            {
                int d = kpDigit[raw];
                if (d >= 0)
                    wap.keyDigit(d);
                else if (raw == KP_A)
                    wap.keyUp();
                else if (raw == KP_B)
                    wap.keyDown();
                else if (raw == KP_STAR)
                    wap.keyT9Next();
                dispatched = true;
            }
        }
    }
    else if (raw >= 0)
    {
        /* Long-press dispatch.  C/D map to soft keys; digit keys
         * insert a literal '0'-'9' (replacing the multitap letter
         * the short-press just inserted, in ABC modes); '#' jumps
         * straight to numeric mode, or opens the URL bar outside a
         * text field. */
        if (!kpLongFired && now - kpPressMs >= KP_LONG_PRESS_MS)
        {
            kpLongFired = 1;
            if (raw == KP_C)
            {
                wap.keyLeftSoft();
                dispatched = true;
            }
            else if (raw == KP_D)
            {
                wap.keyRightSoft();
                dispatched = true;
            }
            else if (raw == KP_HASH)
            {
                wap.keyModeNumeric();
                dispatched = true;
            }
            else
            {
                int d = kpDigit[raw];
                if (d >= 0)
                {
                    wap.keyDigitLong(d);
                    dispatched = true;
                }
            }
        }
        else if (raw == KP_D && kpLongFired == 1 &&
                 now - kpPressMs >= KP_LONG_PRESS_MS + KP_CLEAR_HOLD_MS)
        {
            kpLongFired = 2;
            wap.keyRightSoftLong();
            dispatched = true;
        }
        /* Auto-repeat on UP/DOWN */
        if ((raw == KP_A || raw == KP_B) && now >= kpRepeatMs)
        {
            kpRepeatMs = now + KP_REPEAT_INTERVAL_MS;
            if (raw == KP_A)
                wap.keyUp();
            else
                wap.keyDown();
            dispatched = true;
        }
    }
    return dispatched;
}

void setup(void)
{
    Serial.begin(115200);
    Serial.println("BasicBrowser_SSD1306");

    Wire.begin(OLED_SDA, OLED_SCL);
    Wire.setClock(400000);
    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C))
    {
        Serial.println("SSD1306 init failed");
        while (1)
            delay(1000);
    }
    display.clearDisplay();
    display.display();

    keypadInit();

    MicroWAP::Config cfg;
    cfg.gfx             = &display;
    cfg.fg_color        = SSD1306_WHITE;
    cfg.bg_color        = SSD1306_BLACK;
    /* Push status repaints (splash, loading indicator) to the OLED at once */
    cfg.present         = [] {
                              display.display();
                          };
    /* Keys while a page loads (Back cancels it) or a dialog waits
     * (the certificate prompt: Select accepts, Back cancels) */
    cfg.poll            = [] {
                              keypadPoll();
                          };

    /* Splash while Wi-Fi joins.  Swap in your own 1-bpp logo with
     * cfg.splash.logo / logo_w / logo_h (MSB-first rows). */
    cfg.splash.title    = "MicroWAP Browser";
    cfg.splash.min_ms   = 1500;
    /* cfg.home_url     = "http://192.168.1.20:8077/index.wml"; */
    cfg.bookmarks       = bookmarks;
    cfg.bookmark_count  = sizeof(bookmarks) / sizeof(bookmarks[0]);
    /* ...or a "URL title" file (Options -> Add / Delete bookmark edit it):
     *   #include <LittleFS.h>  #include <MicroWAPFile.h>  LittleFS.begin(true);
     *   cfg.bookmark_source = wapBookmarkFile(LittleFS, "/bookmarks.txt");
     * Leave both unset for no bookmarks; cfg.keep_recent = false keeps
     * recent pages in RAM only. */
    /* Build settings (library wap_config.h) are set like the screen size,
     *   --build-property "compiler.c.extra_flags=-DFEATURE_T9=0"
     * (and compiler.cpp.extra_flags): the README's "Trimming flash" lists
     * the FEATURE_* parts that can be left out.  The look is fixed. */
    wap.splash(cfg);

    /* Always start the STA netif so lwIP comes up — NetworkUDP::begin
     * asserts on a NULL TCP/IP semaphore otherwise.  Connect only if a
     * real SSID is configured. */
    WiFi.mode(WIFI_STA);

    if (WIFI_SSID[0])
    {
        WiFi.begin(WIFI_SSID, WIFI_PASS);
        wap.splashStatus("JOINING WI-FI");
        Serial.printf("WiFi: %s", WIFI_SSID);
        for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++)
        {
            wap.splashProgress(-1);
            delay(500);
            Serial.print(".");
        }
        Serial.println();
        if (WiFi.status() == WL_CONNECTED)
        {
            Serial.println(WiFi.localIP());
            wap.splashStatus("CONNECTED");
        }
        else
        {
            Serial.println("WiFi failed — running offline");
            wap.splashStatus("OFFLINE");
        }
        wap.splashProgress(-2);     /* hide the progress line */
    }

    /* Wire up network only when WiFi is up; otherwise the browser
     * still launches and renders, just with no fetch capability. */
    if (WiFi.status() == WL_CONNECTED)
    {
        cfg.http_client     = &httpClient;
        cfg.udp             = &wapUdp;
        cfg.gateway_host    = "127.0.0.1";
        cfg.gateway_cl_port = 9200;
        cfg.gateway_co_port = 9201;
        /* https:// directly; servers HTTPS_CA doesn't vouch for get an
         * Accept / Cancel prompt.  Drop this line (and the
         * MicroWAPHttps.h include) to save ~94 KB of flash. */
#if defined(ESP32)
        cfg.https           = wapHttps(httpsClient, HTTPS_CA);
#endif
        /* WTLS to the gateway (https:// in gateway mode): the gateway's
         * CA (WTLSCertificates DER, here wtls_test_ca), and Security on for every
         * page:
         *   static const wap_wtls_ca_t cas[] = {
         *       { wtls_test_ca, sizeof(wtls_test_ca) } };
         *   cfg.wtls_cas = cas;  cfg.wtls_ca_count = 1;
         *   cfg.gateway_secure = true;
         * Certificate dates are checked once the clock is set
         * (configTime(0, 0, "pool.ntp.org")). */
    }
    wap.begin(cfg);
    display.display();
}

/* Title-bar signal bars from the Wi-Fi link, checked about every 2 s:
 * loop() comes round every 5+ ms, so it lands in the first 8 ms of each
 * 2048 ms once or twice (no state kept, no RAM). */
static void netStatusPoll(void)
{
    if ((millis() & 2047) >= 8)
        return;
    wap.setNetStatus(WiFi.status() == WL_CONNECTED
                     ? MicroWAP::rssiBars(WiFi.RSSI()) : WAP_NET_OFFLINE);
}

void loop(void)
{
    bool needFlush = keypadPoll();
    if (wap.loop())
        needFlush = true;
    if (needFlush)
        display.display();
    netStatusPoll();
    delay(5);
}
