/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the event loop (sim_loop.h)
 */
#include <stddef.h>
#include "net/net.h"
#include "host.h"
#include "sim_loop.h"

#define MAX_WATCHES 8
#define MAX_TIMERS  4

typedef struct {
    int            id;              /* 0: a free slot */
    int            sock;
    loop_socket_fn on_ready;
    void          *user;
} watch_t;

typedef struct {
    loop_due_fn due;
    loop_run_fn run;
    int         running;
} timer_t_;

static watch_t       g_watches[MAX_WATCHES];
static int           g_last_id;
static timer_t_      g_timers[MAX_TIMERS];
static int           g_timer_count;
static loop_after_fn g_after;
static int           g_quit;

int loop_watch(int sock, loop_socket_fn on_ready, void *user)
{
    for (int idx = 0; idx < MAX_WATCHES; idx++)
    {
        watch_t *watch = &g_watches[idx];
        if (watch->id)
            continue;
        g_last_id++;
        if (g_last_id <= 0)
            g_last_id = 1;
        watch->id = g_last_id;
        watch->sock = sock;
        watch->on_ready = on_ready;
        watch->user = user;
        return watch->id;
    }
    return -1;
}

void loop_unwatch(int watch_id)
{
    for (int idx = 0; idx < MAX_WATCHES; idx++)
    {
        watch_t *watch = &g_watches[idx];
        if (watch->id && watch->id == watch_id)
        {
            host_forget_socket(watch->sock);
            watch->id = 0;
        }
    }
}

void loop_add_timer(loop_due_fn due, loop_run_fn run)
{
    if (g_timer_count >= MAX_TIMERS)
        return;
    g_timers[g_timer_count].due = due;
    g_timers[g_timer_count].run = run;
    g_timers[g_timer_count].running = 0;
    g_timer_count++;
}

void loop_set_after(loop_after_fn after)
{
    g_after = after;
}

int loop_until(uint32_t now, uint32_t when)
{
    int32_t left = (int32_t)(when - now);

    if (left < 0)
        return 0;
    return (int)left;
}

static void run_timers(void)
{
    for (int idx = 0; idx < g_timer_count; idx++)
    {
        timer_t_ *timer = &g_timers[idx];
        uint32_t now = wap_millis();
        uint32_t due;

        if (timer->running)
            continue;
        due = timer->due();
        if (!due || loop_until(now, due) > 0)
            continue;
        timer->running = 1;
        timer->run(now);
        timer->running = 0;
    }
}

/* Up to the next timer that may run, -1 for none */
static int wait_time(void)
{
    uint32_t now = wap_millis();
    int shortest = -1;

    for (int idx = 0; idx < g_timer_count; idx++)
    {
        uint32_t due;
        int left;

        if (g_timers[idx].running)
            continue;
        due = g_timers[idx].due();
        if (!due)
            continue;
        left = loop_until(now, due);
        if (shortest < 0 || left < shortest)
            shortest = left;
    }
    return shortest;
}

void loop_iterate(int may_block)
{
    int ids[MAX_WATCHES];
    int socks[MAX_WATCHES];
    int ready[MAX_WATCHES];
    int count = 0;
    int timeout = 0;

    run_timers();
    for (int idx = 0; idx < MAX_WATCHES; idx++)
    {
        if (!g_watches[idx].id)
            continue;
        ids[count] = g_watches[idx].id;
        socks[count] = g_watches[idx].sock;
        ready[count] = 0;
        count++;
    }
    if (may_block && !g_quit)
        timeout = wait_time();
    host_wait(socks, count, timeout, ready);

    /* A callback may unwatch (or close) the others: run each that is
     * still watched */
    for (int idx = 0; idx < count; idx++)
    {
        if (!ready[idx])
            continue;
        for (int slot = 0; slot < MAX_WATCHES; slot++)
        {
            watch_t *watch = &g_watches[slot];
            if (watch->id == ids[idx])
            {
                watch->on_ready(watch->sock, watch->user);
                break;
            }
        }
    }
    run_timers();
    if (g_after)
        g_after();
}

void loop_quit(void)
{
    g_quit = 1;
}

int loop_quitting(void)
{
    return g_quit;
}
