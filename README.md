<p align="center">
  <img src="docs/microwap-icon.svg" width="128" alt="MicroWAP icon: a pixel Earth and satellite on a green phone LCD">
</p>

<h1 align="center">MicroWAP Browser</h1>

A WAP/WML 1.3 browser for microcontrollers, as an Arduino library.

- Draws on any Adafruit_GFX display.
- Takes input from any keypad.
- Fetches over HTTP or a WAP gateway, through your `Client` and `UDP`.
- No heap allocation in the core loop.



https://github.com/user-attachments/assets/d1dc8783-a09e-462f-a05b-b94aecbdc320




## Boards

| Board | Build |
|---|---|
| ESP32, ESP32-S3, ESP32-C3, ESP32-C6 | Everything, `https://` included. |
| ESP8266 | `WAP_LITE 3`: no WMLScript, text WML only, no `https://`. |
| STM32, RP2040, SAM | The library builds. Bring your own `Client` / `UDP`. |

Each example has its wiring in its own `pins.h`:

| Sketch | ESP32 | S3 | C3 | C6 | ESP8266 |
|---|:-:|:-:|:-:|:-:|:-:|
| `BasicBrowser_SSD1306` (OLED + 4x4 keypad) | yes | yes | yes | yes | no |
| `BasicBrowser_SSD1306_IrRemote` (OLED + IR remote) | yes | yes | yes | yes | yes |
| `BasicBrowser_ST77xx` (TFT + 4x4 keypad) | yes | yes | no | yes | no |

"no" means the board has too few free GPIOs for that sketch.

## Features

- WML 1.3, as text or WBXML.
- WMLScript, as text or bytecode.
- WBMP images, inline or as a page of their own.
- Plain-text pages (`.txt`, code, logs), paged with HTTP / WSP `Range`.
- Multi-tap and T9 text input, access keys, format masks.
- WSP over UDP, and direct HTTP/1.0 with cookies and redirects.
- WTLS to the gateway, and HTTPS over the host's TLS.
- A small-screen UI: soft keys, numbered lists, a start screen of
  bookmarks and recent pages, a loading indicator with Cancel.
- Text kept as UTF-8. Latin-1 glyphs, ASCII stand-ins for the rest.
- Tested against gtrxac.fi and ~40 other live WAP sites.
- ~26 KB of static RAM on ESP32. Worst-case stack under 3 KB.

## Quick start

1. Install **MicroWAP Browser** and Adafruit GFX from the Library
   Manager. Or clone this repository into `libraries/`.
2. Open `examples/BasicBrowser_SSD1306`.
3. Wire the board as its `pins.h` says.
4. ESP32: select **Tools > Partition Scheme > Huge APP**. The sketch
   stops with that message otherwise.
5. Set `WIFI_SSID` and `WIFI_PASS`.
6. Upload. The Serial Monitor runs at 115200 baud.

The browser uses direct HTTP. Set `cfg.gateway_host` and its ports for
a WAP gateway.

```cpp
#include <MicroWAP.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <MicroWAPHttps.h>              // https:// (~94 KB of flash)

Adafruit_SSD1306 display(128, 64, &Wire, -1);
WiFiClient       http;
WiFiClientSecure https;
WiFiUDP          udp;
MicroWAP         wap;

void setup() {
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);

    MicroWAP::Config cfg;
    cfg.gfx           = &display;
    cfg.fg_color      = SSD1306_WHITE;
    cfg.bg_color      = SSD1306_BLACK;
    cfg.present       = [] { display.display(); };
    cfg.poll          = [] { scanKeypad(); };  // keys during loads

    WiFi.begin(WIFI_SSID, WIFI_PASS);
    while (WiFi.status() != WL_CONNECTED) delay(500);

    cfg.http_client = &http;
    cfg.https       = wapHttps(https, nullptr);  // CA PEM, or ask per server
    cfg.udp         = &udp;
    wap.begin(cfg);
}

void loop() {
    bool flush = scanKeypad();      // calls wap.keyUp(), keyDigit(), ...
    if (wap.loop()) flush = true;
    if (flush) display.display();
}
```

