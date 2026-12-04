/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - WMLScript bytecode: loading and verifying
 *
 * WMLScript:
 *  - 9 WMLSCRIPT BINARY FORMAT
 *  - 11 BYTECODE VERIFICATION
 * The code is kept
 * as it arrives (the VM runs it); the constants go to the unit's table,
 * their strings as UTF-8.
 */
#include <string.h>
#include "script/wmls.h"
#include "script/insn.h"
#include "text/charset.h"
#include "text/url.h"
#include "text/utf8.h"

#if FEATURE_WMLS

/* The bytecode being read */
static struct {
    const uint8_t *src;
    int            len, pos;
    int            bad;             /* read past the end */
    uint8_t        given_cs;        /* the charset given outside the unit */
} bc;

static int read_u8(void)
{
    if (bc.pos >= bc.len)
    {
        bc.bad = 1;
        return 0;
    }
    return bc.src[bc.pos++];
}

static uint32_t read_be(int bytes)
{
    uint32_t val = 0;
    for (int idx = 0; idx < bytes; idx++)
        val = val << 8 | (uint32_t)read_u8();
    return val;
}

/* WMLScript: 9.1.2 Multi-byte Integer Format */
static uint32_t read_mb(void)
{
    uint32_t val = 0;
    for (int count = 0; count < 5; count++)
    {
        int byte = read_u8();
        val = val << 7 | (uint32_t)(byte & 0x7F);
        if (!(byte & 0x80))
            return val;
    }
    bc.bad = 1;
    return 0;
}

/* `len` bytes to come: their start, or NULL when the unit ends first */
static const uint8_t *read_bytes(uint32_t len)
{
    if (len > (uint32_t)(bc.len - bc.pos))
    {
        bc.bad = 1;
        return NULL;
    }
    const uint8_t *at = bc.src + bc.pos;
    bc.pos += (int)len;
    return at;
}

/* ---- The unit's arena ---- */

/* Room for `bytes` more at the bottom, below the constant table? */
static int arena_room(const wmls_unit_t *unit, int bytes)
{
    int table = WMLS_CONST_SIZE * unit->consts;
    return unit->used + bytes <= unit->cap - table;
}

/* A constant entry: the table grows down from the arena's end */
static int add_const(wmls_unit_t *unit, uint8_t type, uint32_t bits)
{
    if (unit->consts >= WMLS_MAX_CONSTS || !arena_room(unit, WMLS_CONST_SIZE))
        return -1;
    unit->consts++;
    uint8_t *entry = unit->arena + unit->cap - WMLS_CONST_SIZE * unit->consts;
    entry[0] = type;
    for (int idx = 0; idx < 4; idx++)
        entry[1 + idx] = (uint8_t)(bits >> (8 * idx));
    return 0;
}

/* src[0..len) in charset cs as a NUL-terminated UTF-8 string at the
 * bottom of the arena: its offset, or WMLS_NONE when it does not fit */
static uint16_t add_text(wmls_unit_t *unit, const uint8_t *src, int len, uint8_t cs)
{
    uint16_t start = unit->used;
    for (int pos = 0; pos < len; )
    {
        uint32_t cp;
        pos += cs_dec(cs, (const char *)src + pos, len - pos, &cp);
        char seq[4];
        int seq_len = utf8_put(seq, 0, 4, cp ? cp : '?');
        if (!arena_room(unit, seq_len + 1))
            return WMLS_NONE;
        memcpy(unit->arena + unit->used, seq, (size_t)seq_len);
        unit->used = (uint16_t)(unit->used + seq_len);
    }
    if (!arena_room(unit, 1))
        return WMLS_NONE;
    unit->arena[unit->used++] = '\0';
    return start;
}

