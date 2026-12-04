/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - Build configuration
 *
 * Every limit and feature switch, in one place.  Each is #ifndef-guarded:
 * set it with -D (Arduino: compiler.c.extra_flags and
 * compiler.cpp.extra_flags).  The target is detected first; its section
 * sizes the screen and the pools.
 */
#ifndef WAP_CONFIG_H
#define WAP_CONFIG_H

#include <stdint.h>

/* ---- Target ----
 * PLATFORM_ESP32 is the device profile (ESP32's sizes, a short # =
 * Select): every Arduino core and ESP-IDF build gets it; anything else
 * is the PC browser's */
#if !defined(PLATFORM_PC) && !defined(PLATFORM_ESP32)
#if defined(ESP_PLATFORM) || defined(ARDUINO)
#define PLATFORM_ESP32 1
#else
#define PLATFORM_PC   1
#endif
#endif
#ifndef PLATFORM_ESP32
#define PLATFORM_ESP32 0
#endif

#if PLATFORM_ESP32
/* ESP32: a 128x64 OLED, ~320 KB of DRAM shared with Wi-Fi.  The pools
 * are the measured content envelope of real WAP sites: shrinking them
 * cuts real decks short. */
#define WAP_DEF_SCREEN_WIDTH  128
#define WAP_DEF_SCREEN_HEIGHT 64
#define WAP_DEF_SCREEN_SCALE  1
#define WAP_DEF_MAX_NODES     160    /* DOM nodes (130-180 on portal pages) */
#define WAP_DEF_MAX_STR_POOL  2048   /* DOM string bytes, one arena with the nodes */
#define WAP_DEF_MAX_FILE_BUF  4096   /* a reply's body */
#define WAP_DEF_MAX_URL       160    /* an absolute URL with its query */
#define WAP_DEF_MAX_VAR_VALUE 192    /* a variable's value, a text run */
#define WAP_DEF_ATTR_MAX      160    /* an attribute value (longer ones are cut) */
#define WAP_DEF_MAX_VARS      16
#define WAP_DEF_VAR_POOL      768    /* variable names and values */
#define WAP_DEF_MAX_FOCUS     32     /* focusable items on a card */
#define WAP_DEF_MAX_ROWS      32     /* rows of a picker */
#define WAP_DEF_HISTORY_POOL  384    /* history URLs and POST bodies */
#define WAP_DEF_RECENT_MAX    6
#define WAP_DEF_RECENT_POOL   384
#define WAP_DEF_WMLS_CODE     2048   /* a script's bytecode */
#define WAP_DEF_WMLS_STRINGS  1024
#define WAP_DEF_WMLS_CONSTS   144
#define WAP_DEF_WMLS_VAR_POOL 64
#define WAP_DEF_WMLS_RT_POOL  896    /* strings a script makes while it runs */
#define WAP_DEF_WMLS_EXT_CODE 512    /* the unit an external call loads */
#define WAP_DEF_WMLS_EXT_STRINGS 256
#define WAP_DEF_WMLS_ARG_BUF  256    /* a URL call's arguments */
#define WAP_DEF_MAX_PDU       2048   /* WSP Client-SDU-Size */
#define WAP_DEF_MAX_BODY      4096
#define WAP_DEF_MAX_COOKIES   3
#define WAP_DEF_PF_BUF        256    /* a form's postfield body */
#define WAP_DEF_MARSHAL_BUF   256    /* string arguments of an external call */
#define WAP_DEF_CT_STR        32     /* a Content-Type / Cache-Control value */
#else
/* The PC simulator: room for the large multi-card decks of the test corpus */
#define WAP_DEF_SCREEN_WIDTH  240
#define WAP_DEF_SCREEN_HEIGHT 160
#define WAP_DEF_SCREEN_SCALE  2
#define WAP_DEF_MAX_NODES     1024
#define WAP_DEF_MAX_STR_POOL  24576
#define WAP_DEF_MAX_FILE_BUF  32768
#define WAP_DEF_MAX_URL       512
#define WAP_DEF_MAX_VAR_VALUE 256
#define WAP_DEF_ATTR_MAX      256
#define WAP_DEF_MAX_VARS      64
#define WAP_DEF_VAR_POOL      8192
#define WAP_DEF_MAX_FOCUS     48
#define WAP_DEF_MAX_ROWS      64
#define WAP_DEF_HISTORY_POOL  512
#define WAP_DEF_RECENT_MAX    8
#define WAP_DEF_RECENT_POOL   1024
#define WAP_DEF_WMLS_CODE     4096
#define WAP_DEF_WMLS_STRINGS  2048
#define WAP_DEF_WMLS_CONSTS   256
#define WAP_DEF_WMLS_VAR_POOL 192
#define WAP_DEF_WMLS_RT_POOL  2048
#define WAP_DEF_WMLS_EXT_CODE 4096
#define WAP_DEF_WMLS_EXT_STRINGS 2048
#define WAP_DEF_WMLS_ARG_BUF  512
#define WAP_DEF_MAX_PDU       4096
#define WAP_DEF_MAX_BODY      16384
#define WAP_DEF_MAX_COOKIES   4
#define WAP_DEF_PF_BUF        1024
#define WAP_DEF_MARSHAL_BUF   512
#define WAP_DEF_CT_STR        64
#endif

