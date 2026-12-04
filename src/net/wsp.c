/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 24-Mar-2026
 *
 * MicroWAP Browser - Through a WAP gateway: WSP (WAP-230) over WTP (WAP-224)
 *
 * A GET goes connectionless (a TID byte and the WSP GET); a POST goes in
 * a WSP session, each PDU a WTP class 2 transaction.  All of it happens
 * in the response's buffer: a request is built at its end, with room in
 * front for the TID byte or the WTP header, and the replies are received
 * (and a secure request sealed) in front of it.  https:// (or a gateway
 * set secure) goes over WTLS.
 */
#include <stdio.h>
#include <string.h>
#include "net/net.h"
#include "net/transport.h"
#include "text/charset.h"
#include "text/url.h"

/* ---- The gateway ---- */

static char     gateway_host[WAP_MAX_HOST];    /* "": WAP_GATEWAY_HOST */
static uint16_t cl_port = WAP_GATEWAY_PORT;
static uint16_t co_port = WAP_GATEWAY_CO_PORT;
static uint8_t  secure_on;
static uint16_t secure_cl_port = WAP_GATEWAY_SECURE_PORT;
static uint16_t secure_co_port = WAP_GATEWAY_SECURE_CO_PORT;

void wap_set_gateway(const char *host, uint16_t port)
{
    if (host && host[0] && host != gateway_host)
        snprintf(gateway_host, sizeof(gateway_host), "%s", host);
    if (port)
        cl_port = port;
}

void wap_set_gateway_co_port(uint16_t port)
{
    if (port)
        co_port = port;
}

const char *wap_gateway_host(void)
{
    if (!gateway_host[0])
        return WAP_GATEWAY_HOST;
    return gateway_host;
}

uint16_t wap_gateway_cl_port(void)
{
    return cl_port;
}

uint16_t wap_gateway_co_port(void)
{
    return co_port;
}

void wap_set_gateway_secure(int on)
{
    secure_on = (uint8_t)(on && FEATURE_WTLS);
}

int wap_gateway_secure(void)
{
    return secure_on;
}

void wap_set_gateway_secure_ports(uint16_t cl, uint16_t co)
{
    if (cl)
        secure_cl_port = cl;
    if (co)
        secure_co_port = co;
}

uint16_t wap_gateway_secure_cl_port(void)
{
    return secure_cl_port;
}

uint16_t wap_gateway_secure_co_port(void)
{
    return secure_co_port;
}

/* WSP: Table 36 Status Code Assignments: 0x10.. is 1xx and so on, each
 * class from its first code, but 0x50 and 0x51 (416, 417) and the 5xx */
int wsp_status_to_http(uint8_t status)
{
    int group = status >> 4;
    int code = status & 0x0F;
    if (group >= 1 && group <= 3)
        return group * 100 + code;
    if (group == 4)
        return 400 + code;
    if (status == 0x50 || status == 0x51)
        return 416 + (status - 0x50);
    if (group == 6)
        return 500 + code;
    return 500;
}

#if FEATURE_NET_BUILTIN

static uint8_t         active;
static wap_transport_t transport = WAP_TRANSPORT_GATEWAY;

int net_init_direct(void)
{
    if (!FEATURE_HTTP_CLIENT)
        return -1;
    if (!active)
    {
        transport = WAP_TRANSPORT_DIRECT_HTTP;
        active = 1;
    }
    return 0;
}

int net_is_active(void)
{
    return active;
}

wap_transport_t net_transport(void)
{
    return transport;
}

#if FEATURE_WSP_GATEWAY

/* WSP: Table 39 Header Field Name Assignments, Table 38 parameters */
#define HDR_ACCEPT          0x00
#define HDR_ACCEPT_CHARSET  0x01
#define HDR_CACHE_CONTROL   0x08
#define HDR_CONTENT_LENGTH  0x0D
#define HDR_CONTENT_RANGE   0x10
#define HDR_LOCATION        0x1C
#define HDR_RANGE           0x23
#define HDR_REFERER         0x24
#define HDR_USER_AGENT      0x29
#define HDR_SET_COOKIE      0x41
#define PARAM_CHARSET       0x01
#define PARAM_DOMAIN        0x0D
#define PARAM_MAX_AGE       0x0E
#define PARAM_PATH          0x0F
#define PARAM_SECURE        0x10
#define PARAM_DOMAIN_14     0x1C
#define PARAM_PATH_14       0x1D

#define SHORT_INT    0x80               /* 8.4.2.1 Short-integer */
#define LENGTH_QUOTE 31                 /* 8.4.2.2 Length */

/* WSP: 8.2.1 PDU Common Fields: the PDU types */
#define PDU_CONNECT      0x01
#define PDU_CONNECTREPLY 0x02
#define PDU_REDIRECT     0x03
#define PDU_REPLY        0x04
#define PDU_DISCONNECT   0x05
#define PDU_GET          0x40
#define PDU_POST         0x60

