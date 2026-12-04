/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Nov-2026
 *
 * MicroWAP Browser PC simulator - what pc_simulator.c shares: the
 * browser's start, the keyboard, the end, the (i)'s text
 */
#ifndef SIM_H
#define SIM_H

#include "wap.h"

/* Trust the WTLS CA certificate in file (--wtls-ca).
 * Returns 0, -1 if it can't be read. */
int  sim_load_wtls_ca(const char *path);

/* What the browser is started with, and its start again */
extern wap_host_t    sim_host;
extern wap_options_t sim_options;
void sim_restart(void);

/* The keyboard (HOST_KEY_*, host.h); the end (a blocked fetch or dialog
 * unwinds first) */
void sim_keyboard(int kind, int ch);
void sim_quit(void);

/* The (i)'s text */
const char *sim_info_text(void);

#endif /* SIM_H */
