/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Nov-2026
 *
 * BasicBrowser_SSD1306_IrRemote - the pins, per board
 *
 *   Board       SSD1306 SDA, SCL   IR receiver OUT
 *   ESP32            21, 22             15
 *   ESP32-S3          8,  9              4
 *   ESP32-C3          8,  9              4
 *   ESP32-C6         23, 22              2
 *   ESP8266       4 (D2), 5 (D1)     14 (D5)
 *
 * The IR receiver's VCC goes to 3.3 V, GND to GND.
 */
#ifndef PINS_H
#define PINS_H

#if defined(ESP8266)
#define OLED_SDA    4
#define OLED_SCL    5
#define IR_PIN      14
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#define OLED_SDA    8
#define OLED_SCL    9
#define IR_PIN      4
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define OLED_SDA    8
#define OLED_SCL    9
#define IR_PIN      4
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
#define OLED_SDA    23
#define OLED_SCL    22
#define IR_PIN      2
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define OLED_SDA    21
#define OLED_SCL    22
#define IR_PIN      15
#else
#error "No pins for this board: add them to pins.h"
#endif

#endif /* PINS_H */
