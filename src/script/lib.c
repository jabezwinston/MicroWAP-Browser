/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - The WMLScript standard libraries (WMLScript Libraries:
 * 7-12) and the Console extension
 *
 * Each function's parameters are one letter each in `signatures`: the
 * dispatcher converts every argument to its type first (6.2) and an
 * argument that is invalid, or cannot be converted, makes the result
 * invalid (6.3); the functions see only values of their types.
 */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "script/wmls.h"
#include "script/lib.h"
#include "text/charset.h"
#include "text/url.h"
#include "text/utf8.h"

#if FEATURE_WMLS

/* Parameter types:
 *   S a string          N a number (integer if it can be, else float)
 *   I an index: a number, a float cut by Float.int()
 *   F a float           A anything but invalid
 *   a anything, invalid too        s a string, invalid as "invalid"
 * One packed list per library, a function per entry, in function-ID order */
static const char *const signatures[LIB_COUNT] = {
    /* Lang: abs min max parseInt parseFloat isInt isFloat maxInt minInt
     * float exit abort random seed characterSet */
    "N\0NN\0NN\0S\0S\0a\0a\0\0\0\0a\0s\0I\0I\0\0",
    /* Float: int floor ceil pow round sqrt maxFloat minFloat */
    "N\0N\0N\0NN\0N\0F\0\0\0",
    /* String: length isEmpty charAt subString find replace elements
     * elementAt removeAt replaceAt insertAt squeeze trim compare toString
     * format */
    "S\0S\0SI\0SII\0SS\0SSS\0SS\0SIS\0SIS\0SSIS\0SSIS\0S\0S\0SS\0a\0SA\0",
    /* URL: isValid getScheme getHost getPort getPath getParameters getQuery
     * getFragment getBase getReferer resolve escapeString unescapeString
     * loadString */
    "S\0S\0S\0S\0S\0S\0S\0S\0\0\0SS\0S\0S\0SS\0",
    /* WMLBrowser: getVar setVar go prev newContext getCurrentCard refresh */
    "S\0SS\0S\0\0\0\0\0",
    /* Dialogs: prompt confirm alert */
    "SS\0SSS\0S\0",
    /* Console: print println */
#if FEATURE_WMLS_CONSOLE
    "a\0a\0",
#else
    "",
#endif
};
/* Functions per library (an entry may be empty: count, don't walk) */
static const uint8_t function_count[LIB_COUNT] = {
    15, 8, 16, 14, 7, 3, FEATURE_WMLS_CONSOLE ? 2 : 0
};

static const char *signature(unsigned lib, unsigned func)
{
    if (lib >= LIB_COUNT || func >= function_count[lib])
        return NULL;
    const char *entry = signatures[lib];
    for (unsigned skip = 0; skip < func; skip++)
        entry += strlen(entry) + 1;
    return entry;
}

int wmls_lib_argc(unsigned lib, unsigned func)
{
    const char *sig = signature(lib, func);
    if (!sig)
        return -1;
    return (int)strlen(sig);
}

/* ---- Strings ---- */

/* A string being made at the top of the runtime pool */
typedef struct {
    wmls_vm_t *vm;
    char      *buf;
    int        len, cap;
    int        full;
} out_t;

static void out_begin(out_t *out, wmls_vm_t *vm)
{
    out->vm = vm;
    out->buf = vm->rt + vm->rt_used;
    out->len = 0;
    out->cap = WMLS_RT_POOL - vm->rt_used - 1;
    out->full = 0;
}

static void out_put(out_t *out, const char *str, int len)
{
    if (out->len + len > out->cap)
    {
        out->full = 1;
        return;
    }
    memmove(out->buf + out->len, str, (size_t)len);
    out->len += len;
}

static void out_str(out_t *out, const char *str)
{
    out_put(out, str, (int)strlen(str));
}

static wmls_val_t out_end(out_t *out)
{
    if (out->full)
    {
        out->vm->error = WMLS_E_MEMORY;
        return wmls_invalid();
    }
    const char *str = wmls_new_string(out->vm, out->buf, out->len);
    if (!str)
        return wmls_invalid();
    return wmls_str(str);
}

/* A new string of str[0..len) */
static wmls_val_t new_str(wmls_vm_t *vm, const char *str, int len)
{
    const char *made = wmls_new_string(vm, str, len);
    if (!made)
        return wmls_invalid();
    return wmls_str(made);
}

static int str_chars(const char *str)
{
    return utf8_count(str, -1);
}

/* The white space of squeeze and trim (WMLScript Libraries: 9.12, 9.13) */
static int is_white(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ||
           ch == '\v' || ch == '\f';
}

/* ---- Lang (WMLScript Libraries: 7) ---- */

