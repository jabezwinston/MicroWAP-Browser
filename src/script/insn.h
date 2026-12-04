/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - WMLScript instructions, decoded
 *
 * Inside the script layer only: the VM, the verifier and the compiler
 * read an instruction through this one decoder, so they agree on every
 * form of it.
 */
#ifndef WAP_WMLS_INSN_H
#define WAP_WMLS_INSN_H

#include <stdint.h>

typedef struct {
    uint8_t  op;            /* the long form's opcode: OP_JUMP_FW for
                               JUMP_FW_S too, OP_LOAD_VAR for LOAD_VAR_S ... */
    uint8_t  len;           /* bytes, the opcode included */
    uint8_t  argc;          /* CALL_URL's argument count */
    uint16_t arg;           /* the first operand (offset, index) */
    uint16_t arg2;          /* the second (CALL_LIB's library, CALL_URL's
                               function name) */
} wmls_insn_t;

/* The instruction at code[0..left): its length, 0 when it is not one
 * or does not end before left */
int wmls_decode(const uint8_t *code, int left, wmls_insn_t *insn);

#endif /* WAP_WMLS_INSN_H */