/* WTP: 8 Structure and Encoding of Protocol Data Units: types, header */
#define WTP_INVOKE   0x01
#define WTP_RESULT   0x02
#define WTP_ACK      0x03
#define WTP_ABORT    0x04
#define WTP_CON      0x80
#define WTP_GTR      0x04
#define WTP_TTR      0x02
#define WTP_RID      0x01
#define WTP_TVE_TOK  0x04               /* Ack: TID verification */
#define WTP_RESPONDER 0x8000            /* TID bit 15 (7.8.1) */
#define WTP_CLASS_0  0
#define WTP_CLASS_2  2

#define PDU_HEAD 4                      /* room before a request for its header */

static int      udp = -1;
static uint16_t next_tid;
static uint8_t  session;                /* a WSP session is up */
static uint8_t  session_secure;         /* ... over WTLS */
static uint32_t session_id;
static int      secure_conn = -1;       /* the request goes over WTLS conn */

/* An Ack or the Disconnect at SMALL_AT (never two at once), sealed in
 * front of it when secure */
#if FEATURE_WTLS
#define SMALL_AT WTLS_SEND_OVERHEAD
#else
#define SMALL_AT 0
#endif
static uint8_t  small_pdu[SMALL_AT + 10];

/* ---- Datagrams ---- */

int gateway_send(int conn, const uint8_t *buf, int len)
{
    const wap_net_t *net = wap_net();
    uint16_t port = conn == WTLS_CL ? secure_cl_port : secure_co_port;
    if (conn < 0)
        port = conn == -1 ? cl_port : co_port;
    if (!net || !net->udp_send)
        return -1;
    return net->udp_send(udp, wap_gateway_host(), port, buf, len);
}

int gateway_recv(uint8_t *buf, int max, int timeout_ms)
{
    const wap_net_t *net = wap_net();
    if (!net || !net->udp_recv)
        return -1;
    return net->udp_recv(udp, buf, max, timeout_ms);
}

/* To the CL (-1) or CO (-2) port; a secure request is sealed into out
 * (cap bytes, free while it goes), the data kept for a re-transmission */
static int send_pdu(const uint8_t *data, int len, int plain_port, uint8_t *out, int cap)
{
#if FEATURE_WTLS
    if (secure_conn >= 0)
        return wtls_send(secure_conn, data, len, out, cap);
#else
    (void)out;
    (void)cap;
#endif
    return gateway_send(plain_port, data, len);
}

static int receive_pdu(uint8_t *buf, int max)
{
#if FEATURE_WTLS
    if (secure_conn >= 0)
        return wtls_recv(secure_conn, buf, max, WAP_RECV_TIMEOUT_MS);
#endif
    return gateway_recv(buf, max, WAP_RECV_TIMEOUT_MS);
}

/* A request: built in the last WAP_MAX_PDU bytes of the response's
 * buffer (PDU_HEAD of them in front of it) and moved to its end, the
 * replies received in front of it */
#define PDU_ROOM (WAP_MAX_PDU - PDU_HEAD)
_Static_assert(WAP_MAX_BODY >= WAP_MAX_PDU + 512, "a request leaves room for its reply");

typedef struct {
    uint8_t *pdu;                       /* PDU_HEAD bytes free in front */
    int      len;
    uint8_t *reply;                     /* the response's buffer */
    int      reply_cap;                 /* up to the request */
} request_t;

static uint8_t *build_area(const wap_response_t *resp)
{
    return resp->body + WAP_MAX_BODY - WAP_MAX_PDU + PDU_HEAD;
}

/* The request built at pdu (len bytes, -1 none) to the buffer's end */
static int place(request_t *req, wap_response_t *resp, const uint8_t *pdu, int len)
{
    if (len < 0)
        return -1;
    req->pdu = resp->body + WAP_MAX_BODY - len;
    memmove(req->pdu, pdu, (size_t)len);
    req->len = len;
    req->reply = resp->body;
    req->reply_cap = (int)(req->pdu - PDU_HEAD - resp->body);
    if (req->reply_cap > WAP_MAX_PDU)
        req->reply_cap = WAP_MAX_PDU;   /* a reply PDU: what arrives of it */
    return 0;
}

/* ---- WSP: 8.1.2 Variable Length Unsigned Integers ---- */

static int put_uintvar(uint8_t *out, uint32_t val)
{
    uint8_t tmp[5];
    int count = 0;
    do
    {
        tmp[count++] = (uint8_t)(val & 0x7F);
        val >>= 7;
    }
    while (val);
    for (int idx = 0; idx < count; idx++)
        out[idx] = (uint8_t)(tmp[count - 1 - idx] | (idx < count - 1 ? 0x80 : 0));
    return count;
}

/* A uintvar at data[pos..end): its bytes, 0 when it is not whole */
static int get_uintvar(const uint8_t *data, int pos, int end, uint32_t *val)
{
    *val = 0;
    for (int count = 0; count < 5 && pos + count < end; count++)
    {
        *val = *val << 7 | (data[pos + count] & 0x7F);
        if (!(data[pos + count] & 0x80))
            return count + 1;
    }
    return 0;
}

