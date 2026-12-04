/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Oct-2026
 *
 * MicroWAP Browser - Fetching: redirects, cookies, what every request shares
 */
#if !defined(ARDUINO) && !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L         /* clock_gettime */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net/net.h"
#include "text/charset.h"
#include "text/url.h"
#include "wap_scratch.h"

#if defined(ARDUINO)
#include <Arduino.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

/* The clock and the loading flags: offline builds have them too */
static uint8_t loading, cancelled;
#if FEATURE_WAP_NETWORK
static uint8_t last_error;              /* WAP_ERR_*; beside the flags: one word */
#endif

/* The host's clock: Arduino's millis(), Windows' tick count, else the
 * monotonic clock */
uint32_t wap_millis(void)
{
#if defined(ARDUINO)
    return (uint32_t)millis();
#elif defined(_WIN32)
    return (uint32_t)GetTickCount();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)(now.tv_sec * 1000u + (uint32_t)(now.tv_nsec / 1000000));
#endif
}

/* A navigation's loading, from its start to its end (the UI marks it);
 * a cancel lasts until the next one */
void wap_loading_set(int on)
{
    loading = (uint8_t)(on != 0);
    cancelled = 0;
}

int wap_loading_active(void)
{
    return loading;
}

int wap_loading_cancelled(void)
{
    return loading && cancelled;
}

void wap_loading_cancel(void)
{
    if (loading)
        cancelled = 1;
}

#if FEATURE_WAP_NETWORK

_Static_assert(sizeof(wap_cookie_fields_t) <= sizeof(wap_scratch.net),
               "a Set-Cookie fits its scratch");

static const wap_net_t *host_net;
static uint8_t     req_opts = CS_UTF8;
static const char *last_url = "";
static uint32_t    range_at;
static int       (*cert_prompt)(const char *message);
/* The caller's text, which it keeps until the fetch ends (a transport
 * reads it as it builds the request; finish() lets it go) */
static const char *referer;
static const char *accept_only;         /* the caller's too, until it clears it */

/* The URL of a request: a fetch never starts another before it ends */
static char req_url[WAP_MAX_URL];

void wap_set_net(const wap_net_t *net)
{
    host_net = net;
}

const wap_net_t *wap_net(void)
{
    return host_net;
}

uint8_t wap_req_opts(void)
{
    return req_opts;
}

void wap_set_req_opts(uint8_t opts)
{
    req_opts = opts;
}

void wap_set_referer(const char *url)
{
    referer = url;
}

const char *wap_referer(void)
{
    return referer ? referer : "";
}

void wap_set_accept(const char *type)
{
    accept_only = type;
}

const char *wap_accept(void)
{
    return accept_only;
}

int wap_last_error(void)
{
    return last_error;
}

const char *wap_last_url(void)
{
    return last_url;
}

void wap_set_cert_prompt(int (*prompt)(const char *message))
{
    cert_prompt = prompt;
}

int wap_cert_confirm(const char *why, const char *who, char *buf, int cap)
{
    if (who)
        snprintf(buf, (size_t)cap, "%s:\n%s\nContinue?", why, who);
    else
        snprintf(buf, (size_t)cap, "%s\nContinue?", why);
    int accepted = cert_prompt && cert_prompt(buf);
    buf[0] = '\0';
    return accepted;
}

/* ---- Text pages: windows of a file (HTTP / WSP Range) ---- */

void wap_set_range(uint32_t at)
{
    range_at = at;
}

int wap_range_window(void)
{
#if FEATURE_WSP_GATEWAY
    if (net_transport() == WAP_TRANSPORT_GATEWAY)
        return WAP_RANGE_PDU;
#endif
    return WAP_MAX_BODY;
}

int wap_req_range(uint32_t *first, uint32_t *last)
{
    if (!FEATURE_TEXT_PAGES || !range_at)
        return 0;
    uint32_t at = range_at & ~WAP_RANGE_BACK;
    uint32_t window = (uint32_t)wap_range_window();
    if (range_at & WAP_RANGE_BACK)
    {
        *first = at > window ? at - window : 0;
        *last = at - 1;
    }
    else
    {
        *first = at;
        *last = at + window - 1;
    }
    return 1;
}

