/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 24-Mar-2026
 *
 * MicroWAP Browser - HTTP/1.0 straight to the server (RFC 1945, RFC 9110),
 * https:// over the host's TLS (FEATURE_HTTPS)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net/net.h"
#include "net/transport.h"
#include "text/charset.h"
#include "text/url.h"

#if FEATURE_NET_BUILTIN && FEATURE_HTTP_CLIENT

/* What this build can show (a gateway then sends text decks to one
 * without WBXML) */
#if FEATURE_WML_BINARY
#define ACCEPT_WMLC  "application/vnd.wap.wmlc, "
#else
#define ACCEPT_WMLC  ""
#endif
#if FEATURE_WMLS_BINARY
#define ACCEPT_WMLSC "application/vnd.wap.wmlscriptc, "
#else
#define ACCEPT_WMLSC ""
#endif
#if FEATURE_WMLS_TEXT
#define ACCEPT_WMLS  "text/vnd.wap.wmlscript, "
#else
#define ACCEPT_WMLS  ""
#endif
#define HTTP_ACCEPT ACCEPT_WMLC ACCEPT_WMLSC "text/vnd.wap.wml, " ACCEPT_WMLS \
                    "image/vnd.wap.wbmp, text/plain"
#define HTTP_PORT        80
#define HTTPS_PORT       443
#define RECV_SLICE_MS    1000           /* one wait, so a cancel is seen */

/* The request being made: never two at once */
static const char *request_url;
#if FEATURE_HTTPS
static char        trusted_host[WAP_MAX_HOST];  /* the user accepted it */
#endif

void http_reset(void)
{
#if FEATURE_HTTPS
    trusted_host[0] = '\0';
#endif
}

/* http(s)://host[:port][/path]: the parts; 0 or -WAP_ERR_* */
static int split_url(const char *url, char *host, int *port, int *tls)
{
    const char *at = url;
    *tls = 0;
    if (!strncmp(at, "http://", 7))
    {
        at += 7;
    }
    else if (!strncmp(at, "https://", 8))
    {
        if (!FEATURE_HTTPS)
            return -WAP_ERR_HTTPS;
        at += 8;
        *tls = 1;
    }
    else
    {
        return -WAP_ERR_PROTOCOL;
    }
    int host_len = (int)strcspn(at, ":/?#");
    if (host_len <= 0 || host_len >= WAP_MAX_HOST)
        return -WAP_ERR_PROTOCOL;
    memcpy(host, at, (size_t)host_len);
    host[host_len] = '\0';
    at += host_len;
    *port = *tls ? HTTPS_PORT : HTTP_PORT;
    if (*at == ':')
    {
        int num = atoi(at + 1);
        if (num > 0 && num <= 65535)
            *port = num;
    }
    return 0;
}

/* The path of a URL split_url accepted: its start and *len ("/" for none) */
static const char *url_path(const char *url, int *len)
{
    const char *at = strstr(url, "://") + 3;
    at += strcspn(at, "/?#");
    if (*at != '/' && *at != '?')
        at = "/";
    *len = (int)strcspn(at, "#");
    return at;
}

/* Bytes from the connection: > 0, 0 at its end (*eof) or past the
 * deadline, -1 on an error or a cancel */
static int receive(wap_socket_t sock, uint8_t *buf, int max, uint32_t deadline, int *eof)
{
    const wap_net_t *net = wap_net();
    for (;;)
    {
        uint32_t start = wap_millis();
        int got = net->tcp_recv(sock, buf, max, RECV_SLICE_MS);
        if (wap_loading_cancelled())
            return -1;
        if (got != 0)
            return got < 0 ? -1 : got;
        /* nothing, early: the server closed; at the slice's end: a wait */
        if (wap_millis() - start < RECV_SLICE_MS / 2)
        {
            *eof = 1;
            return 0;
        }
        if ((int32_t)(wap_millis() - deadline) >= 0)
            return 0;
    }
}

/* Does line start with header name (case ignored)?  Its value then */
static const char *header_value(char *line, const char *name)
{
    int len = (int)strlen(name);
    if (!ascii_case_equal(line, name, len))
        return NULL;
    const char *val = line + len;
    while (*val == ' ')
        val++;
    return val;
}

/* One header line (NUL-terminated) into resp; Content-Length to *length */
static void read_header(char *line, wap_response_t *resp, long *length)
{
    const char *val;
    if ((val = header_value(line, "content-type:")) != NULL)
        wap_resp_content_type(resp, val);
    else if ((val = header_value(line, "location:")) != NULL)
        snprintf(resp->location, sizeof(resp->location), "%s", val);
    else if ((val = header_value(line, "content-length:")) != NULL)
        *length = atol(val);
    else if ((val = header_value(line, "set-cookie:")) != NULL)
        wap_cookie_parse_setcookie(val, request_url);
    else if (FEATURE_TEXT_PAGES && (val = header_value(line, "content-range:")) != NULL)
    {
        const char *total = strchr(val, '/');
        if (total)
            resp->size = (uint32_t)strtoul(total + 1, NULL, 10);
    }
}