static double num_of(const wmls_val_t *val)
{
    if (val->type == WMLS_FLOAT)
        return val->as.real;
    return val->as.integer;
}

/* 7.2 min, 7.3 max: the first of two equal numbers is the one kept */
static wmls_val_t min_max(const wmls_val_t *args, int want_max)
{
    double left = num_of(&args[0]), right = num_of(&args[1]);
    int pick_right = want_max ? right > left : right < left;
    return args[pick_right];
}

/* 7.4 parseInt: leading white space, a sign, digits up to the first
 * other character; invalid without digits or past 32 bits */
static wmls_val_t parse_int(const char *str)
{
    while (is_white(*str))
        str++;
    const char *start = str;
    if (*str == '+' || *str == '-')
        str++;
    if (*str < '0' || *str > '9')
        return wmls_invalid();
    char *end;
    long long num = strtoll(start, &end, 10);
    if (num < INT32_MIN || num > INT32_MAX)
        return wmls_invalid();
    return wmls_int((int32_t)num);
}

/* 7.5 parseFloat: the longest floating-point literal at the start */
static wmls_val_t parse_float(const char *str)
{
    if (!wmls_float())
        return wmls_invalid();
    while (is_white(*str))
        str++;
    const char *at = str;
    if (*at == '+' || *at == '-')
        at++;
    int digits = 0;
    while (*at >= '0' && *at <= '9')
        at++, digits++;
    if (*at == '.')
    {
        at++;
        while (*at >= '0' && *at <= '9')
            at++, digits++;
    }
    if (!digits)
        return wmls_invalid();
    if (*at == 'e' || *at == 'E')
    {
        const char *exp = at + 1;
        if (*exp == '+' || *exp == '-')
            exp++;
        if (*exp >= '0' && *exp <= '9')
        {
            while (*exp >= '0' && *exp <= '9')
                exp++;
            at = exp;
        }
    }
    char buf[64];
    int len = (int)(at - str);
    if (len >= (int)sizeof(buf))
        len = (int)sizeof(buf) - 1;
    memcpy(buf, str, (size_t)len);
    buf[len] = '\0';
    return wmls_real(strtod(buf, NULL));
}

/* 7.13 random: 0..value.  After 7.14 seed, a repeatable sequence (the
 * Park-Miller minimal standard generator), else libc's rand(). */
static wmls_val_t random_upto(wmls_vm_t *vm, int32_t limit)
{
    if (limit < 0)
        return wmls_invalid();
    if (limit == 0)
        return wmls_int(0);
    double unit;
    if (vm->rng == 0)
    {
        unit = (double)rand() / ((double)RAND_MAX + 1.0);
    }
    else
    {
        vm->rng = (int32_t)(((int64_t)vm->rng * 16807) % 2147483647);
        unit = (vm->rng - 1) / 2147483646.0;
    }
    return wmls_int((int32_t)floor(unit * ((double)limit + 1.0)));
}

WAP_NOINLINE
static wmls_val_t lang(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    wmls_val_t val;
    switch (func)
    {
    case 0:                                     /* abs */
        if (args[0].type == WMLS_FLOAT)
            return wmls_real(fabs(args[0].as.real));
        if (args[0].as.integer == INT32_MIN)
            return wmls_invalid();
        return wmls_int(abs(args[0].as.integer));
    case 1:                                     /* min */
    case 2:                                     /* max */
        return min_max(args, func == 2);
    case 3:                                     /* parseInt */
        return parse_int(args[0].as.string);
    case 4:                                     /* parseFloat */
        return parse_float(args[0].as.string);
    case 5:                                     /* isInt */
    case 6:                                     /* isFloat */
    {
        if (args[0].type == WMLS_INVALID)
            return wmls_invalid();
        const char *str = wmls_to_str(vm, &args[0]);
        if (!str)
            return wmls_invalid();
        val = func == 5 ? parse_int(str) : parse_float(str);
        return wmls_bool(val.type != WMLS_INVALID);
    }
    case 7:                                     /* maxInt */
        return wmls_int(INT32_MAX);
    case 8:                                     /* minInt */
        return wmls_int(INT32_MIN);
    case 9:                                     /* float */
        return wmls_bool(wmls_float());
    case 10:                                    /* exit */
        vm->result = args[0];
        vm->error = WMLS_E_EXIT;
        return args[0];
    case 11:                                    /* abort */
        vm->result = args[0];
        vm->error = WMLS_E_ABORT;
        return args[0];
    case 12:                                    /* random */
        return random_upto(vm, args[0].as.integer);
    case 13:                                    /* seed */
        if (args[0].as.integer >= 0)
            vm->rng = args[0].as.integer % 2147483646 + 1;
        else
            vm->rng = rand() % 2147483646 + 1;
        return wmls_str("");
    default:                                    /* characterSet */
        return wmls_int(CS_MIB_UTF8);
    }
}

