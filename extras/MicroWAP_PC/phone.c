/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the phone (phone.h)
 *
 * Every shape is a signed distance (negative inside), so edges are
 * anti-aliased by coverage and a click hits exactly what is drawn.  The
 * body without its keys is kept (base) and the keys are drawn over it
 * again when one goes down or up; the LCD is redrawn on its own.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wap_config.h"
#include "wap.h"
#include "ui/font.h"
#include "phone.h"

/* ---- Colours (0x00RRGGBB) ---- */
#define COLOR_DESK        0x2a2c30
#define COLOR_RIM         0x5b616b
#define COLOR_BODY_TOP    0x3d424a
#define COLOR_BODY_BOTTOM 0x23262b
#define COLOR_EARPIECE    0x131518
#define COLOR_BRAND       0x8d949e
#define COLOR_BEZEL       0x111315
#define COLOR_LCD         0xa7bb8d
#define COLOR_INK         0x262b22
#define COLOR_SHADOW      0x141619
#define COLOR_CAP_TOP     0xe6e8eb
#define COLOR_CAP_BOTTOM  0xc3c7cc
#define COLOR_CAP_DOWN_TOP    0xaeb2b8
#define COLOR_CAP_DOWN_BOTTOM 0xa0a4aa
#define COLOR_LABEL       0x202328
#define COLOR_LETTERS     0x4f5560
#define COLOR_DARK_TOP    0x5e646e
#define COLOR_DARK_BOTTOM 0x464b53
#define COLOR_DARK_DOWN_TOP    0x3c4047
#define COLOR_DARK_DOWN_BOTTOM 0x34383e
#define COLOR_SELECT_TOP  0x767d88
#define COLOR_SELECT_BOTTOM 0x5a6069
#define COLOR_MARK        0xd2d6dc
#define COLOR_MIC         0x16181b

/* ---- Layout (pixels) ---- */
#define LCD_W           (SCREEN_WIDTH * SCREEN_SCALE)
#define LCD_H           (SCREEN_HEIGHT * SCREEN_SCALE)
#define SIDE_MARGIN     40
#define MIN_BODY_W      440
#define BODY_RADIUS     40
#define RIM             2
#define EARPIECE_Y      20
#define EARPIECE_W      72
#define EARPIECE_H      6
#define BRAND_Y         36
#define INFO_X          36          /* the (i): its centre, radius, ring */
#define INFO_Y          36
#define INFO_RADIUS     11
#define INFO_RING       1.5f
#define LCD_Y           72
#define BEZEL           12
#define BEZEL_RADIUS    16
#define NAV_GAP         26          /* bezel to the ring's top */
#define RING_RADIUS     64
#define RING_SPLIT      2           /* half the gap between Up and Down */
#define SELECT_RADIUS   27
#define SELECT_GAP      4           /* ring to the Select disc */
#define SOFT_W          112
#define SOFT_H          40
#define SOFT_DROP       10          /* soft keys below the ring's top */
#define PAD_GAP_Y       22          /* ring to the keypad */
#define KEY_H           56
#define KEY_GAP_X       14
#define KEY_GAP_Y       12
#define KEY_RADIUS      14
#define BOTTOM_MARGIN   40
#define SHADOW_DROP     3
#define PRESS_DROP      2

#define BODY_W_RAW (LCD_W + 2 * SIDE_MARGIN)
#if BODY_W_RAW > MIN_BODY_W
#define BODY_W BODY_W_RAW
#else
#define BODY_W MIN_BODY_W
#endif
#define LCD_X     ((BODY_W - LCD_W) / 2)
#define RING_CX   (BODY_W / 2)
#define RING_CY   (LCD_Y + LCD_H + BEZEL + NAV_GAP + RING_RADIUS)
#define PAD_Y     (RING_CY + RING_RADIUS + PAD_GAP_Y)
#define KEY_W     ((BODY_W - 2 * SIDE_MARGIN - 2 * KEY_GAP_X) / 3)
#define BODY_H    (PAD_Y + 4 * KEY_H + 3 * KEY_GAP_Y + BOTTOM_MARGIN)
#define KEYS_TOP  (RING_CY - RING_RADIUS - SHADOW_DROP)

