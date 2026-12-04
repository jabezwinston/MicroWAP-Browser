/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser - PC simulator
 *
 * The browser in a phone: phone.c draws it, host_x11.c / host_win32.c
 * put it in a window and report the mouse and the keyboard, sim_loop.c
 * runs wap_loop() every 100 ms between them.  Click the phone's keys;
 * the keyboard types text (and Backspace, Enter, Up, Down).  The (i) at
 * the phone's top left shows what this is: the version, the copyright
 * and the licences.
 *
 * Resolution is compile-time (wap_config.h's desktop profile sets
 * SCREEN_WIDTH / SCREEN_HEIGHT / SCREEN_SCALE).  It starts on HTTP; a
 * gateway on the command line starts it on WSP through that gateway:
 *
 *   ./build/sim -g 10.0.0.1:9200,9201
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#else
#include <signal.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wap_config.h"
#include "wap.h"
#include "ui/browser.h"
#include "net_posix.h"
#include "store_posix.h"
#include "sim.h"
#include "sim_loop.h"
#include "sim_socket.h"
#include "phone.h"
#include "host.h"
#if NET_POSIX_TLS
#include "mbedtls/version.h"
#endif

/* ---- Keys for a waiting dialog (WMLScript Dialogs.*, a certificate
 * prompt): queued, as several can arrive in one round of the loop (fast
 * typing, `kbd text`) before the dialog takes the first ---- */
#define FEED_MAX 32
typedef struct {
    int  key;                       /* WAP_KEY_* */
    char ch;
} feed_t;
static feed_t g_feed[FEED_MAX];
static int    g_feed_first;
static int    g_feed_count;
static int    g_awaiting;

/* ---- -g: start on WSP through the gateway given ---- */
static int g_start_wsp;

/* ---- The window ---- */
static int g_windowed;
static int g_screen_stale;

/* What the browser is started with (sim_restart: again) */
wap_host_t    sim_host;
wap_options_t sim_options;

/* ---- Demo splash (-s) ---- */
static const wap_splash_t g_demo_splash = {
    NULL, 0, 0, WAP_PRODUCT_NAME, "V" WAP_VERSION " - WML 1.3", WAP_SPLASH_CENTER, 1500
};

/* ================================================================
 *  Command-line parsing
 * ================================================================ */
static int readable(const char *path)
{
    FILE *file = fopen(path, "rb");

    if (!file)
        return 0;
    fclose(file);
    return 1;
}

static void usage_and_exit(const char *argv0, const char *msg,
                           const char *value, int exit_code)
{
    FILE *stream = (exit_code == 0) ? stdout : stderr;

    if (msg)
    {
        fprintf(stream, "%s", msg);
        if (value && value[0])
            fprintf(stream, ": %s", value);
        fputc('\n', stream);
    }
    fprintf(stream, "Usage: %s [-h|--help] [-g host[:port][,co_port]]",
            argv0 ? argv0 : "microwap");
    fprintf(stream,
            "\n"
            "       [-s] [--home URL] [--store DIR] [--bookmarks FILE]\n"
            "       [--wtls-ca FILE] [--tls-ca FILE]\n");

    if (exit_code == 0)
    {
        fprintf(stream, "\nOptions:\n");
        fprintf(stream, "  -h, --help              Show this help message and exit\n");
        fprintf(stream, "  -g, --gateway SPEC      Start on WSP through this WAP gateway\n");
        fprintf(stream, "                          (without it: HTTP to the server)\n");
        fprintf(stream, "                          Format: host[:port][,co_port]\n");
        fprintf(stream, "                          Default: %s:%d,%d\n",
                WAP_GATEWAY_HOST, WAP_GATEWAY_PORT, WAP_GATEWAY_CO_PORT);
        fprintf(stream, "  -s, --splash            Show the demo splash for 1.5 s\n");
        fprintf(stream, "      --home URL          Open URL at start-up (after the splash)\n");
        fprintf(stream, "      --store DIR         Keep recent pages across runs in DIR\n");
        fprintf(stream, "      --bookmarks FILE    Start-screen bookmarks: \"URL title\" lines\n");
        fprintf(stream, "      --wtls-ca FILE      Trust this WTLS CA certificate (WAP-261\n");
        fprintf(stream, "                          WTLSCertificates)\n");
        fprintf(stream, "      --tls-ca FILE       Trust the CAs in this PEM file for https://\n");
        fprintf(stream, "                          (default: the system's)\n");
    }

    exit(exit_code);
}

static int parse_port_value(const char *text, int *out_port)
{
    char *end = NULL;
    long value;
    if (!text || !text[0])
        return 0;
    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || !end || *end != '\0' || value <= 0 || value > 65535)
        return 0;
    *out_port = (int)value;
    return 1;
}

