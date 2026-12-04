/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 20-Mar-2026
 *
 * MicroWAP Browser - The 5x7 font
 */
#ifndef WAP_FONT_H
#define WAP_FONT_H

#include <stdint.h>
#include "wap_config.h"

/* A character's glyph (five columns, bit 0 the top row), or NULL */
const uint8_t *font_glyph(uint32_t cp);

/* What stands in for a character with no glyph: ASCII characters (tmp,
 * 5 bytes, may hold them), "" for an invisible one, "?" */
const char *font_standin(uint32_t cp, char *tmp);

#endif /* WAP_FONT_H */
