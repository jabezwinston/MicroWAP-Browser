/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 24-Mar-2026
 *
 * MicroWAP Browser - What the built-in transports share (wsp.c, http.c, wtls.c)
 */
#ifndef WAP_TRANSPORT_H
#define WAP_TRANSPORT_H

#include "net/net.h"

/* A reply not read yet */
static inline void transport_reset(wap_response_t *resp)
{
    resp->status = 0;
    resp->content_type = 0;
    resp->charset = 0;
    resp->secure = 0;
    resp->content_type_str[0] = '\0';
    resp->location[0] = '\0';
    resp->size = 0;
    resp->body_len = 0;
}

/* HTTP straight to the server (http.c) */
/* One request: a NULL body a GET, else a POST.  0, or -WAP_ERR_* */
int  http_request(const char *url, const char *body, int body_len, wap_response_t *resp);
void http_reset(void);                  /* forget the hosts the user trusted */

/* WTLS to the gateway (wtls.c): the connectionless and the session port */
#define WTLS_CL 0
#define WTLS_CO 1
#define WTLS_RECORD_OVERHEAD 33         /* a record's header, MAC, padding */
/* What a send may add: the ChangeCipherSpec and Finished records in
 * front of the first data after a resumption, too */
#define WTLS_SEND_OVERHEAD   (WTLS_RECORD_OVERHEAD + 6 + 45)
/* The handshake, if the connection is not open, in work[0..cap) (the
 * reply's buffer, before the request is built): 0, or -WAP_ERR_* */
int  wtls_open(int conn, uint8_t *work, int cap);
int  wtls_is_open(int conn);
/* data[0..len) sealed as one record into out (cap bytes: len +
 * WTLS_RECORD_OVERHEAD, and the ChangeCipherSpec and Finished that go in
 * front of the first one after a resumption) and sent; data is kept for
 * a re-transmission.  len, or -1 */
int  wtls_send(int conn, const uint8_t *data, int len, uint8_t *out, int cap);
/* A record's data into buf: > 0 its length, 0 a timeout, < 0 an error */
int  wtls_recv(int conn, uint8_t *buf, int max, int timeout_ms);
void wtls_reset(void);
/* The gateway's datagrams for WTLS (wsp.c) */
int  gateway_send(int conn, const uint8_t *buf, int len);
int  gateway_recv(uint8_t *buf, int max, int timeout_ms);

#endif /* WAP_TRANSPORT_H */