/* ---- Requests (WSP: 8.2.3, 8.4) ---- */

/* The headers every request has; *room the space for them (more than
 * the fixed ones and a content type, WAP_CT_STR_MAX) */
static int common_headers(uint8_t *out, int room, const char *url)
{
    static const uint8_t accept[] = {
#if FEATURE_WML_BINARY
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_APP_WMLC,
#endif
#if FEATURE_WMLS_BINARY
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_APP_WMLSC,
#endif
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_WML,
#if FEATURE_WMLS_TEXT
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_WMLS,
#endif
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_IMG_WBMP,
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_PLAIN,
    };
    const char *only = wap_accept();
    int len;
    if (only)
    {
        /* 8.4.2.7 Accept as Extension-media, the type's text */
        out[0] = SHORT_INT | HDR_ACCEPT;
        len = 1 + (int)strlen(only) + 1;
        memcpy(out + 1, only, (size_t)len - 1);
    }
    else
    {
        len = (int)sizeof(accept);
        memcpy(out, accept, sizeof(accept));
    }
    if (wap_req_opts() & WAP_REQ_NOCACHE)
    {
        out[len++] = SHORT_INT | HDR_CACHE_CONTROL;
        out[len++] = SHORT_INT | 0x00;          /* no-cache */
    }
    out[len++] = SHORT_INT | HDR_USER_AGENT;
    memcpy(out + len, WAP_USER_AGENT, sizeof(WAP_USER_AGENT));
    len += (int)sizeof(WAP_USER_AGENT);
    const char *ref = wap_referer();
    int ref_len = (int)strlen(ref) + 1;
    if (ref_len > 1 && len + 1 + ref_len < room)
    {
        out[len++] = SHORT_INT | HDR_REFERER;
        memcpy(out + len, ref, (size_t)ref_len);
        len += ref_len;
    }
    wap_set_referer(NULL);                      /* one request's */
    uint32_t first, last;
    if (FEATURE_TEXT_PAGES && wap_req_range(&first, &last))
    {
        /* 8.4.2.42 Range: Value-length, Byte-range, two uintvars */
        out[len] = SHORT_INT | HDR_RANGE;
        out[len + 2] = 0x80;
        int range_len = 3 + put_uintvar(out + len + 3, first);
        range_len += put_uintvar(out + len + range_len, last);
        out[len + 1] = (uint8_t)(range_len - 2);
        len += range_len;
    }
    /* 8.4.1.1: Cookie (1.3) by its name, to a gateway whose encoding
     * version is not known, and so its text value (8.4.1.2) */
    int cookie_room = room - len - 8;
    if (cookie_room > 0)
    {
        int cookies = wap_cookie_build_header(url, (char *)out + len + 7, cookie_room);
        if (cookies > 0)
        {
            memcpy(out + len, "Cookie", 7);
            len += 7 + cookies;
            out[len++] = '\0';
        }
    }
    return len;
}

/* 8.2.3.1 Get: the PDU at out; its length or -1 */
static int build_get(uint8_t *out, const char *url)
{
    int url_len = (int)strlen(url);
    if (url_len > WAP_MAX_URL)
        return -1;
    int len = 0;
    out[len++] = PDU_GET;
    len += put_uintvar(out + len, (uint32_t)url_len);
    memcpy(out + len, url, (size_t)url_len);
    len += url_len;
    out[len++] = SHORT_INT | HDR_ACCEPT_CHARSET;
    out[len++] = SHORT_INT | CS_MIB_UTF8;
    return len + common_headers(out + len, PDU_ROOM - len, url);
}

/* 8.2.3.2 Post: the form's Content-Type (8.4.2.24, the general form with
 * its charset), the headers, the body.  The headers are built where they
 * go, past room for the PDU type and two uintvars; the PDU starts where
 * those then begin (*start). */
#define POST_PREFIX_MAX 11
static int build_post(uint8_t *out, const char *url, const char *body, int body_len,
                      uint8_t **start)
{
    int url_len = (int)strlen(url);
    if (url_len > WAP_MAX_URL)
        return -1;
    uint8_t *headers = out + POST_PREFIX_MAX + url_len;
    int len = 3;
    uint16_t mib = cs_mib(wap_req_opts() & WAP_REQ_CS);
    headers[1] = SHORT_INT | WSP_CT_APP_URLENCODED;
    headers[2] = SHORT_INT | PARAM_CHARSET;
    if (mib < 0x80)
    {
        headers[len++] = (uint8_t)(SHORT_INT | mib);
    }
    else
    {
        headers[len++] = 2;                     /* a Long-integer */
        headers[len++] = (uint8_t)(mib >> 8);
        headers[len++] = (uint8_t)mib;
    }
    headers[0] = (uint8_t)(len - 1);
    int room = PDU_ROOM - (int)(headers - out);
    len += common_headers(headers + len, room - len, url);
    if (len + body_len > room)
        return -1;
    memcpy(headers + len, body, (size_t)body_len);
    uint8_t prefix[POST_PREFIX_MAX];
    int prefix_len = 0;
    prefix[prefix_len++] = PDU_POST;
    prefix_len += put_uintvar(prefix + prefix_len, (uint32_t)url_len);
    prefix_len += put_uintvar(prefix + prefix_len, (uint32_t)len);
    *start = headers - url_len - prefix_len;
    memcpy(*start, prefix, (size_t)prefix_len);
    memcpy(*start + prefix_len, url, (size_t)url_len);
    return prefix_len + url_len + len + body_len;
}

