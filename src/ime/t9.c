/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 28-Mar-2026
 *
 * MicroWAP Browser - T9: the dictionary's words for a key sequence
 *
 * ime_t9_dict.h (extras/t9dict/gen_t9_dict.py) packs each letter in 5
 * bits: its key (2..9) less 2, and its place on the key.  The words are
 * sorted by length, then by keys, so a sequence's words are one run,
 * found by binary search.
 */
#include <stdint.h>
#include <string.h>
#include "ime/ime.h"

#if FEATURE_IME_WORD_BUILTIN
#include "ime/ime_t9_dict.h"

#define MAX_CANDIDATES 32

static const char key_first[8] = { 'a', 'd', 'g', 'j', 'm', 'p', 't', 'w' };

static struct {
    char     digits[IME_WORD_MAX + 1];
    uint8_t  count;                     /* digits */
    uint16_t first;                     /* the run's first word */
    uint8_t  words, index;
    char     word[IME_WORD_MAX + 1];
} t9;

static unsigned field_at(unsigned bit)
{
    unsigned pair = dict[bit >> 3] | (unsigned)dict[(bit >> 3) + 1] << 8;
    return pair >> (bit & 7) & 31;
}

static unsigned word_bit(int word)
{
    return dict_bit[t9.count] + (unsigned)word * 5u * t9.count;
}

/* The word's keys against the sequence's */
static int compare(int word)
{
    unsigned bit = word_bit(word);
    for (int idx = 0; idx < t9.count; idx++, bit += 5)
    {
        int diff = (int)(field_at(bit) >> 2) - (t9.digits[idx] - '2');
        if (diff)
            return diff;
    }
    return 0;
}

static void search(void)
{
    t9.words = 0;
    t9.index = 0;
    int len = t9.count;
    if (len == 0 || len > T9_DICT_MAXLEN)
        return;
    int total = (int)(dict_bit[len + 1] - dict_bit[len]) / (5 * len);
    int low = 0, high = total;
    while (low < high)
    {
        int mid = (low + high) >> 1;
        if (compare(mid) < 0)
            low = mid + 1;
        else
            high = mid;
    }
    t9.first = (uint16_t)low;
    for (; low < total && t9.words < MAX_CANDIDATES && compare(low) == 0; low++)
        t9.words++;
}

void ime_word_reset(void)
{
    t9.count = 0;
    t9.digits[0] = '\0';
    t9.words = 0;
    t9.index = 0;
}

void ime_word_press(int digit)
{
    if (digit < 2 || digit > 9 || t9.count >= IME_WORD_MAX)
        return;
    t9.digits[t9.count++] = (char)('0' + digit);
    t9.digits[t9.count] = '\0';
    search();
}

void ime_word_backspace(void)
{
    if (!t9.count)
        return;
    t9.digits[--t9.count] = '\0';
    search();
}

void ime_word_next(void)
{
    if (t9.words)
        t9.index = (uint8_t)((t9.index + 1) % t9.words);
}

const char *ime_word_candidate(void)
{
    return ime_word_at(t9.index);
}

const char *ime_word_default(void)
{
    int idx;
    for (idx = 0; idx < t9.count; idx++)
        t9.word[idx] = key_first[t9.digits[idx] - '2'];
    t9.word[idx] = '\0';
    return t9.word;
}

const char *ime_word_digits(void)
{
    return t9.digits;
}

int ime_word_active(void)
{
    return t9.count > 0;
}

int ime_word_count(void)
{
    return t9.words;
}

int ime_word_index(void)
{
    return t9.index;
}

const char *ime_word_at(int idx)
{
    if (idx < 0 || idx >= t9.words)
        return NULL;
    unsigned bit = word_bit(t9.first + idx);
    int pos;
    for (pos = 0; pos < t9.count; pos++, bit += 5)
    {
        unsigned field = field_at(bit);
        t9.word[pos] = (char)(key_first[field >> 2] + (field & 3));
    }
    t9.word[pos] = '\0';
    return t9.word;
}

#endif /* FEATURE_IME_WORD_BUILTIN */