static int parse_gateway_spec(const char *spec, char *host, int host_sz,
                              int *port, int *co_port)
{
    char buf[320];
    char *comma, *colon;
    int parsed_port    = WAP_GATEWAY_PORT;
    int parsed_co_port = WAP_GATEWAY_CO_PORT;

    if (!spec || !spec[0])
        return 0;
    snprintf(buf, sizeof(buf), "%s", spec);

    comma = strrchr(buf, ',');
    if (comma)
    {
        *comma++ = '\0';
        if (!parse_port_value(comma, &parsed_co_port))
            return 0;
    }
    colon = strrchr(buf, ':');
    if (colon)
    {
        *colon++ = '\0';
        if (!parse_port_value(colon, &parsed_port))
            return 0;
    }
    if (!buf[0])
        return 0;
    snprintf(host, host_sz, "%s", buf);
    *port = parsed_port;
    *co_port = parsed_co_port;
    return 1;
}

/* The trusted WTLS CA (--wtls-ca, control `wtls_ca`) */
int sim_load_wtls_ca(const char *path)
{
#if FEATURE_WTLS
    static uint8_t cert[2048];
    static wap_wtls_ca_t ca;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    size_t n = fread(cert, 1, sizeof(cert), f);
    fclose(f);
    if (n == 0)
        return -1;
    ca.cert = cert;
    ca.len = (uint16_t)n;
    wap_set_wtls_cas(&ca, 1);
    return 0;
#else
    (void)path;
    return -1;
#endif
}

static void parse_cli_args(int *argc, char ***argv)
{
    if (!argc || !argv || !*argv || *argc <= 0)
        return;

    char **args = *argv;
    int write_idx = 1;
    for (int i = 1; i < *argc; i++)
    {
        const char *arg = args[i];

        if (strcmp(arg, "-g") == 0 || strcmp(arg, "--gateway") == 0)
        {
            if (i + 1 >= *argc)
                usage_and_exit(args[0], "Missing value for gateway option", NULL, 2);
            char host[256];
            int port = 0, co_port = 0;
            if (!parse_gateway_spec(args[i + 1], host, sizeof(host),
                                    &port, &co_port))
            {
                usage_and_exit(args[0], "Invalid gateway specification", args[i + 1], 2);
            }
            wap_set_gateway(host, (uint16_t)port);
            wap_set_gateway_co_port((uint16_t)co_port);
            g_start_wsp = 1;
            i++;
            continue;
        }
        if (strcmp(arg, "-s") == 0 || strcmp(arg, "--splash") == 0)
        {
            sim_options.splash = &g_demo_splash;
            continue;
        }
        if (strcmp(arg, "--home") == 0)
        {
            if (i + 1 >= *argc)
                usage_and_exit(args[0], "Missing value for home option", NULL, 2);
            sim_options.home = args[++i];
            continue;
        }
        if (strcmp(arg, "--store") == 0 || strcmp(arg, "--bookmarks") == 0)
        {
            if (i + 1 >= *argc)
                usage_and_exit(args[0], "Missing value for option", arg, 2);
            if (arg[2] == 's')
                store_posix_set_dir(args[++i]);
            else
                store_posix_set_bookmarks(args[++i]);
            continue;
        }
        if (strcmp(arg, "--wtls-ca") == 0)
        {
            if (i + 1 >= *argc)
                usage_and_exit(args[0], "Missing value for option", arg, 2);
            if (sim_load_wtls_ca(args[++i]) != 0)
                usage_and_exit(args[0], "Can't read the WTLS CA", args[i], 2);
            continue;
        }
        if (strcmp(arg, "--tls-ca") == 0)
        {
            if (i + 1 >= *argc)
                usage_and_exit(args[0], "Missing value for option", arg, 2);
            if (!readable(args[++i]))
                usage_and_exit(args[0], "Can't read the TLS CA", args[i], 2);
            net_posix_set_tls_ca(args[i]);
            continue;
        }
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0)
            usage_and_exit(args[0], NULL, NULL, 0);

        args[write_idx++] = args[i];
    }
    args[write_idx] = NULL;
    *argc = write_idx;
}

/* ================================================================
 *  Keys: the phone's, the keyboard's
 *
 *  As the device's MicroWAP.cpp maps them: a WMLScript dialog
 *  waiting for a key gets it (feed), else the browser does.
 * ================================================================ */
static int awaiting(void)
{
    return g_awaiting;
}

/* A key for the waiting dialog */
static void feed(int key, char ch)
{
    feed_t *slot;

    if (g_feed_count >= FEED_MAX)
        return;
    slot = &g_feed[(g_feed_first + g_feed_count) % FEED_MAX];
    slot->key = key;
    slot->ch = ch;
    g_feed_count++;
}

