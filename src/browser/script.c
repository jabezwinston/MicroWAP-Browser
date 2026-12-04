/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 29-Mar-2026
 *
 * MicroWAP Browser - WMLScript in the browser: running a script#func(args)
 * href, an external call's unit, and the browser's side of the
 * libraries (WMLScript Libraries: 10 WMLBrowser, 11 Dialogs; URL.loadString)
 */
#include <stdio.h>
#include <string.h>
#include "browser/state.h"
#include "host.h"
#include "script/wmls.h"
#include "text/charset.h"
#include "ui/browser.h"

#if FEATURE_WMLS

static struct {
    wmls_unit_t unit;
    wmls_vm_t   vm;                     /* the compiler's scratch too */
    uint8_t     arena[WMLS_MAX_CODE + WMLS_MAX_STRINGS];
    uint8_t     running;
} main_script;

#if FEATURE_WMLS_EXTCALL && FEATURE_WAP_NETWORK
static struct {
    wmls_unit_t unit;
    wmls_vm_t   vm;
    uint8_t     arena[WMLS_EXT_MAX_CODE + WMLS_EXT_MAX_STRINGS];
    uint8_t     running;
} ext_script;
#endif

void script_init(void)
{
    wmls_unit_bind(&main_script.unit, main_script.arena, sizeof(main_script.arena));
#if FEATURE_WMLS_EXTCALL && FEATURE_WAP_NETWORK
    wmls_unit_bind(&ext_script.unit, ext_script.arena, sizeof(ext_script.arena));
#endif
}

#if FEATURE_WAP_NETWORK
/* The reply as a unit: bytecode, or source compiled (in the charset the
 * reply names, WMLScript: 7.1.7): 0, or -1 */
static int load_unit(wmls_unit_t *unit, wmls_vm_t *scratch, wap_response_t *resp)
{
    if (resp->content_type == WSP_CT_APP_WMLSC)
    {
#if FEATURE_WMLS_BINARY
        wmls_set_charset(resp->charset);
        return wmls_load(unit, resp->body, resp->body_len);
#else
        return -1;
#endif
    }
#if FEATURE_WMLS_TEXT
    wmls_set_charset(cs_prepare(resp->body, &resp->body_len, resp->charset));
    resp->body[resp->body_len] = '\0';
    return wmls_compile(unit, scratch, (const char *)resp->body, resp->body_len);
#else
    (void)scratch;
    return -1;
#endif
}

/* The arguments kept while the script runs (it holds pointers to them) */
static char arg_copy[WMLS_ARG_BUF];

/* The arguments copied there, args pointed at the copies: how many fit */
static int copy_args(const char **args, int argc)
{
    int used = 0;
    if (argc > MAX_WMLS_ARGS)
        argc = MAX_WMLS_ARGS;
    for (int idx = 0; idx < argc; idx++)
    {
        int len = args[idx] ? (int)strlen(args[idx]) : 0;
        if (used + len + 1 > (int)sizeof(arg_copy))
            return idx;
        memcpy(arg_copy + used, args[idx] ? args[idx] : "", (size_t)len + 1);
        args[idx] = arg_copy + used;
        used += len + 1;
    }
    return argc;
}

/* Fetch the unit at url (fetched: it is the reply already) and run func:
 * 0, or -1 with the error shown.  url is the caller's, kept while the
 * script runs (the VM reads it) */
WAP_NOINLINE
static int run_script(const char *url, const char *func, const char **args, int argc,
                      unsigned quoted, int fetched)
{
    if (main_script.running)
        return -1;
    argc = copy_args(args, argc);
    loading_begin(url, nav_over_page());
    int status = fetched ? 0 : wap_get(url, &page_reply);
    const char *why = "Script error";
    if (status != 0 || page_reply.status != 200 || page_reply.body_len <= 0)
    {
        nav_set_fail(status ? LOAD_NET : LOAD_STATUS, page_reply.status);
        why = nav_error();
        status = -1;
    }
    else
    {
        status = load_unit(&main_script.unit, &main_script.vm, &page_reply);
    }
    if (status == 0)
    {
        wmls_set_referer(browser.url);
        var_stage_commit();
        main_script.running = 1;
        status = wmls_exec_text(&main_script.vm, &main_script.unit, func, url, args, argc,
                                quoted) != 0;
        if (main_script.vm.result.type == WMLS_STRING)
            why = main_script.vm.result.as.string;      /* Lang.abort's */
        main_script.running = 0;
        if (status)
            nav_cancel();
    }
    if (wap_loading_cancelled())
        why = NULL;
    loading_end();
    if (status)
    {
        loading_wipe();
        if (why)
            dialog_message("Error", why);
    }
    return status;
}

