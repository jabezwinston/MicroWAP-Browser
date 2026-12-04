/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 24-Mar-2026
 *
 * MicroWAP Browser - Networking
 *
 * fetch.c is what the browser calls: wap_get() / wap_post() follow
 * redirects and keep the cookies, whatever carries the request.  A
 * transport answers one request: WSP through a WAP gateway (wsp.c, WTLS
 * in wtls.c) or HTTP straight to the server (http.c).  It is a link-time
 * contract (net_*), so a host can bring its own (FEATURE_NET_BUILTIN 0).
 * The host gives the sockets (wap_net_t).
 */
#ifndef WAP_NET_H
#define WAP_NET_H

#include <stdint.h>
#include "wap_config.h"

/* ---- The host's sockets ---- */
typedef int wap_socket_t;

typedef struct {
    /* UDP to the gateway: a handle bound to local_port (0: any), -1 */
    wap_socket_t (*udp_open)(uint16_t local_port);
    int  (*udp_send)(wap_socket_t sock, const char *host, uint16_t port,
                     const uint8_t *buf, int len);
    /* > 0 bytes, 0 timeout, < 0 error */
    int  (*udp_recv)(wap_socket_t sock, uint8_t *buf, int max, int timeout_ms);
    void (*udp_close)(wap_socket_t sock);
    /* TCP to a server */
    wap_socket_t (*tcp_connect)(const char *host, uint16_t port, int timeout_ms);
    int  (*tcp_send)(wap_socket_t sock, const uint8_t *buf, int len);
    /* > 0 bytes, 0 end of stream or timeout, < 0 error */
    int  (*tcp_recv)(wap_socket_t sock, uint8_t *buf, int max, int timeout_ms);
    void (*tcp_close)(wap_socket_t sock);
    /* Optional (NULL: none).  WTLS needs random bytes (0 on success) and
     * checks certificate dates only with a clock (seconds since 1970). */
    int      (*rand_bytes)(uint8_t *buf, int len);
    uint32_t (*unix_time)(void);
    /* https:// (FEATURE_HTTPS): a TLS connection used like a TCP one.
     * With verify, the server's chain and name are checked: a handle,
     * -1, or why it was not trusted (WAP_TLS_*). */
    wap_socket_t (*tls_connect)(const char *host, uint16_t port, int timeout_ms,
                                int verify);
} wap_net_t;

#define WAP_TLS_UNTRUSTED     (-2)
#define WAP_TLS_NAME_MISMATCH (-3)
#define WAP_TLS_EXPIRED       (-4)

void             wap_set_net(const wap_net_t *net);
const wap_net_t *wap_net(void);
uint32_t         wap_millis(void);             /* the host's clock */

/* ---- A reply ---- */
typedef struct {
    int      status;                    /* HTTP's (200, 404 ...) */
    uint8_t  content_type;              /* WSP_CT_*, 0 unknown */
    uint8_t  charset;                   /* the Content-Type's (charset.h) */
    uint8_t  secure;                    /* it came over WTLS or TLS */
    char     content_type_str[WAP_CT_STR_MAX];  /* the media type */
    char     location[WAP_MAX_URL];     /* a redirect's */
    uint32_t size;                      /* the file's length (Content-Length,
                                           Content-Range), 0 unknown */
    uint8_t *body;                      /* the caller's WAP_MAX_BODY bytes */
    int      body_len;
} wap_response_t;

/* WSP: Table 40 Content Type Assignments (the ones the browser reads) */
#define WSP_CT_TEXT_HTML      0x02
#define WSP_CT_TEXT_PLAIN     0x03
#define WSP_CT_TEXT_WML       0x08
#define WSP_CT_TEXT_WMLS      0x09
#define WSP_CT_APP_OCTET      0x11
#define WSP_CT_APP_URLENCODED 0x12
#define WSP_CT_APP_WMLC       0x14
#define WSP_CT_APP_WMLSC      0x15
#define WSP_CT_IMG_WBMP       0x21

/* Why the last wap_get()/wap_post() failed; the transports return them
 * negated */
enum {
    WAP_ERR_NONE = 0,
    WAP_ERR_CONNECT,                    /* unreachable */
    WAP_ERR_TIMEOUT,                    /* no (whole) reply in time */
    WAP_ERR_HTTPS,                      /* https:// with no TLS here */
    WAP_ERR_REDIRECTS,                  /* more than WAP_MAX_REDIRECTS */
    WAP_ERR_PROTOCOL,                   /* a bad URL or reply */
    WAP_ERR_CANCELLED,                  /* the user cancelled it */
    WAP_ERR_SECURITY                    /* the secure connection failed */
};

#define WAP_MAX_REDIRECTS     5
#define WAP_RECV_TIMEOUT_MS   5000      /* one receive */
#define WAP_TOTAL_TIMEOUT_MS  15000     /* a whole request */
#define WAP_MAX_RETRIES       3

/* ---- The browser's side (fetch.c) ---- */

/* url (made a URI first), redirects followed: 0 with the reply in resp,
 * -1 (wap_last_error() says why).  A POST answered with a redirect GETs
 * it and returns 1 when that worked. */
int wap_get(const char *url, wap_response_t *resp);
int wap_post(const char *url, const char *body, int body_len, wap_response_t *resp);
int wap_last_error(void);
const char *wap_last_url(void);         /* the last URL a reply came from */