/* ---- Shapes ---- */
#define SHAPE_ROUND_RECT 0
#define SHAPE_DISC       1
#define SHAPE_RING_UP    2
#define SHAPE_RING_DOWN  3

typedef struct {
    int   kind;
    float left, top, width, height;     /* the bounding box */
    float radius;
} shape_t;

typedef struct {
    shape_t     shape;
    const char *name;
} phone_key_t;

static phone_key_t  g_keys[PHONE_KEY_COUNT];
/* Allocated: kept out of the exe's data on Windows */
static uint32_t    *g_pixels;
static uint32_t    *g_base;
static int          g_dirty;
static phone_key_fn g_on_key;

/* The key held down */
static int      g_down = PHONE_KEY_NONE;
static uint32_t g_down_at;
static int      g_long_done;
static uint32_t g_repeat_at;
static int      g_mouse_held;

/* ================================================================
 *  Distances and colours
 * ================================================================ */
static float clamp01(float val)
{
    if (val < 0.0f)
        return 0.0f;
    if (val > 1.0f)
        return 1.0f;
    return val;
}

static float max_of(float first, float second)
{
    if (first > second)
        return first;
    return second;
}

static float round_rect_distance(float pos_x, float pos_y, float left, float top,
                                 float width, float height, float radius)
{
    float half_w = width / 2.0f;
    float half_h = height / 2.0f;
    float dist_x = fabsf(pos_x - (left + half_w)) - (half_w - radius);
    float dist_y = fabsf(pos_y - (top + half_h)) - (half_h - radius);
    float out_x = max_of(dist_x, 0.0f);
    float out_y = max_of(dist_y, 0.0f);
    float outside = sqrtf(out_x * out_x + out_y * out_y);
    float inside = max_of(dist_x, dist_y);

    if (inside > 0.0f)
        inside = 0.0f;
    return outside + inside - radius;
}

static float disc_distance(float pos_x, float pos_y, float centre_x, float centre_y,
                           float radius)
{
    float dist_x = pos_x - centre_x;
    float dist_y = pos_y - centre_y;

    return sqrtf(dist_x * dist_x + dist_y * dist_y) - radius;
}

/* Up and Down: the ring round Select, cut across its middle */
static float ring_half_distance(const shape_t *shape, float pos_x, float pos_y, int upper)
{
    float centre_x = shape->left + shape->width / 2.0f;
    float centre_y = shape->top + (upper ? shape->height : 0.0f);
    float outer = disc_distance(pos_x, pos_y, centre_x, centre_y, shape->radius);
    float inner = -disc_distance(pos_x, pos_y, centre_x, centre_y,
                                 SELECT_RADIUS + SELECT_GAP);
    float cut;

    if (upper)
        cut = pos_y - (centre_y - RING_SPLIT);
    else
        cut = (centre_y + RING_SPLIT) - pos_y;
    return max_of(max_of(outer, inner), cut);
}

static float shape_distance(const shape_t *shape, float pos_x, float pos_y)
{
    switch (shape->kind)
    {
    case SHAPE_DISC:
        return disc_distance(pos_x, pos_y, shape->left + shape->radius,
                             shape->top + shape->radius, shape->radius);
    case SHAPE_RING_UP:
        return ring_half_distance(shape, pos_x, pos_y, 1);
    case SHAPE_RING_DOWN:
        return ring_half_distance(shape, pos_x, pos_y, 0);
    default:
        return round_rect_distance(pos_x, pos_y, shape->left, shape->top,
                                   shape->width, shape->height, shape->radius);
    }
}

static uint32_t mix(uint32_t under, uint32_t over, float amount)
{
    uint32_t out = 0;

    for (int shift = 0; shift <= 16; shift += 8)
    {
        float low = (float)((under >> shift) & 0xff);
        float high = (float)((over >> shift) & 0xff);
        uint32_t channel = (uint32_t)(low + (high - low) * amount + 0.5f);
        out |= channel << shift;
    }
    return out;
}

