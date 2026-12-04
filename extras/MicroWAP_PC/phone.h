/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the phone
 *
 * A compact candybar phone drawn into a 0x00RRGGBB pixel buffer: the
 * browser's screen as a green backlit LCD, two soft keys, an up/down ring
 * with Select in its centre, and the 12-key pad.  The same picture on
 * every host (the screen exactly; an anti-aliased edge may round a level
 * apart between x87 and SSE): the window code only shows the buffer and
 * reports the mouse.
 *
 * A key held down acts as a phone's does (the keypad sketches'
 * timings): a digit types at once and its long press follows at
 * PHONE_LONG_MS; Up/Down repeat; # cycles the input mode on release, or
 * held gives 123 (the URL bar outside a field); the right soft key held
 * PHONE_CLEAR_MS is Clear.
 */
#ifndef PHONE_H
#define PHONE_H

#include <stdint.h>

/* The keys */
#define PHONE_KEY_NONE       (-1)
#define PHONE_KEY_SOFT_LEFT  0
#define PHONE_KEY_SOFT_RIGHT 1
#define PHONE_KEY_UP         2
#define PHONE_KEY_DOWN       3
#define PHONE_KEY_SELECT     4
#define PHONE_KEY_STAR       5
#define PHONE_KEY_HASH       6
#define PHONE_KEY_DIGIT      7      /* + 0..9 */
#define PHONE_KEY_COUNT      17

/* What a key did (the on_key callback's kind) */
#define PHONE_PRESS 0               /* pressed, or a repeat of Up/Down */
#define PHONE_LONG  1               /* held PHONE_LONG_MS */
#define PHONE_HELD  2               /* the right soft key held PHONE_CLEAR_MS */

#define PHONE_LONG_MS         350
#define PHONE_CLEAR_MS        700
#define PHONE_REPEAT_DELAY_MS 400
#define PHONE_REPEAT_MS       100

typedef void (*phone_key_fn)(int key, int kind);

/* Lay the phone out and draw it, the screen blank */
void phone_init(phone_key_fn on_key);
int  phone_width(void);
int  phone_height(void);
const uint32_t *phone_pixels(void);

/* 1 when the pixels changed since the last call (then clear) */
int  phone_take_dirty(void);

/* The browser's screen (gfx_fb) onto the LCD */
void phone_show_screen(void);

/* The (i) at the body's top left (the simulator's information): 1 when
 * the window point is on it; its centre and radius */
int  phone_info_at(int pos_x, int pos_y);
void phone_info_spot(int *centre_x, int *centre_y, int *radius);

/* The mouse, in window coordinates; now in milliseconds */
void phone_mouse_down(int pos_x, int pos_y, uint32_t now);
void phone_mouse_up(uint32_t now);

/* A key by name: pressed and released */
void phone_press(int key, uint32_t now);
void phone_release(uint32_t now);

/* Long presses and repeats: run at or after phone_due(), which is the
 * time of the next one (0: none pending) */
void     phone_tick(uint32_t now);
uint32_t phone_due(void);

/* Names: "lsoft" "rsoft" "up" "down" "select" "star" "hash" "0".."9" */
int         phone_key_by_name(const char *name);
const char *phone_key_name(int key);

/* The whole phone as a binary PPM (P6): 0, -1 on an I/O error */
int phone_write_ppm(const char *path);

#endif /* PHONE_H */