/* Where the head ends (past its empty line) in buf[0..len), or -1 */
static int head_end(const uint8_t *buf, int from, int len)
{
    for (int pos = from; pos + 1 < len; pos++)
    {
        if (buf[pos] != '\n')
            continue;
        if (buf[pos + 1] == '\n')
            return pos + 2;
        if (pos + 2 < len && buf[pos + 1] == '\r' && buf[pos + 2] == '\n')
            return pos + 3;
    }
    return -1;
}

/* The status line and headers of buf[0..end) into resp: 0, or -1 */
static int read_head(uint8_t *buf, int end, wap_response_t *resp, long *length)
{
    char *text = (char *)buf;
    char *code = memchr(text, ' ', (size_t)end);
    if (end < 12 || strncmp(text, "HTTP/", 5) || !code || code + 4 > text + end)
        return -1;
    for (int idx = 1; idx <= 3; idx++)
        if (code[idx] < '0' || code[idx] > '9')
            return -1;
    resp->status = atoi(code + 1);
    char *line = memchr(text, '\n', (size_t)end);
    while (line && line < text + end)
    {
        line++;
        int line_len = (int)strcspn(line, "\r\n");
        if (line + line_len > text + end)
            break;
        char saved = line[line_len];
        line[line_len] = '\0';
        if (line_len)
            read_header(line, resp, length);
        line[line_len] = saved;
        line = memchr(line, '\n', (size_t)(text + end - line));
    }
    return 0;
}

/* RFC 9110: 14.2 Range: a server that sends the whole file (200) is
 * answered as if it had sent the window (206) */
static int range_window(wap_response_t *resp, long *length, uint32_t *skip)
{
    uint32_t first, last;
    if (resp->status == 200 && *length > 0)
        resp->size = (uint32_t)*length;
    if (resp->status != 200 || !wap_req_range(&first, &last))
        return WAP_MAX_BODY;
    resp->status = 206;
    *skip = first;
    if (*length >= 0)
        *length = *length > (long)first ? *length - (long)first : 0;
    return (int)(last - first) + 1;
}

static int read_response(wap_socket_t sock, wap_response_t *resp)
{
    uint8_t *buf = resp->body;
    uint32_t deadline = wap_millis() + WAP_TOTAL_TIMEOUT_MS;
    int got = 0, end = -1, eof = 0;
    while (end < 0 && !eof && got < WAP_MAX_BODY)
    {
        int count = receive(sock, buf + got, WAP_MAX_BODY - got, deadline, &eof);
        if (count < 0)
            return -WAP_ERR_CONNECT;
        if (count == 0 && !eof)
            break;
        int from = got > 2 ? got - 2 : 0;
        got += count;
        end = head_end(buf, from, got);
    }
    if (got == 0)
        return -WAP_ERR_TIMEOUT;
    if (end < 0 && !eof)
        return -WAP_ERR_TIMEOUT;
    if (end < 0)
        end = got;                      /* a head the server ended */
    long length = -1;
    if (read_head(buf, end, resp, &length))
        return -WAP_ERR_PROTOCOL;
    int len = got - end;
    memmove(buf, buf + end, (size_t)len);
    uint32_t skip = 0;
    int cap = range_window(resp, &length, &skip);
    for (;;)
    {
        int drop = len < (long)skip ? len : (int)skip;
        skip -= (uint32_t)drop;
        len -= drop;
        memmove(buf, buf + drop, (size_t)len);
        if (eof || len >= cap || (length >= 0 && len >= length))
            break;
        int count = receive(sock, buf + len, WAP_MAX_BODY - len, deadline, &eof);
        if (count <= 0)
            break;
        len += count;
    }
    if (length >= 0 && len > length)
        len = (int)length;
    if (len > cap)
        len = cap;
    resp->body_len = len;
    return 0;
}

#if FEATURE_HTTPS
/* A TLS connection; a server not trusted is the user's to accept once */
WAP_NOINLINE
static wap_socket_t tls_open(const char *host, uint16_t port, char *message, int cap)
{
    const wap_net_t *net = wap_net();
    if (!net->tls_connect)
        return -WAP_ERR_HTTPS;
    int verify = strcmp(host, trusted_host) != 0;
    wap_socket_t sock = net->tls_connect(host, port, WAP_TOTAL_TIMEOUT_MS, verify);
    if (sock >= 0)
        return sock;
    if (sock == -1 || !verify || wap_loading_cancelled())
        return -WAP_ERR_CONNECT;
    const char *why = "Unknown certificate";
    if (sock == WAP_TLS_NAME_MISMATCH)
        why = "Name mismatch";
    else if (sock == WAP_TLS_EXPIRED)
        why = "Certificate expired";
    if (!wap_cert_confirm(why, host, message, cap))
        return -WAP_ERR_CANCELLED;
    snprintf(trusted_host, sizeof(trusted_host), "%s", host);
    sock = net->tls_connect(host, port, WAP_TOTAL_TIMEOUT_MS, 0);
    return sock >= 0 ? sock : -WAP_ERR_CONNECT;
}
#endif

