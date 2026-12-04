/*
 * BasicBrowser_ST77xx — minimal WAP browser example (color TFT).
 *
 *   Display:  ST7735 (128x128 / 128x160) or ST7789 (240x240 / 240x320)
 *   Input:    4x4 matrix keypad
 *   Network:  WiFiClient (HTTP) + WiFiClientSecure (https://) +
 *             WiFiUDP (WAP gateway)
 *
 * Wiring: pins.h, for the ESP32, ESP32-S3 and ESP32-C6.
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
 * Pick the display by uncommenting one ST_PANEL_* below.  The browser
 * canvas is monochrome, 128x64 by default, and is drawn centred on the
 * panel; fg/bg colours map mono pixels to any RGB565 value and the
 * chrome (title bar, soft keys) uses ACCENT.
 *
 * To use more of the panel, build the library with a bigger canvas
 * (the framebuffer costs W*H/8 bytes of RAM), e.g. with arduino-cli:
 *   --build-property "compiler.cpp.extra_flags=-DSCREEN_WIDTH=120 -DSCREEN_HEIGHT=120"
 *   --build-property "compiler.c.extra_flags=-DSCREEN_WIDTH=120 -DSCREEN_HEIGHT=120"
 *   240x240 -> 120x120 (drawn 2x)    128x160 -> 128x160    128x128 -> 128x128
 * The sketch doubles the canvas automatically when it fits the panel.
 */
#include <MicroWAP.h>
#include "pins.h"

/* ESP32: Wi-Fi, TLS and the browser outgrow the default 1.2 MB app
 * partition, so stop here rather than at the link */
#if defined(ARDUINO_PARTITION_default) || defined(ARDUINO_PARTITION_default_ffat)
#error "Select Tools > Partition Scheme > Huge APP (3MB No OTA/1MB SPIFFS)"
#endif
#include <wap_config.h>      /* SCREEN_WIDTH / SCREEN_HEIGHT of the canvas */
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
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

/* ---- Pick a panel ---- */
#define ST_PANEL_ST7789_240x240
//#define ST_PANEL_ST7789_240x320
//#define ST_PANEL_ST7735_128x160
//#define ST_PANEL_ST7735_128x128

/* ---- Build-time WiFi credentials ---- */
#ifndef WIFI_SSID
#define WIFI_SSID  "Wokwi-GUEST"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS  ""
#endif

/* Chrome colour (RGB565): amber.  0 = same as the text colour. */
#define ACCENT 0xFD20

#if defined(ST_PANEL_ST7789_240x240)
  #define TFT_W 240
  #define TFT_H 240
Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
  #define TFT_BEGIN()  tft.init(TFT_W, TFT_H)
#elif defined(ST_PANEL_ST7789_240x320)
  #define TFT_W 240
  #define TFT_H 320
Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
  #define TFT_BEGIN()  tft.init(TFT_W, TFT_H)
#elif defined(ST_PANEL_ST7735_128x160)
  #define TFT_W 128
  #define TFT_H 160
Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);
  #define TFT_BEGIN()  tft.initR(INITR_BLACKTAB)
#elif defined(ST_PANEL_ST7735_128x128)
  #define TFT_W 128
  #define TFT_H 128
Adafruit_ST7735 tft(TFT_CS, TFT_DC, TFT_RST);
  #define TFT_BEGIN()  tft.initR(INITR_144GREENTAB)
#else
  #error "Pick one ST_PANEL_* macro"
#endif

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
    Serial.println("BasicBrowser_ST77xx");

    TFT_BEGIN();
    tft.setRotation(0);
    tft.fillScreen(ST77XX_BLACK);

    keypadInit();

    MicroWAP::Config cfg;
    cfg.gfx             = &tft;
    cfg.fg_color        = ST77XX_WHITE;
    cfg.bg_color        = ST77XX_BLACK;
    cfg.accent_color    = ACCENT;
    cfg.scale = (TFT_W >= 2 * SCREEN_WIDTH && TFT_H >= 2 * SCREEN_HEIGHT) ? 2 : 1;
    /* Keys while a page loads (Back cancels it) or a dialog waits
     * (the certificate prompt: Select accepts, Back cancels) */
    cfg.poll            = [] {
                              keypadPoll();
                          };
    cfg.splash.title    = "WAP";
    cfg.splash.subtitle = "BROWSER";
    cfg.splash.layout   = WAP_SPLASH_WORDMARK;
    cfg.splash.min_ms   = 1500;
    /* Build settings (library wap_config.h) are set like the screen size,
     *   --build-property "compiler.c.extra_flags=-DFEATURE_T9=0"
     * (and compiler.cpp.extra_flags): the README's "Trimming flash" lists
     * the FEATURE_* parts that can be left out.  The look is fixed. */
    wap.splash(cfg);                /* TFT draws straight to the glass */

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
            Serial.println(WiFi.localIP());
        else
            Serial.println("WiFi failed — running offline");
        wap.splashStatus(WiFi.status() == WL_CONNECTED ? "CONNECTED" : "OFFLINE");
        wap.splashProgress(-2);
    }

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
    }
    wap.begin(cfg);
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
    keypadPoll();
    wap.loop();
    netStatusPoll();
    delay(5);
}