/* 8.2.2.1 Connect: version 1.0, the capabilities (8.3), the headers a
 * session keeps (the User-Agent, then what it accepts) */
/* Its Accept and Accept-Charset headers: two bytes each, the WML deck,
 * WBMP, plain text and UTF-8 always, the others when the build has them */
#define CONNECT_ACCEPT_LEN (2 * (4 + FEATURE_WML_BINARY + FEATURE_WMLS_BINARY + FEATURE_WMLS_TEXT))

static int build_connect(uint8_t *out)
{
    static const uint8_t head[] = {
        PDU_CONNECT, 0x10,
        14,                                                           /* CapabilitiesLen */
        1 + sizeof(WAP_USER_AGENT) + CONNECT_ACCEPT_LEN,              /* HeadersLen */
        3, SHORT_INT | 0x00, WAP_MAX_PDU >> 8, WAP_MAX_PDU & 0xFF,   /* Client-SDU */
        3, SHORT_INT | 0x01, WAP_MAX_PDU >> 8, WAP_MAX_PDU & 0xFF,   /* Server-SDU */
        2, SHORT_INT | 0x02, 0x00,                                    /* Protocol options */
        2, SHORT_INT | 0x03, 0x01,                                    /* Method MOR */
        SHORT_INT | HDR_USER_AGENT,
    };
    static const uint8_t accept[] = {
#if FEATURE_WML_BINARY
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_APP_WMLC,
#endif
#if FEATURE_WMLS_BINARY
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_APP_WMLSC,
#endif
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_WML,
#if FEATURE_WMLS_TEXT
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_WMLS,
#endif
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_IMG_WBMP,
        SHORT_INT | HDR_ACCEPT, SHORT_INT | WSP_CT_TEXT_PLAIN,
        SHORT_INT | HDR_ACCEPT_CHARSET, SHORT_INT | CS_MIB_UTF8,
    };
    _Static_assert(1 + sizeof(WAP_USER_AGENT) + sizeof(accept) < 0x80, "the headers' length is one byte");
    _Static_assert(sizeof(accept) == CONNECT_ACCEPT_LEN, "HeadersLen counts the Accept headers");
    int len = (int)sizeof(head);
    memcpy(out, head, sizeof(head));
    memcpy(out + len, WAP_USER_AGENT, sizeof(WAP_USER_AGENT));
    len += (int)sizeof(WAP_USER_AGENT);
    memcpy(out + len, accept, sizeof(accept));
    return len + (int)sizeof(accept);
}

/* ---- Replies (WSP: 8.2.3.3, 8.4.2) ---- */

typedef struct {
    const uint8_t *data;
    int            pos, end;
} reader_t;

/* 8.4.2.2 Value-length: the value's length (cut at end); pos past it */
static int value_length(reader_t *rd)
{
    uint32_t len = rd->data[rd->pos++];
    if (len == LENGTH_QUOTE)
    {
        int count = get_uintvar(rd->data, rd->pos, rd->end, &len);
        if (!count)
            return rd->end - rd->pos;
        rd->pos += count;
    }
    if (len > (uint32_t)(rd->end - rd->pos))
        len = (uint32_t)(rd->end - rd->pos);
    return (int)len;
}

/* Past a value: a Short-integer, a Value-length and its data, or text
 * up to its NUL (8.4.2.1, 8.4.1.2) */
static void skip_value(reader_t *rd)
{
    if (rd->pos >= rd->end)
        return;
    uint8_t first = rd->data[rd->pos];
    if (first & SHORT_INT)
    {
        rd->pos++;
        return;
    }
    if (first <= LENGTH_QUOTE)
    {
        int len = value_length(rd);
        rd->pos += len;
        return;
    }
    while (rd->pos < rd->end && rd->data[rd->pos])
        rd->pos++;
    if (rd->pos < rd->end)
        rd->pos++;
}

/* An Integer-value (8.4.2.3): a Short-integer or a Long-integer */
static uint32_t read_int(reader_t *rd)
{
    uint8_t first = rd->data[rd->pos];
    uint32_t val = 0;
    if (first & SHORT_INT)
    {
        rd->pos++;
        return first & 0x7F;
    }
    if (first > 30)
    {
        skip_value(rd);
        return 0;
    }
    rd->pos++;
    for (int count = 0; count < first && rd->pos < rd->end; count++)
        val = val << 8 | rd->data[rd->pos++];
    return val;
}

