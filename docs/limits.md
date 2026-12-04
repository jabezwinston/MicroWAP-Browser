# MicroWAP Browser: limits and buffers

All memory is static, and these sizes set it. They live in
`src/wap_config.h`, whose ESP32 and desktop sections set the per-target
values, or in the header named in the table.
Every buffer is sized from the content the browser has to handle, so read
the comment at a definition before you shrink it.

| Macro | ESP32 | PC | Bounds |
|---|---:|---:|---|
| `SCREEN_WIDTH` × `SCREEN_HEIGHT` | 128 × 64 | 240 × 160 | the canvas, in pixels; the framebuffer is `FB_SIZE` = ⌈W/8⌉ × H bytes |
| `MAX_NODES` | 160 | 1024 | DOM nodes of a deck (with `MAX_STR_POOL`, one arena shared by nodes and strings) |
| `MAX_STR_POOL` | 2048 | 24576 | DOM string bytes |
| `MAX_FILE_BUF` | 4096 | 32768 | a local deck or script file |
| `MAX_VARS` / `MAX_VAR_NAME` / `MAX_VAR_VALUE` | 16 / 24 / 192 | 64 / 24 / 256 | WML variables: how many, name and value bytes |
| `VAR_POOL_SIZE` | 768 | 8192 | the bytes all variables share |
| `MAX_HISTORY` / `HISTORY_POOL_SIZE` | 8 / 384 | 8 / 512 | history entries (WML 1.3: 12.2.1) and the bytes their URLs share |
| `HISTORY_POST_MAX` | 96 | 96 | a POST body kept so Back can repeat it; longer ones go back as a GET |
| `MAX_FOCUS_ITEMS` | 32 | 48 | links and fields on one card |
| `MAX_DIR_ENTRIES` | 32 | 64 | rows of a select picker (`<option>`s of one `<select>`) |
| `MAX_DO_ITEMS` | 16 | 16 | `<do>` elements on one card |
| `WAP_RECENT_MAX` / `WAP_RECENT_POOL` | 6 / 384 | 8 / 1024 | recent pages on the start screen and their bytes |
| `WAP_MAX_URL` | 160 | 512 | a URL fetched or typed |
| `WAP_MAX_BODY` | 4096 | 16384 | a response body; a text page's window over direct HTTP |
| `WAP_MAX_PDU` | 2048 | 4096 | a WSP PDU (the Client-SDU-Size offered); ¾ of it is a text page's window through a gateway |
| `WAP_CT_STR_MAX` | 32 | 64 | a Content-Type's media type |
| `PF_BUF_MAX` | 256 | 1024 | a URL-encoded postfield body |
| `WAP_MAX_HOST` | 64 | 64 | a host name (gateway, redirect, accepted TLS host, cookie domain) |
| `WAP_MAX_COOKIES` | 3 | 4 | cookies in the jar; `WAP_COOKIE_NAME_MAX` / `VAL_MAX` / `DOMAIN_MAX` / `PATH_MAX` (24 / 64 / 48 / 48, `net/net.h`) bound each field |
| `WAP_MAX_REDIRECTS` | 5 | 5 | redirects followed per request (`net/net.h`) |
| `WMLS_MAX_CODE` / `WMLS_MAX_STRINGS` | 2048 / 1024 | 4096 / 2048 | a compiled script unit's code and string bytes |
| `WMLS_MAX_CONSTS` | 144 | 256 | a unit's constants |
| `WMLS_EXT_MAX_CODE` / `_STRINGS` | 512 / 256 | 4096 / 2048 | the unit an external call loads |
| `WMLS_VAR_POOL` / `WMLS_RT_POOL` | 64 / 896 | 192 / 2048 | variable slots and string bytes while a script runs |
| `WMLS_EXT_MARSHAL_BUF` / `WMLS_ARG_BUF` | 256 / 256 | 512 / 512 | arguments passed to another unit, or in a `script#f(...)` URL |
| `WMLS_MAX_STEPS` | 1000000 | 1000000 | instructions before a script is stopped |
| `MAX_NAVIGATE_HOPS` | 8 | 8 | tasks one key press may chain (onenterforward, timers, script `go()`) |
| `WML_MAX_PARSE_DEPTH` / `RENDER_MAX_DEPTH` / `WMLS_MAX_PARSE_DEPTH` | 10 / 8 / 12 | 10 / 8 / 12 | element nesting parsed and laid out, statement and expression nesting compiled; deeper content is skipped or refused |
| `WAP_RECV_TIMEOUT_MS` / `WAP_TOTAL_TIMEOUT_MS` / `WAP_MAX_RETRIES` | 5000 / 15000 / 3 | 5000 / 15000 / 3 | WTP waits and re-transmissions (`net/net.h`) |
| `WAP_GATEWAY_PORT` / `_CO_PORT` / `_SECURE_PORT` / `_SECURE_CO_PORT` | 9200-9203 | 9200-9203 | the gateway's connectionless, session, and WTLS ports |
| `WAP_TICK_MS` | 100 | 100 | the browser's tick in `wap_loop()`: the unit of WML timers |

The WMLScript engine's other limits (`WMLS_MAX_FUNCS`, `WMLS_MAX_VARS`,
`WMLS_MAX_STACK` and the others) are listed under
[Trimming flash](build-options.md#trimming-flash).
