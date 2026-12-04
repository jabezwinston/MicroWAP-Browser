# MicroWAP Browser: build options

Every option is an `#ifndef`-guarded macro in `src/wap_config.h`. Pass
it like any build flag, e.g. `-DFEATURE_T9=0`. With arduino-cli:

```sh
--build-property "compiler.c.extra_flags=-DFEATURE_T9=0"
--build-property "compiler.cpp.extra_flags=-DFEATURE_T9=0"
```

## Trimming flash

The ESP32 SSD1306 example links ~103 KB of library flash. The savings
below are measured with the esp32 core's compiler and flags.

| Option | Saves | Without it |
|---|---|---|
| `FEATURE_WTLS 0` | ~11 KB flash, ~330 B RAM | No WTLS. `https://` goes to the gateway in the clear, or direct over HTTPS. No Security switch. |
| `FEATURE_HTTPS 0` | ~0.5 KB flash, 64 B RAM | No `https://` over direct HTTP. The TLS client (~94 KB) links in only when a sketch includes `MicroWAPHttps.h`. |
| `FEATURE_WAP_NETWORK 0` | ~39 KB flash, ~11.7 KB RAM | No network. Only the start screen and Options menu remain. Turns off HTTP, WSP, WTLS, HTTPS and text pages. |
| `FEATURE_WSP_GATEWAY 0` | ~6 KB flash (~17 KB and ~340 B RAM with WTLS) | HTTP only. No WAP gateway or gateway menus. Needs `FEATURE_HTTP_CLIENT`. |
| `FEATURE_WMLS_TEXT 0` + `FEATURE_WMLS_BINARY 0` | ~29 KB flash, ~8.7 KB RAM | No WMLScript. A script link shows "Can't display this content". |
| `FEATURE_T9 0` | ~6.2 KB | No T9 or multi-tap. Digit keys type digits; letters come from `keyChar()`. |
| `FEATURE_CHARSETS 0` | ~3.3 KB | No ISO-8859-2..16, Windows-125x or KOI8. Such decks read as unlabelled. |
| `FEATURE_TEXT_PAGES 0` | ~2.7 KB | No plain-text pages. |
| `FEATURE_SPLASH 0` | ~1.2 KB | No splash screen. |
| `FEATURE_HTML_ENTITIES 0` | ~1.1 KB | HTML 4 entity names beyond Latin-1 render as written. |
| `FEATURE_BOOKMARKS 0` | ~1 KB, 64 B RAM | No bookmarks on the start screen. |
| `FEATURE_WMLS_CONSOLE 0` | ~360 B | No `Console.print` / `println`. |

## Lite builds

`WAP_LITE` steps a build down for a board short of RAM. A board takes
only the step it needs.

| `WAP_LITE` | Leaves out | ESP8266 example, RAM used of 80 KB |
|---|---|---:|
| 0 (default) | nothing | 71.3 KB |
| 1 | the WMLScript compiler (compiled `.wmlsc` scripts still run) | 70.1 KB |
| 2 | ... and WBXML decks (gateways are asked for text WML) | 69.4 KB |
| 3 | ... and WMLScript altogether | 60.5 KB |

ESP8266 keeps its constants in RAM, so it defaults to 3. That leaves
~19 KB of heap for Wi-Fi and TCP; step 2 would leave ~11 KB. Every
other board defaults to 0. A `FEATURE_*` flag set by hand wins over
`WAP_LITE`.

## WMLScript limits

These set RAM and the largest script that runs.

| Macro | Default | Bounds |
|---|---:|---|
| `WMLS_MAX_FUNCS` | 24 | functions in a unit |
| `WMLS_MAX_VARS` | 24 | locals and parameters per function |
| `WMLS_MAX_STACK` | 32 | operands |
| `WMLS_MAX_FRAMES` | 8 | nested calls |
| `WMLS_MAX_PRAGMAS` | 8 | pragmas |
| `WMLS_MAX_FUNC_NAME` | 32 | bytes of a function name |
| `WMLS_EXT_MAX_ARGS` | 8 | arguments to another unit |
| `MAX_WMLS_ARGS` | 8 | arguments in a `script#func(...)` URL |

`WAP_MULTITAP_MS` (1200) is how long multi-tap waits before it commits
a letter. The buffer sizes are in [limits.md](limits.md).

## Replacing a module

The input methods (`src/ime/`) and network transports (`src/net/`) sit
behind link-time contracts. They cost no RAM.

| Contract | Built-in module | Leave it out with |
|---|---|---|
| `net/net.h` `net_*()`: one GET / POST | `net/wsp.c` + `net/wtls.c`, `net/http.c` | `FEATURE_NET_BUILTIN 0` |
| `ime/ime.h` `ime_char_*()`: character composer | `ime/multitap.c` | `FEATURE_IME_CHAR_BUILTIN 0` |
| `ime/ime.h` `ime_word_*()`: word predictor | `ime/t9.c` | `FEATURE_IME_WORD_BUILTIN 0` |

Set the flag to 0 and define the contract's functions in your sketch.
The browser keeps redirects, Range and the cookie jar (`net/fetch.c`).
Your network module:

- reports a 3xx with its `Location`;
- hands received cookies to `wap_cookie_set()` or
  `wap_cookie_parse_setcookie()`;
- sends the output of `wap_cookie_build_header()`.

A module without a WAP gateway goes with `FEATURE_WSP_GATEWAY 0`.
