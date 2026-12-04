/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - The browser context's variables (WML 1.3: 10 The
 * Browser Context)
 *
 * Names and values are strings in one pool, the table holding where
 * each pair is.  A new value goes at the pool's top; when it is full the
 * pool is packed (dead strings dropped) and tried again.  A task's
 * <setvar>s are staged above the live pairs and committed together
 * (12.5: all of them are substituted before any is set).
 */
#include <string.h>
#include "browser/state.h"

_Static_assert(VAR_POOL_SIZE <= UINT16_MAX, "pool offsets are 16-bit");

static struct {
    char     pool[VAR_POOL_SIZE];
    uint16_t top;
    uint16_t stage;                     /* the staged pairs' start + 1, 0 none */
    uint16_t name[MAX_VARS], value[MAX_VARS];
    int      count;
} vars;

/* Is offset `at` one a live variable uses (moved to `to`)? */
static int relocate(int at, int to)
{
    int live = 0;
    for (int idx = 0; idx < vars.count; idx++)
    {
        if (vars.name[idx] == at)
        {
            vars.name[idx] = (uint16_t)to;
            live = 1;
        }
        if (vars.value[idx] == at)
        {
            vars.value[idx] = (uint16_t)to;
            live = 1;
        }
    }
    return live;
}

/* Dead strings out; the staged pairs (from stage - 1) kept */
static void pack(void)
{
    int dst = 0;
    int stage = vars.stage - 1;
    for (int at = 0; at < vars.top; )
    {
        int len = (int)strlen(vars.pool + at) + 1;
        if (at == stage)
            vars.stage = (uint16_t)(dst + 1);
        int keep = relocate(at, dst) || (stage >= 0 && at >= stage);
        if (keep)
        {
            memmove(vars.pool + dst, vars.pool + at, (size_t)len);
            dst += len;
        }
        at += len;
    }
    vars.top = (uint16_t)dst;
}

/* A string at the top (with `subst`, its $(var)s substituted, cut to
 * MAX_VAR_VALUE): its offset + 1, or 0 when it does not fit */
static int pool_put(const char *text, int subst)
{
    for (int attempt = 0; attempt < 2; attempt++)
    {
        int room = VAR_POOL_SIZE - vars.top;
        char *dst = vars.pool + vars.top;
        int len = (int)strlen(text);
        int fits = len < room;
        if (subst)
        {
            int cap = room < MAX_VAR_VALUE ? room : MAX_VAR_VALUE;
            len = cap > 0 ? wml_subst(text, dst, cap, CONV_NOESC, var_get) : 0;
            fits = cap > 0 && (len < cap - 1 || cap == MAX_VAR_VALUE);
        }
        else if (fits)
        {
            memcpy(dst, text, (size_t)len + 1);
        }
        if (fits)
        {
            vars.top = (uint16_t)(vars.top + len + 1);
            return (int)(dst - vars.pool) + 1;
        }
        pack();
    }
    return 0;
}

void var_stage_drop(void)
{
    if (vars.stage)
        vars.top = (uint16_t)(vars.stage - 1);
    vars.stage = 0;
}

void var_stage_begin(void)
{
    var_stage_drop();
    vars.stage = (uint16_t)(vars.top + 1);
}

/* A pair onto the stage (subst 2: substituted, the name checked) */
WAP_NOINLINE
static void stage_pair(const char *name, const char *value, int subst)
{
    if (!vars.stage)
        return;
    int at = pool_put(name, subst);
    if (at && subst == 2 && !wml_var_name_ok(vars.pool + at - 1))
    {
        vars.top = (uint16_t)(at - 1);  /* 10.3.1: not a name, not set */
        return;
    }
    if (!at || !pool_put(value ? value : "", subst))
        var_stage_drop();
}

void var_stage(const char *name, const char *value)
{
    stage_pair(name, value, 2);
}

static int find(const char *name)
{
    for (int idx = 0; idx < vars.count; idx++)
        if (!strcmp(vars.pool + vars.name[idx], name))
            return idx;
    return -1;
}

void var_stage_commit(void)
{
    if (!vars.stage)
        return;
    int at = vars.stage - 1;
    vars.stage = 0;
    while (at < vars.top)
    {
        int name = at;
        at += (int)strlen(vars.pool + at) + 1;
        int value = at;
        at += (int)strlen(vars.pool + at) + 1;
        int idx = find(vars.pool + name);
        if (idx < 0 && vars.count == MAX_VARS)
            continue;
        if (idx < 0)
        {
            idx = vars.count++;
            vars.name[idx] = (uint16_t)name;
        }
        vars.value[idx] = (uint16_t)value;
    }
}

const char *var_get(const char *name)
{
    if (!name)
        return NULL;
    int idx = find(name);
    return idx < 0 ? NULL : vars.pool + vars.value[idx];
}

static void set(const char *name, const char *value, int subst)
{
    if (!name)
        return;
    var_stage_begin();
    stage_pair(name, value, subst);
    var_stage_commit();
}

void var_set(const char *name, const char *value)
{
    set(name, value, 0);
}

void var_set_vdata(const char *name, const char *value)
{
    set(name, value, 1);
}

/* The pool's bytes in use (a test watches it pack) */
int var_pool_used(void)
{
    return vars.top;
}

void var_clear(void)
{
    vars.stage = 0;
    vars.count = 0;
    vars.top = 0;
}
