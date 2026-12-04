/*
 * BasicBrowser_IrRemote — WAP browser driven by an IR remote.
 *
 *   Display:  SSD1306 128x64 I2C OLED
 *   Input:    NEC IR remote (the cheap 17-key "MX" remote, addr 0x00)
 *   Network:  WiFiClient (HTTP) + WiFiClientSecure (https://) +
 *             WiFiUDP (WAP gateway)
 *
 * Wiring: pins.h, for the ESP32, ESP32-S3, ESP32-C3, ESP32-C6 and
 * ESP8266.
 *
 * Remote → action mapping (NEC, address 0x00):
 *
 *   UP / DOWN          arrow keys; auto-repeat while held
 *   LEFT  (short)      Back
 *   LEFT  (long)       Left soft key  (Options / Menu)
 *   RIGHT (short)      Select         (mirrors OK)
 *   RIGHT (long)       Right soft key; held on ~1 s, a held Clear empties
 *                      a text field
 *   OK                 Select
 *   0-9 (short)        Digit / multitap letter
 *   0-9 (long)         Insert literal digit
 *   *                  T9 candidate cycle
 *   # (short)          Cycle input mode (T9 / abc / ABC / 123)
 *   # (long)           Jump to numeric (123) mode; outside a text field,
 *                      open the URL bar (cfg.hash_opens_address)
 *
 * LEFT, RIGHT and # use a release-detect pattern so a short tap doesn't
 * also fire the long-press action when held briefly.
 *
 * Configure WiFi creds + WAP gateway in the constants below.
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

#define DECODE_NEC
#define NO_LED_FEEDBACK_CODE    /* begin() turns the feedback LED off anyway */
#if defined(ESP32)
#define SEND_PWM_BY_TIMER       /* IRremote's ESP32 default, said here (nothing is sent) */
#endif
#include <IRremote.hpp>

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

/* ---- NEC remote codes (addr 0x00) ---- */
#define IR_ADDR  0x00

#define IR_UP    0x18
#define IR_DOWN  0x52
#define IR_LEFT  0x08
#define IR_RIGHT 0x5A
#define IR_OK    0x1C
#define IR_1     0x45
#define IR_2     0x46
#define IR_3     0x47
#define IR_4     0x44
#define IR_5     0x40
#define IR_6     0x43
#define IR_7     0x07
#define IR_8     0x15
#define IR_9     0x09
#define IR_0     0x19
#define IR_STAR  0x16
#define IR_HASH  0x0D

/* NEC sends a repeat frame ~110 ms after the initial press, then
 * every ~110 ms while held.  Three repeats ≈ 330 ms ≈ a long-press. */
#define IR_LONG_REPEATS         3
/* RIGHT still held ~700 ms after the right soft key: a held Clear */
#define IR_CLEAR_REPEATS        (IR_LONG_REPEATS + 6)
/* After the last frame, give one repeat-window of slack before we
 * declare the button released and fire any deferred short-press. */
#define IR_RELEASE_TIMEOUT_MS 140

static int irToDigit(uint16_t cmd)
{
    switch (cmd)
    {
    case IR_0:
        return 0;
    case IR_1:
        return 1;
    case IR_2:
        return 2;
    case IR_3:
        return 3;
    case IR_4:
        return 4;
    case IR_5:
        return 5;
    case IR_6:
        return 6;
    case IR_7:
        return 7;
    case IR_8:
        return 8;
    case IR_9:
        return 9;
    }
    return -1;
}

static bool dispatchShort(uint16_t cmd)
{
    int d = irToDigit(cmd);
    if (d >= 0)
    {
        wap.keyDigit(d);
        return true;
    }
    switch (cmd)
    {
    case IR_UP:
        wap.keyUp();
        return true;
    case IR_DOWN:
        wap.keyDown();
        return true;
    case IR_LEFT:
        wap.keySelect();
        return true;
    case IR_RIGHT:
        wap.keyBack();
        return true;
    case IR_OK:
        wap.keySelect();
        return true;
    case IR_STAR:
        wap.keyT9Next();
        return true;
    case IR_HASH:
        wap.keyModeCycle();
        return true;
    }
    return false;
}