/* A Text-string (8.4.2.1) into dst (cap bytes); a quote before it goes */
static void read_text(reader_t *rd, char *dst, int cap)
{
    if (rd->pos < rd->end && rd->data[rd->pos] == '"')
        rd->pos++;
    int start = rd->pos;
    while (rd->pos < rd->end && rd->data[rd->pos])
        rd->pos++;
    int len = rd->pos - start;
    if (len > 0 && len < cap)
    {
        memcpy(dst, rd->data + start, (size_t)len);
        dst[len] = '\0';
    }
    if (rd->pos < rd->end)
        rd->pos++;
}

/* 8.4.2.24 Content-Type: constrained (a Short-integer or text) or the
 * general form (Value-length, the media, its parameters) */
static void content_type(reader_t *rd, wap_response_t *resp)
{
    int end = rd->end;
    int general = rd->data[rd->pos] <= LENGTH_QUOTE;
    if (general)
    {
        int len = value_length(rd);
        end = rd->pos + len;
    }
    reader_t media = { rd->data, rd->pos, end };
    int start = media.pos;
    skip_value(&media);
    uint8_t first = rd->data[start];
    if (first & SHORT_INT)
        resp->content_type = first & 0x7F;
    else if (first >= 32 && media.pos > start && !rd->data[media.pos - 1])
        wap_resp_content_type(resp, (const char *)rd->data + start);
    while (general && media.pos < end)
    {
        /* the parameters: (token, value) pairs; the Charset's a MIBenum */
        uint8_t token = rd->data[media.pos];
        skip_value(&media);
        if (token == (SHORT_INT | PARAM_CHARSET) && media.pos < end)
        {
            reader_t val = media;
            resp->charset = cs_by_mib(read_int(&val));
        }
        skip_value(&media);
    }
    rd->pos = general ? end : media.pos;
}

/* 8.4.2.68 Set-Cookie (binary): its version, name, value, parameters */
static void set_cookie(reader_t *rd, const char *url)
{
    if (rd->pos >= rd->end || rd->data[rd->pos] > LENGTH_QUOTE)
    {
        skip_value(rd);
        return;
    }
    int len = value_length(rd);
    reader_t ck = { rd->data, rd->pos, rd->pos + len };
    rd->pos += len;
    skip_value(&ck);                            /* the cookie version */
    wap_cookie_fields_t *fields = wap_cookie_begin();
    read_text(&ck, fields->name, sizeof(fields->name));
    read_text(&ck, fields->value, sizeof(fields->value));
    while (ck.pos < ck.end)
    {
        uint8_t first = ck.data[ck.pos];
        if (!(first & SHORT_INT))
        {
            /* an Untyped-parameter (8.4.2.4): Expires comes so */
            int name = ck.pos;
            skip_value(&ck);
            int name_len = ck.pos - name - 1;
            if (!fields->expires_s &&
                wap_cookie_expires((const char *)ck.data + name, name_len,
                                   (const char *)ck.data + ck.pos, ck.end - ck.pos))
                fields->remove = 1;
            skip_value(&ck);
            continue;
        }
        ck.pos++;
        uint8_t param = first & 0x7F;
        if (param == PARAM_DOMAIN || param == PARAM_DOMAIN_14)
            read_text(&ck, fields->domain, sizeof(fields->domain));
        else if (param == PARAM_PATH || param == PARAM_PATH_14)
            read_text(&ck, fields->path, sizeof(fields->path));
        else if (param == PARAM_MAX_AGE && ck.pos < ck.end && ck.data[ck.pos] <= 4)
            wap_cookie_max_age(fields, (long)read_int(&ck));
        else if (param == PARAM_MAX_AGE && ck.pos < ck.end && (ck.data[ck.pos] & SHORT_INT))
            wap_cookie_max_age(fields, (long)read_int(&ck));
        else
        {
            if (param == PARAM_SECURE)
                fields->secure = 1;
            skip_value(&ck);
        }
    }
    wap_cookie_commit(fields, url);
}

/* 8.4.2.23 Content-Range: first byte, then the entity's length */
static void content_range(reader_t *rd, wap_response_t *resp)
{
    int len = value_length(rd);
    int end = rd->pos + len;
    uint32_t val;
    int count = get_uintvar(rd->data, rd->pos, end, &val);
    int at = rd->pos + count;
    if (count && at < end && rd->data[at] != 0x80 && get_uintvar(rd->data, at, end, &val))
        resp->size = val;
    rd->pos = end;
}

/* A header by its code (8.4.2.x) */
static void binary_header(reader_t *rd, uint8_t field, wap_response_t *resp, const char *url)
{
    switch (field)
    {
    case HDR_LOCATION:
        read_text(rd, resp->location, sizeof(resp->location));
        break;
    case HDR_CONTENT_LENGTH:
    {
        reader_t val = *rd;
        if (FEATURE_TEXT_PAGES && !resp->size)
            resp->size = read_int(&val);
        skip_value(rd);
        break;
    }
    case HDR_CONTENT_RANGE:
        if (FEATURE_TEXT_PAGES && rd->data[rd->pos] <= LENGTH_QUOTE)
            content_range(rd, resp);
        else
            skip_value(rd);
        break;
    case HDR_SET_COOKIE:
        set_cookie(rd, url);
        break;
    default:
        skip_value(rd);
        break;
    }
}