The example sketches include a full 4×4 keypad scanner, with debounce,
long press and auto-repeat.

## Documentation

| Page | Covers |
|---|---|
| [user-interface.md](docs/user-interface.md) | The look, splash, start screen, bookmarks, recent pages, loading, address key, text pages, signal icon. |
| [build-options.md](docs/build-options.md) | `FEATURE_*` flags and their savings, `WAP_LITE`, WMLScript limits, replacing a module. |
| [limits.md](docs/limits.md) | Every buffer and pool, with ESP32 and PC sizes. |
| [secure-connections.md](docs/secure-connections.md) | WTLS, HTTPS, trusted CAs, the certificate prompt. |

## Repository layout

```
.
├── src/                  the library
│   ├── MicroWAP.h        the Arduino front end
│   ├── MicroWAPFile.h    bookmarks in a file (opt-in)
│   ├── MicroWAPHttps.h   https:// over WiFiClientSecure (opt-in)
│   ├── wap.h             the C host interface
│   ├── wap_config.h      limits and FEATURE_* flags
│   ├── text/             UTF-8, charsets, WML and WBXML, URLs
│   ├── script/           WMLScript compiler and VM
│   ├── net/              fetching, WSP/WTP, HTTP, WTLS
│   ├── ui/               font, framebuffer, layout
│   ├── browser/          screens, keys, navigation, forms
│   └── ime/              multi-tap and T9
├── examples/             three sketches, each with its pins.h
├── docs/                 the pages above
├── extras/               (GitHub main branch only)
│   ├── MicroWAP_PC/      the PC browser
│   └── t9dict/           the T9 word list and its generator
└── Makefile              builds the PC browser (main branch only)
```

The Arduino library download (Library Manager or release zip) holds
`src/`, `examples/` and `docs/`. The rest is on the `main` branch.

## MicroWAP PC browser

The same browser on a desktop, in a window drawn as a phone. Builds
for Windows, Linux and macOS are on the
[Releases](https://github.com/jabezwinston/MicroWAP-Browser/releases)
page. To build it yourself, clone the `main` branch:

```sh
make sim
./build/sim                                  # HTTP straight to the server
./build/sim -g 10.0.0.1:9200,9201            # through a WAP gateway
./build/sim -s --home http://host/index.wml  # splash, then a home page
./build/sim --store ~/.wapsim --bookmarks bm.txt
./build/sim --tls-ca tls/ca.pem              # trust these CAs for https://
make sim240 && ./build/sim240/sim            # 240x160 instead of 128x64
```

Click the phone's keys. Hold the mouse button for a long press. The
keyboard types characters, Backspace, Enter, Up and Down. The (i) at
the top left shows the version and licences.

- **Linux**: `make sim`. Needs the libX11 development package.
- **Windows**: `make sim-win` cross-builds one static
  `build/win32/microwap.exe` with i686 mingw-w64. It runs on XP and later.
- **macOS**: `make sim-mac OSXCROSS=.../bin` builds
  `build/mac/MicroWAP.app` for macOS 11+, Intel and Apple silicon. It
  needs [osxcross](https://github.com/tpoechtrager/osxcross) with the
  15.4 SDK, and [rcodesign](https://github.com/indygreg/apple-platform-rs)
  on `PATH` or in `RCODESIGN=`. The app is not notarised: right-click >
  Open the first time.

`extras/MicroWAP_PC/fetch.sh` downloads and builds mbedTLS (for
`https://`) into `third_party/` on the first build.

## Licence

Apache License 2.0 (`LICENSE`). Every source file carries its
`SPDX-License-Identifier`. The PC browser links mbedTLS (Apache-2.0).
The Windows exe also carries the mingw-w64 runtime.