/* ---- Requests ---- */

/* A request's end: why it failed (a cancel wins), the URL that worked */
static int finish(int status, const char *url)
{
    if (wap_loading_cancelled())
        status = -WAP_ERR_CANCELLED;
    last_error = (uint8_t)(status < 0 ? -status : WAP_ERR_NONE);
    if (status == 0)
        last_url = url;
    referer = NULL;
    return status < 0 ? -1 : 0;
}

/* A transport's failure as an error: -WAP_ERR_*, the bare -1 a connect one */
static int failure(int status)
{
    return status < -1 ? status : -WAP_ERR_CONNECT;
}

static int is_redirect(const wap_response_t *resp)
{
    return resp->status >= 300 && resp->status < 400 && resp->location[0];
}

/* The redirect's target, resolved against the URL it answered (in the
 * reply's body, which is not wanted) */
static void follow(const wap_response_t *resp)
{
    char *target = (char *)resp->body;
    url_resolve(req_url, resp->location, target, WAP_MAX_URL);
    url_to_uri(target, req_url, sizeof(req_url));
}

int wap_get(const char *url, wap_response_t *resp)
{
    if (!net_is_active() || !url || !resp)
        return -1;
    if (wap_loading_cancelled())
        return finish(-WAP_ERR_CANCELLED, NULL);
    if (url != req_url)
        url_to_uri(url, req_url, sizeof(req_url));
    for (int hop = 0; hop <= WAP_MAX_REDIRECTS; hop++)
    {
        int status = net_get(req_url, resp);
        if (status != 0 || wap_loading_cancelled())
            return finish(failure(status), NULL);
        if (!is_redirect(resp))
            return finish(0, req_url);
        follow(resp);
    }
    return finish(-WAP_ERR_REDIRECTS, NULL);
}

int wap_post(const char *url, const char *body, int body_len, wap_response_t *resp)
{
    if (!net_is_active() || !url || !resp)
        return -1;
    if (wap_loading_cancelled())
        return finish(-WAP_ERR_CANCELLED, NULL);
    url_to_uri(url, req_url, sizeof(req_url));
    int status = net_post(req_url, body, body_len, resp);
    if (status != 0)
        return finish(failure(status), NULL);
    if (!is_redirect(resp))
        return finish(0, req_url);
    /* answered with a redirect: a GET of it (RFC 9110: 15.4) */
    follow(resp);
    return wap_get(req_url, resp) | 1;
}

/* WSP: 8.4.2.24 Content type field
 * RFC 9110: 8.3 Content-Type
 * The media type (cut where the parameters start), the charset, and the
 * WSP code of the types the browser reads */
void wap_resp_content_type(wap_response_t *resp, const char *type)
{
    static const char names[] =
        "vnd.wap.wmlc\0" "vnd.wap.wmlscriptc\0" "vnd.wap.wmlscript\0"
        "vnd.wap.wml\0" "text/xml\0" "text/html\0" "vnd.wap.wbmp\0";
    static const uint8_t codes[] = {
        WSP_CT_APP_WMLC, WSP_CT_APP_WMLSC, WSP_CT_TEXT_WMLS, WSP_CT_TEXT_WML,
        WSP_CT_TEXT_WML, WSP_CT_TEXT_HTML, WSP_CT_IMG_WBMP
    };
    resp->charset = cs_from_content_type(type);
    int len = (int)strcspn(type, ";");
    while (len > 0 && type[len - 1] == ' ')
        len--;
    if (len > 0 && len < (int)sizeof(resp->content_type_str))
    {
        memcpy(resp->content_type_str, type, (size_t)len);
        resp->content_type_str[len] = '\0';
    }
    const char *name = names;
    for (int idx = 0; *name; idx++)
    {
        if (strstr(resp->content_type_str, name))
        {
            resp->content_type = codes[idx];
            return;
        }
        name += strlen(name) + 1;
    }
}

/* ---- Cookies (RFC 6265: 5 User Agent Requirements) ---- */

#define COOKIE_SECURE    1
#define COOKIE_HOST_ONLY 2