/* A key to the dialog when one waits (dialog_key 0: it takes none
 * there), else to the browser */
static void dispatch_key(int dialog_key, char ch, int browser_key)
{
    if (awaiting())
    {
        if (dialog_key)
            feed(dialog_key, ch);
        return;
    }
    wap_key(browser_key);
}

static void phone_pressed(int key)
{
    switch (key)
    {
    case PHONE_KEY_SOFT_LEFT:
        dispatch_key(WAP_KEY_OK, 0, WAP_SOFT_LEFT);
        break;
    case PHONE_KEY_SOFT_RIGHT:
        dispatch_key(WAP_KEY_CANCEL, 0, WAP_SOFT_RIGHT);
        break;
    case PHONE_KEY_UP:
        dispatch_key(WAP_KEY_UP, 0, WAP_UP);
        break;
    case PHONE_KEY_DOWN:
        dispatch_key(WAP_KEY_DOWN, 0, WAP_DOWN);
        break;
    case PHONE_KEY_SELECT:
        dispatch_key(WAP_KEY_OK, 0, WAP_SELECT);
        break;
    case PHONE_KEY_STAR:
        dispatch_key(0, 0, WAP_STAR);
        break;
    case PHONE_KEY_HASH:
        dispatch_key(0, 0, WAP_HASH);
        break;
    default:
        dispatch_key(WAP_KEY_CHAR, (char)('0' + key - PHONE_KEY_DIGIT),
                     WAP_DIGIT + key - PHONE_KEY_DIGIT);
        break;
    }
}

static void on_phone_key(int key, int kind)
{
    if (kind == PHONE_PRESS)
    {
        phone_pressed(key);
        return;
    }
    /* A dialog takes no long presses (its digit was typed already) */
    if (awaiting())
        return;
    if (kind == PHONE_HELD)
        wap_key(WAP_SOFT_RIGHT_LONG);
    else if (key == PHONE_KEY_HASH)
        wap_key(WAP_HASH_LONG);
    else if (key >= PHONE_KEY_DIGIT)
        wap_key(WAP_DIGIT_LONG + key - PHONE_KEY_DIGIT);
}

void sim_keyboard(int kind, int ch)
{
    switch (kind)
    {
    case HOST_KEY_CHAR:
        if (ch >= 32 && ch < 127)
            dispatch_key(WAP_KEY_CHAR, (char)ch, ch);
        break;
    case HOST_KEY_BACKSPACE:
        dispatch_key(WAP_KEY_BACKSPACE, 0, WAP_BACK);
        break;
    case HOST_KEY_ENTER:
        dispatch_key(WAP_KEY_OK, 0, WAP_SELECT);
        break;
    case HOST_KEY_UP:
        dispatch_key(WAP_KEY_UP, 0, WAP_UP);
        break;
    case HOST_KEY_DOWN:
        dispatch_key(WAP_KEY_DOWN, 0, WAP_DOWN);
        break;
    default:
        break;
    }
}

/* ================================================================
 *  The window
 * ================================================================ */
/* ---- The (i): what this program is ---- */
#ifdef _WIN32
#define SIM_PLATFORM "Windows"
#define SIM_RUNTIME  "\nmingw-w64 runtime"
#elif defined(__APPLE__)
#define SIM_PLATFORM "macOS"
#define SIM_RUNTIME  ""
#else
#define SIM_PLATFORM "X11"
#define SIM_RUNTIME  "\nXlib, X11 licence"
#endif
#if NET_POSIX_TLS
#define SIM_TLS "\nMbed TLS " MBEDTLS_VERSION_STRING ", Apache License 2.0"
#else
#define SIM_TLS ""
#endif
#define STR_OF(x) #x
#define STR(x)    STR_OF(x)

const char *sim_info_text(void)
{
    return WAP_PRODUCT_NAME " " WAP_VERSION "\n"
           "PC simulator, " SIM_PLATFORM ", "
           STR(SCREEN_WIDTH) "x" STR(SCREEN_HEIGHT) "\n"
           "Copyright (C) 2026 Jabez Winston\n"
           WAP_LICENSE "\n"
           SIM_TLS SIM_RUNTIME;
}

static void on_mouse(int pos_x, int pos_y, int down)
{
    if (down && phone_info_at(pos_x, pos_y))
    {
        if (g_windowed)
            host_message("About " WAP_PRODUCT_NAME, sim_info_text());
        return;
    }
    if (down)
        phone_mouse_down(pos_x, pos_y, wap_millis());
    else
        phone_mouse_up(wap_millis());
}

static void on_close(void)
{
    sim_quit();
}

