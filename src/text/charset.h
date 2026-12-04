/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Oct-2026
 *
 * MicroWAP Browser - Character encodings
 *
 * WML 1.3: 6.1 Reference Processing Model
 *
 * Every character of an encoding the browser recognises maps to Unicode,
 * and is kept as UTF-8.  A deck's encoding comes from, in order: a
 * byte-order mark, the Content-Type's charset, the XML declaration, else
 * a look at its bytes.  Recognised: UTF-8, UTF-16, UCS-4, US-ASCII,
 * ISO-8859-1 / Windows-1252 (one: C1 bytes read as 1252), and with
 * FEATURE_CHARSETS ISO-8859-2..16, Windows-1250..1258, KOI8-R/U.
 * Shift_JIS, EUC-JP, ISO-2022-JP, GB18030, Big5 and EUC-KR are split into
 * characters shown as '?': the font has no CJK glyphs.
 */
#ifndef WAP_CHARSET_H
#define WAP_CHARSET_H

#include <stdint.h>
#include "wap_config.h"
#include "text/charset_data.h"     /* the CS_* ids */

#define CS_MIB_UTF8 106            /* what the browser asks for and sends */

/* The id of an IANA name or alias (case and punctuation ignored), of a
 * MIBenum, of a Content-Type's charset parameter; CS_NONE if none */
uint8_t cs_by_name(const char *name, int len);
uint8_t cs_by_mib(uint32_t mib);
uint8_t cs_from_content_type(const char *ct);

/* The preferred MIME name (out: 16 bytes; CS_NONE: "utf-8"); its length */
int cs_name(uint8_t cs, char *out);
/* The MIBenum sent for it (CS_NONE: UTF-8's) */
uint16_t cs_mib(uint8_t cs);

/* Make a deck readable byte by byte: a byte-order mark goes, UTF-16 and
 * UCS-4 (from a BOM, the first bytes of an XML declaration, or cs) and
 * ISO-2022-JP become UTF-8 in place.  Returns the charset to read the
 * rest with: cs, CS_UTF8 after a conversion, CS_NONE when none is known. */
uint8_t cs_prepare(uint8_t *buf, int *len, uint8_t cs);

/* The charset an XML declaration names at the start of s, or CS_NONE */
uint8_t cs_declared(const char *s, int len);

/* The character at s (len > 0 bytes) of text in cs into *cp; returns its
 * bytes.  CS_NONE / CS_UTF8 read UTF-8 (an invalid byte as ISO-8859-1);
 * C1 controls are read as Windows-1252; a CJK character is '?'; a byte
 * a code page leaves undefined is 0. */
int cs_dec(uint8_t cs, const char *s, int len, uint32_t *cp);

/* The charset of a deck that names none, from its bytes (an error case
 * that WML 1.3: 6.1 leaves to the user agent): UTF-8 (CS_NONE) if it mostly
 * is; else the host's default (cs_set_default); else Windows-1251 or
 * KOI8-R when high bytes fill whole words, ISO-8859-1 otherwise. */
uint8_t cs_undeclared(const char *s, int len);
/* The host's charset for decks that name none (NULL, "": guess): 0, or
 * -1 for a name not known (the default kept) */
int cs_set_default(const char *name);

/* cp in charset cs into out (4 bytes); the length, 0 if cs can't hold it.
 * CS_NONE, UTF-16 and UCS-4 give UTF-8 (what is sent back). */
int cs_enc(uint8_t cs, uint32_t cp, char *out);

#endif /* WAP_CHARSET_H */