/* "a, 'b c', 3)": each argument unescaped into its buffer at `bufs`;
 * argc, the quoted ones' bits from bit 8 */
WAP_NOINLINE
static unsigned parse_args(char *at, char *bufs, const char **args)
{
    static const char white[] = " \t\n\v\f\r";
    unsigned quoted = 0;
    int argc = 0;
    while (*at && *at != ')' && argc < MAX_WMLS_ARGS)
    {
        at += strspn(at, white);
        if (*at == ')' || !*at)
            break;
        char *start = at, *end;
        if (*at == '\'' || *at == '"')
        {
            /* to the quote that is followed by a ',' or ')' */
            quoted |= 1u << argc;
            for (end = ++start; (end = strchr(end, *at)) != NULL &&
                 !strchr(",)", end[1 + strspn(end + 1, white)]); end++)
                ;
            if (!end)
                end = start + strlen(start);
            at = end + (*end != '\0');
        }
        else
        {
            at = end = start + strcspn(start, ",)");
            while (end > start && strchr(white, end[-1]))
                end--;
        }
        char saved = *end;
        *end = '\0';
        char *buf = bufs + argc * MAX_VAR_VALUE;
        url_unescape(start, buf, MAX_VAR_VALUE);
        *end = saved;
        args[argc++] = buf;
        at += strspn(at, white);
        if (*at == ',')
            at++;
    }
    return (unsigned)argc | quoted << 8;
}

_Static_assert(MAX_WMLS_ARGS * MAX_VAR_VALUE + WAP_MAX_URL <= WAP_MAX_PDU,
               "a call's arguments and URL fit the image buffer");
#endif /* FEATURE_WAP_NETWORK */

void script_call(char *url, char *hash, int fetched)
{
#if FEATURE_WAP_NETWORK
    char func[WMLS_MAX_FUNC_NAME];
    const char *args[MAX_WMLS_ARGS];
    char *bufs = (char *)layout_images;
    unsigned quoted = 0;
    int argc = 0;
    snprintf(func, sizeof(func), "%.*s", (int)strcspn(hash + 1, "("), hash + 1);
    char *open = strchr(hash + 1, '(');
    if (open)
    {
        unsigned packed = parse_args(open + 1, bufs, args);
        argc = (int)(packed & 0xFF);
        quoted = packed >> 8;
    }
    *hash = '\0';
    /* the unit's URL takes the href's buffer: the one fetched, else the
     * href resolved */
    if (fetched)
    {
        snprintf(url, WAP_MAX_URL, "%s", wap_last_url());
    }
    else
    {
        int on_network = !strncmp(browser.url, "http://", 7) ||
                         !strncmp(browser.url, "https://", 8);
        if (!net_is_active() || !on_network)
            return;
        char *abs = bufs + MAX_WMLS_ARGS * MAX_VAR_VALUE;
        url_resolve(browser.url, url, abs, WAP_MAX_URL);
        snprintf(url, WAP_MAX_URL, "%s", abs);
    }
    run_script(url, func, args, argc, quoted, fetched);
#else
    (void)url;
    (void)hash;
    (void)fetched;
#endif
}

/* ---- What the script layer asks of the browser ---- */

int wmls_host_tick(void)
{
    return loading_poll();
}

int wmls_host_browser(void)
{
    return 1;
}

const char *wmls_host_getvar(const char *name)
{
    return var_get(name);
}

int wmls_host_setvar(const char *name, const char *value)
{
    var_set(name, value);
    const char *now = var_get(name);
    return now && !strcmp(now, value);
}

/* WMLBrowser.go(""): the go before it is cancelled */
void wmls_host_go(const char *url)
{
    if (url[0])
        nav_href(url);
    else
        nav_cancel();
}

void wmls_host_prev(void)
{
    if (nav_history_count() > 0)
        nav_back();
    else
        nav_cancel();
}

void wmls_host_newcontext(void)
{
    nav_new_context();
}

void wmls_host_refresh(void)
{
    redraw();
}

const char *wmls_host_card(const char **card)
{
    if (!browser.card || !browser.url[0])
        return NULL;
    *card = dom_attr(browser.card, AT_ID);
    return browser.url;
}

void wmls_host_alert(const char *message)
{
    dialog_message("Alert", message);
}

int wmls_host_confirm(const char *message, const char *ok, const char *cancel)
{
    return dialog_confirm(message, ok, cancel);
}