static void blend(uint32_t *buf, int pos_x, int pos_y, uint32_t color, float amount)
{
    if (pos_x < 0 || pos_y < 0 || pos_x >= BODY_W || pos_y >= BODY_H || amount <= 0.0f)
        return;
    uint32_t *pixel = &buf[pos_y * BODY_W + pos_x];
    *pixel = mix(*pixel, color, amount);
}

/* A shape, moved down by drop, shaded top to bottom */
static void fill_shape(uint32_t *buf, const shape_t *shape, int drop, uint32_t top_color,
                       uint32_t bottom_color)
{
    int first_x = (int)floorf(shape->left) - 1;
    int last_x = (int)ceilf(shape->left + shape->width) + 1;
    int first_y = (int)floorf(shape->top) - 1;
    int last_y = (int)ceilf(shape->top + shape->height) + 1;

    for (int row = first_y; row <= last_y; row++)
    {
        float shade = clamp01((row - shape->top) / shape->height);
        uint32_t color = mix(top_color, bottom_color, shade);
        for (int col = first_x; col <= last_x; col++)
        {
            float dist = shape_distance(shape, col + 0.5f, row + 0.5f);
            blend(buf, col, row + drop, color, clamp01(0.5f - dist));
        }
    }
}

static void fill_rect(uint32_t *buf, int left, int top, int width, int height,
                      uint32_t color)
{
    for (int row = top; row < top + height; row++)
        for (int col = left; col < left + width; col++)
            blend(buf, col, row, color, 1.0f);
}

/* A triangle with its tip up or down, 4x4 samples a pixel */
static void fill_triangle(uint32_t *buf, float centre_x, float centre_y, float half_w,
                          float height, int tip_up, uint32_t color)
{
    int first_x = (int)floorf(centre_x - half_w);
    int last_x = (int)ceilf(centre_x + half_w);
    int first_y = (int)floorf(centre_y - height / 2.0f);
    int last_y = (int)ceilf(centre_y + height / 2.0f);

    for (int row = first_y; row <= last_y; row++)
    {
        for (int col = first_x; col <= last_x; col++)
        {
            int hits = 0;
            for (int sample = 0; sample < 16; sample++)
            {
                float pos_x = col + ((sample % 4) + 0.5f) / 4.0f;
                float pos_y = row + ((sample / 4) + 0.5f) / 4.0f;
                float from_tip = pos_y - (centre_y - height / 2.0f);
                if (!tip_up)
                    from_tip = (centre_y + height / 2.0f) - pos_y;
                if (from_tip < 0.0f || from_tip > height)
                    continue;
                if (fabsf(pos_x - centre_x) <= half_w * from_tip / height)
                    hits++;
            }
            blend(buf, col, row, color, hits / 16.0f);
        }
    }
}

/* ================================================================
 *  Text in the browser's own 5x7 font
 * ================================================================ */
static int text_width(const char *text, int scale)
{
    int len = (int)strlen(text);

    if (len == 0)
        return 0;
    return len * 6 * scale - scale;
}

static void draw_text(uint32_t *buf, int left, int top, const char *text, int scale,
                      uint32_t color)
{
    for (const char *str = text; *str; str++)
    {
        const uint8_t *glyph = font_glyph((uint8_t)*str);
        if (glyph)
        {
            for (int col = 0; col < 5; col++)
                for (int row = 0; row < 8; row++)
                    if (glyph[col] & (1u << row))
                        fill_rect(buf, left + col * scale, top + row * scale, scale,
                                  scale, color);
        }
        left += 6 * scale;
    }
}

/* ================================================================
 *  Layout
 * ================================================================ */
static void set_shape(int key, int kind, float left, float top, float width,
                      float height, float radius)
{
    shape_t *shape = &g_keys[key].shape;

    shape->kind = kind;
    shape->left = left;
    shape->top = top;
    shape->width = width;
    shape->height = height;
    shape->radius = radius;
}

