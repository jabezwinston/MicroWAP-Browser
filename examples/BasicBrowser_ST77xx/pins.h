/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Nov-2026
 *
 * BasicBrowser_ST77xx - the pins, per board
 *
 * The TFT is on the board's default SPI pins (SDA = MOSI, SCK); CS, DC
 * and RST are below (RST -1: wire it to the board's EN / RST pin).  VCC
 * and BLK go to 3.3 V, GND to GND.
 *
 *   Board      TFT CS DC RST  MOSI SCK   Keypad rows 0-3   Keypad cols 0-3
 *   ESP32           5  2   4    23  18    32 33 25 26       27 14 12 13
 *   ESP32-S3       10 14  21    11  12     4  5  6  7       15 16 17 18
 *   ESP32-C6       18 20  -1    19  21     0  1  2  3        6  7 22 23
 *
 * The ESP32-C3 and the ESP8266 have too few free GPIOs for the TFT and
 * a 4x4 keypad.
 */
#ifndef PINS_H
#define PINS_H

#if defined(ESP8266)
#error "ESP8266: too few GPIOs for the TFT and a 4x4 keypad; use BasicBrowser_SSD1306_IrRemote"
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#error "ESP32-C3: too few GPIOs for the TFT and a 4x4 keypad; use BasicBrowser_SSD1306"
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#define TFT_CS      10
#define TFT_DC      14
#define TFT_RST     21
#define KP_ROW_PINS 4, 5, 6, 7
#define KP_COL_PINS 15, 16, 17, 18
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
#define TFT_CS      18
#define TFT_DC      20
#define TFT_RST     -1
#define KP_ROW_PINS 0, 1, 2, 3
#define KP_COL_PINS 6, 7, 22, 23
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define TFT_CS      5
#define TFT_DC      2
#define TFT_RST     4
#define KP_ROW_PINS 32, 33, 25, 26
#define KP_COL_PINS 27, 14, 12, 13
#else
#error "No pins for this board: add them to pins.h"
#endif

#endif /* PINS_H */