void wmls_host_prompt(const char *message, const char *input, char *out, int cap)
{
    dialog_prompt(message, input, out, cap);
}

#if FEATURE_WMLS_CONSOLE
void wmls_host_console(const char *text, int newline)
{
    host_console(text, newline);
}
#endif

#if FEATURE_WAP_NETWORK
/* Does the reply's type match the one asked for (its parameters aside)? */
static int type_matches(const char *have, const char *want)
{
    int len = (int)strlen(want);
    return ascii_case_equal(have, want, len) && (have[len] == '\0' || have[len] == ';');
}

/* The reply's type: as named, else its WSP code's */
static const char *reply_type(const wap_response_t *resp)
{
    if (resp->content_type_str[0])
        return resp->content_type_str;
    switch (resp->content_type)
    {
    case WSP_CT_TEXT_PLAIN:
        return "text/plain";
    case WSP_CT_TEXT_HTML:
        return "text/html";
    case WSP_CT_TEXT_WML:
        return "text/vnd.wap.wml";
    case WSP_CT_TEXT_WMLS:
        return "text/vnd.wap.wmlscript";
    default:
        return "";
    }
}
#endif

/* WMLScript Libraries: 10.14 loadString: the request accepts only the
 * type; a failure gives an HTTP status (one a gateway would send when
 * nothing answered), never invalid */
#define LOAD_NO_REPLY     502           /* Bad Gateway */
#define LOAD_TIMED_OUT    504           /* Gateway Timeout */
#define LOAD_WRONG_TYPE   406           /* Not Acceptable */

int wmls_host_load(const char *url, const char *type, const char **body)
{
#if FEATURE_WAP_NETWORK
    if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))
        return -1;                      /* a scheme with no error codes here */
    wap_response_t *resp = &page_reply;
    if (strlen(type) >= sizeof(resp->content_type_str))
        return -LOAD_WRONG_TYPE;        /* no reply's type could match it */
    if (!net_is_active())
        return -LOAD_NO_REPLY;
    wap_set_accept(type);
    int failed = wap_get(url, resp);
    wap_set_accept(NULL);
    if (failed)
        return wap_last_error() == WAP_ERR_TIMEOUT ? -LOAD_TIMED_OUT : -LOAD_NO_REPLY;
    if (resp->status != 200)
        return resp->status >= 100 ? -resp->status : -LOAD_NO_REPLY;
    if (resp->body_len < 0)
        return -LOAD_NO_REPLY;
    if (!type_matches(reply_type(resp), type))
        return -LOAD_WRONG_TYPE;
    resp->body[resp->body_len] = '\0';
    *body = (const char *)resp->body;
    return resp->body_len;
#else
    (void)url;
    (void)type;
    (void)body;
    return -1;
#endif
}

int wmls_host_call(const char *url, const char *caller_url, const char *func,
                   const wmls_val_t *args, int argc, wmls_val_t *result)
{
#if FEATURE_WMLS_EXTCALL && FEATURE_WAP_NETWORK
    static char ext_url[WAP_MAX_URL];   /* the unit's, while it runs */
    if (ext_script.running || !net_is_active())
        return WMLS_E_LOAD;
    url_resolve(caller_url ? caller_url : "", url, ext_url, sizeof(ext_url));
    char *hash = strchr(ext_url, '#');
    if (hash)
        *hash = '\0';
    if (strncmp(ext_url, "http://", 7) && strncmp(ext_url, "https://", 8))
        return WMLS_E_LOAD;
    wap_response_t *resp = &page_reply;
    if (wap_get(ext_url, resp) != 0 || resp->status != 200 || resp->body_len <= 0)
        return WMLS_E_LOAD;
    if (load_unit(&ext_script.unit, &ext_script.vm, resp) != 0)
        return WMLS_E_LOAD;
    ext_script.running = 1;
    wmls_set_referer(caller_url);
    int error = wmls_exec(&ext_script.vm, &ext_script.unit, func, ext_url, args, argc);
    ext_script.running = 0;
    if (error)
        return WMLS_E_EXTERNAL;
    *result = ext_script.vm.result;
    return 0;
#else
    (void)url;
    (void)caller_url;
    (void)func;
    (void)args;
    (void)argc;
    (void)result;
    return WMLS_E_LOAD;
#endif
}

#else /* no WMLScript */

void script_init(void)
{
}

void script_call(char *url, char *hash, int fetched)
{
    (void)url;
    (void)hash;
    (void)fetched;
}

#endif /* FEATURE_WMLS */
