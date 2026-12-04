/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - The WMLScript interpreter (WMLScript: 10, 12)
 */
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "script/wmls.h"
#include "script/insn.h"
#include "script/lib.h"

#if FEATURE_WMLS

static uint8_t float_on = WMLS_FLOAT_SUPPORTED;
static const char *referer;

void wmls_set_float(int supported)
{
    float_on = supported && WMLS_FLOAT_SUPPORTED;
}

int wmls_float(void)
{
    return float_on;
}

void wmls_set_referer(const char *url)
{
    referer = url;
}

/* WMLScript: 7.1.7 Character Set Resolution: the charset given outside
 * the next unit (one compile or load) */
static uint8_t outside_charset;

void wmls_set_charset(uint8_t cs)
{
    outside_charset = cs;
}

uint8_t wmls_take_charset(void)
{
    uint8_t cs = outside_charset;
    outside_charset = 0;
    return cs;
}

/* ---- Values ---- */

wmls_val_t wmls_int(int32_t num)
{
    wmls_val_t val;
    val.type = WMLS_INTEGER;
    val.as.integer = num;
    return val;
}

wmls_val_t wmls_bool(int flag)
{
    wmls_val_t val;
    val.type = WMLS_BOOLEAN;
    val.as.integer = flag != 0;
    return val;
}

wmls_val_t wmls_invalid(void)
{
    wmls_val_t val;
    val.type = WMLS_INVALID;
    val.as.integer = 0;
    return val;
}

wmls_val_t wmls_str(const char *str)
{
    wmls_val_t val;
    val.type = WMLS_STRING;
    val.as.string = str;
    return val;
}

/* WMLScript: 6.2.7.2 Floating-point Size: a result that is not a finite
 * float is invalid, an underflow is 0.0 */
wmls_val_t wmls_real(double num)
{
    if (!float_on || isnan(num) || fabs(num) > FLT_MAX)
        return wmls_invalid();
    wmls_val_t val;
    val.type = WMLS_FLOAT;
    val.as.real = fabs(num) < FLT_MIN ? 0.0f : (float)num;
    return val;
}

/* An integer result: invalid outside 32 bits (12.4.1.2 Integer Overflow) */
static wmls_val_t int_result(int64_t num)
{
    if (num < INT32_MIN || num > INT32_MAX)
        return wmls_invalid();
    return wmls_int((int32_t)num);
}

/* ---- WMLScript: 7.4 Numeric String Grammar ---- */

