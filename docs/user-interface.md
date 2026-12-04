# MicroWAP Browser: look and start-up

The look is fixed: a 9 px padded title bar, soft keys in a 3×5 micro
font at the left and right, numbered list rows (1-9 pick a row), the
input mode (T9 / Abc / 123) or the position ("3/6") in the footer
centre, dotted link underlines, a 1 px grid round every `<table>` cell
(each cell's text wrapping inside its column, 9 px rows), a 1 px
scrollbar (a dotted track and a solid thumb), the loading screen and
spinner, and the signal icon.  128×64 shows 6 content rows.  The footer
centre is status only, never a key.  Bold text advances 7 px, so its
letters don't touch.

Colour panels can set `accent_color` (title bar and soft keys) and
`scale` (the canvas is drawn `scale`× and centred; build with
`-DSCREEN_WIDTH=120 -DSCREEN_HEIGHT=120` for a 240×240 panel at 2×).
Build settings are `#ifndef`-guarded in `wap_config.h`; on Arduino pass
them with `--build-property "compiler.c.extra_flags=-DSCREEN_WIDTH=120
-DSCREEN_HEIGHT=120"` plus the same for `compiler.cpp.extra_flags`.  Two
of them change what is shown:

| Setting | Default | Effect |
|---|---|---|
| `WAP_LOADING_DELAY_MS` | 200 | nothing is drawn while a fetch is younger than this |
| `FEATURE_HTML_ENTITIES` | 1 | Named character entities beyond WML 1.3: 6.2 and the HTML 4 Latin-1 set: the Greek letters and the other HTML 4 names (`&mu;`, `&euro;`, `&hellip;` ...).  0 saves ~1.1 KB of flash; those names then render as `&name;` |

The splash is off unless the sketch sets `cfg.splash.min_ms`: logo (1-bpp,
MSB-first rows; `nullptr` = the built-in mark, the icon's 14×14
satellite), `title`, `subtitle`, `layout` (`WAP_SPLASH_CENTER`, `_SIDE`,
`_WORDMARK`).  `wap.splash(cfg)` shows it
before `begin()`, `splashStatus()`/`splashProgress()` update it, and the
first `loop()` after `min_ms` (or any key) leaves it for `cfg.home_url`, or
the start screen.  `cfg.present` lets buffered panels (SSD1306) show these
status repaints at once.  A C host passes the splash in
`wap_options_t.splash`, and calls `wap_splash_show(&host, &splash)` to
show it before `wap_begin()`.  `FEATURE_SPLASH 0` compiles the splash out
(~1.2 KB).

## Start screen

The start screen is a list: "Go to address", then BOOKMARKS and RECENT
(a heading shows only when its section has entries).  Select opens the
row; the transport (HTTP / WSP / OFFLINE) is a badge in the title bar.
The browser starts on HTTP, straight to the server (through the gateway
only in a build without the HTTP client).  Options -> Protocol switches
to WSP through a WAP gateway and holds the gateway settings; a gateway
that does not answer sends the fetch, and the ones after it, over HTTP.  Options on a row adds
actions for it: Add bookmark and Remove from list on a recent page,
Delete bookmark (after a confirm) on a bookmark.  The last row, About,
shows the name, version, copyright and licence (`WAP_PRODUCT_NAME`,
`WAP_VERSION` in wap_config.h).  If the home URL fails at start-up, the
list stays and a message box says why.

Recent pages are the decks opened by GET (POST replies can't be fetched
again), newest first, each once: `WAP_RECENT_MAX` of them (8 on PC, 6 on
ESP32) in a `WAP_RECENT_POOL`-byte pool (1024 / 384), with the card title
cut to 24 bytes.  0 turns the list off.  They survive a reboot through a
host store (the `load` / `save` hooks of `wap_host_t`: one blob under the
key `"recent"`, saved about 2 s after the list last changed).
`MicroWAP` keeps them in ESP32 NVS (Preferences, namespace
`"wapbrowser"`, ~2.7 KB of flash) unless `cfg.keep_recent = false`; on
other cores set `cfg.store`.

Bookmarks take no library RAM: the browser asks the host for one entry at
a time (the `bookmark_*` hooks of `wap_host_t`).  `MicroWAP` serves them
from one of:

| Source | Config | Add / Delete on the device |
|---|---|---|
| none | leave both unset | — |
| a list in the program | `cfg.bookmarks` = array of `{ url, title }`, `cfg.bookmark_count` | no (read-only) |
| a file on a mounted filesystem (ESP32 / ESP8266) | `#include <MicroWAPFile.h>`, then `cfg.bookmark_source = wapBookmarkFile(LittleFS, "/bookmarks.txt")` (or SD, SPIFFS, FFat) | yes |
| your own source | `cfg.bookmark_source` = a `wap_bookmarks_t` (`MicroWAP.h`) | if it sets `add` / `remove` |

The file has one bookmark per line: the URL, then an optional title
(free text).  Blank lines and lines starting with `#` are skipped:

```
# bookmarks.txt
http://gtrxac.fi/wap/ gtrxac.fi
http://192.168.1.20:8077/index.wml Local test server
```

Add appends a line; Delete writes the other lines to `PATH.tmp` and
renames it over the file, keeping comments.  A `.tmp` left by a power cut
between those two steps is picked up on the next read.  C hosts can use
`wap_bookmark_parse_line()` / `wap_bookmark_format_line()` for their own
files.  The filesystem code is in its own header, so sketches that don't
include `MicroWAPFile.h` don't link it (LittleFS adds ~42 KB).
`FEATURE_BOOKMARKS 0` compiles the section out.

## Back

Back (the right soft key, a `<prev/>` task, `WMLBrowser.prev()`) returns
to the card that was left, as it was left: scrolled to the same place,
with the same link (usually the one that was followed) focused.  A card
from another deck is fetched again first, and a POST reply is posted
again.  If the card comes back shorter (the server sent something else,
or its variables changed), it is shown no lower than its end.  A focused
item that is gone or out of view loses the focus.  A link always opens
its card at the top, even one that Back has just left.  Each of the
`MAX_HISTORY` (8) entries keeps its place in the 8 bytes it already used.

## Loading indicator

Nothing shows for the first 200 ms of a fetch, so quick ones don't flash.
After that:

- **A load started from a page** (a link, a soft-key or Options action, a
  form, Back to a page that must be fetched again, a timer, a script)
  leaves the page on screen.  The title bar shows the address being loaded
  (without `http://`, cut with "…" when too long), and the footer shows a
  spinner between a blank left soft key and Cancel.  The new page's title
  and soft keys replace them.
- **A load from the URL bar, the start screen or the home URL at boot**
  gets a loading screen: the address in the URL-bar box, an hourglass and
  `LOADING` with 1-3 dots stepping every 350 ms, and Cancel on the right
  soft key.

Back or the right soft key cancels the fetch.  The page (with its own
title and soft keys) and history stay as they were, with no error box.

The library runs only between network operations, so the host drives the
indicator by calling `wap_loading_tick()` from its wait loops (frames go
out like the splash's).  The tick also calls the poll function
(`cfg.poll` in `MicroWAP`, the `poll` hook in C), where the host
reads its keys and feeds them as usual.  During a fetch only Back and the
right soft key act, and `wap_loop()` does nothing.  Receive waits should
return early once `wap_loading_cancelled()` is 1.  `MicroWAP` does all
of this in its UDP and TCP receive loops.  It can't cancel while
`WiFiClient::connect()` resolves and connects; the Cancel takes effect
once the connect returns.  Hosts with their own `wap_net_t` add the same
calls.

## Address key

Long-press `#` (`wap.keyModeNumeric()`, `wap_key(WAP_HASH_LONG)` in C)
opens the URL bar from a page, its Options menu, the start screen or
the main menu.  Back on an empty bar returns there (to the page, from its
Options menu).  In a text field it
still jumps to 123 mode.  A device with a spare key, such as a dial key,
can open the URL bar with `wap.keyGoToAddress()` (`wap_key(WAP_ADDRESS)`)
and set `cfg.hash_opens_address = false` (`no_hash_address = 1` in
`wap_options_t`) so long `#` does nothing outside text fields.  The example sketches act on
a short `#` when it is released, so a long press doesn't also fire the
short one (on a page a short `#` is Select).

The editors' cursor is a 1 px bar before the character it sits on.

## Plain-text pages

A reply that is neither a deck nor an image but text opens as a page of
its own, titled with its file name ("Text" when the URL has no path):
a `text/` type (`text/plain`, `text/x-csrc` for a `.c`),
`application/octet-stream` (a server that doesn't know the name), JSON,
JavaScript or no type at all, as long as its first 512 bytes hold no NUL
or other control byte but white space and ESC.  HTML (any type naming
`html`), WMLScript and any other type (a PDF, media, an archive) are not
text pages, however their bytes look.  The text keeps its white space
(a tab goes to the next 4-column stop; LF, CR and CR LF each end a line),
long lines wrap between words, `$` `&` `<` show as written, a terminal
colour sequence (`ESC [ ... m`) is dropped and any other control
character shows as a space.  The charset comes from the Content-Type,
else from the bytes, as for a deck that names none.

The text is read into the deck's own arena (about 4.5 KB of UTF-8 on
ESP32), so a file is read one window at a time: `WAP_MAX_BODY` bytes over
direct HTTP, three quarters of `WAP_MAX_PDU` through a gateway (the rest
of the PDU is headers).  Down past the end of a window fetches the next
one and Up above its top the previous one, each a GET with a `Range:
bytes=first-last` header (RFC 9110 14.2; through a gateway the WSP Range
header, WSP 8.4.2.42).  A window starts at a line, two windows share the
lines that fill a screen, and the screen moves exactly one row per key
press across them (where a line is too long for two windows to share,
over half a window, it jumps to the next one instead).  A server that ignores Range sends the whole file: over
direct HTTP the bytes before the window are dropped as they arrive and
those after it are not read, so no buffer overflows; a gateway's 200 ends
the paging.  The scrollbar shows where the screen is in the whole file
when the reply gives its length (Content-Length, or the total of
Content-Range): the byte its top row starts at, so the thumb never moves
back as the screen moves on.  A UTF-16 or UCS-4 file is shown as far as one reply
holds, unpaged.

Paging state lives in unused attribute slots of the page's own nodes, so
it costs no RAM.  `FEATURE_TEXT_PAGES 0` compiles text pages out (see
[Trimming flash](build-options.md#trimming-flash)).

## Network status icon

`wap_set_net_status(level)` (`wap.setNetStatus()`) shows signal bars at
the left of the title bar on every screen that has one, and the title
moves right to make room: 1-4 bars, `WAP_NET_OFFLINE` (0, an x over
empty bars), or `WAP_NET_HIDDEN` (-1, the default: no icon).  Only the
level is kept.  The next `wap_loop()` repaints when it changed, so a host
reports its link from its loop.  The example sketches do this about every
2 s from Wi-Fi: `MicroWAP::rssiBars(WiFi.RSSI())` maps -60 dBm or
better to 4 bars, -70 to 3, -80 to 2 and anything weaker to 1.