/* WMLScript: 9.4 Constant Pool */
static int read_constants(wmls_unit_t *unit)
{
    uint32_t count = read_mb();
    uint8_t cs = cs_by_mib(read_mb());
    if (!cs)
        cs = bc.given_cs;               /* 9.1.3: unknown, the one outside */
    if (count > WMLS_MAX_CONSTS)
        return -1;
    for (uint32_t idx = 0; idx < count && !bc.bad; idx++)
    {
        int type = read_u8();
        uint32_t bits = 0;
        uint8_t kind = WMLS_INTEGER;
        if (type == 0)
            bits = (uint32_t)(int32_t)(int8_t)read_u8();
        else if (type == 1)
            bits = (uint32_t)(int32_t)(int16_t)read_be(2);
        else if (type == 2)
            bits = read_be(4);
        else if (type == 3)
        {
            bits = read_be(4);
            kind = WMLS_FLOAT;
        }
        else if (type >= 4 && type <= 6)
        {
            uint32_t len = type == 5 ? 0 : read_mb();
            const uint8_t *text = read_bytes(len);
            if (bc.bad)
                return -1;
            /* 9.4.1.3.2 UTF-8, 9.4.1.3.3 the pool's character set */
            uint16_t at = add_text(unit, text, (int)len, type == 6 ? cs : CS_UTF8);
            if (at == WMLS_NONE)
                return -1;
            bits = at;
            kind = WMLS_STRING;
        }
        else
        {
            return -1;                  /* a reserved type */
        }
        if (bc.bad || add_const(unit, kind, bits))
            return -1;
    }
    return bc.bad ? -1 : 0;
}

/* Is constant k a string? */
static int is_string_const(const wmls_unit_t *unit, uint32_t k)
{
    return k < unit->consts && wmls_const(unit, k).type == WMLS_STRING;
}

/* WMLScript: 9.5 Pragma Pool */
static int read_pragmas(wmls_unit_t *unit)
{
    uint32_t count = read_mb();
    if (count > WMLS_MAX_PRAGMAS)
        return -1;
    for (uint32_t idx = 0; idx < count && !bc.bad; idx++)
    {
        wmls_pragma_t *pragma = &unit->pragma[unit->pragmas++];
        pragma->type = (uint8_t)read_u8();
        static const uint8_t args_of[] = { 1, 1, 2, 3 };
        if (pragma->type > PRAGMA_UA_PROP_SCHEME)
            return -1;
        for (int arg = 0; arg < args_of[pragma->type]; arg++)
        {
            uint32_t k = read_mb();
            if (!is_string_const(unit, k))
                return -1;
            pragma->arg[arg] = (uint16_t)k;
        }
    }
    return bc.bad ? -1 : 0;
}

/* WMLScript: 9.6 Function Pool */
static int read_functions(wmls_unit_t *unit)
{
    int count = read_u8();
    int names = read_u8();
    if (count > WMLS_MAX_FUNCS || names == 0 || names > count)
        return -1;
    unit->funcs = (uint8_t)count;
    for (int idx = 0; idx < count; idx++)
        unit->func[idx].name = WMLS_NONE;
    for (int idx = 0; idx < names && !bc.bad; idx++)
    {
        int func = read_u8();
        int len = read_u8();
        const uint8_t *name = read_bytes((uint32_t)len);
        if (bc.bad || func >= count)
            return -1;
        uint16_t at = add_text(unit, name, len, CS_UTF8);
        if (at == WMLS_NONE || !wml_var_name_ok(wmls_unit_str(unit, at)))
            return -1;                  /* WMLScript: 6.1.6 Identifiers */
        unit->func[func].name = at;
    }
    for (int idx = 0; idx < count && !bc.bad; idx++)
    {
        wmls_func_t *func = &unit->func[idx];
        func->args = (uint8_t)read_u8();
        int locals = read_u8();
        if (func->args + locals > 255)
            return -1;
        func->vars = (uint8_t)(func->args + locals);
        uint32_t size = read_mb();
        const uint8_t *code = read_bytes(size);
        if (bc.bad || !arena_room(unit, (int)size))
            return -1;
        func->code = unit->used;
        func->size = (uint16_t)size;
        memcpy(unit->arena + unit->used, code, size);
        unit->used = (uint16_t)(unit->used + size);
    }
    return bc.bad ? -1 : 0;
}