static void lay_out(void)
{
    static const char names[PHONE_KEY_COUNT][8] = {
        "lsoft", "rsoft", "up", "down", "select", "star", "hash",
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"
    };
    /* The pad, row by row: 1 2 3 / 4 5 6 / 7 8 9 / * 0 # */
    static const int pad[12] = {
        PHONE_KEY_DIGIT + 1, PHONE_KEY_DIGIT + 2, PHONE_KEY_DIGIT + 3,
        PHONE_KEY_DIGIT + 4, PHONE_KEY_DIGIT + 5, PHONE_KEY_DIGIT + 6,
        PHONE_KEY_DIGIT + 7, PHONE_KEY_DIGIT + 8, PHONE_KEY_DIGIT + 9,
        PHONE_KEY_STAR, PHONE_KEY_DIGIT + 0, PHONE_KEY_HASH
    };
    float ring_left = RING_CX - RING_RADIUS;
    float ring_top = RING_CY - RING_RADIUS;
    float soft_top = ring_top + SOFT_DROP;

    for (int key = 0; key < PHONE_KEY_COUNT; key++)
        g_keys[key].name = names[key];

    set_shape(PHONE_KEY_SOFT_LEFT, SHAPE_ROUND_RECT, SIDE_MARGIN, soft_top, SOFT_W,
              SOFT_H, SOFT_H / 2.0f);
    set_shape(PHONE_KEY_SOFT_RIGHT, SHAPE_ROUND_RECT, BODY_W - SIDE_MARGIN - SOFT_W,
              soft_top, SOFT_W, SOFT_H, SOFT_H / 2.0f);
    set_shape(PHONE_KEY_UP, SHAPE_RING_UP, ring_left, ring_top, 2 * RING_RADIUS,
              RING_RADIUS, RING_RADIUS);
    set_shape(PHONE_KEY_DOWN, SHAPE_RING_DOWN, ring_left, RING_CY, 2 * RING_RADIUS,
              RING_RADIUS, RING_RADIUS);
    set_shape(PHONE_KEY_SELECT, SHAPE_DISC, RING_CX - SELECT_RADIUS,
              RING_CY - SELECT_RADIUS, 2 * SELECT_RADIUS, 2 * SELECT_RADIUS,
              SELECT_RADIUS);

    for (int idx = 0; idx < 12; idx++)
    {
        int col = idx % 3;
        int row = idx / 3;
        set_shape(pad[idx], SHAPE_ROUND_RECT, SIDE_MARGIN + col * (KEY_W + KEY_GAP_X),
                  PAD_Y + row * (KEY_H + KEY_GAP_Y), KEY_W, KEY_H, KEY_RADIUS);
    }
}

/* ================================================================
 *  Drawing
 * ================================================================ */
/* The (i): a ring with the font's i in it, in the logo's grey */
static void draw_info(uint32_t *buf)
{
    float inner = INFO_RADIUS - INFO_RING;
    shape_t disc = {
        SHAPE_DISC, INFO_X - INFO_RADIUS, INFO_Y - INFO_RADIUS, 2 * INFO_RADIUS,
        2 * INFO_RADIUS, INFO_RADIUS
    };
    uint32_t body = mix(COLOR_BODY_TOP, COLOR_BODY_BOTTOM, (float)INFO_Y / BODY_H);

    fill_shape(buf, &disc, 0, COLOR_BRAND, COLOR_BRAND);
    disc.left = INFO_X - inner;
    disc.top = INFO_Y - inner;
    disc.width = 2 * inner;
    disc.height = 2 * inner;
    disc.radius = inner;
    fill_shape(buf, &disc, 0, body, body);
    /* the glyph's stem is its middle column of five, 7 rows high */
    draw_text(buf, INFO_X - 5, INFO_Y - 7, "i", 2, COLOR_BRAND);
}