#ifndef SCREEN_WIDTH
#define SCREEN_WIDTH    WAP_DEF_SCREEN_WIDTH
#endif
#ifndef SCREEN_HEIGHT
#define SCREEN_HEIGHT   WAP_DEF_SCREEN_HEIGHT
#endif
#ifndef SCREEN_SCALE
#define SCREEN_SCALE    WAP_DEF_SCREEN_SCALE
#endif
#ifndef MAX_NODES
#define MAX_NODES       WAP_DEF_MAX_NODES
#endif
#ifndef MAX_STR_POOL
#define MAX_STR_POOL    WAP_DEF_MAX_STR_POOL
#endif
#ifndef MAX_FILE_BUF
#define MAX_FILE_BUF    WAP_DEF_MAX_FILE_BUF
#endif
#ifndef WAP_MAX_URL
#define WAP_MAX_URL     WAP_DEF_MAX_URL
#endif
#ifndef MAX_VAR_VALUE
#define MAX_VAR_VALUE   WAP_DEF_MAX_VAR_VALUE
#endif
#define MAX_VAR_NAME    24
#ifndef WML_ATTR_MAX
#define WML_ATTR_MAX    WAP_DEF_ATTR_MAX
#endif
#ifndef MAX_VARS
#define MAX_VARS        WAP_DEF_MAX_VARS
#endif
#ifndef VAR_POOL_SIZE
#define VAR_POOL_SIZE   WAP_DEF_VAR_POOL
#endif
#ifndef MAX_FOCUS_ITEMS
#define MAX_FOCUS_ITEMS WAP_DEF_MAX_FOCUS
#endif
#ifndef MAX_DIR_ENTRIES
#define MAX_DIR_ENTRIES WAP_DEF_MAX_ROWS
#endif
#define MAX_HISTORY     8              /* WML 1.3: 12.2.1 Limited History */
#define HISTORY_POST_MAX 96            /* a POST body kept for prev */
#ifndef HISTORY_POOL_SIZE
#define HISTORY_POOL_SIZE WAP_DEF_HISTORY_POOL
#endif
#define MAX_DO_ITEMS    16             /* <do>s listed in Options */
#define WAP_MAX_HOST    64             /* a host name with its NUL */
#ifndef WAP_MAX_PDU
#define WAP_MAX_PDU     WAP_DEF_MAX_PDU
#endif
#ifndef WAP_MAX_BODY
#define WAP_MAX_BODY    WAP_DEF_MAX_BODY
#endif
#ifndef WAP_MAX_COOKIES
#define WAP_MAX_COOKIES WAP_DEF_MAX_COOKIES
#endif
#ifndef PF_BUF_MAX
#define PF_BUF_MAX      WAP_DEF_PF_BUF
#endif
#define WAP_CT_STR_MAX  WAP_DEF_CT_STR