int wmls_load(wmls_unit_t *unit, const uint8_t *bytecode, int len)
{
    wmls_unit_bind(unit, unit->arena, unit->cap);
    bc.src = bytecode;
    bc.len = len;
    bc.pos = 0;
    bc.bad = 0;
    bc.given_cs = wmls_take_charset();
    /* WMLScript: 9.3 Bytecode Header: version 1.0 or 1.1 (major - 1 in
     * the high nibble), and the size of all that follows */
    int version = read_u8();
    if (version > 0x01)
        return -1;
    uint32_t size = read_mb();
    if (bc.bad || size != (uint32_t)(bc.len - bc.pos))
        return -1;
    if (read_constants(unit) || read_pragmas(unit) || read_functions(unit))
        return -1;
    if (bc.pos != bc.len)
        return -1;                      /* bytes after the last function */
    return wmls_verify(unit);
}

/* ---- WMLScript: 11.2 Runtime Validity Checks ---- */

/* Does an instruction start at `target` of the function's code? */
static int starts_insn(const uint8_t *code, int size, int target)
{
    int pos = 0;
    wmls_insn_t insn;
    while (pos < target)
    {
        int len = wmls_decode(code + pos, size - pos, &insn);
        if (!len)
            return 0;
        pos += len;
    }
    return pos == target;
}

/* The instruction at pos of function func refers to what exists */
static int insn_ok(const wmls_unit_t *unit, const wmls_func_t *func,
                   const wmls_insn_t *insn, int pos)
{
    const uint8_t *code = unit->arena + func->code;
    switch (insn->op)
    {
    case OP_JUMP_FW:
    case OP_JUMP_FW_W:
    case OP_TJUMP_FW:
    case OP_TJUMP_FW_W:
        return starts_insn(code, func->size, pos + insn->len + insn->arg) ||
               pos + insn->len + insn->arg == func->size;
    case OP_JUMP_BW:
    case OP_JUMP_BW_W:
    case OP_TJUMP_BW:
    case OP_TJUMP_BW_W:
        return insn->arg <= pos && starts_insn(code, func->size, pos - insn->arg);
    case OP_CALL:
        return insn->arg < unit->funcs;
    case OP_CALL_LIB:
    case OP_CALL_LIB_W:
        return wmls_lib_argc(insn->arg2, insn->arg) >= 0;
    case OP_CALL_URL:
    case OP_CALL_URL_W:
        return is_string_const(unit, insn->arg) && is_string_const(unit, insn->arg2) &&
               wml_var_name_ok(wmls_const(unit, insn->arg2).as.string);
    case OP_LOAD_VAR:
    case OP_STORE_VAR:
    case OP_INCR_VAR:
    case OP_DECR_VAR:
    case OP_ADD_ASG:
    case OP_SUB_ASG:
        return insn->arg < func->vars;
    case OP_LOAD_CONST:
    case OP_LOAD_CONST_W:
        return insn->arg < unit->consts;
    default:
        return 1;
    }
}

int wmls_verify(const wmls_unit_t *unit)
{
    for (int idx = 0; idx < unit->funcs; idx++)
    {
        const wmls_func_t *func = &unit->func[idx];
        const uint8_t *code = unit->arena + func->code;
        for (int pos = 0; pos < func->size; )
        {
            wmls_insn_t insn;
            int len = wmls_decode(code + pos, func->size - pos, &insn);
            if (!len || !insn_ok(unit, func, &insn, pos))
                return -1;
            pos += len;
        }
    }
    return 0;
}

#endif /* FEATURE_WMLS */
