/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 28-Mar-2026
 *
 * MicroWAP Browser - Phase scratch
 *
 * Buffers that live for one phase only share this union: a fetch, the
 * parse that follows it, the layout of a card and a UI action never
 * overlap.  Anything that must survive a fetch (a pending URL, script
 * arguments) does not belong here.
 */
#ifndef WAP_SCRATCH_H
#define WAP_SCRATCH_H

#include "wap_config.h"

/* The parser's run buffer: a text run (split at MAX_VAR_VALUE) or one
 * attribute value (cut at WML_ATTR_MAX); a start tag flushes the text
 * before its attributes are read, so the two never overlap */
#if MAX_VAR_VALUE > WML_ATTR_MAX
#define WAP_PARSE_BUF MAX_VAR_VALUE
#else
#define WAP_PARSE_BUF WML_ATTR_MAX
#endif

typedef union {
    struct {
        char run[WAP_PARSE_BUF];
    } parse;
    /* a fetch's working state, one at a time: a Set-Cookie being read
     * (net/fetch.c), a WTLS record's keys (net/wtls.c) */
    uint32_t net[50];
    /* a card's layout (ui/layout.c): a text run with its variables, an
     * image's URL; a fetch of the image may reuse it, once that is resolved */
    struct {
        char text[MAX_VAR_VALUE];
        char url[WAP_MAX_URL];
    } layout;
    /* a picker's marks being read (browser/form.c) */
    uint8_t picks[MAX_DIR_ENTRIES];
} wap_scratch_t;

extern wap_scratch_t wap_scratch;

#endif /* WAP_SCRATCH_H */
