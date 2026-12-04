/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 03-Jul-2026
 *
 * MicroWAP Browser - URLs and variable references
 *
 * RFC 2396 / RFC 3986 references, the escaping WML and WMLScript use,
 * and WML 1.3: 10.3.1 Variable Substitution.  Every function that writes
 * takes the output's capacity and always ends it with a NUL.
 */
#ifndef WAP_URL_H
#define WAP_URL_H

#include <stdint.h>

/* The charset text sent back is in: the current deck's (WML 1.3: 9.5.1) */
void url_set_charset(uint8_t cs);

/* "%XX" at str as a byte, or -1 */
int url_pct_byte(const char *str);

/* Escape for a URL (WMLScript Libraries: URL.escapeString, WML 1.3:
 * 10.3.1 escape): all but letters, digits and -_.!~*'() as %xx of the
 * text in the outgoing charset (lower-case hex) */
int url_escape(const char *str, char *out, int cap);
/* %XX back to bytes; text that is not UTF-8 is read in the outgoing
 * charset */
int url_unescape(const char *str, char *out, int cap);
/* application/x-www-form-urlencoded (HTML 4: 17.13.4): space as '+',
 * all but letters, digits and -_.~ as %XX */
int url_form_encode(const char *str, char *out, int cap);
/* A URL as it goes on the wire: bytes outside printable ASCII as %XX */
int url_to_uri(const char *str, char *out, int cap);

/* The length of "scheme:" at str, 0 if it has none */
int url_scheme_len(const char *str);
/* ref against base (RFC 3986: 5.2); a local file base joins its directory */
void url_resolve(const char *base, const char *ref, char *out, int cap);
/* RFC 3986: 5.2.4 Remove Dot Segments, on the path at the start of path
 * (up to '?' or '#'), in place */
void url_remove_dots(char *path);
/* The shortest form of ref that resolves to it against base: ref itself
 * from another site, else its path or a "../" form (out holds that) */
const char *url_relative(const char *ref, const char *base, char *out, int cap);

/* Do a and b match in their first len bytes, ASCII case ignored? */
int ascii_case_equal(const char *str_a, const char *str_b, int len);

/* ---- Variables ---- */

typedef const char *(*wml_var_fn)(const char *name);

/* Conversions (WML 1.3: 10.3.1) */
#define CONV_NOESC  0
#define CONV_ESCAPE 1
#define CONV_UNESC  2

/* in with its variable references replaced by their values ("$$" is
 * '$'), each converted as it says or by default_conv; a value cut short
 * keeps whole characters.  The length of out. */
int wml_subst(const char *in, char *out, int cap, int default_conv, wml_var_fn get);

/* Is name a WML variable name ([A-Za-z_][A-Za-z0-9_]*)? */
int wml_var_name_ok(const char *name);

#endif /* WAP_URL_H */
