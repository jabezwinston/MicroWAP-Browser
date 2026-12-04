/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - the event loop
 *
 * Sockets, timers and the window, on one thread.  A browser call that
 * blocks (a WMLScript dialog, a fetch) runs the loop again from inside:
 * socket callbacks may run again while one is still running, timers
 * never do.
 */
#ifndef SIM_LOOP_H
#define SIM_LOOP_H

#include <stdint.h>

typedef void (*loop_socket_fn)(int sock, void *user);
typedef uint32_t (*loop_due_fn)(void);  /* the next time it runs (ms), 0 none */
typedef void (*loop_run_fn)(uint32_t now);
typedef void (*loop_after_fn)(void);

/* Watch a socket for reading: an id, -1 when full */
int  loop_watch(int sock, loop_socket_fn on_ready, void *user);
void loop_unwatch(int watch_id);

void loop_add_timer(loop_due_fn due, loop_run_fn run);
/* Run at the end of every round (the window's repaint) */
void loop_set_after(loop_after_fn after);

/* One round: wait (up to the next timer when may_block, else not at
 * all), then run what is ready */
void loop_iterate(int may_block);

void loop_quit(void);
int  loop_quitting(void);

/* Milliseconds from now until when (0 if passed) */
int loop_until(uint32_t now, uint32_t when);

#endif /* SIM_LOOP_H */