static bool dispatchLong(uint16_t cmd)
{
    int d = irToDigit(cmd);
    if (d >= 0)
    {
        wap.keyDigitLong(d);
        return true;
    }
    switch (cmd)
    {
    case IR_LEFT:
        wap.keyLeftSoft();
        return true;
    case IR_RIGHT:
        wap.keyRightSoft();
        return true;
    case IR_HASH:
        wap.keyModeNumeric();
        return true;
    }
    return false;
}

static bool isDeferredKey(uint16_t cmd)
{
    /* Keys whose short and long actions are unrelated — defer the
     * short-press until release so a long-hold doesn't fire both. */
    return cmd == IR_LEFT || cmd == IR_RIGHT || cmd == IR_HASH;
}

static uint16_t      irLastCmd;
static int           irRepeatCount;
static bool          irLongFired;
static bool          irDeferredShort;
static uint16_t      irDeferredCmd;
static unsigned long irLastDecodeMs;

static bool irPoll(void)
{
    bool dispatched = false;
    unsigned long now = millis();

    /* Deferred short-press fires once the button has been quiet long
     * enough that we know the user has released it. */
    if (irDeferredShort && (now - irLastDecodeMs) > IR_RELEASE_TIMEOUT_MS)
    {
        if (dispatchShort(irDeferredCmd))
            dispatched = true;
        irDeferredShort = false;
    }

    if (!IrReceiver.decode())
        return dispatched;
    auto &d = IrReceiver.decodedIRData;
    irLastDecodeMs = now;

    if (d.protocol == NEC && d.address == IR_ADDR)
    {
        bool repeat = d.flags & IRDATA_FLAGS_IS_REPEAT;
        uint16_t cmd = repeat ? irLastCmd : d.command;

        if (!repeat)
        {
            /* New press preempts any pending deferred short. */
            if (irDeferredShort)
            {
                if (dispatchShort(irDeferredCmd))
                    dispatched = true;
                irDeferredShort = false;
            }
            irLastCmd     = cmd;
            irRepeatCount = 0;
            irLongFired   = false;
            if (isDeferredKey(cmd))
            {
                irDeferredShort = true;
                irDeferredCmd   = cmd;
            }
            else
            {
                if (dispatchShort(cmd))
                    dispatched = true;
            }
        }
        else
        {
            irRepeatCount++;
            if (cmd == IR_UP || cmd == IR_DOWN)
            {
                if (dispatchShort(cmd))
                    dispatched = true;
            }
            else if (!irLongFired && irRepeatCount >= IR_LONG_REPEATS)
            {
                irLongFired    = true;
                irDeferredShort = false;     /* long supersedes short */
                if (dispatchLong(cmd))
                    dispatched = true;
            }
            else if (cmd == IR_RIGHT && irRepeatCount == IR_CLEAR_REPEATS)
            {
                wap.keyRightSoftLong();
                dispatched = true;
            }
        }
    }
    else
    {
        Serial.printf("IR unknown: proto=%d addr=0x%04X cmd=0x%04X\n",
                      (int)d.protocol, d.address, d.command);
    }
    IrReceiver.resume();
    return dispatched;
}

void setup(void)
{
    Serial.begin(115200);
    Serial.println("BasicBrowser_IrRemote");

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

    IrReceiver.begin(IR_PIN, DISABLE_LED_FEEDBACK);

    MicroWAP::Config cfg;
    cfg.gfx             = &display;
    cfg.fg_color        = SSD1306_WHITE;
    cfg.bg_color        = SSD1306_BLACK;
    cfg.present         = [] {
                              display.display();
                          };
    /* Keys while a page loads (Back cancels it) or a dialog waits
     * (the certificate prompt: Select accepts, Back cancels) */
    cfg.poll            = [] {
                              irPoll();
                          };
    cfg.splash.title    = "MicroWAP Browser";
    cfg.splash.subtitle = "IR remote";
    cfg.splash.layout   = WAP_SPLASH_SIDE;
    cfg.splash.min_ms   = 1500;
    /* Build settings (library wap_config.h) are set like the screen size,
     *   --build-property "compiler.c.extra_flags=-DFEATURE_T9=0"
     * (and compiler.cpp.extra_flags): the README's "Trimming flash" lists
     * the FEATURE_* parts that can be left out.  The look is fixed. */
    wap.splash(cfg);                /* covers the Wi-Fi join below */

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
    bool needFlush = irPoll();
    if (wap.loop())
        needFlush = true;
    if (needFlush)
        display.display();
    netStatusPoll();
    delay(5);
}