/* The request head into buf (the reply's buffer, free until it comes) */
static int request_head(char *buf, int cap, const char *host, int port, int tls,
                        const char *body, int body_len)
{
    int path_len;
    const char *path = url_path(request_url, &path_len);
    int len = snprintf(buf, (size_t)cap, "%s %.*s HTTP/1.0\r\nHost: %s",
                       body ? "POST" : "GET", path_len, path, host);
    if (port != (tls ? HTTPS_PORT : HTTP_PORT))
        len += snprintf(buf + len, (size_t)(cap - len), ":%d", port);
    const char *accept = wap_accept();
    len += snprintf(buf + len, (size_t)(cap - len),
                    "\r\nUser-Agent: " WAP_USER_AGENT "\r\nAccept: %s"
                    "\r\nAccept-Charset: utf-8, *;q=0.5\r\nConnection: close\r\n%s",
                    accept ? accept : HTTP_ACCEPT,
                    wap_req_opts() & WAP_REQ_NOCACHE ? "Cache-Control: no-cache\r\n" : "");
    if (body)
    {
        char charset[16];
        cs_name(wap_req_opts() & WAP_REQ_CS, charset);
        len += snprintf(buf + len, (size_t)(cap - len),
                        "Content-Type: application/x-www-form-urlencoded; charset=%s\r\n"
                        "Content-Length: %d\r\n", charset, body_len);
    }
    int room = cap - len - 12;
    if (room > 0)
    {
        int cookies = wap_cookie_build_header(request_url, buf + len + 8, room);
        if (cookies > 0)
        {
            memcpy(buf + len, "Cookie: ", 8);
            len += 8 + cookies;
            len += snprintf(buf + len, (size_t)(cap - len), "\r\n");
        }
    }
    if (wap_referer()[0])
        len += snprintf(buf + len, (size_t)(cap - len), "Referer: %s\r\n", wap_referer());
    wap_set_referer(NULL);              /* one request's */
    uint32_t first, last;
    if (FEATURE_TEXT_PAGES && wap_req_range(&first, &last))
        len += snprintf(buf + len, (size_t)(cap - len), "Range: bytes=%lu-%lu\r\n",
                        (unsigned long)first, (unsigned long)last);
    len += snprintf(buf + len, (size_t)(cap - len), "\r\n");
    return len < cap ? len : -1;
}

int http_request(const char *url, const char *body, int body_len, wap_response_t *resp)
{
    transport_reset(resp);
    request_url = url;
    const wap_net_t *net = wap_net();
    if (!net || !net->tcp_connect || !net->tcp_send || !net->tcp_recv || !net->tcp_close)
        return -WAP_ERR_CONNECT;
    char host[WAP_MAX_HOST];
    int port, tls;
    int status = split_url(url, host, &port, &tls);
    if (status)
        return status;
    char *head = (char *)resp->body;
    int head_len = request_head(head, WAP_MAX_BODY, host, port, tls, body, body_len);
    if (head_len < 0)
        return -WAP_ERR_PROTOCOL;
    wap_socket_t sock;
#if FEATURE_HTTPS
    if (tls)
        sock = tls_open(host, (uint16_t)port, resp->location, (int)sizeof(resp->location));
    else
#endif
    sock = net->tcp_connect(host, (uint16_t)port, WAP_TOTAL_TIMEOUT_MS);
    if (sock < 0 || wap_loading_cancelled())
    {
        if (sock >= 0)
            net->tcp_close(sock);
        if (tls && sock < 0)
            return sock;                /* the TLS reason */
        return -WAP_ERR_CONNECT;
    }
    int sent = net->tcp_send(sock, (const uint8_t *)head, head_len) == head_len;
    if (sent && body_len > 0)
        sent = net->tcp_send(sock, (const uint8_t *)body, body_len) == body_len;
    if (!sent)
    {
        net->tcp_close(sock);
        return -WAP_ERR_CONNECT;
    }
    status = read_response(sock, resp);
    net->tcp_close(sock);
    resp->secure = (uint8_t)(tls && status == 0);
    return status;
}

#endif /* FEATURE_NET_BUILTIN && FEATURE_HTTP_CLIENT */