/* A header by its name (8.4.1.1): Set-Cookie's text value is the HTTP one */
static void text_header(reader_t *rd, const char *url)
{
    int name = rd->pos;
    skip_value(rd);
    int value = rd->pos;
    skip_value(rd);
    int is_set_cookie = value - name == 11 &&
                        ascii_case_equal((const char *)rd->data + name, "set-cookie", 10);
    if (is_set_cookie && rd->pos > value && !rd->data[rd->pos - 1])
        wap_cookie_parse_setcookie((const char *)rd->data + value, url);
}

/* 8.2.3.3 Reply in data[0..len) (the response's buffer): its body moved
 * to the start.  0, or -1 when it is not a Reply */
static int read_reply(uint8_t *data, int len, wap_response_t *resp, const char *url)
{
    if (len < 3 || data[0] != PDU_REPLY)
        return -1;
    resp->status = wsp_status_to_http(data[1]);
    uint32_t headers_len;
    int count = get_uintvar(data, 2, len, &headers_len);
    if (!count)
        return -1;
    int start = 2 + count;
    if (headers_len > (uint32_t)(len - start))
        headers_len = (uint32_t)(len - start);
    reader_t rd = { data, start, start + (int)headers_len };
    if (rd.pos < rd.end)
        content_type(&rd, resp);
    while (rd.pos < rd.end)
    {
        uint8_t first = data[rd.pos];
        if (first & SHORT_INT)
        {
            rd.pos++;
            binary_header(&rd, first & 0x7F, resp, url);
        }
        else if (first >= 32)
        {
            text_header(&rd, url);
        }
        else
        {
            rd.pos++;
        }
    }
    int body = start + (int)headers_len;
    resp->body_len = len - body;
    if (resp->body_len > WAP_MAX_BODY)
        resp->body_len = WAP_MAX_BODY;
    memmove(resp->body, data + body, (size_t)resp->body_len);
    return 0;
}

/* ---- WTP (WAP-224): class 2 transactions on the session port ---- */

static void put_wtp_header(uint8_t *out, uint8_t first, uint16_t tid)
{
    out[0] = first;
    out[1] = (uint8_t)(tid >> 8 & 0x7F);        /* bit 15 clear (7.8.1) */
    out[2] = (uint8_t)tid;
}

static void send_ack(uint16_t tid, uint8_t flags)
{
    uint8_t *ack = small_pdu + SMALL_AT;
    put_wtp_header(ack, (uint8_t)(WTP_ACK << 3 | flags), tid);
    send_pdu(ack, 3, -2, small_pdu, (int)sizeof(small_pdu));
}

/* Where a Result's data starts: past its TPIs (8.2.1) */
static int result_data(const uint8_t *buf, int len)
{
    int pos = 3;
    int more = buf[0] & WTP_CON;
    while (more && pos < len)
    {
        uint8_t tpi = buf[pos];
        more = tpi & WTP_CON;
        if (tpi & 0x04)                         /* a long TPI */
            pos += 2 + (pos + 1 < len ? buf[pos + 1] : 0);
        else
            pos += 1 + (tpi & 0x03);
    }
    return pos;
}

/* 9.5 WTP Initiator: the Invoke of the request (class 2), its Result's
 * data at req->reply: its length, or -1 */
static int transaction(const request_t *req)
{
    uint16_t tid = next_tid++ & 0x7FFF;
    uint8_t *invoke = req->pdu - 4;
    uint8_t *reply = req->reply;
    int cap = req->reply_cap;
    put_wtp_header(invoke, WTP_INVOKE << 3 | WTP_GTR | WTP_TTR, tid);
    invoke[3] = WTP_CLASS_2;
    int invoke_len = req->len + 4;
    uint32_t deadline = wap_millis() + WAP_TOTAL_TIMEOUT_MS;
    int hold_on = 0;
    for (int attempt = 0; attempt < WAP_MAX_RETRIES && !wap_loading_cancelled(); attempt++)
    {
        if (!hold_on && send_pdu(invoke, invoke_len, -2, reply, cap) < 0)
            return -1;
        invoke[0] |= WTP_RID;                   /* 8.2.6: a re-transmission */
        while ((int32_t)(wap_millis() - deadline) < 0 && !wap_loading_cancelled())
        {
            int got = receive_pdu(reply, cap);
            if (got <= 0)
                break;
            if (got < 3 || ((reply[1] << 8 | reply[2]) & 0x7FFF) != tid)
                continue;                       /* another transaction's */
            int type = reply[0] >> 3 & 0x0F;
            if (type == WTP_RESULT)
            {
                send_ack(tid, 0);
                int data = result_data(reply, got);
                memmove(reply, reply + data, (size_t)(got - data));
                return got - data;
            }
            if (type == WTP_ABORT)
                return -1;
            if (type == WTP_ACK && (reply[0] & WTP_TVE_TOK))
                send_ack(tid, WTP_TVE_TOK);     /* 7.9.3: the TID is ours */
            else if (type == WTP_ACK)
                hold_on = 1;                    /* 9.5: the result will come */
        }
    }
    return -1;
}