typedef struct {
    char     name[WAP_COOKIE_NAME_MAX];
    char     value[WAP_COOKIE_VAL_MAX];
    char     domain[WAP_COOKIE_DOMAIN_MAX];
    char     path[WAP_COOKIE_PATH_MAX];
    uint32_t expires_s;                 /* wap_millis() seconds, 0 session */
    uint8_t  flags;
    uint8_t  used;
    uint16_t age;                       /* uses since its last; the oldest goes */
} cookie_t;

static cookie_t cookie_jar[WAP_MAX_COOKIES];

WAP_NOINLINE
static uint32_t now_s(void)
{
    return wap_millis() / 1000;
}

static int expired(const cookie_t *cookie)
{
    return cookie->expires_s && (int32_t)(now_s() - cookie->expires_s) >= 0;
}

static void age_all(void)
{
    for (int idx = 0; idx < WAP_MAX_COOKIES; idx++)
        if (cookie_jar[idx].age < UINT16_MAX)
            cookie_jar[idx].age++;
}

void wap_cookie_clear_all(void)
{
    memset(cookie_jar, 0, sizeof(cookie_jar));
}

/* The host of an http(s) URL: its start, *len (0: none) */
static const char *url_host(const char *url, int *len)
{
    int skip = 0;
    if (!strncmp(url, "http://", 7))
        skip = 7;
    else if (!strncmp(url, "https://", 8))
        skip = 8;
    *len = skip ? (int)strcspn(url + skip, "/:?#") : 0;
    return url + skip;
}

/* The path after a host: its start, *len (none: "/") */
static const char *url_path(const char *after_host, int *len)
{
    const char *path = after_host + strcspn(after_host, "/?#");
    if (*path != '/')
        path = "/";
    *len = (int)strcspn(path, "?#");
    return path;
}

/* 5.1.4 the default path: up to the path's last '/' ("/" for none) */
static int path_dir(const char *path, int len)
{
    while (--len > 0 && path[len] != '/')
        ;
    return len ? len : 1;
}

/* 5.1.3 Domain Matching (host_only: the host itself) */
static int domain_matches(const char *domain, const char *host, int host_len, int host_only)
{
    int len = (int)strlen(domain);
    if (len > host_len || !ascii_case_equal(host + host_len - len, domain, len))
        return 0;
    if (len == host_len)
        return 1;
    /* a suffix on a label boundary, and not of an IP address */
    char last = host[host_len - 1];
    return !host_only && host[host_len - len - 1] == '.' && !(last >= '0' && last <= '9');
}

/* 5.1.4 Paths and Path-Match */
static int path_matches(const char *cookie_path, const char *path, int len)
{
    int cookie_len = (int)strlen(cookie_path);
    if (cookie_len > len || strncmp(path, cookie_path, (size_t)cookie_len))
        return 0;
    return cookie_len == len || cookie_path[cookie_len - 1] == '/' || path[cookie_len] == '/';
}

/* The cookie of (name, domain, path) for url; with `create` a new one
 * (in a free slot, else the least used one's).  NULL when the domain is
 * not one url's host may set (5.3 step 6). */
static cookie_t *cookie_slot(const char *name, const char *domain, const char *path,
                             const char *url, int create)
{
    int host_len, path_len, domain_len;
    const char *host = url_host(url, &host_len);
    int flags = 0;
    if (domain && *domain == '.')
        domain++;
    if (domain && *domain)
    {
        if (!domain_matches(domain, host, host_len, 0))
            return NULL;
        domain_len = (int)strlen(domain);
    }
    else
    {
        domain = host;
        domain_len = host_len;
        flags = COOKIE_HOST_ONLY;
    }
    if (!domain_len || domain_len >= WAP_COOKIE_DOMAIN_MAX)
        return NULL;
    if (path && *path == '/')
    {
        path_len = (int)strlen(path);
    }
    else
    {
        path = url_path(host + host_len, &path_len);
        path_len = path_dir(path, path_len);
    }
    while (path_len >= WAP_COOKIE_PATH_MAX)
        path_len = path_dir(path, path_len);
    int free_slot = -1, oldest = 0;
    for (int idx = 0; idx < WAP_MAX_COOKIES; idx++)
    {
        cookie_t *cookie = &cookie_jar[idx];
        if (cookie->used && expired(cookie))
            cookie->used = 0;
        if (!cookie->used)
        {
            if (free_slot < 0)
                free_slot = idx;
            continue;
        }
        if (cookie->age > cookie_jar[oldest].age)
            oldest = idx;
        int same_name = !strcmp(cookie->name, name);
        int same_domain = ascii_case_equal(cookie->domain, domain, domain_len) &&
                          !cookie->domain[domain_len];
        int same_path = !strncmp(cookie->path, path, (size_t)path_len) &&
                        !cookie->path[path_len];
        if (same_name && same_domain && same_path)
        {
            cookie->flags = (uint8_t)flags;
            return cookie;
        }
    }
    if (!create)
        return NULL;
    cookie_t *cookie = &cookie_jar[free_slot < 0 ? oldest : free_slot];
    memset(cookie, 0, sizeof(*cookie));
    cookie->used = 1;
    snprintf(cookie->name, sizeof(cookie->name), "%s", name);
    memcpy(cookie->domain, domain, (size_t)domain_len);
    memcpy(cookie->path, path, (size_t)path_len);
    cookie->flags = (uint8_t)flags;
    return cookie;
}

