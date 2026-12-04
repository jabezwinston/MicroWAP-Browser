/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Nov-2026
 *
 * BasicBrowser_SSD1306 - the pins, per board
 *
 *   Board       SSD1306 SDA, SCL   Keypad rows 0-3   Keypad cols 0-3
 *   ESP32            21, 22         32 33 25 26       27 14 12 13
 *   ESP32-S3          8,  9          4  5  6  7       15 16 17 18
 *   ESP32-C3          8,  9          0  1  3  4        5  6  7 10
 *   ESP32-C6         23, 22          0  1  2  3        6  7 18 19
 *
 * The ESP8266 has too few free GPIOs for a 4x4 keypad beside the
 * display: BasicBrowser_SSD1306_IrRemote runs on it.
 */
#ifndef PINS_H
#define PINS_H

#if defined(ESP8266)
#error "ESP8266: too few GPIOs for a 4x4 keypad and the display; use BasicBrowser_SSD1306_IrRemote"
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#define OLED_SDA    8
#define OLED_SCL    9
#define KP_ROW_PINS 4, 5, 6, 7
#define KP_COL_PINS 15, 16, 17, 18
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define OLED_SDA    8
#define OLED_SCL    9
#define KP_ROW_PINS 0, 1, 3, 4
#define KP_COL_PINS 5, 6, 7, 10
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
#define OLED_SDA    23
#define OLED_SCL    22
#define KP_ROW_PINS 0, 1, 2, 3
#define KP_COL_PINS 6, 7, 18, 19
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define OLED_SDA    21
#define OLED_SCL    22
#define KP_ROW_PINS 32, 33, 25, 26
#define KP_COL_PINS 27, 14, 12, 13
#else
#error "No pins for this board: add them to pins.h"
#endif

#endif /* PINS_H */
