/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - UTF-8
 *
 * All text inside the browser is UTF-8.  Bytes that arrive in another
 * form are converted on the way in (charset.h); a byte that is not part
 * of a valid sequence is read as ISO-8859-1, so nothing is lost.
 */
#ifndef WAP_UTF8_H
#define WAP_UTF8_H

#include <stdint.h>

/* The character at s (len > 0 bytes) into *cp; returns the bytes it
 * takes.  An invalid, overlong, surrogate or cut sequence is one
 * ISO-8859-1 byte. */
int utf8_dec(const char *s, int len, uint32_t *cp);

/* The next character of a NUL-terminated string, advancing *s past it;
 * 0 at the end (never read past the NUL) */
uint32_t utf8_get(const char **s);

/* Append cp to buf[pos..cap): the bytes written (the whole sequence or
 * none) */
int utf8_put(char *buf, int pos, int cap, uint32_t cp);

/* Characters in s[0..len) (len < 0: up to the NUL) */
int utf8_count(const char *s, int len);

/* Byte offset of the n-th character (the end if there are fewer) */
int utf8_offset(const char *s, int n);

/* Start of the character before byte offset pos */
int utf8_prev(const char *s, int pos);

/* The longest prefix of s, in whole characters, under max bytes */
int utf8_fit(const char *s, int max);

/* len, less a cut sequence at the end of s[0..len) */
int utf8_trim(const char *s, int len);

/* A C1 control (0x80-0x9F) read as Windows-1252 does: what pages that
 * name ISO-8859-1 mean by those bytes; other values unchanged */
uint32_t utf8_c1(uint32_t cp);

#endif /* WAP_UTF8_H */