/* The next request's options: the charset of what it sends (CS_*), and
 * WAP_REQ_NOCACHE (WML 1.3: 9.5.1 cache-control) */
#define WAP_REQ_CS      0x7F
#define WAP_REQ_NOCACHE 0x80
uint8_t wap_req_opts(void);
void    wap_set_req_opts(uint8_t opts);

/* The referer the next request sends (one request; WML 1.3: 9.5.1) */
void        wap_set_referer(const char *url);
const char *wap_referer(void);

/* The one content type the next requests accept, which the caller keeps
 * and clears (NULL: the browser's list); URL.loadString's, WMLScript
 * Libraries: 10.14 */
void        wap_set_accept(const char *type);
const char *wap_accept(void);

/* A text page read a window at a time (FEATURE_TEXT_PAGES): the next
 * GETs ask for the window at byte `at` (with WAP_RANGE_BACK, the one
 * ending there); 0 asks for the whole file */
#define WAP_RANGE_BACK 0x80000000u
#define WAP_RANGE_PDU  (WAP_MAX_PDU * 3 / 4)    /* a window through a gateway */
void wap_set_range(uint32_t at);
int  wap_req_range(uint32_t *first, uint32_t *last);
int  wap_range_window(void);

/* A fetch in progress, and the user's cancel of it */
void wap_loading_set(int on);           /* the UI's: a navigation loads */
int  wap_loading_active(void);
int  wap_loading_cancelled(void);
void wap_loading_cancel(void);

/* The user decides about a server not trusted (the host's dialog): 1 go on */
void wap_set_cert_prompt(int (*prompt)(const char *message));
/* Ask the user about a server not trusted (who: whose certificate, or
 * NULL), the question built in buf: 1 accepted */
int  wap_cert_confirm(const char *why, const char *who, char *buf, int cap);

/* WTLS: the CAs trusted (WTLSCertificates; the host's to keep) */
typedef struct {
    const uint8_t *cert;
    uint16_t       len;
} wap_wtls_ca_t;
void wap_set_wtls_cas(const wap_wtls_ca_t *cas, int count);

/* ---- Cookies (RFC 6265) ---- */
#define WAP_COOKIE_NAME_MAX   24
#define WAP_COOKIE_VAL_MAX    64
#define WAP_COOKIE_DOMAIN_MAX 48
#define WAP_COOKIE_PATH_MAX   48

void wap_cookie_parse_setcookie(const char *value, const char *url);
void wap_cookie_set(const char *name, const char *value, const char *domain,
                    const char *path, uint32_t expires_s, int secure, const char *url);
void wap_cookie_delete(const char *name, const char *domain, const char *path,
                       const char *url);
void wap_cookie_clear_all(void);
/* The Cookie header's value for url into buf: its length */
int  wap_cookie_build_header(const char *url, char *buf, int cap);

/* A Set-Cookie being read (by the HTTP text form or WSP's binary one) */
typedef struct {
    char     name[WAP_COOKIE_NAME_MAX];
    char     value[WAP_COOKIE_VAL_MAX];
    char     domain[WAP_COOKIE_DOMAIN_MAX];
    char     path[WAP_COOKIE_PATH_MAX];
    uint32_t expires_s;                 /* 0: a session cookie */
    uint8_t  secure, remove;
} wap_cookie_fields_t;
wap_cookie_fields_t *wap_cookie_begin(void);
void wap_cookie_max_age(wap_cookie_fields_t *fields, long seconds);
/* An Expires attribute (name, value) dated before 2000: 1 */
int  wap_cookie_expires(const char *name, int name_len, const char *val, int val_len);
void wap_cookie_commit(const wap_cookie_fields_t *fields, const char *url);

/* A Content-Type's text: its media type, charset and WSP code */
void wap_resp_content_type(wap_response_t *resp, const char *type);

/* ---- The transport (wsp.c and http.c, or the host's) ---- */
typedef enum {
    WAP_TRANSPORT_GATEWAY,              /* WSP over UDP through a WAP gateway */
    WAP_TRANSPORT_DIRECT_HTTP           /* HTTP/1.0 over TCP */
} wap_transport_t;

int  net_init(const char *gateway, int cl_port, int co_port);
int  net_init_direct(void);
void net_shutdown(void);
int  net_is_active(void);
wap_transport_t net_transport(void);
/* One request, no redirects: 0, or -WAP_ERR_* */
int  net_get(const char *url, wap_response_t *resp);
int  net_post(const char *url, const char *body, int body_len, wap_response_t *resp);

/* The gateway (WSP), its secure ports (WTLS) and whether to use them */
void        wap_set_gateway(const char *host, uint16_t cl_port);
void        wap_set_gateway_co_port(uint16_t co_port);
const char *wap_gateway_host(void);
uint16_t    wap_gateway_cl_port(void);
uint16_t    wap_gateway_co_port(void);
void        wap_set_gateway_secure(int on);
int         wap_gateway_secure(void);
void        wap_set_gateway_secure_ports(uint16_t cl_port, uint16_t co_port);
uint16_t    wap_gateway_secure_cl_port(void);
uint16_t    wap_gateway_secure_co_port(void);

/* WSP: Table 36 Status Code Assignments: the HTTP status */
int wsp_status_to_http(uint8_t status);

#endif /* WAP_NET_H */
