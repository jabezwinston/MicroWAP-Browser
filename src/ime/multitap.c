/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 28-Mar-2026
 *
 * MicroWAP Browser - Multitap: each press of a key its next letter
 */
#include <string.h>
#include "ime/ime.h"

#if FEATURE_IME_CHAR_BUILTIN

/* The letters of keys 0..9 */
static const char groups[] =
    " 0\0" ".,!?1\0" "abc\0" "def\0" "ghi\0" "jkl\0" "mno\0" "pqrs\0" "tuv\0" "wxyz\0";

/* The ticks a letter waits for its next press */
#define TIMEOUT_TICKS (WAP_MULTITAP_MS >= 2 * WAP_TICK_MS ? WAP_MULTITAP_MS / WAP_TICK_MS : 1)

static struct {
    int key;                            /* -1 none */
    int index, ticks;
} tap = { -1, 0, 0 };

static const char *group_of(int digit)
{
    const char *at = groups;
    for (; digit > 0; digit--)
        at += strlen(at) + 1;
    return at;
}

int ime_char_active(void)
{
    return tap.key >= 0;
}

char ime_char_press(int digit, int *is_cycle)
{
    int cycle = 0;
    if (digit < 0 || digit > 9)
    {
        if (is_cycle)
            *is_cycle = 0;
        return '\0';
    }
    const char *letters = group_of(digit);
    if (tap.key == digit)
    {
        tap.index = (tap.index + 1) % (int)strlen(letters);
        cycle = 1;
    }
    else
    {
        tap.index = 0;
    }
    if (is_cycle)
        *is_cycle = cycle;
    tap.key = digit;
    tap.ticks = TIMEOUT_TICKS;
    return letters[tap.index];
}

void ime_char_commit(void)
{
    tap.key = -1;
}

int ime_char_key(void)
{
    return tap.key;
}

int ime_char_index(void)
{
    return tap.index;
}

const char *ime_char_group(int digit)
{
    return digit >= 0 && digit <= 9 ? group_of(digit) : "";
}

int ime_char_tick(void)
{
    if (tap.key < 0 || --tap.ticks > 0)
        return 0;
    tap.key = -1;
    return 1;
}

#endif /* FEATURE_IME_CHAR_BUILTIN */
