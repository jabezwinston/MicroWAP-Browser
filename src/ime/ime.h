/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Oct-2026
 *
 * MicroWAP Browser - Text entry on a keypad: a link-time contract
 *
 * ime_char_*: multitap (a key's letters in turn, multitap.c); ime_word_*:
 * a word from its key sequence (T9, t9.c).  A host may link its own
 * (FEATURE_IME_CHAR_BUILTIN / FEATURE_IME_WORD_BUILTIN 0).
 */
#ifndef WAP_IME_H
#define WAP_IME_H

#include "wap_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Multitap: the letter a press gives (*is_cycle: it replaces the last
 * one); the pending letter commits on another key or after the timeout */
int         ime_char_active(void);
char        ime_char_press(int digit, int *is_cycle);
void        ime_char_commit(void);
int         ime_char_key(void);         /* the pending key, -1 none */
int         ime_char_index(void);       /* its letter */
const char *ime_char_group(int digit);  /* the key's letters */
int         ime_char_tick(void);        /* a WAP_TICK_MS tick: 1 committed */

/* Words */
#define IME_WORD_MAX 16
void        ime_word_reset(void);
void        ime_word_press(int digit);
void        ime_word_backspace(void);
void        ime_word_next(void);
const char *ime_word_candidate(void);   /* NULL: no word for the keys */
const char *ime_word_default(void);     /* each key's first letter */
const char *ime_word_digits(void);
int         ime_word_active(void);
int         ime_word_count(void);
int         ime_word_index(void);
const char *ime_word_at(int idx);

#ifdef __cplusplus
}
#endif

#endif /* WAP_IME_H */