/* ---- Float (WMLScript Libraries: 8) ---- */

/* An integer result of a float function: invalid outside 32 bits */
static wmls_val_t int_of(double num)
{
    if (num < INT32_MIN || num > INT32_MAX)
        return wmls_invalid();
    return wmls_int((int32_t)num);
}

static wmls_val_t float_lib(unsigned func, const wmls_val_t *args)
{
    if (!wmls_float())
        return wmls_invalid();                  /* 6.4 integer-only devices */
    double num = num_of(&args[0]);
    switch (func)
    {
    case 0:                                     /* int */
        return int_of(trunc(num));
    case 1:                                     /* floor */
        return int_of(floor(num));
    case 2:                                     /* ceil */
        return int_of(ceil(num));
    case 3:                                     /* pow */
    {
        double power = num_of(&args[1]);
        if (num == 0 && power < 0)
            return wmls_invalid();
        if (num < 0 && power != trunc(power))
            return wmls_invalid();
        return wmls_real(pow(num, power));
    }
    case 4:                                     /* round: half up */
        return int_of(floor(num + 0.5));
    case 5:                                     /* sqrt */
        if (num < 0)
            return wmls_invalid();
        return wmls_real(sqrt(num));
    case 6:                                     /* maxFloat */
        return wmls_real(FLT_MAX);
    default:                                    /* minFloat */
        return wmls_real(FLT_MIN);
    }
}

/* ---- String (WMLScript Libraries: 9) ---- */

/* The separator: the first character of sep, into out (5 bytes); 0
 * when sep is empty */
static int separator(const char *sep, char *out)
{
    if (!*sep)
        return 0;
    uint32_t cp;
    int len = utf8_dec(sep, (int)strlen(sep), &cp);
    memcpy(out, sep, (size_t)len);
    out[len] = '\0';
    return 1;
}

/* Elements of str separated by sep */
static int element_count(const char *str, const char *sep)
{
    int count = 1;
    int sep_len = (int)strlen(sep);
    for (const char *hit = strstr(str, sep); hit; hit = strstr(hit + sep_len, sep))
        count++;
    return count;
}

/* Element idx of str (clamped to the elements there are): its start,
 * its length in *len */
static const char *element_at(const char *str, int idx, const char *sep, int *len)
{
    int count = element_count(str, sep);
    if (idx < 0)
        idx = 0;
    if (idx >= count)
        idx = count - 1;
    int sep_len = (int)strlen(sep);
    const char *at = str;
    for (; idx > 0; idx--)
        at = strstr(at, sep) + sep_len;
    const char *end = strstr(at, sep);
    if (!end)
        end = at + strlen(at);
    *len = (int)(end - at);
    return at;
}

/* 9.8 elementAt, 9.9 removeAt, 9.10 replaceAt, 9.11 insertAt */
static wmls_val_t element_op(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    const char *str = args[0].as.string;
    int takes_item = func == 9 || func == 10;
    int sep_arg = takes_item ? 3 : 2;
    int idx = takes_item ? args[2].as.integer : args[1].as.integer;
    char sep[5];
    if (!separator(args[sep_arg].as.string, sep))
        return wmls_invalid();
    int sep_len = (int)strlen(sep);
    int count = element_count(str, sep);
    int len;
    const char *elem = element_at(str, idx, sep, &len);
    if (func == 7)                              /* elementAt */
        return new_str(vm, elem, len);
    out_t out;
    out_begin(&out, vm);
    int head = (int)(elem - str);
    const char *rest = elem + len;
    if (func == 8)
    { /* removeAt */
        if (count == 1)
            return wmls_str("");
        if (*rest)
            rest += sep_len;                    /* the separator after it */
        else
            head -= sep_len;                    /* the last: the one before */
        out_put(&out, str, head);
        out_str(&out, rest);
        return out_end(&out);
    }
    const char *item = args[1].as.string;
    if (func == 9)
    { /* replaceAt */
        out_put(&out, str, head);
        out_str(&out, item);
        out_str(&out, rest);
        return out_end(&out);
    }
    /* insertAt: before element idx; past the last one, after it */
    if (!*str)
        return wmls_str(item);
    if (idx >= count)
    {
        out_str(&out, str);
        out_str(&out, sep);
        out_str(&out, item);
        return out_end(&out);
    }
    out_put(&out, str, head);
    out_str(&out, item);
    out_str(&out, sep);
    out_str(&out, elem);
    return out_end(&out);
}