void wap_cookie_set(const char *name, const char *value, const char *domain,
                    const char *path, uint32_t expires_s, int secure, const char *url)
{
    if (!name || !name[0])
        return;
    age_all();
    cookie_t *cookie = cookie_slot(name, domain, path, url, 1);
    if (!cookie)
        return;
    snprintf(cookie->value, sizeof(cookie->value), "%s", value ? value : "");
    cookie->expires_s = expires_s;
    if (secure)
        cookie->flags |= COOKIE_SECURE;
    cookie->age = 0;
}

void wap_cookie_delete(const char *name, const char *domain, const char *path,
                       const char *url)
{
    cookie_t *cookie = cookie_slot(name, domain, path, url, 0);
    if (cookie)
        cookie->used = 0;
}

/* 5.4 The Cookie Header */
int wap_cookie_build_header(const char *url, char *buf, int cap)
{
    int host_len, path_len;
    const char *host = url_host(url, &host_len);
    if (!host_len)
        return 0;
    const char *path = url_path(host + host_len, &path_len);
    int is_https = !strncmp(url, "https://", 8);
    int len = 0;
    age_all();
    for (int idx = 0; idx < WAP_MAX_COOKIES; idx++)
    {
        cookie_t *cookie = &cookie_jar[idx];
        if (!cookie->used)
            continue;
        if (expired(cookie))
        {
            cookie->used = 0;
            continue;
        }
        if (!domain_matches(cookie->domain, host, host_len, cookie->flags & COOKIE_HOST_ONLY))
            continue;
        if (!path_matches(cookie->path, path, path_len))
            continue;
        if ((cookie->flags & COOKIE_SECURE) && !is_https)
            continue;
        int need = snprintf(buf + len, (size_t)(cap - len), "%s%s=%s", len ? "; " : "",
                            cookie->name, cookie->value);
        if (need <= 0 || len + need >= cap)
            break;
        len += need;
        cookie->age = 0;
    }
    if (len < cap)
        buf[len] = '\0';
    return len;
}

/* An Expires attribute: dated before 2000 (its four-digit year), the
 * cookie is in the past (5.2.1, read loosely) */
int wap_cookie_expires(const char *name, int name_len, const char *val, int val_len)
{
    if (name_len != 7 || !ascii_case_equal(name, "expires", 7))
        return 0;
    for (int pos = 0; pos + 3 < val_len && val[pos]; pos++)
    {
        int digits = 0;
        while (digits < 5 && pos + digits < val_len && val[pos + digits] >= '0' &&
               val[pos + digits] <= '9')
            digits++;
        if (digits != 4)
        {
            pos += digits;
            continue;
        }
        int year = atoi(val + pos);
        return year >= 1601 && year < 2000;
    }
    return 0;
}

wap_cookie_fields_t *wap_cookie_begin(void)
{
    wap_cookie_fields_t *fields = (wap_cookie_fields_t *)(void *)wap_scratch.net;
    memset(fields, 0, sizeof(*fields));
    return fields;
}