/* ---- WMLScript ---- */
#ifndef WMLS_MAX_CODE
#define WMLS_MAX_CODE       WAP_DEF_WMLS_CODE
#endif
#ifndef WMLS_MAX_STRINGS
#define WMLS_MAX_STRINGS    WAP_DEF_WMLS_STRINGS
#endif
#ifndef WMLS_MAX_CONSTS
#define WMLS_MAX_CONSTS     WAP_DEF_WMLS_CONSTS
#endif
#ifndef WMLS_VAR_POOL
#define WMLS_VAR_POOL       WAP_DEF_WMLS_VAR_POOL
#endif
#ifndef WMLS_RT_POOL
#define WMLS_RT_POOL        WAP_DEF_WMLS_RT_POOL
#endif
#ifndef WMLS_EXT_MAX_CODE
#define WMLS_EXT_MAX_CODE   WAP_DEF_WMLS_EXT_CODE
#endif
#ifndef WMLS_EXT_MAX_STRINGS
#define WMLS_EXT_MAX_STRINGS WAP_DEF_WMLS_EXT_STRINGS
#endif
#ifndef WMLS_ARG_BUF
#define WMLS_ARG_BUF        WAP_DEF_WMLS_ARG_BUF
#endif
#define WMLS_EXT_MARSHAL_BUF WAP_DEF_MARSHAL_BUF
#ifndef WMLS_MAX_FUNCS
#define WMLS_MAX_FUNCS      24
#endif
#ifndef WMLS_MAX_VARS
#define WMLS_MAX_VARS       24         /* parameters and locals of a function */
#endif
#ifndef WMLS_MAX_STACK
#define WMLS_MAX_STACK      32
#endif
#ifndef WMLS_MAX_FRAMES
#define WMLS_MAX_FRAMES     8
#endif
#ifndef WMLS_MAX_PRAGMAS
#define WMLS_MAX_PRAGMAS    8
#endif
#ifndef WMLS_MAX_FUNC_NAME
#define WMLS_MAX_FUNC_NAME  32
#endif
#ifndef WMLS_EXT_MAX_ARGS
#define WMLS_EXT_MAX_ARGS   8
#endif
#ifndef MAX_WMLS_ARGS
#define MAX_WMLS_ARGS       8          /* arguments of a script#func(...) URL */
#endif
#ifndef WMLS_MAX_STEPS
#define WMLS_MAX_STEPS      1000000    /* instructions before a script is stopped */
#endif
/* 1: the compile-time errors WAP-193 requires of a compiler (wmlsc);
 * 0: the browser runs what it can */
#ifndef WMLS_STRICT
#define WMLS_STRICT         0
#endif
#ifndef WMLS_FLOAT_SUPPORTED
#define WMLS_FLOAT_SUPPORTED 1
#endif

/* ---- Depth caps (each one bounds a recursion or an explicit stack) ---- */
#ifndef WML_MAX_PARSE_DEPTH
#define WML_MAX_PARSE_DEPTH  10        /* element nesting; the corpus nests 8 */
#endif
#ifndef RENDER_MAX_DEPTH
#define RENDER_MAX_DEPTH     8
#endif
#ifndef WMLS_MAX_PARSE_DEPTH
#define WMLS_MAX_PARSE_DEPTH 12        /* statement + expression nesting */
#endif
#ifndef MAX_NAVIGATE_HOPS
#define MAX_NAVIGATE_HOPS    8         /* navigations one key may chain */
#endif

/* ---- Lite builds: the steps down for a board short of RAM ----
 *   0  everything
 *   1  no WMLScript compiler on the device (compiled .wmlsc scripts
 *      still run)
 *   2  ... and no WBXML decks either: text WML only, and the Accept
 *      headers ask gateways for it
 *   3  ... and no WMLScript at all
 * A board steps down only as far as it must: ESP8266 (80 KB of RAM, its
 * constants in RAM too) takes 3, which leaves Wi-Fi ~19 KB of heap where
 * 2 leaves ~11 KB; every other board 0.  A FEATURE_* given by hand wins. */