/* 9.12 squeeze: each run of white space as one space; 9.13 trim */
static wmls_val_t squeeze_trim(wmls_vm_t *vm, const char *str, int trim)
{
    out_t out;
    out_begin(&out, vm);
    if (trim)
    {
        while (is_white(*str))
            str++;
        int len = (int)strlen(str);
        while (len > 0 && is_white(str[len - 1]))
            len--;
        out_put(&out, str, len);
        return out_end(&out);
    }
    for (; *str; str++)
    {
        if (!is_white(*str))
        {
            out_put(&out, str, 1);
            continue;
        }
        out_put(&out, " ", 1);
        while (is_white(str[1]))
            str++;
    }
    return out_end(&out);
}

/* 9.4 find: the character index of the first match, -1 for none; ""
 * is found at 0 (by choice: the spec says invalid) */
static wmls_val_t find(const char *str, const char *sub)
{
    const char *hit = strstr(str, sub);
    if (!hit)
        return wmls_int(-1);
    return wmls_int(utf8_count(str, (int)(hit - str)));
}

/* 9.6 replace: every match of old by new */
static wmls_val_t replace(wmls_vm_t *vm, const char *str, const char *old, const char *new_str)
{
    int old_len = (int)strlen(old);
    if (!old_len)
        return wmls_invalid();
    out_t out;
    out_begin(&out, vm);
    for (const char *hit; (hit = strstr(str, old)) != NULL; str = hit + old_len)
    {
        out_put(&out, str, (int)(hit - str));
        out_str(&out, new_str);
    }
    out_str(&out, str);
    return out_end(&out);
}

/* 9.15 format: the first specifier %[width][.precision]type of d, f or
 * s takes the value; the later ones are dropped; "%%" is '%' */
static int read_count(const char **at)
{
    int num = 0;
    while (**at >= '0' && **at <= '9')
        num = num * 10 + (*(*at)++ - '0');
    return num;
}

/* One specifier's text for the value into buf; -1 when it can't be */
static int format_one(wmls_vm_t *vm, char type, int width, int prec,
                      const wmls_val_t *val, char *buf, int cap)
{
    int32_t num;
    double real;
    if (type == 'd')
    {
        wmls_val_t conv = *val;
        if (conv.type == WMLS_FLOAT)
            conv = wmls_int((int32_t)trunc(conv.as.real));
        if (!wmls_to_int(&conv, &num))
            return -1;
        if (prec >= 0)
            return snprintf(buf, (size_t)cap, "%*.*ld", width, prec, (long)num);
        return snprintf(buf, (size_t)cap, "%*ld", width, (long)num);
    }
    if (type == 'f')
    {
        if (!wmls_float() || !wmls_to_real(val, &real))
            return -1;
        return snprintf(buf, (size_t)cap, "%*.*f", width, prec < 0 ? 6 : prec, real);
    }
    /* 's': width and precision count characters */
    const char *str = wmls_to_str(vm, val);
    if (!str)
        return -1;
    int bytes = (int)strlen(str);
    if (prec >= 0)
        bytes = utf8_offset(str, prec);
    int pad = prec < 0 ? width - utf8_count(str, bytes) : 0;
    int len = 0;
    for (; pad > 0 && len < cap - 1; pad--)
        buf[len++] = ' ';
    if (len + bytes > cap - 1)
        bytes = cap - 1 - len;
    memcpy(buf + len, str, (size_t)bytes);
    len += bytes;
    buf[len] = '\0';
    return len;
}

static wmls_val_t format(wmls_vm_t *vm, const char *fmt, const wmls_val_t *val)
{
    out_t out;
    int used = 0;
    char text[96];
    int text_len = -1;
    /* the value's text first: building it may add to the pool */
    for (const char *at = fmt; *at; at++)
    {
        if (*at != '%' || at[1] == '%')
        {
            at += *at == '%';
            continue;
        }
        at++;
        int width = read_count(&at), prec = -1;
        if (*at == '.')
        {
            at++;
            prec = read_count(&at);
        }
        if (*at != 'd' && *at != 'f' && *at != 's')
            return wmls_invalid();
        if (!used)
        {
            text_len = format_one(vm, *at, width, prec, val, text, sizeof(text));
            if (text_len < 0)
                return wmls_invalid();
            used = 1;
        }
    }
    out_begin(&out, vm);
    used = 0;
    for (const char *at = fmt; *at; at++)
    {
        if (*at != '%')
        {
            out_put(&out, at, 1);
            continue;
        }
        if (at[1] == '%')
        {
            out_put(&out, "%", 1);
            at++;
            continue;
        }
        at++;
        read_count(&at);
        if (*at == '.')
        {
            at++;
            read_count(&at);
        }
        if (!used && text_len >= 0)
            out_put(&out, text, text_len);
        used = 1;
    }
    return out_end(&out);
}