static void draw_body(uint32_t *buf)
{
    shape_t shape = { SHAPE_ROUND_RECT, 0, 0, BODY_W, BODY_H, BODY_RADIUS };

    for (int idx = 0; idx < BODY_W * BODY_H; idx++)
        buf[idx] = COLOR_DESK;
    fill_shape(buf, &shape, 0, COLOR_RIM, COLOR_RIM);
    shape.left = RIM;
    shape.top = RIM;
    shape.width = BODY_W - 2 * RIM;
    shape.height = BODY_H - 2 * RIM;
    shape.radius = BODY_RADIUS - RIM;
    fill_shape(buf, &shape, 0, COLOR_BODY_TOP, COLOR_BODY_BOTTOM);

    shape.left = (BODY_W - EARPIECE_W) / 2.0f;
    shape.top = EARPIECE_Y;
    shape.width = EARPIECE_W;
    shape.height = EARPIECE_H;
    shape.radius = EARPIECE_H / 2.0f;
    fill_shape(buf, &shape, 0, COLOR_EARPIECE, COLOR_EARPIECE);

    draw_text(buf, (BODY_W - text_width("MicroWAP", 2)) / 2, BRAND_Y, "MicroWAP", 2, COLOR_BRAND);
    draw_info(buf);

    shape.left = LCD_X - BEZEL;
    shape.top = LCD_Y - BEZEL;
    shape.width = LCD_W + 2 * BEZEL;
    shape.height = LCD_H + 2 * BEZEL;
    shape.radius = BEZEL_RADIUS;
    fill_shape(buf, &shape, 0, COLOR_BEZEL, COLOR_BEZEL);

    shape.kind = SHAPE_DISC;
    shape.radius = 3;
    shape.left = BODY_W / 2.0f - 3;
    shape.top = BODY_H - BOTTOM_MARGIN / 2.0f - 3;
    fill_shape(buf, &shape, 0, COLOR_MIC, COLOR_MIC);
}

/* The space bar under 0: a small open bracket */
static void draw_space_mark(uint32_t *buf, int left, int bottom, uint32_t color)
{
    fill_rect(buf, left, bottom - 6, 2, 6, color);
    fill_rect(buf, left, bottom - 2, 14, 2, color);
    fill_rect(buf, left + 12, bottom - 6, 2, 6, color);
}

static void draw_pad_label(uint32_t *buf, int key, const shape_t *shape, int drop)
{
    static const char letters[10][6] = {
        "", ".,!?", "abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"
    };
    char main_label[2] = { 0, 0 };
    const char *small = "";
    int small_w;

    if (key == PHONE_KEY_STAR)
        main_label[0] = '*';
    else if (key == PHONE_KEY_HASH)
        main_label[0] = '#';
    else
    {
        main_label[0] = (char)('0' + key - PHONE_KEY_DIGIT);
        small = letters[key - PHONE_KEY_DIGIT];
    }
    small_w = text_width(small, 2);
    if (key == PHONE_KEY_DIGIT + 0)
        small_w = 14;

    int main_w = text_width(main_label, 3);
    int gap = small_w ? 10 : 0;
    int left = (int)(shape->left + (shape->width - (main_w + gap + small_w)) / 2.0f);
    int top = (int)(shape->top + (shape->height - 21) / 2.0f) + drop;

    draw_text(buf, left, top, main_label, 3, COLOR_LABEL);
    if (key == PHONE_KEY_DIGIT + 0)
        draw_space_mark(buf, left + main_w + gap, top + 20, COLOR_LETTERS);
    else
        draw_text(buf, left + main_w + gap, top + 7, small, 2, COLOR_LETTERS);
}

static void draw_key(uint32_t *buf, int key)
{
    const shape_t *shape = &g_keys[key].shape;
    int down = key == g_down;
    int drop = 0;
    uint32_t top_color;
    uint32_t bottom_color;

    if (down)
        drop = PRESS_DROP;
    if (key >= PHONE_KEY_STAR)
    {
        top_color = down ? COLOR_CAP_DOWN_TOP : COLOR_CAP_TOP;
        bottom_color = down ? COLOR_CAP_DOWN_BOTTOM : COLOR_CAP_BOTTOM;
    }
    else if (key == PHONE_KEY_SELECT)
    {
        top_color = down ? COLOR_DARK_DOWN_TOP : COLOR_SELECT_TOP;
        bottom_color = down ? COLOR_DARK_DOWN_BOTTOM : COLOR_SELECT_BOTTOM;
    }
    else
    {
        top_color = down ? COLOR_DARK_DOWN_TOP : COLOR_DARK_TOP;
        bottom_color = down ? COLOR_DARK_DOWN_BOTTOM : COLOR_DARK_BOTTOM;
    }

    fill_shape(buf, shape, SHADOW_DROP, COLOR_SHADOW, COLOR_SHADOW);
    fill_shape(buf, shape, drop, top_color, bottom_color);

    float centre_x = shape->left + shape->width / 2.0f;
    switch (key)
    {
    case PHONE_KEY_SOFT_LEFT:
    case PHONE_KEY_SOFT_RIGHT:
        fill_rect(buf, (int)centre_x - 14, (int)(shape->top + shape->height / 2.0f) - 2 + drop,
                  28, 4, COLOR_MARK);
        break;
    case PHONE_KEY_UP:
        fill_triangle(buf, centre_x, shape->top + 17 + drop, 9, 10, 1, COLOR_MARK);
        break;
    case PHONE_KEY_DOWN:
        fill_triangle(buf, centre_x, shape->top + shape->height - 17 + drop, 9, 10, 0,
                      COLOR_MARK);
        break;
    case PHONE_KEY_SELECT:
        break;
    default:
        draw_pad_label(buf, key, shape, drop);
        break;
    }
}