/* 5.2.2 Max-Age: zero or less removes the cookie */
void wap_cookie_max_age(wap_cookie_fields_t *fields, long seconds)
{
    if (seconds <= 0)
    {
        fields->remove = 1;
        return;
    }
    uint32_t at = now_s() + (uint32_t)seconds;
    fields->expires_s = at ? at : 1;
    fields->remove = 0;
}

void wap_cookie_commit(const wap_cookie_fields_t *fields, const char *url)
{
    if (!fields->name[0])
        return;
    if (fields->remove)
        wap_cookie_delete(fields->name, fields->domain, fields->path, url);
    else
        wap_cookie_set(fields->name, fields->value, fields->domain, fields->path,
                       fields->expires_s, fields->secure, url);
}

static const char *skip_blanks(const char *at)
{
    while (*at == ' ' || *at == '\t')
        at++;
    return at;
}

static int is_trailing_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

/* text[0..len) into a field of `cap` bytes (when it fits) */
static void copy_field(char *field, int cap, const char *text, int len)
{
    if (len > 0 && len < cap)
    {
        memcpy(field, text, (size_t)len);
        field[len] = '\0';
    }
}

/* One attribute of a Set-Cookie (5.2) */
static void cookie_attribute(wap_cookie_fields_t *fields, const char *name, int name_len,
                             const char *val, int val_len, int *max_age, int *in_past)
{
    if (name_len == 6 && ascii_case_equal(name, "domain", 6) && val)
    {
        copy_field(fields->domain, sizeof(fields->domain), val, val_len);
    }
    else if (name_len == 4 && ascii_case_equal(name, "path", 4) && val)
    {
        copy_field(fields->path, sizeof(fields->path), val, val_len);
    }
    else if (name_len == 6 && ascii_case_equal(name, "secure", 6))
    {
        fields->secure = 1;
    }
    else if (name_len == 7 && ascii_case_equal(name, "max-age", 7) && val && val_len > 0)
    {
        *max_age = 1;
        wap_cookie_max_age(fields, strtol(val, NULL, 10));
    }
    else if (val && wap_cookie_expires(name, name_len, val, val_len))
    {
        *in_past = 1;
    }
}

/* 5.2 The Set-Cookie Header */
void wap_cookie_parse_setcookie(const char *value, const char *url)
{
    if (!value || !value[0] || !url)
        return;
    wap_cookie_fields_t *fields = wap_cookie_begin();
    const char *at = skip_blanks(value);
    const char *eq = strchr(at, '=');
    if (!eq)
        return;
    int name_len = (int)(eq - at);
    while (name_len > 0 && is_trailing_space(at[name_len - 1]))
        name_len--;
    if (name_len <= 0 || name_len >= WAP_COOKIE_NAME_MAX)
        return;
    memcpy(fields->name, at, (size_t)name_len);
    at = skip_blanks(eq + 1);
    int val_len = (int)strcspn(at, ";");
    const char *next = at + val_len;
    while (val_len > 0 && is_trailing_space(at[val_len - 1]))
        val_len--;
    if (val_len >= WAP_COOKIE_VAL_MAX)
        val_len = WAP_COOKIE_VAL_MAX - 1;
    memcpy(fields->value, at, (size_t)val_len);
    int max_age = 0, in_past = 0;
    for (at = next; *at; )
    {
        at = skip_blanks(*at == ';' ? at + 1 : at);
        if (!*at)
            break;
        const char *attr = at;
        int attr_len = (int)strcspn(attr, "=;");
        at += attr_len;
        while (attr_len > 0 && attr[attr_len - 1] == ' ')
            attr_len--;
        const char *attr_val = NULL;
        int attr_val_len = 0;
        if (*at == '=')
        {
            attr_val = skip_blanks(at + 1);
            attr_val_len = (int)strcspn(attr_val, ";");
            at = attr_val + attr_val_len;
            while (attr_val_len > 0 && is_trailing_space(attr_val[attr_val_len - 1]))
                attr_val_len--;
        }
        cookie_attribute(fields, attr, attr_len, attr_val, attr_val_len, &max_age, &in_past);
    }
    if (!max_age && in_past)
        fields->remove = 1;             /* 5.3: Max-Age wins over Expires */
    wap_cookie_commit(fields, url);
}

#endif /* FEATURE_WAP_NETWORK */