WAP_NOINLINE
static wmls_val_t string_lib(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    const char *str = args[0].as.string;
    switch (func)
    {
    case 0:                                     /* length */
        return wmls_int(str_chars(str));
    case 1:                                     /* isEmpty */
        return wmls_bool(!*str);
    case 2:                                     /* charAt */
    {
        int idx = args[1].as.integer;
        if (idx < 0 || idx >= str_chars(str))
            return wmls_str("");
        int at = utf8_offset(str, idx);
        return new_str(vm, str + at, utf8_offset(str, idx + 1) - at);
    }
    case 3:                                     /* subString */
    {
        int start = args[1].as.integer, len = args[2].as.integer;
        if (start < 0)
            start = 0;
        if (len <= 0 || start >= str_chars(str))
            return wmls_str("");
        int from = utf8_offset(str, start);
        int to = utf8_offset(str + from, len);
        return new_str(vm, str + from, to);
    }
    case 4:                                     /* find */
        return find(str, args[1].as.string);
    case 5:                                     /* replace */
        return replace(vm, str, args[1].as.string, args[2].as.string);
    case 6:                                     /* elements */
    {
        char sep[5];
        if (!separator(args[1].as.string, sep))
            return wmls_invalid();
        return wmls_int(element_count(str, sep));
    }
    case 7:                                     /* elementAt */
    case 8:                                     /* removeAt */
    case 9:                                     /* replaceAt */
    case 10:                                    /* insertAt */
        return element_op(vm, func, args);
    case 11:                                    /* squeeze */
    case 12:                                    /* trim */
        return squeeze_trim(vm, str, func == 12);
    case 13:                                    /* compare */
    {
        int order = strcmp(str, args[1].as.string);
        return wmls_int((order > 0) - (order < 0));
    }
    case 14:                                    /* toString */
        if (args[0].type == WMLS_INVALID)
            return wmls_str("invalid");
        str = wmls_to_str(vm, &args[0]);
        return str ? wmls_str(str) : wmls_invalid();
    default:                                    /* format */
        return format(vm, str, &args[1]);
    }
}

/* ---- URL (WMLScript Libraries: 10) ---- */

enum { URL_SCHEME, URL_HOST, URL_PORT, URL_PATH, URL_PARAMS, URL_QUERY, URL_FRAGMENT, URL_PARTS };

typedef struct {
    const char *at[URL_PARTS];
    int         len[URL_PARTS];
} url_parts_t;

/* RFC 2396: 3 URI Syntactic Components: the parts of url (absent ones
 * NULL), 0 when it is not a URL */
static int url_split(const char *url, url_parts_t *parts)
{
    memset(parts, 0, sizeof(*parts));
    const char *at = url;
    int scheme = url_scheme_len(url);
    if (scheme)
    {
        parts->at[URL_SCHEME] = url;
        parts->len[URL_SCHEME] = scheme - 1;
        at += scheme;
    }
    if (at[0] == '/' && at[1] == '/')
    {
        const char *auth = at + 2;
        int auth_len = (int)strcspn(auth, "/?#");
        const char *user = memchr(auth, '@', (size_t)auth_len);
        const char *host = user ? user + 1 : auth;
        int host_len = (int)(auth + auth_len - host);
        const char *colon = memchr(host, ':', (size_t)host_len);
        parts->at[URL_HOST] = host;
        parts->len[URL_HOST] = colon ? (int)(colon - host) : host_len;
        if (colon)
        {
            parts->at[URL_PORT] = colon + 1;
            parts->len[URL_PORT] = (int)(host + host_len - colon - 1);
        }
        at = auth + auth_len;
    }
    int path_len = (int)strcspn(at, "?#");
    const char *last = at + path_len;
    while (last > at && last[-1] != '/')
        last--;
    const char *semi = memchr(last, ';', (size_t)(at + path_len - last));
    parts->at[URL_PATH] = at;
    parts->len[URL_PATH] = path_len;
    if (semi)
    {
        parts->at[URL_PARAMS] = semi + 1;
        parts->len[URL_PARAMS] = (int)(at + path_len - semi - 1);
    }
    at += path_len;
    if (*at == '?')
    {
        int len = (int)strcspn(at + 1, "#");
        parts->at[URL_QUERY] = at + 1;
        parts->len[URL_QUERY] = len;
        at += 1 + len;
    }
    if (*at == '#')
    {
        parts->at[URL_FRAGMENT] = at + 1;
        parts->len[URL_FRAGMENT] = (int)strlen(at + 1);
    }
    return 1;
}

/* 10.5 getPath: the path without the parameters of its segments */
static wmls_val_t path_of(wmls_vm_t *vm, const char *path, int len)
{
    out_t out;
    out_begin(&out, vm);
    for (int pos = 0; pos < len; )
    {
        int seg = (int)strcspn(path + pos, ";/");
        if (pos + seg > len)
            seg = len - pos;
        out_put(&out, path + pos, seg);
        pos += seg;
        if (pos < len && path[pos] == ';')
            while (pos < len && path[pos] != '/')
                pos++;
        /* the segment's parameters */
        if (pos < len && path[pos] == '/')
            out_put(&out, path + pos++, 1);
    }
    return out_end(&out);
}