/* After every round of the loop: the phone onto the screen if it changed */
static void present(void)
{
    if (g_windowed && phone_take_dirty())
        host_present(phone_pixels());
}

void sim_quit(void)
{
    loading_cancel();               /* let a blocked fetch unwind */
    loop_quit();                    /* and a blocked Dialogs.* (Cancel) */
}

/* ================================================================
 *  Library callbacks
 * ================================================================ */
static void sim_show(int status_only, void *user)
{
    (void)user;
    (void)status_only;
    if (!g_windowed)
    {
        g_screen_stale = 1;         /* drawn when a `winshot` asks */
        return;
    }
    phone_show_screen();
    present();
}

/* The next key for the dialog: one typed ahead, or the loop runs until
 * one comes (Cancel when the simulator ends) */
static int sim_await_key(char *out_ch, void *user)
{
    int was_awaiting = g_awaiting;
    feed_t next = { WAP_KEY_CANCEL, 0 };

    (void)user;
    g_awaiting = 1;
    while (!g_feed_count && !loop_quitting())
        loop_iterate(1);
    if (g_feed_count)
    {
        next = g_feed[g_feed_first];
        g_feed_first = (g_feed_first + 1) % FEED_MAX;
        g_feed_count--;
    }
    g_awaiting = was_awaiting;
    if (out_ch)
        *out_ch = next.ch;
    return next.key;
}

/* A fetch blocks inside net_posix's waits.  Between slices: step the
 * loading indicator, and (through the poll function, only while a page or
 * script loads) keep the window and the sockets going so Back /
 * Cancel still get through. */
static void sim_poll(void *user)
{
    (void)user;
    loop_iterate(0);
}

static int sim_net_idle(void)
{
    wap_loading_tick();
    return wap_loading_cancelled();
}

/* ================================================================
 *  Timers: the browser's 100 ms tick, the phone's long presses
 * ================================================================ */
#define TICK_MS 100
static uint32_t g_next_tick;

static uint32_t tick_due(void)
{
    return g_next_tick;
}

static void tick_run(uint32_t now)
{
    g_next_tick = now + TICK_MS;
    if (g_next_tick == 0)
        g_next_tick = 1;
    /* Keys typed ahead of a dialog that never came */
    if (!g_awaiting)
        g_feed_count = 0;
    wap_loop();
}

static void phone_run(uint32_t now)
{
    phone_tick(now);
}

/* ================================================================
 *  Entry
 * ================================================================ */
/* The browser (again), with the store's and the options' latest */
void sim_restart(void)
{
    store_posix_hooks(&sim_host);
    wap_begin(&sim_host, &sim_options);
}

/* A Windows GUI exe has no console: write to the one it was started from */
static void attach_console(void)
{
#ifdef _WIN32
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
#endif
}

/* The phone's window; 0, -1 when there is no display */
static int open_window(const host_events_t *events)
{
    if (host_open(WAP_PRODUCT_NAME, phone_width(), phone_height(), events) != 0)
    {
        fprintf(stderr, "microwap: can't open a window (no display?)\n");
        return -1;
    }
    g_windowed = 1;
    return 0;
}

int main(int argc, char *argv[])
{
    static const host_events_t events = {
        on_mouse, sim_keyboard, on_close
    };

    attach_console();
#ifndef _WIN32
    /* A control client gone mid-reply is a failed send, not the end */
    signal(SIGPIPE, SIG_IGN);
#endif
    if (sim_socket_startup() != 0)
    {
        fprintf(stderr, "sim: can't start the sockets\n");
        return 1;
    }
    parse_cli_args(&argc, &argv);

    /* Register library callbacks before browser_init so the first
     * blit lands on the right surface and net_init can open
     * the gateway socket. */
    sim_host.show = sim_show;
    sim_host.await_key = sim_await_key;
    sim_host.net = &posix_net;
    sim_host.poll = sim_poll;
    net_posix_set_idle(sim_net_idle);

    phone_init(on_phone_key);
    if (open_window(&events) != 0)
        return 1;
    loop_add_timer(tick_due, tick_run);
    loop_add_timer(phone_due, phone_run);
    loop_set_after(present);
    g_next_tick = wap_millis() + TICK_MS;

    memset(gfx_fb, 0, FB_SIZE);
    if (g_windowed)
        host_present(phone_pixels());
    sim_restart();
#if FEATURE_WSP_GATEWAY
    if (g_start_wsp)
    {
        /* the browser starts on HTTP; a restart keeps what this picks */
        net_shutdown();
        net_init(wap_gateway_host(), wap_gateway_cl_port(), wap_gateway_co_port());
    }
#endif

    while (!loop_quitting())
        loop_iterate(1);
    return 0;
}