static void draw_keys(void)
{
    memcpy(&g_pixels[KEYS_TOP * BODY_W], &g_base[KEYS_TOP * BODY_W],
           sizeof(g_pixels[0]) * BODY_W * (BODY_H - KEYS_TOP));
    for (int key = 0; key < PHONE_KEY_COUNT; key++)
        draw_key(g_pixels, key);
    g_dirty = 1;
}

void phone_show_screen(void)
{
    for (int row = 0; row < LCD_H; row++)
    {
        uint32_t *line = &g_pixels[(LCD_Y + row) * BODY_W + LCD_X];
        int fb_y = row / SCREEN_SCALE;
        for (int col = 0; col < LCD_W; col++)
        {
            if (wap_pixel(col / SCREEN_SCALE, fb_y))
                line[col] = COLOR_INK;
            else
                line[col] = COLOR_LCD;
        }
    }
    g_dirty = 1;
}

void phone_init(phone_key_fn on_key)
{
    size_t bytes = sizeof(uint32_t) * BODY_W * BODY_H;

    g_on_key = on_key;
    g_pixels = malloc(bytes);
    g_base = malloc(bytes);
    if (!g_pixels || !g_base)
    {
        fprintf(stderr, "phone: out of memory\n");
        exit(1);
    }
    lay_out();
    draw_body(g_base);
    memcpy(g_pixels, g_base, bytes);
    draw_keys();
    phone_show_screen();
}

int phone_width(void)
{
    return BODY_W;
}

int phone_height(void)
{
    return BODY_H;
}

const uint32_t *phone_pixels(void)
{
    return g_pixels;
}

int phone_take_dirty(void)
{
    int was = g_dirty;

    g_dirty = 0;
    return was;
}

/* ================================================================
 *  Keys held and released
 * ================================================================ */
static int is_digit(int key)
{
    return key >= PHONE_KEY_DIGIT && key < PHONE_KEY_DIGIT + 10;
}

static int repeats(int key)
{
    return key == PHONE_KEY_UP || key == PHONE_KEY_DOWN;
}

static int has_long(int key)
{
    return is_digit(key) || key == PHONE_KEY_HASH;
}

void phone_press(int key, uint32_t now)
{
    if (key < 0 || key >= PHONE_KEY_COUNT)
        return;
    if (g_down != PHONE_KEY_NONE)
        phone_release(now);

    g_down = key;
    g_down_at = now;
    g_long_done = 0;
    g_repeat_at = now + PHONE_REPEAT_DELAY_MS;
    draw_keys();
    /* # acts on release: held, it is 123 instead */
    if (key != PHONE_KEY_HASH && g_on_key)
        g_on_key(key, PHONE_PRESS);
}

void phone_release(uint32_t now)
{
    int key = g_down;

    (void)now;
    if (key == PHONE_KEY_NONE)
        return;
    g_down = PHONE_KEY_NONE;
    draw_keys();
    if (key == PHONE_KEY_HASH && !g_long_done && g_on_key)
        g_on_key(key, PHONE_PRESS);
}