/* 10.11 resolve: a base with an authority and no path has the path "/" */
static wmls_val_t resolve(wmls_vm_t *vm, const char *base, const char *ref)
{
    char abs[WAP_MAX_URL];
    char rooted[WAP_MAX_URL];
    url_parts_t parts;
    url_split(base, &parts);
    if (parts.at[URL_HOST] && parts.len[URL_PATH] == 0)
    {
        int head = (int)(parts.at[URL_PATH] - base);
        if (head + 1 + (int)strlen(base + head) < (int)sizeof(rooted))
        {
            memcpy(rooted, base, (size_t)head);
            rooted[head] = '/';
            strcpy(rooted + head + 1, base + head);
            base = rooted;
        }
    }
    url_resolve(base, ref, abs, sizeof(abs));
    return new_str(vm, abs, (int)strlen(abs));
}

/* 10.12 escapeString: each character outside the unreserved ones as
 * %xx of its code (ISO-8859-1); above U+00FF it can't be: invalid.
 * 10.13 unescapeString: each %xx as the character of that code. */
static wmls_val_t escape_lib(wmls_vm_t *vm, const char *str, int unescape)
{
    static const char hex[] = "0123456789abcdef";
    out_t out;
    out_begin(&out, vm);
    for (const char *at = str; *at; )
    {
        int byte = unescape ? url_pct_byte(at) : -1;
        uint32_t cp;
        if (byte >= 0)
        {
            cp = (uint32_t)byte;
            at += 3;
        }
        else
        {
            cp = utf8_get(&at);
        }
        if (cp > 0xFF || (unescape && cp >= 0x80 && byte < 0))
            return wmls_invalid();
        int plain = (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
                    (cp >= '0' && cp <= '9') || (cp && strchr("-_.!~*'()", (int)cp));
        if (unescape || plain)
        {
            char seq[4];
            out_put(&out, seq, utf8_put(seq, 0, 4, cp));
            continue;
        }
        char pct[3] = { '%', hex[cp >> 4], hex[cp & 15] };
        out_put(&out, pct, 3);
    }
    return out_end(&out);
}

/* RFC 2396 characters a URL may hold as they are (and '%' escapes) */
static int url_char_ok(const char *at)
{
    uint8_t ch = (uint8_t)*at;
    if (ch == '%')
        return url_pct_byte(at) >= 0;
    if (ch <= ' ' || ch >= 0x7F)
        return 0;
    return !strchr("<>\"{}|\\^`", ch);
}

/* 10.1 isValid */
static int url_valid(const char *url)
{
    if (!*url)
        return 0;
    for (const char *at = url; *at; at++)
        if (!url_char_ok(at))
            return 0;
    int fragments = 0;
    for (const char *at = url; *at; at++)
        fragments += *at == '#';
    url_parts_t parts;
    url_split(url, &parts);
    if (parts.at[URL_PORT])
        for (int pos = 0; pos < parts.len[URL_PORT]; pos++)
            if (parts.at[URL_PORT][pos] < '0' || parts.at[URL_PORT][pos] > '9')
                return 0;
    return fragments <= 1;
}

/* 10.14 loadString: one text type, no spaces around it, else invalid */
static wmls_val_t load_string(wmls_vm_t *vm, const char *url, const char *type)
{
    if (strncmp(type, "text/", 5) || !type[5] || strchr(type, ' ') || strchr(type, ','))
        return wmls_invalid();
    char abs[WAP_MAX_URL];
    url_resolve(vm->url ? vm->url : "", url, abs, sizeof(abs));
    const char *body = NULL;
    int len = wmls_host_load(abs, type, &body);
    if (len < -1)
        return wmls_int(-len);                  /* the error (HTTP status) */
    if (len < 0 || vm->rt_used + len + 1 > WMLS_RT_POOL)
        return wmls_invalid();                  /* none, or too big: not cut */
    return new_str(vm, body, len);
}

static wmls_val_t url_lib(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    const char *url = func < 8 ? args[0].as.string : NULL;
    url_parts_t parts;
    char rel[WAP_MAX_URL];
    switch (func)
    {
    case 0:                                     /* isValid */
        return wmls_bool(url_valid(url));
    case 8:                                     /* getBase */
    {
        const char *base = vm->url ? vm->url : "";
        return new_str(vm, base, (int)strcspn(base, "#"));
    }
    case 9:                                     /* getReferer */
    {
        const char *from = vm->referer;
        if (!from)
            return wmls_str("");
        const char *short_form = url_relative(from, vm->url ? vm->url : "", rel, sizeof(rel));
        return new_str(vm, short_form, (int)strlen(short_form));
    }
    case 10:                                    /* resolve */
        if (!url_valid(args[0].as.string))
            return wmls_invalid();
        return resolve(vm, args[0].as.string, args[1].as.string);
    case 11:                                    /* escapeString */
    case 12:                                    /* unescapeString */
        return escape_lib(vm, args[0].as.string, func == 12);
    case 13:                                    /* loadString */
        return load_string(vm, args[0].as.string, args[1].as.string);
    default:                                    /* the parts, 1-7 */
        if (!url_valid(url))
            return wmls_invalid();
        url_split(url, &parts);
        {
            static const uint8_t part_of[] = { 0, URL_SCHEME, URL_HOST, URL_PORT, URL_PATH,
                                               URL_PARAMS, URL_QUERY, URL_FRAGMENT };
            int part = part_of[func];
            if (!parts.at[part])
                return wmls_str("");
            if (part == URL_PATH)
                return path_of(vm, parts.at[part], parts.len[part]);
            return new_str(vm, parts.at[part], parts.len[part]);
        }
    }
}

/* ---- WMLBrowser (WMLScript Libraries: 11) ---- */

/* 11.5 getCurrentCard: the card's smallest URL relative to the unit */
WAP_NOINLINE
static wmls_val_t current_card(wmls_vm_t *vm)
{
    const char *card = NULL;
    const char *deck = wmls_host_card(&card);
    if (!deck)
        return wmls_invalid();
    char url[WAP_MAX_URL];
    int len = (int)strlen(deck);
    if (len > (int)sizeof(url) - 2)
        len = (int)sizeof(url) - 2;
    memcpy(url, deck, (size_t)len);
    url[len] = '\0';
    if (card && *card && len + 1 + (int)strlen(card) < (int)sizeof(url))
    {
        url[len] = '#';
        strcpy(url + len + 1, card);
    }
    /* the same base: the unit's directory; else absolute (11.6) */
    const char *unit = vm->url ? vm->url : "";
    int dir = (int)strcspn(unit, "?#");
    while (dir > 0 && unit[dir - 1] != '/')
        dir--;
    const char *short_form = url;
    int deck_dir = (int)strcspn(url, "?#");
    while (deck_dir > 0 && url[deck_dir - 1] != '/')
        deck_dir--;
    if (dir > 0 && dir == deck_dir && !strncmp(url, unit, (size_t)dir))
        short_form = url + dir;
    return new_str(vm, short_form, (int)strlen(short_form));
}

static wmls_val_t browser_lib(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    if (!wmls_host_browser())
        return wmls_invalid();
    switch (func)
    {
    case 0:                                     /* getVar */
    {
        if (!wml_var_name_ok(args[0].as.string))
            return wmls_invalid();
        const char *val = wmls_host_getvar(args[0].as.string);
        return new_str(vm, val ? val : "", val ? (int)strlen(val) : 0);
    }
    case 1:                                     /* setVar */
        if (!wml_var_name_ok(args[0].as.string))
            return wmls_invalid();
        return wmls_bool(wmls_host_setvar(args[0].as.string, args[1].as.string));
    case 2:                                     /* go */
        wmls_host_go(args[0].as.string);
        return wmls_str("");
    case 3:                                     /* prev */
        if (!vm->new_context)                   /* 11.5: the history is gone */
            wmls_host_prev();
        return wmls_str("");
    case 4:                                     /* newContext */
        vm->new_context = 1;
        wmls_host_newcontext();
        return wmls_str("");
    case 5:                                     /* getCurrentCard */
        return current_card(vm);
    default:                                    /* refresh */
        wmls_host_refresh();
        return wmls_str("");
    }
}

/* ---- Dialogs (WMLScript Libraries: 12), Console ---- */

WAP_NOINLINE
static wmls_val_t dialogs_lib(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    switch (func)
    {
    case 0:                                     /* prompt */
    {
        char input[MAX_VAR_VALUE];
        wmls_host_prompt(args[0].as.string, args[1].as.string, input, sizeof(input));
        return new_str(vm, input, (int)strlen(input));
    }
    case 1:                                     /* confirm */
        return wmls_bool(wmls_host_confirm(args[0].as.string, args[1].as.string,
                                           args[2].as.string));
    default:                                    /* alert */
        wmls_host_alert(args[0].as.string);
        return wmls_str("");
    }
}

#if FEATURE_WMLS_CONSOLE
static wmls_val_t console_lib(wmls_vm_t *vm, unsigned func, const wmls_val_t *args)
{
    const char *text = "invalid";
    if (args[0].type != WMLS_INVALID)
        text = wmls_to_str(vm, &args[0]);
    if (!text)
        return wmls_invalid();
    wmls_host_console(text, func == 1);
    return wmls_str("");
}
#endif

/* ---- The dispatcher ---- */

/* An argument as parameter type `kind` into *out: 1, or 0 when it can't
 * be (6.3: the result is then invalid) */
static int convert(wmls_vm_t *vm, char kind, const wmls_val_t *arg, wmls_val_t *out)
{
    int32_t num;
    double real;
    *out = *arg;
    if (kind == 'a')
        return 1;
    if (kind == 's' && arg->type == WMLS_INVALID)
    {
        *out = wmls_str("invalid");
        return 1;
    }
    if (arg->type == WMLS_INVALID)
        return 0;
    switch (kind)
    {
    case 'S':
    case 's':
    {
        const char *str = wmls_to_str(vm, arg);
        if (!str)
            return 0;
        *out = wmls_str(str);
        return 1;
    }
    case 'N':
    case 'I':
        if (wmls_to_int(arg, &num))
        {
            *out = wmls_int(num);
            return 1;
        }
        if (!wmls_to_real(arg, &real))
            return 0;
        if (kind == 'N')
        {
            *out = wmls_real(real);
            return out->type != WMLS_INVALID;
        }
        if (real < INT32_MIN || real > INT32_MAX)
            return 0;
        *out = wmls_int((int32_t)trunc(real));  /* Float.int() */
        return 1;
    case 'F':
        if (!wmls_to_real(arg, &real))
            return 0;
        *out = wmls_real(real);
        return out->type != WMLS_INVALID;
    default:                                    /* 'A' */
        return 1;
    }
}

wmls_val_t wmls_lib_call(wmls_vm_t *vm, unsigned lib, unsigned func, const wmls_val_t *args)
{
    const char *sig = signature(lib, func);
    wmls_val_t conv[4];
    for (int idx = 0; sig[idx]; idx++)
        if (!convert(vm, sig[idx], &args[idx], &conv[idx]))
            return wmls_invalid();
    switch (lib)
    {
    case LIB_LANG:
        return lang(vm, func, conv);
    case LIB_FLOAT:
        return float_lib(func, conv);
    case LIB_STRING:
        return string_lib(vm, func, conv);
    case LIB_URL:
        return url_lib(vm, func, conv);
    case LIB_WMLBROWSER:
        return browser_lib(vm, func, conv);
    case LIB_DIALOGS:
        return dialogs_lib(vm, func, conv);
    default:
#if FEATURE_WMLS_CONSOLE
        return console_lib(vm, func, conv);
#else
        return wmls_invalid();          /* not reached: no signature */
#endif
    }
}

/* ---- WMLScript: 6.7.2 Access Control ---- */

/* Does host end with domain on a label boundary? */
static int domain_match(const char *host, int host_len, const char *domain)
{
    int len = (int)strlen(domain);
    if (len > host_len)
        return 0;
    const char *tail = host + host_len - len;
    if (!ascii_case_equal(tail, domain, len))
        return 0;
    return tail == host || tail[-1] == '.' || domain[0] == '.';
}

/* Does path start with prefix on a segment boundary? */
static int path_match(const char *path, int path_len, const char *prefix)
{
    int len = (int)strlen(prefix);
    if (len > path_len || strncmp(path, prefix, (size_t)len))
        return 0;
    return len == path_len || prefix[len - 1] == '/' || path[len] == '/';
}

int wmls_access_ok(const char *url, const char *domain, const char *path,
                   const char *from)
{
    if (!from)
        return 1;                               /* the user's own call */
    url_parts_t own, ref;
    url_split(url ? url : "", &own);
    url_split(from, &ref);
    if (!ref.at[URL_HOST])
        return 0;
    /* the defaults: the unit's own host, every path */
    if (domain && !domain_match(ref.at[URL_HOST], ref.len[URL_HOST], domain))
        return 0;
    if (!domain && own.at[URL_HOST] &&
        (own.len[URL_HOST] != ref.len[URL_HOST] ||
         !ascii_case_equal(own.at[URL_HOST], ref.at[URL_HOST], own.len[URL_HOST])))
        return 0;
    if (!path)
        return 1;
    /* a relative path is the unit's directory's (6.7.2) */
    char abs[WAP_MAX_URL];
    if (path[0] != '/')
    {
        url_parts_t made;
        url_resolve(url ? url : "", path, abs, sizeof(abs));
        url_split(abs, &made);
        if (!made.at[URL_PATH])
            return 0;
        int len = (int)strcspn(made.at[URL_PATH], "?#");
        memmove(abs, made.at[URL_PATH], (size_t)len);
        abs[len] = '\0';
        path = abs;
    }
    return path_match(ref.at[URL_PATH], ref.len[URL_PATH], path);
}

#endif /* FEATURE_WMLS */