#ifndef WAP_LITE
#if defined(ARDUINO_ARCH_ESP8266)
#define WAP_LITE              3
#else
#define WAP_LITE              0
#endif
#endif

/* ---- Features ---- */
#ifndef FEATURE_WML_BINARY
#define FEATURE_WML_BINARY    (WAP_LITE < 2)   /* WBXML decks */
#endif
#ifndef FEATURE_WMLS_TEXT
#define FEATURE_WMLS_TEXT     (WAP_LITE < 1)   /* WMLScript compiled on the device */
#endif
#ifndef FEATURE_WMLS_BINARY
#define FEATURE_WMLS_BINARY   (WAP_LITE < 3)   /* WMLScript bytecode */
#endif
#define FEATURE_WMLS (FEATURE_WMLS_TEXT || FEATURE_WMLS_BINARY)
#ifndef FEATURE_WMLS_EXTCALL
#define FEATURE_WMLS_EXTCALL  1        /* calls into another script unit */
#endif
#ifndef FEATURE_WMLS_CONSOLE
#define FEATURE_WMLS_CONSOLE  1        /* the Console library */
#endif
#ifndef FEATURE_WAP_NETWORK
#define FEATURE_WAP_NETWORK   1
#endif
#ifndef FEATURE_HTTP_CLIENT
#define FEATURE_HTTP_CLIENT   1
#endif
#ifndef FEATURE_WSP_GATEWAY
#define FEATURE_WSP_GATEWAY   1
#endif
#ifndef FEATURE_WTLS
#define FEATURE_WTLS          1
#endif
#ifndef FEATURE_HTTPS
#define FEATURE_HTTPS         1
#endif
#ifndef FEATURE_T9
#define FEATURE_T9            1
#endif
#ifndef FEATURE_FONT_LATIN1
#define FEATURE_FONT_LATIN1   1
#endif
#ifndef FEATURE_FONT_GREEK
#define FEATURE_FONT_GREEK    1
#endif
#ifndef FEATURE_CHARSETS
#define FEATURE_CHARSETS      1        /* the single-byte code pages */
#endif
#ifndef FEATURE_HTML_ENTITIES
#define FEATURE_HTML_ENTITIES 1        /* HTML 4 entity names beyond Latin-1 */
#endif
#ifndef FEATURE_SPLASH
#define FEATURE_SPLASH        1
#endif
#ifndef FEATURE_BOOKMARKS
#define FEATURE_BOOKMARKS     1
#endif
#ifndef WAP_RECENT_MAX
#define WAP_RECENT_MAX        WAP_DEF_RECENT_MAX
#endif
#ifndef WAP_RECENT_POOL
#define WAP_RECENT_POOL       WAP_DEF_RECENT_POOL
#endif
#ifndef FEATURE_TEXT_PAGES
#define FEATURE_TEXT_PAGES    1        /* .txt and other plain-text pages */
#endif
#ifndef FEATURE_NET_BUILTIN
#define FEATURE_NET_BUILTIN   1        /* 0: the host links its own net_*() */
#endif
#ifndef FEATURE_IME_CHAR_BUILTIN
#define FEATURE_IME_CHAR_BUILTIN 1     /* 0: the host links its own ime_char_*() */
#endif
#ifndef FEATURE_IME_WORD_BUILTIN
#define FEATURE_IME_WORD_BUILTIN 1     /* 0: the host links its own ime_word_*() */
#endif
#ifndef FEATURE_DEBUG_LOG
#define FEATURE_DEBUG_LOG     (!PLATFORM_ESP32)
#endif