static int is_str_space(char ch)
{
    return ch == '\t' || ch == '\v' || ch == '\f' || ch == ' ' ||
           ch == '\n' || ch == '\r';
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static const char *skip_digits(const char *at)
{
    while (is_digit(*at))
        at++;
    return at;
}

/* str as a number: 1 for a decimal integer literal (*num), 2 for a
 * floating-point one (*real; also an integer too big for 32 bits), 0 for
 * neither (and for a float outside the float range) */
int wmls_parse_number(const char *str, int32_t *num, double *real)
{
    const char *at = str;
    while (is_str_space(*at))
        at++;
    const char *start = at;
    if (*at == '+' || *at == '-')
        at++;
    const char *digits = at;
    at = skip_digits(at);
    int int_digits = at != digits;
    int fraction = 0;
    if (*at == '.')
    {
        const char *frac = ++at;
        at = skip_digits(at);
        fraction = 1;
        if (!int_digits && at == frac)
            return 0;               /* "." alone */
    }
    else if (!int_digits)
    {
        return 0;
    }
    int exponent = 0;
    if (*at == 'e' || *at == 'E')
    {
        at++;
        if (*at == '+' || *at == '-')
            at++;
        const char *exp_digits = at;
        at = skip_digits(at);
        if (at == exp_digits)
            return 0;
        exponent = 1;
    }
    const char *end = at;
    while (is_str_space(*at))
        at++;
    if (*at)
        return 0;
    double val = strtod(start, NULL);
    (void)end;
    if (!fraction && !exponent && val >= INT32_MIN && val <= INT32_MAX)
    {
        *num = (int32_t)strtol(start, NULL, 10);
        return 1;
    }
    if (isnan(val) || fabs(val) > FLT_MAX)
        return 0;
    *real = val;
    return 2;
}

/* ---- WMLScript: 6.8 Automatic Data Type Conversion Rules ---- */

/* As a boolean: 0, 1, or -1 for invalid */
int wmls_to_bool(const wmls_val_t *val)
{
    switch (val->type)
    {
    case WMLS_INTEGER:
    case WMLS_BOOLEAN:
        return val->as.integer != 0;
    case WMLS_FLOAT:
        return val->as.real != 0.0f;
    case WMLS_STRING:
        return val->as.string[0] != '\0';
    default:
        return -1;
    }
}

/* As an integer into *num: 1 when the conversion is legal */
int wmls_to_int(const wmls_val_t *val, int32_t *num)
{
    double real;
    switch (val->type)
    {
    case WMLS_INTEGER:
    case WMLS_BOOLEAN:
        *num = val->as.integer;
        return 1;
    case WMLS_STRING:
        return wmls_parse_number(val->as.string, num, &real) == 1;
    default:
        return 0;                   /* a float is not an integer (6.8.3) */
    }
}

/* As a float into *real: 1 when the conversion is legal */
int wmls_to_real(const wmls_val_t *val, double *real)
{
    int32_t num;
    if (!float_on)
        return 0;
    switch (val->type)
    {
    case WMLS_INTEGER:
    case WMLS_BOOLEAN:
        *real = val->as.integer;
        return 1;
    case WMLS_FLOAT:
        *real = val->as.real;
        return 1;
    case WMLS_STRING:
    {
        int kind = wmls_parse_number(val->as.string, &num, real);
        if (kind == 1)
            *real = num;
        return kind != 0;
    }
    default:
        return 0;
    }
}

/* A float as the shortest %g form that reads back as the same value
 * (6.8.2: the string must equal the float: 16777216.0 is "16777216") */
WAP_NOINLINE
static void float_text(float real, char *buf)
{
    for (int digits = 6; digits <= 9; digits++)
    {
        snprintf(buf, 32, "%.*g", digits, (double)real);
        if ((float)strtod(buf, NULL) == real)
            return;
    }
}

const char *wmls_to_text(const wmls_val_t *val, char *buf)
{
    switch (val->type)
    {
    case WMLS_STRING:
        return val->as.string;
    case WMLS_INTEGER:
        snprintf(buf, 32, "%ld", (long)val->as.integer);
        return buf;
    case WMLS_FLOAT:
        float_text(val->as.real, buf);
        return buf;
    case WMLS_BOOLEAN:
        return val->as.integer ? "true" : "false";
    default:
        return "";
    }
}

/* As a string (NULL: invalid, or the pool is full); numbers are made in
 * the pool */
const char *wmls_to_str(wmls_vm_t *vm, const wmls_val_t *val)
{
    if (val->type == WMLS_INVALID)
        return NULL;
    if (val->type == WMLS_STRING)
        return val->as.string;
    char buf[32];
    const char *text = wmls_to_text(val, buf);
    return wmls_new_string(vm, text, (int)strlen(text));
}

/* ---- Strings the script makes ---- */

const char *wmls_new_string(wmls_vm_t *vm, const char *str, int len)
{
    /* the same string again is the one already there */
    for (int at = 0; at < vm->rt_used; )
    {
        const char *have = vm->rt + at;
        int have_len = (int)strlen(have);
        if (have_len == len && !memcmp(have, str, (size_t)len))
            return have;
        at += have_len + 1;
    }
    if (vm->rt_used + len + 1 > WMLS_RT_POOL)
    {
        vm->error = WMLS_E_MEMORY;      /* 12.3.3.2 Out of Memory */
        return NULL;
    }
    char *dst = vm->rt + vm->rt_used;
    memmove(dst, str, (size_t)len);     /* str may be the pool's top */
    dst[len] = '\0';
    vm->rt_used = (uint16_t)(vm->rt_used + len + 1);
    return dst;
}

/* a then b, as one new string */
static wmls_val_t concat(wmls_vm_t *vm, const char *str_a, const char *str_b)
{
    int len_a = (int)strlen(str_a), len_b = (int)strlen(str_b);
    if (vm->rt_used + len_a + len_b + 1 > WMLS_RT_POOL)
    {
        vm->error = WMLS_E_MEMORY;
        return wmls_invalid();
    }
    /* joined at the pool's top, then stored (or found) there */
    char *top = vm->rt + vm->rt_used;
    memmove(top, str_a, (size_t)len_a);
    memmove(top + len_a, str_b, (size_t)len_b);
    const char *joined = wmls_new_string(vm, top, len_a + len_b);
    if (!joined)
        return wmls_invalid();
    return wmls_str(joined);
}

/* ---- WMLScript: 6.9 Operator Data Type Conversion Rules ---- */

/* Unary arithmetic (rule 5): an integer operation if the operand is an
 * integer or can be one, else a floating-point one */
static wmls_val_t unary(int op, const wmls_val_t *val)
{
    int32_t num;
    double real;
    if (wmls_to_int(val, &num))
    {
        int64_t wide = num;
        if (op == OP_UMINUS)
            return int_result(-wide);
        if (op == OP_INCR)
            return int_result(wide + 1);
        return int_result(wide - 1);
    }
    if (val->type != WMLS_FLOAT && val->type != WMLS_STRING)
        return wmls_invalid();
    if (!wmls_to_real(val, &real))
        return wmls_invalid();
    float num_f = (float)real;
    if (op == OP_UMINUS)
        return wmls_real(-num_f);
    if (op == OP_INCR)
        return wmls_real(num_f + 1.0f);
    return wmls_real(num_f - 1.0f);
}

/* Integer operations: bitwise, shifts, div, % (integers only) */
static wmls_val_t int_binary(int op, int32_t left, int32_t right)
{
    int64_t wide = left;
    switch (op)
    {
    case OP_B_AND:
        return wmls_int(left & right);
    case OP_B_OR:
        return wmls_int(left | right);
    case OP_B_XOR:
        return wmls_int(left ^ right);
    case OP_B_LSHIFT:
        return wmls_int((int32_t)((uint32_t)left << (right & 31)));
    case OP_B_RSSHIFT:
        return wmls_int(left >> (right & 31));
    case OP_B_RSZSHIFT:
        return wmls_int((int32_t)((uint32_t)left >> (right & 31)));
    case OP_IDIV:
        if (right == 0)
            return wmls_invalid();
        return int_result(wide / right);
    default:                            /* OP_REM */
        if (right == 0)
            return wmls_invalid();
        return int_result(wide % right);
    }
}

/* -1, 0, 1 as a comparison's result */
static wmls_val_t compare(int op, int order)
{
    switch (op)
    {
    case OP_EQ:
        return wmls_bool(order == 0);
    case OP_NE:
        return wmls_bool(order != 0);
    case OP_LT:
        return wmls_bool(order < 0);
    case OP_LE:
        return wmls_bool(order <= 0);
    case OP_GT:
        return wmls_bool(order > 0);
    default:                            /* OP_GE */
        return wmls_bool(order >= 0);
    }
}

static int is_compare(int op)
{
    return op >= OP_EQ && op <= OP_NE;
}

static int order_of(double left, double right)
{
    if (left < right)
        return -1;
    return left > right;
}

/* Arithmetic and comparisons on numbers (rules 6, 7): floating-point if
 * either is a float, else integer if both can be, else floating-point */
static wmls_val_t numeric(int op, const wmls_val_t *left, const wmls_val_t *right)
{
    int32_t num_l, num_r;
    double real_l, real_r;
    int either_float = left->type == WMLS_FLOAT || right->type == WMLS_FLOAT;
    if (!either_float && op != OP_DIV && wmls_to_int(left, &num_l) &&
        wmls_to_int(right, &num_r))
    {
        int64_t wide_l = num_l, wide_r = num_r;
        if (is_compare(op))
            return compare(op, order_of((double)wide_l, (double)wide_r));
        if (op == OP_ADD)
            return int_result(wide_l + wide_r);
        if (op == OP_SUB)
            return int_result(wide_l - wide_r);
        return int_result(wide_l * wide_r);         /* OP_MUL */
    }
    if (!wmls_to_real(left, &real_l) || !wmls_to_real(right, &real_r))
        return wmls_invalid();
    /* single precision (WMLScript: 6.2.7): the operands are floats first */
    float num_l_f = (float)real_l, num_r_f = (float)real_r;
    if (is_compare(op))
        return compare(op, order_of(num_l_f, num_r_f));
    switch (op)
    {
    case OP_ADD:
        return wmls_real(num_l_f + num_r_f);
    case OP_SUB:
        return wmls_real(num_l_f - num_r_f);
    case OP_MUL:
        return wmls_real(num_l_f * num_r_f);
    default:                            /* OP_DIV */
        if (num_r_f == 0)
            return wmls_invalid();
        return wmls_real(num_l_f / num_r_f);
    }
}

/* A binary operator on two values (WMLScript: 6.9, 6.10) */
wmls_val_t wmls_binary(wmls_vm_t *vm, int op, const wmls_val_t *left,
                       const wmls_val_t *right)
{
    if (left->type == WMLS_INVALID || right->type == WMLS_INVALID)
        return wmls_invalid();
    int strings = left->type == WMLS_STRING || right->type == WMLS_STRING;
    if (strings && (op == OP_ADD || is_compare(op)))
    {
        const char *str_l = wmls_to_str(vm, left);
        const char *str_r = wmls_to_str(vm, right);
        if (!str_l || !str_r)
            return wmls_invalid();
        if (op == OP_ADD)
            return concat(vm, str_l, str_r);
        int order = strcmp(str_l, str_r);
        return compare(op, (order > 0) - (order < 0));
    }
    if (op >= OP_IDIV && op <= OP_B_RSZSHIFT && op != OP_B_NOT)
    {
        int32_t num_l, num_r;
        if (!wmls_to_int(left, &num_l) || !wmls_to_int(right, &num_r))
            return wmls_invalid();
        return int_binary(op, num_l, num_r);
    }
    return numeric(op, left, right);
}

/* ---- Units ---- */

void wmls_unit_bind(wmls_unit_t *unit, uint8_t *arena, int cap)
{
    memset(unit, 0, sizeof(*unit));
    unit->arena = arena;
    unit->cap = (uint16_t)cap;
}

const char *wmls_unit_str(const wmls_unit_t *unit, uint16_t at)
{
    return (const char *)unit->arena + at;
}

wmls_val_t wmls_const(const wmls_unit_t *unit, unsigned k)
{
    const uint8_t *entry = unit->arena + unit->cap - WMLS_CONST_SIZE * (k + 1);
    uint32_t bits = (uint32_t)entry[1] | (uint32_t)entry[2] << 8 |
                    (uint32_t)entry[3] << 16 | (uint32_t)entry[4] << 24;
    wmls_val_t val;
    val.type = entry[0];
    if (val.type == WMLS_FLOAT && !float_on)
        return wmls_invalid();          /* WMLScript: 13 SUPPORT FOR INTEGER ONLY DEVICES */
    if (val.type == WMLS_STRING)
        val.as.string = wmls_unit_str(unit, (uint16_t)bits);
    else if (val.type == WMLS_FLOAT)
        memcpy(&val.as.real, &bits, 4);
    else
        val.as.integer = (int32_t)bits;
    return val;
}

int wmls_find_func(const wmls_unit_t *unit, const char *name)
{
    for (int idx = 0; idx < unit->funcs; idx++)
    {
        uint16_t at = unit->func[idx].name;
        if (at != WMLS_NONE && !strcmp(wmls_unit_str(unit, at), name))
            return idx;
    }
    return -1;
}

/* ---- Decoding (WMLScript: 10.5) ---- */

/* Operand layout of the long forms 0x01..OP_DEBUG */
enum { ARG_NONE, ARG_U8, ARG_U16, ARG_U8_U8, ARG_U8_U16, ARG_URL, ARG_URL_W };
static const uint8_t operands[] = {
    /* JUMP_FW .. TJUMP_BW_W */
    ARG_U8, ARG_U16, ARG_U8, ARG_U16, ARG_U8, ARG_U16, ARG_U8, ARG_U16,
    /* CALL, CALL_LIB, CALL_LIB_W, CALL_URL, CALL_URL_W */
    ARG_U8, ARG_U8_U8, ARG_U8_U16, ARG_URL, ARG_URL_W,
    /* LOAD_VAR, STORE_VAR, INCR_VAR, DECR_VAR, LOAD_CONST, LOAD_CONST_W */
    ARG_U8, ARG_U8, ARG_U8, ARG_U8, ARG_U8, ARG_U16,
    /* CONST_0 .. CONST_FALSE, INCR, DECR */
    ARG_NONE, ARG_NONE, ARG_NONE, ARG_NONE, ARG_NONE, ARG_NONE, ARG_NONE,
    ARG_NONE, ARG_NONE,
    /* ADD_ASG, SUB_ASG */
    ARG_U8, ARG_U8,
};

/* Bytes of each operand layout after the opcode */
static const uint8_t operand_len[] = { 0, 1, 2, 2, 3, 3, 5 };

static uint16_t be16(const uint8_t *at)
{
    return (uint16_t)(at[0] << 8 | at[1]);
}

/* A short form: its long opcode and operand */
static int decode_short(uint8_t byte, wmls_insn_t *insn)
{
    static const uint8_t long_op[] = { OP_JUMP_FW, OP_JUMP_BW, OP_TJUMP_FW, OP_LOAD_VAR };
    if (byte >= 0x80)
    {
        insn->op = long_op[(byte >> 5) - 4];
        insn->arg = byte & 0x1F;
        return 1;
    }
    if (byte < OP_STORE_VAR_S || byte >= 0x78)
        return 0;
    if (byte < OP_CALL_S)
    {
        insn->op = byte < OP_LOAD_CONST_S ? OP_STORE_VAR : OP_LOAD_CONST;
        insn->arg = byte & 0x0F;
        return 1;
    }
    static const uint8_t call_op[] = { OP_CALL, OP_CALL_LIB, OP_INCR_VAR };
    insn->op = call_op[(byte - OP_CALL_S) >> 3];
    insn->arg = byte & 0x07;
    return 1;
}

int wmls_decode(const uint8_t *code, int left, wmls_insn_t *insn)
{
    uint8_t byte = code[0];
    memset(insn, 0, sizeof(*insn));
    int layout = ARG_NONE;
    if (byte >= OP_STORE_VAR_S)
    {
        if (!decode_short(byte, insn))
            return 0;
        if (byte >= OP_CALL_LIB_S && byte < OP_INCR_VAR_S)
            layout = ARG_U8;                    /* CALL_LIB_S lindex */
    }
    else
    {
        if (byte == 0 || byte > OP_DEBUG)
            return 0;
        insn->op = byte;
        if (byte <= OP_SUB_ASG)
            layout = operands[byte - 1];
    }
    int len = 1 + operand_len[layout];
    if (len > left)
        return 0;
    const uint8_t *arg = code + 1;
    switch (layout)
    {
    case ARG_U8:
        if (insn->op == OP_CALL_LIB)
            insn->arg2 = arg[0];                /* CALL_LIB_S: the library */
        else
            insn->arg = arg[0];
        break;
    case ARG_U16:
        insn->arg = be16(arg);
        break;
    case ARG_U8_U8:
        insn->arg = arg[0];
        insn->arg2 = arg[1];
        break;
    case ARG_U8_U16:
        insn->arg = arg[0];
        insn->arg2 = be16(arg + 1);
        break;
    case ARG_URL:
        insn->arg = arg[0];
        insn->arg2 = arg[1];
        insn->argc = arg[2];
        break;
    case ARG_URL_W:
        insn->arg = be16(arg);
        insn->arg2 = be16(arg + 2);
        insn->argc = arg[4];
        break;
    }
    insn->len = (uint8_t)len;
    return len;
}

/* ---- The interpreter ---- */

static int fail(wmls_vm_t *vm, int error)
{
    if (!vm->error)
        vm->error = (uint8_t)error;
    return error;
}

static int push(wmls_vm_t *vm, wmls_val_t val)
{
    if (vm->sp >= WMLS_MAX_STACK)
        return fail(vm, WMLS_E_STACK);
    vm->stack[vm->sp++] = val;
    return 0;
}

/* The top value off the stack (invalid on underflow, which the
 * verifier's stack check makes impossible for valid code) */
static wmls_val_t pop(wmls_vm_t *vm)
{
    wmls_frame_t *frame = &vm->frame[vm->frames - 1];
    if (vm->sp <= frame->stack)
    {
        fail(vm, WMLS_E_UNDERFLOW);
        return wmls_invalid();
    }
    return vm->stack[--vm->sp];
}

/* Enter function idx with its arguments on the stack (argc of them) */
static int enter(wmls_vm_t *vm, int idx, int argc)
{
    const wmls_func_t *func = &vm->unit->func[idx];
    if (vm->frames >= WMLS_MAX_FRAMES || vm->vars_used + func->vars > WMLS_VAR_POOL)
        return fail(vm, WMLS_E_STACK);
    if (vm->sp < argc)
        return fail(vm, WMLS_E_UNDERFLOW);
    wmls_frame_t *frame = &vm->frame[vm->frames++];
    frame->func = (uint8_t)idx;
    frame->vars = vm->vars_used;
    frame->pc = 0;
    vm->sp = (uint8_t)(vm->sp - argc);
    frame->stack = vm->sp;
    wmls_val_t *vars = vm->vars + vm->vars_used;
    vm->vars_used = (uint8_t)(vm->vars_used + func->vars);
    /* the arguments, the rest the empty string (WMLScript: 6.4.2.1) */
    for (int var = 0; var < func->vars; var++)
    {
        if (var < argc && var < func->args)
            vars[var] = vm->stack[vm->sp + var];
        else
            vars[var] = wmls_str("");
    }
    return 0;
}

/* Leave the running function with its return value */
static void leave(wmls_vm_t *vm, wmls_val_t result)
{
    wmls_frame_t *frame = &vm->frame[--vm->frames];
    vm->vars_used = frame->vars;
    vm->sp = frame->stack;
    if (vm->frames == 0)
        vm->result = result;
    else
        push(vm, result);
}

/* An external function (WMLScript: 6.4.2.2): CALL_URL */
WAP_NOINLINE
static int call_url(wmls_vm_t *vm, const wmls_insn_t *insn)
{
    wmls_val_t url = wmls_const(vm->unit, insn->arg);
    wmls_val_t name = wmls_const(vm->unit, insn->arg2);
    if (vm->sp - vm->frame[vm->frames - 1].stack < insn->argc)
        return fail(vm, WMLS_E_UNDERFLOW);
    wmls_val_t *args = vm->stack + vm->sp - insn->argc;
    wmls_val_t result;
    int error = wmls_host_call(url.as.string, vm->url, name.as.string, args, insn->argc,
                               &result);
    if (error)
        return fail(vm, error);
    vm->sp = (uint8_t)(vm->sp - insn->argc);
    /* the result's string lives in the callee's memory: copy it here */
    if (result.type == WMLS_STRING)
    {
        const char *copy = wmls_new_string(vm, result.as.string, (int)strlen(result.as.string));
        if (!copy)
            return vm->error;
        result.as.string = copy;
    }
    return push(vm, result);
}

/* A library function: its arguments off the stack, its result on */
static int call_lib(wmls_vm_t *vm, unsigned lib, unsigned func)
{
    int argc = wmls_lib_argc(lib, func);
    if (argc < 0)
        return fail(vm, WMLS_E_VERIFY);
    if (vm->sp - vm->frame[vm->frames - 1].stack < argc)
        return fail(vm, WMLS_E_UNDERFLOW);
    vm->sp = (uint8_t)(vm->sp - argc);
    wmls_val_t result = wmls_lib_call(vm, lib, func, vm->stack + vm->sp);
    if (vm->error)
        return vm->error;
    return push(vm, result);
}

/* Jump by an instruction's offset from where it starts (pc) */
static uint16_t jump_target(const wmls_insn_t *insn, uint16_t pc)
{
    int forward = insn->op == OP_JUMP_FW || insn->op == OP_JUMP_FW_W ||
                  insn->op == OP_TJUMP_FW || insn->op == OP_TJUMP_FW_W;
    if (forward)
        return (uint16_t)(pc + insn->len + insn->arg);
    return (uint16_t)(pc - insn->arg);
}

static int is_jump(int op)
{
    return op >= OP_JUMP_FW && op <= OP_TJUMP_BW_W;
}

static int is_tjump(int op)
{
    return op >= OP_TJUMP_FW && op <= OP_TJUMP_BW_W;
}

/* SCAND / SCOR (WMLScript: 10.5.8): the converted value, and false when
 * the second operand is not to be evaluated */
static int short_circuit(wmls_vm_t *vm, int op)
{
    wmls_val_t val = pop(vm);
    int flag = wmls_to_bool(&val);
    wmls_val_t conv = flag < 0 ? wmls_invalid() : wmls_bool(flag);
    if (op == OP_SCOR && flag == 0)
        return push(vm, wmls_bool(1));      /* evaluate the second */
    int skip = op == OP_SCAND ? flag != 1 : 1;
    if (push(vm, conv))
        return vm->error;
    if (skip)
        return push(vm, wmls_bool(0));
    return 0;
}

/* One instruction of the running function; returns an error or 0 */
static int step(wmls_vm_t *vm)
{
    wmls_frame_t *frame = &vm->frame[vm->frames - 1];
    const wmls_func_t *func = &vm->unit->func[frame->func];
    const uint8_t *code = vm->unit->arena + func->code;
    if (frame->pc >= func->size)
    {
        leave(vm, wmls_str(""));        /* off the end: return "" */
        return 0;
    }
    wmls_insn_t insn;
    if (!wmls_decode(code + frame->pc, func->size - frame->pc, &insn))
        return fail(vm, WMLS_E_VERIFY);
    uint16_t pc = frame->pc;
    frame->pc = (uint16_t)(pc + insn.len);
    wmls_val_t *vars = vm->vars + frame->vars;
    wmls_val_t val, right;              /* val: the one value the step pushes */
    int32_t num;
    int flag;
    if (is_jump(insn.op))
    {
        if (is_tjump(insn.op))
        {
            val = pop(vm);
            if (wmls_to_bool(&val) == 1)
                return vm->error;
        }
        frame->pc = jump_target(&insn, pc);
        return vm->error;
    }
    switch (insn.op)
    {
    case OP_CALL:
        return enter(vm, insn.arg, vm->unit->func[insn.arg].args);
    case OP_CALL_LIB:
    case OP_CALL_LIB_W:
        return call_lib(vm, insn.arg2, insn.arg);
    case OP_CALL_URL:
    case OP_CALL_URL_W:
        return call_url(vm, &insn);
    case OP_LOAD_VAR:
        val = vars[insn.arg];
        break;
    case OP_STORE_VAR:
        vars[insn.arg] = pop(vm);
        return vm->error;
    case OP_INCR_VAR:
    case OP_DECR_VAR:
        vars[insn.arg] = unary(insn.op == OP_INCR_VAR ? OP_INCR : OP_DECR, &vars[insn.arg]);
        return 0;
    case OP_ADD_ASG:
    case OP_SUB_ASG:
        right = pop(vm);
        vars[insn.arg] = wmls_binary(vm, insn.op == OP_ADD_ASG ? OP_ADD : OP_SUB,
                                     &vars[insn.arg], &right);
        return vm->error;
    case OP_LOAD_CONST:
    case OP_LOAD_CONST_W:
        val = wmls_const(vm->unit, insn.arg);
        break;
    case OP_CONST_0:
    case OP_CONST_1:
        val = wmls_int(insn.op - OP_CONST_0);
        break;
    case OP_CONST_M1:
        val = wmls_int(-1);
        break;
    case OP_CONST_ES:
        val = wmls_str("");
        break;
    case OP_CONST_INVALID:
        val = wmls_invalid();
        break;
    case OP_CONST_TRUE:
    case OP_CONST_FALSE:
        val = wmls_bool(insn.op == OP_CONST_TRUE);
        break;
    case OP_INCR:
    case OP_DECR:
    case OP_UMINUS:
        val = pop(vm);
        val = unary(insn.op, &val);
        break;
    case OP_B_NOT:
        val = pop(vm);
        val = wmls_to_int(&val, &num) ? wmls_int(~num) : wmls_invalid();
        break;
    case OP_NOT:
    case OP_TOBOOL:
        val = pop(vm);
        flag = wmls_to_bool(&val);
        if (flag < 0)
            val = wmls_invalid();
        else
            val = wmls_bool(insn.op == OP_NOT ? !flag : flag);
        break;
    case OP_SCAND:
    case OP_SCOR:
        return short_circuit(vm, insn.op);
    case OP_POP:
        pop(vm);
        return vm->error;
    case OP_TYPEOF:
        val = pop(vm);
        val = wmls_int(val.type);
        break;
    case OP_ISVALID:
        val = pop(vm);
        val = wmls_bool(val.type != WMLS_INVALID);
        break;
    case OP_RETURN:
        val = pop(vm);
        leave(vm, val);
        return vm->error;
    case OP_RETURN_ES:
        leave(vm, wmls_str(""));
        return 0;
    case OP_DEBUG:
        return 0;
    default:                            /* the binary operators */
        right = pop(vm);
        val = pop(vm);
        val = wmls_binary(vm, insn.op, &val, &right);
        break;
    }
    return push(vm, val);
}

/* WMLScript: 6.7.2 Access Control: may the referer call into the unit? */
static int access_allowed(const wmls_vm_t *vm)
{
    const wmls_unit_t *unit = vm->unit;
    const char *domain = NULL, *path = NULL;
    for (int idx = 0; idx < unit->pragmas; idx++)
    {
        const wmls_pragma_t *pragma = &unit->pragma[idx];
        if (pragma->type == PRAGMA_ACCESS_DOMAIN)
            domain = wmls_const(unit, pragma->arg[0]).as.string;
        else if (pragma->type == PRAGMA_ACCESS_PATH)
            path = wmls_const(unit, pragma->arg[0]).as.string;
    }
    if (!domain && !path)
        return 1;                       /* no pragma: open to all */
    return wmls_access_ok(vm->url, domain, path, vm->referer);
}

/* Run from the entry already entered until the outermost function returns */
static int run(wmls_vm_t *vm)
{
    while (vm->frames > 0)
    {
        if (++vm->steps > WMLS_MAX_STEPS || ((vm->steps & 255) == 0 && wmls_host_tick()))
            return fail(vm, WMLS_E_STOPPED);
        if (step(vm))
            break;
    }
    return vm->error;
}

/* The run's end: the result, or the fatal error's description */
static int finish(wmls_vm_t *vm, int error)
{
    if (error == WMLS_E_EXIT)
        return 0;                       /* Lang.exit(): its value is the result */
    if (error == WMLS_E_ABORT)
        return error;                   /* Lang.abort(): its description */
    if (error)
        vm->result = wmls_invalid();
    return error;
}

/* A run's start: the VM cleared, for unit */
WAP_NOINLINE
static void begin(wmls_vm_t *vm, const wmls_unit_t *unit, const char *url)
{
    memset(vm, 0, offsetof(wmls_vm_t, rt));
    vm->unit = unit;
    vm->url = url;
    vm->referer = referer;              /* this run's: the next one sets its own */
    referer = NULL;
    vm->result = wmls_invalid();
}

/* The function `name` called with the argc arguments on the stack, run
 * to its return */
static int call(wmls_vm_t *vm, const char *name, int argc)
{
    int idx = wmls_find_func(vm->unit, name);
    /* WMLScript: 6.4.2.2 External Functions: one of that name, called with as
     * many arguments as it has parameters */
    if (idx < 0 || argc != vm->unit->func[idx].args)
        return finish(vm, WMLS_E_EXTERNAL);
    if (!access_allowed(vm))
        return finish(vm, WMLS_E_ACCESS);
    int error = enter(vm, idx, argc);
    if (!error)
        error = run(vm);
    return finish(vm, error);
}

int wmls_exec(wmls_vm_t *vm, const wmls_unit_t *unit, const char *name,
              const char *url, const wmls_val_t *args, int argc)
{
    begin(vm, unit, url);
    if (argc > WMLS_MAX_STACK)
        return finish(vm, WMLS_E_STACK);
    for (int arg = 0; arg < argc; arg++)
        vm->stack[vm->sp++] = args[arg];
    return call(vm, name, argc);
}

/* A URL call's argument as written (WMLScript: 8.3.3): a quoted one is
 * a string; another true, false, invalid, the number it reads as, else
 * its text */
static wmls_val_t text_arg(const char *text, int quoted)
{
    int32_t num;
    double real;
    if (!quoted)
    {
        if (!strcmp(text, "true") || !strcmp(text, "false"))
            return wmls_bool(text[0] == 't');
        if (!strcmp(text, "invalid"))
            return wmls_invalid();
        int kind = wmls_parse_number(text, &num, &real);
        if (kind == 1)
            return wmls_int(num);
        if (kind == 2)
            return wmls_real(real);
    }
    return wmls_str(text);
}

_Static_assert(MAX_WMLS_ARGS <= WMLS_MAX_STACK, "a URL call's arguments fit the stack");

int wmls_exec_text(wmls_vm_t *vm, const wmls_unit_t *unit, const char *name,
                   const char *url, const char *const *args, int argc,
                   unsigned quoted)
{
    begin(vm, unit, url);
    if (argc > MAX_WMLS_ARGS)
        argc = MAX_WMLS_ARGS;
    for (int arg = 0; arg < argc; arg++)
        vm->stack[vm->sp++] = text_arg(args[arg], (quoted >> arg) & 1);
    return call(vm, name, argc);
}

#endif /* FEATURE_WMLS */