/* ---- The session (WSP: 8.2.2) ---- */

/* 8.2.2.3 Redirect to another IPv4 gateway (permanent: for the CL port too) */
static int redirect(const uint8_t *data, int len)
{
    if (len < 3)
        return -1;
    int permanent = data[1] & 0x80;
    uint8_t flags = data[2];
    int pos = 3 + (flags & 0x80 ? 1 : 0);      /* a bearer type */
    uint16_t port = co_port;
    if ((flags & 0x40) && pos + 2 <= len)
    {
        port = (uint16_t)(data[pos] << 8 | data[pos + 1]);
        pos += 2;
    }
    if ((flags & 0x3F) != 4 || pos + 4 > len)
        return -1;
    snprintf(gateway_host, sizeof(gateway_host), "%u.%u.%u.%u", data[pos], data[pos + 1],
             data[pos + 2], data[pos + 3]);
    co_port = port;
    if (permanent)
        cl_port = port;
    return 0;
}

WAP_NOINLINE
static int open_session(wap_response_t *resp)
{
    if (session && session_secure != (secure_conn >= 0))
        session = 0;
    if (session)
        return 0;
    request_t req;
    for (int hop = 0; hop <= WAP_MAX_REDIRECTS; hop++)
    {
        uint8_t *out = build_area(resp);
        place(&req, resp, out, build_connect(out));
        int len = transaction(&req);
        if (len <= 0)
            return -1;
        if (resp->body[0] == PDU_REDIRECT && redirect(resp->body, len) == 0)
            continue;
        uint32_t id;
        if (resp->body[0] != PDU_CONNECTREPLY || !get_uintvar(resp->body, 1, len, &id))
            return -1;
        session_id = id;
        session = 1;
        session_secure = secure_conn >= 0;
        return 0;
    }
    return -1;
}

/* 8.2.2.4 Disconnect, best effort (class 0) */
static void close_session(void)
{
    if (!session || udp < 0)
        return;
#if FEATURE_WTLS
    if (session_secure)
    {
        if (!wtls_is_open(WTLS_CO))
        {
            session = 0;
            return;
        }
        secure_conn = WTLS_CO;
    }
#endif
    uint8_t *invoke = small_pdu + SMALL_AT;
    put_wtp_header(invoke, WTP_INVOKE << 3 | WTP_GTR | WTP_TTR, next_tid++);
    invoke[3] = WTP_CLASS_0;
    invoke[4] = PDU_DISCONNECT;
    int len = 5 + put_uintvar(invoke + 5, session_id);
    send_pdu(invoke, len, -2, small_pdu, (int)sizeof(small_pdu));
    session = 0;
    session_id = 0;
    secure_conn = -1;
}

WAP_NOINLINE
static int wsp_post(const char *url, const char *body, int body_len, wap_response_t *resp)
{
    transport_reset(resp);
    if (open_session(resp))
        return -1;
    request_t req;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        uint8_t *start = NULL;
        int len = build_post(build_area(resp), url, body, body_len, &start);
        if (place(&req, resp, start, len))
            return -1;
        len = transaction(&req);
        if (len > 0)
            return read_reply(resp->body, len, resp, url);
        /* the session may be gone: once more in a new one */
        session = 0;
        if (open_session(resp))
            return -1;
    }
    return -1;
}

/* A GET, connectionless: [TID][Get] */
WAP_NOINLINE
static int wsp_get(const char *url, wap_response_t *resp)
{
    transport_reset(resp);
    request_t req;
    uint8_t *out = build_area(resp);
    if (place(&req, resp, out, build_get(out, url)))
        return -1;
    uint8_t tid = (uint8_t)next_tid++;
    uint8_t *datagram = req.pdu - 1;
    datagram[0] = tid;
    uint32_t deadline = wap_millis() + WAP_TOTAL_TIMEOUT_MS;
    for (int attempt = 0; attempt < WAP_MAX_RETRIES && !wap_loading_cancelled(); attempt++)
    {
        if (send_pdu(datagram, req.len + 1, -1, req.reply, req.reply_cap) < 0)
            return -1;
        while ((int32_t)(wap_millis() - deadline) < 0 && !wap_loading_cancelled())
        {
            int got = receive_pdu(req.reply, req.reply_cap);
            if (got <= 0)
                break;
            if (got < 3 || resp->body[0] != tid)
                continue;
            return read_reply(resp->body + 1, got - 1, resp, url);
        }
    }
    return -1;
}

