/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - What the WMLScript libraries and the interpreter share
 *
 * Inside the script layer only.
 */
#ifndef WAP_WMLS_LIB_H
#define WAP_WMLS_LIB_H

#include "script/wmls.h"

/* Values */
wmls_val_t wmls_int(int32_t num);
wmls_val_t wmls_bool(int flag);
wmls_val_t wmls_invalid(void);
wmls_val_t wmls_str(const char *str);
wmls_val_t wmls_real(double num);       /* invalid unless a finite float */

/* WMLScript: 6.8 Automatic Data Type Conversion Rules: 1 when legal */
int wmls_to_bool(const wmls_val_t *val);            /* 0, 1; -1 invalid */
int wmls_to_int(const wmls_val_t *val, int32_t *num);
int wmls_to_real(const wmls_val_t *val, double *real);
const char *wmls_to_str(wmls_vm_t *vm, const wmls_val_t *val);  /* NULL: not */

/* WMLScript: 7.4 Numeric String Grammar: 1 integer, 2 float, 0 neither */
int wmls_parse_number(const char *str, int32_t *num, double *real);

/* A binary operator (WMLScript: 6.9) */
wmls_val_t wmls_binary(wmls_vm_t *vm, int op, const wmls_val_t *left,
                       const wmls_val_t *right);

/* Library function (lib, func) on its arguments (as many as it takes) */
wmls_val_t wmls_lib_call(wmls_vm_t *vm, unsigned lib, unsigned func,
                         const wmls_val_t *args);

/* WMLScript: 6.7.2 Access Control: may referer (NULL: the user) call
 * into the unit at url, given its domain and path (NULL: the defaults)? */
int wmls_access_ok(const char *url, const char *domain, const char *path,
                   const char *referer);

#endif /* WAP_WMLS_LIB_H */