/* What each switch takes with it */
#if !FEATURE_WAP_NETWORK
#undef FEATURE_WSP_GATEWAY
#define FEATURE_WSP_GATEWAY   0
#undef FEATURE_HTTP_CLIENT
#define FEATURE_HTTP_CLIENT   0
#undef FEATURE_TEXT_PAGES
#define FEATURE_TEXT_PAGES    0
#undef FEATURE_BOOKMARKS
#define FEATURE_BOOKMARKS     0
#undef WAP_RECENT_MAX
#define WAP_RECENT_MAX        0
#undef FEATURE_NET_BUILTIN
#define FEATURE_NET_BUILTIN   0
#elif !FEATURE_WSP_GATEWAY && !FEATURE_HTTP_CLIENT
#error "FEATURE_WSP_GATEWAY 0 needs FEATURE_HTTP_CLIENT"
#endif
#if !FEATURE_T9
#undef FEATURE_IME_CHAR_BUILTIN
#define FEATURE_IME_CHAR_BUILTIN 0      /* keypad text entry is what uses them */
#undef FEATURE_IME_WORD_BUILTIN
#define FEATURE_IME_WORD_BUILTIN 0
#endif
#if !FEATURE_WSP_GATEWAY || !FEATURE_NET_BUILTIN
#undef FEATURE_WTLS
#define FEATURE_WTLS          0         /* WTLS is the built-in gateway's */
#endif
#if !FEATURE_HTTP_CLIENT
#undef FEATURE_HTTPS
#define FEATURE_HTTPS         0
#endif
#define WAP_SECURE_FETCH      (FEATURE_WTLS || FEATURE_HTTPS)

/* ---- Timing ---- */
#define WAP_TICK_MS           100      /* the browser's clock tick */
#ifndef WAP_LOADING_DELAY_MS
#define WAP_LOADING_DELAY_MS  200      /* nothing drawn for a younger fetch */
#endif
#ifndef WAP_MULTITAP_MS
#define WAP_MULTITAP_MS       1200     /* a multitap letter commits after this */
#endif

/* ---- The product: Options > About (and the simulator's (i)) ---- */
#define WAP_PRODUCT_NAME      "MicroWAP Browser"
#define WAP_PRODUCT_SHORT     "MicroWAP"         /* the start screen's title */
#define WAP_VERSION           "0.9.5"
#define WAP_COPYRIGHT         "\xC2\xA9 2026 Jabez Winston"   /* (c), in UTF-8 */
#define WAP_LICENSE           "Apache License 2.0"

/* ---- Network defaults ---- */
#ifndef WAP_USER_AGENT
#define WAP_USER_AGENT        "MicroWAP/" WAP_VERSION
#endif
#ifndef WAP_GATEWAY_HOST
#define WAP_GATEWAY_HOST      "127.0.0.1"
#endif
#ifndef WAP_GATEWAY_PORT
#define WAP_GATEWAY_PORT      9200     /* WSP connectionless */
#endif
#ifndef WAP_GATEWAY_CO_PORT
#define WAP_GATEWAY_CO_PORT   9201     /* WSP connection-oriented */
#endif
#ifndef WAP_GATEWAY_SECURE_PORT
#define WAP_GATEWAY_SECURE_PORT    9202
#endif
#ifndef WAP_GATEWAY_SECURE_CO_PORT
#define WAP_GATEWAY_SECURE_CO_PORT 9203
#endif

/* ---- Derived ---- */
#define FONT_WIDTH      5
#define FONT_HEIGHT     7
#define CHAR_WIDTH      6
#define CHAR_HEIGHT     8
#define SCREEN_COLS     (SCREEN_WIDTH / CHAR_WIDTH)
#define SCREEN_ROWS     (SCREEN_HEIGHT / CHAR_HEIGHT)
#define FB_STRIDE       ((SCREEN_WIDTH + 7) / 8)
#define FB_SIZE         (FB_STRIDE * SCREEN_HEIGHT)

#if FEATURE_DEBUG_LOG
#include <stdio.h>
#define WAP_LOG(...)    fprintf(stderr, __VA_ARGS__)
#else
#define WAP_LOG(...)    do { } while (0)
#endif

#define WAP_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* Keeps a helper's locals out of its caller's frame (a deep or hot path) */
#define WAP_NOINLINE __attribute__((noinline))

#endif /* WAP_CONFIG_H */