int net_init(const char *gateway, int cl, int co)
{
    if (active)
        return 0;
    const wap_net_t *net = wap_net();
    if (net && net->udp_open)
        udp = net->udp_open(0);
    if (udp < 0)
        return net_init_direct();       /* no UDP: the server direct */
    wap_set_gateway(gateway, (uint16_t)cl);
    co_port = (uint16_t)(co > 0 ? co : WAP_GATEWAY_CO_PORT);
    next_tid = (uint16_t)((wap_millis() & 0x3FFF) | 1);
    transport = WAP_TRANSPORT_GATEWAY;
    active = 1;
    return 0;
}

void net_shutdown(void)
{
#if FEATURE_HTTPS
    http_reset();
#endif
    close_session();
#if FEATURE_WTLS
    wtls_reset();
#endif
    const wap_net_t *net = wap_net();
    if (udp >= 0 && net && net->udp_close)
        net->udp_close(udp);
    udp = -1;
    transport = WAP_TRANSPORT_GATEWAY;
    active = 0;
}

/* Straight to the server (a NULL body: a GET) */
static int direct(const char *url, const char *body, int body_len, wap_response_t *resp)
{
#if FEATURE_HTTP_CLIENT
    return http_request(url, body, body_len, resp);
#else
    (void)url;
    (void)body;
    (void)body_len;
    (void)resp;
    return -WAP_ERR_CONNECT;
#endif
}

/* The gateway did not answer: straight to the server, from now on */
static int gateway_failed(const char *url, const char *body, int body_len,
                          wap_response_t *resp)
{
    if (!FEATURE_HTTP_CLIENT || wap_loading_cancelled())
        return -WAP_ERR_TIMEOUT;
    transport = WAP_TRANSPORT_DIRECT_HTTP;
    return direct(url, body, body_len, resp);
}

#if FEATURE_WTLS
/* Over WTLS when the gateway is set secure or the URL is https:// */
static int wants_wtls(const char *url)
{
    return secure_on || !strncmp(url, "https://", 8);
}

/* The WTLS connection a request goes over: 0, or why not */
static int secure_begin(int conn, wap_response_t *resp)
{
    int status = wtls_open(conn, resp->body, WAP_MAX_BODY);
    if (status == 0)
        secure_conn = conn;
    return status;
}

/* A secure request's end (status: the request's, or the handshake's);
 * https:// may then go straight to the server over TLS, unless the user
 * refused the gateway or cancelled */
static int secure_end(int status, const char *url, const char *body, int body_len,
                      wap_response_t *resp)
{
    if (secure_conn >= 0)
    {
        status = status ? -WAP_ERR_TIMEOUT : 0;
        resp->secure = status == 0;
        secure_conn = -1;
    }
    int may_go_direct = FEATURE_HTTPS && status != -WAP_ERR_SECURITY &&
                        status != -WAP_ERR_CANCELLED && !wap_loading_cancelled() &&
                        !strncmp(url, "https://", 8);
    if (status && may_go_direct)
        status = direct(url, body, body_len, resp);
    return status;
}
#endif

/* Through the gateway, or (once it failed) straight to the server; GET
 * and POST apart, so a GET's stack holds no session */
int net_get(const char *url, wap_response_t *resp)
{
    if (transport == WAP_TRANSPORT_DIRECT_HTTP)
        return direct(url, NULL, 0, resp);
#if FEATURE_WTLS
    if (wants_wtls(url))
    {
        int status = secure_begin(WTLS_CL, resp);
        if (status == 0)
            status = wsp_get(url, resp);
        return secure_end(status, url, NULL, 0, resp);
    }
#endif
    if (wsp_get(url, resp) == 0)
        return 0;
    return gateway_failed(url, NULL, 0, resp);
}

int net_post(const char *url, const char *body, int body_len, wap_response_t *resp)
{
    if (!body)
        body = "";
    if (transport == WAP_TRANSPORT_DIRECT_HTTP)
        return direct(url, body, body_len, resp);
#if FEATURE_WTLS
    if (wants_wtls(url))
    {
        int status = secure_begin(WTLS_CO, resp);
        if (status == 0)
            status = wsp_post(url, body, body_len, resp);
        return secure_end(status, url, body, body_len, resp);
    }
#endif
    if (wsp_post(url, body, body_len, resp) == 0)
        return 0;
    return gateway_failed(url, body, body_len, resp);
}

#else /* only HTTP */

int net_init(const char *gateway, int cl, int co)
{
    (void)gateway;
    (void)cl;
    (void)co;
    return net_init_direct();
}

void net_shutdown(void)
{
#if FEATURE_HTTPS
    http_reset();
#endif
    active = 0;
}

int net_get(const char *url, wap_response_t *resp)
{
    return http_request(url, NULL, 0, resp);
}

int net_post(const char *url, const char *body, int body_len, wap_response_t *resp)
{
    return http_request(url, body ? body : "", body_len, resp);
}

#endif /* FEATURE_WSP_GATEWAY */
#endif /* FEATURE_NET_BUILTIN */