static int reached(uint32_t now, uint32_t when)
{
    return (int32_t)(now - when) >= 0;
}

static uint32_t long_due(int key)
{
    if (key == PHONE_KEY_SOFT_RIGHT)
        return g_down_at + PHONE_CLEAR_MS;
    return g_down_at + PHONE_LONG_MS;
}

void phone_tick(uint32_t now)
{
    int key = g_down;

    if (key == PHONE_KEY_NONE)
        return;
    if (!g_long_done && (has_long(key) || key == PHONE_KEY_SOFT_RIGHT) &&
        reached(now, long_due(key)))
    {
        int kind = PHONE_LONG;
        g_long_done = 1;
        if (key == PHONE_KEY_SOFT_RIGHT)
            kind = PHONE_HELD;
        if (g_on_key)
            g_on_key(key, kind);
        return;
    }
    if (repeats(key) && reached(now, g_repeat_at))
    {
        g_repeat_at = now + PHONE_REPEAT_MS;
        if (g_on_key)
            g_on_key(key, PHONE_PRESS);
    }
}

uint32_t phone_due(void)
{
    uint32_t due;

    if (g_down == PHONE_KEY_NONE)
        return 0;
    if (!g_long_done && (has_long(g_down) || g_down == PHONE_KEY_SOFT_RIGHT))
        due = long_due(g_down);
    else if (repeats(g_down))
        due = g_repeat_at;
    else
        return 0;
    if (due == 0)
        due = 1;
    return due;
}

/* ================================================================
 *  The mouse
 * ================================================================ */
static int key_at(int pos_x, int pos_y)
{
    for (int key = 0; key < PHONE_KEY_COUNT; key++)
    {
        float dist = shape_distance(&g_keys[key].shape, pos_x + 0.5f, pos_y + 0.5f);
        if (dist <= 0.0f)
            return key;
    }
    return PHONE_KEY_NONE;
}

int phone_info_at(int pos_x, int pos_y)
{
    /* a pixel of slack round the ring */
    return disc_distance(pos_x + 0.5f, pos_y + 0.5f, INFO_X, INFO_Y, INFO_RADIUS + 1) <= 0.0f;
}

void phone_info_spot(int *centre_x, int *centre_y, int *radius)
{
    *centre_x = INFO_X;
    *centre_y = INFO_Y;
    *radius = INFO_RADIUS;
}

void phone_mouse_down(int pos_x, int pos_y, uint32_t now)
{
    int key = key_at(pos_x, pos_y);

    if (key == PHONE_KEY_NONE)
        return;
    g_mouse_held = 1;
    phone_press(key, now);
}

void phone_mouse_up(uint32_t now)
{
    if (!g_mouse_held)
        return;
    g_mouse_held = 0;
    phone_release(now);
}

/* ================================================================
 *  Names, the picture
 * ================================================================ */
int phone_key_by_name(const char *name)
{
    for (int key = 0; key < PHONE_KEY_COUNT; key++)
        if (g_keys[key].name && !strcmp(g_keys[key].name, name))
            return key;
    return PHONE_KEY_NONE;
}

const char *phone_key_name(int key)
{
    if (key < 0 || key >= PHONE_KEY_COUNT)
        return "";
    return g_keys[key].name;
}

int phone_write_ppm(const char *path)
{
    static uint8_t row_buf[BODY_W * 3];
    FILE *file = fopen(path, "wb");
    int failed = 0;

    if (!file)
        return -1;
    fprintf(file, "P6\n%d %d\n255\n", BODY_W, BODY_H);
    for (int row = 0; row < BODY_H; row++)
    {
        for (int col = 0; col < BODY_W; col++)
        {
            uint32_t pixel = g_pixels[row * BODY_W + col];
            row_buf[col * 3] = (uint8_t)(pixel >> 16);
            row_buf[col * 3 + 1] = (uint8_t)(pixel >> 8);
            row_buf[col * 3 + 2] = (uint8_t)pixel;
        }
        if (fwrite(row_buf, 1, sizeof(row_buf), file) != sizeof(row_buf))
            failed = 1;
    }
    if (fclose(file) != 0)
        failed = 1;
    return failed ? -1 : 0;
}
