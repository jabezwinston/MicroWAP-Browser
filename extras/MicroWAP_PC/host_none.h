/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 10-Nov-2026
 *
 * MicroWAP Browser PC simulator - waiting with no window
 *
 * host_wait() when no window is open, for the sockets alone: select() over them, or a sleep when there are none.
 */
#ifndef SIM_HOST_NONE_H
#define SIM_HOST_NONE_H

/* ready[idx] set for each readable socket: 1 if any, else 0 */
int host_none_wait(const int *socks, int count, int timeout_ms, int *ready);

#endif /* SIM_HOST_NONE_H */
