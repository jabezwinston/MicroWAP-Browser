/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - WMLScript
 *
 * A compilation unit holds standard WMLScript bytecode (WMLScript: 10),
 * whether it was compiled here from text (compile.c) or arrived compiled
 * (load.c): the VM (vm.c) runs that one instruction set.  The libraries
 * are in lib.c.  The browser around a script is reached through the
 * wmls_host_*() functions at the end of this header, which the host
 * defines.
 */
#ifndef WAP_WMLS_H
#define WAP_WMLS_H

#include <stdint.h>
#include "wap_config.h"
#if defined(__riscv)
#include <setjmp.h>
#endif

/* ---- Values (WMLScript: 6.2) ----
 * The type numbers are the ones typeof gives (WMLScript: 6.3.9) */
enum {
    WMLS_INTEGER = 0,
    WMLS_FLOAT   = 1,
    WMLS_STRING  = 2,
    WMLS_BOOLEAN = 3,
    WMLS_INVALID = 4
};

typedef struct {
    uint8_t type;
    union {
        int32_t     integer;            /* also a boolean's 0 / 1 */
        float       real;
        const char *string;             /* UTF-8, NUL-terminated */
    } as;
} wmls_val_t;

/* ---- Instructions (WMLScript: 10.5) ---- */
enum {
    OP_JUMP_FW = 0x01, OP_JUMP_FW_W, OP_JUMP_BW, OP_JUMP_BW_W,
    OP_TJUMP_FW, OP_TJUMP_FW_W, OP_TJUMP_BW, OP_TJUMP_BW_W,
    OP_CALL, OP_CALL_LIB, OP_CALL_LIB_W, OP_CALL_URL, OP_CALL_URL_W,
    OP_LOAD_VAR, OP_STORE_VAR, OP_INCR_VAR, OP_DECR_VAR,
    OP_LOAD_CONST, OP_LOAD_CONST_W,
    OP_CONST_0, OP_CONST_1, OP_CONST_M1, OP_CONST_ES, OP_CONST_INVALID,
    OP_CONST_TRUE, OP_CONST_FALSE,
    OP_INCR, OP_DECR, OP_ADD_ASG, OP_SUB_ASG, OP_UMINUS,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_IDIV, OP_REM,
    OP_B_AND, OP_B_OR, OP_B_XOR, OP_B_NOT, OP_B_LSHIFT, OP_B_RSSHIFT, OP_B_RSZSHIFT,
    OP_EQ, OP_LE, OP_LT, OP_GE, OP_GT, OP_NE,
    OP_NOT, OP_SCAND, OP_SCOR, OP_TOBOOL,
    OP_POP, OP_TYPEOF, OP_ISVALID, OP_RETURN, OP_RETURN_ES, OP_DEBUG,
    /* the short forms, their operand in the low bits */
    OP_STORE_VAR_S  = 0x40,             /* 0100iiii */
    OP_LOAD_CONST_S = 0x50,             /* 0101iiii */
    OP_CALL_S       = 0x60,             /* 01100iii */
    OP_CALL_LIB_S   = 0x68,             /* 01101iii lindex */
    OP_INCR_VAR_S   = 0x70,             /* 01110iii */
    OP_JUMP_FW_S    = 0x80,             /* 100iiiii */
    OP_JUMP_BW_S    = 0xA0,             /* 101iiiii */
    OP_TJUMP_FW_S   = 0xC0,             /* 110iiiii */
    OP_LOAD_VAR_S   = 0xE0              /* 111iiiii */
};

/* ---- Libraries (WMLScript Libraries: 6.x, the Console extension) ---- */
enum {
    LIB_LANG, LIB_FLOAT, LIB_STRING, LIB_URL, LIB_WMLBROWSER, LIB_DIALOGS,
    LIB_CONSOLE, LIB_COUNT
};
/* Arguments of library function (lib, func), -1 if there is none */
int wmls_lib_argc(unsigned lib, unsigned func);

/* ---- A compilation unit ----
 * One arena: code and the strings of string constants grow up from its
 * start (in either order), the constant table down from its end, one
 * 5-byte entry per constant: its type, then its value (an integer, the
 * bits of a float, a string's arena offset), little-endian. */
#define WMLS_NONE 0xFFFF                /* an arena offset that is none */
#define WMLS_CONST_SIZE 5

typedef struct {
    uint16_t code;                      /* arena offset of its code */
    uint16_t size;                      /* code bytes */
    uint8_t  args;                      /* parameters */
    uint8_t  vars;                      /* parameters and locals */
    uint16_t name;                      /* arena offset of its name; WMLS_NONE:
                                           not extern (WMLScript: 6.4.1) */
} wmls_func_t;

/* WMLScript: 9.5 Pragma Pool */
enum {
    PRAGMA_ACCESS_DOMAIN = 0,
    PRAGMA_ACCESS_PATH   = 1,
    PRAGMA_UA_PROP       = 2,
    PRAGMA_UA_PROP_SCHEME = 3
};
typedef struct {
    uint8_t  type;                      /* PRAGMA_* */
    uint16_t arg[3];                    /* constant indices */
} wmls_pragma_t;

typedef struct {
    uint8_t      *arena;
    uint16_t      cap;
    uint16_t      used;                 /* bytes from its start */
    uint16_t      consts;               /* constant table entries */
    uint8_t       funcs, pragmas;
    wmls_func_t   func[WMLS_MAX_FUNCS];
    wmls_pragma_t pragma[WMLS_MAX_PRAGMAS];
} wmls_unit_t;

/* Bind a unit to its arena (once; compile and load keep it) */
void wmls_unit_bind(wmls_unit_t *unit, uint8_t *arena, int cap);
/* Constant k of the unit */
wmls_val_t wmls_const(const wmls_unit_t *unit, unsigned k);
/* The unit's string at an arena offset */
const char *wmls_unit_str(const wmls_unit_t *unit, uint16_t at);
/* The function of that name, or -1 */
int wmls_find_func(const wmls_unit_t *unit, const char *name);

/* ---- The virtual machine ---- */
typedef struct {
    uint8_t  func;                      /* the function running */
    uint8_t  vars;                      /* its first variable in vm->vars */
    uint8_t  stack;                     /* the stack depth it started at */
    uint16_t pc;                        /* where it resumes (code offset) */
} wmls_frame_t;

typedef struct {
    const wmls_unit_t *unit;
    const char   *url;                  /* the unit's URL */
    wmls_val_t    stack[WMLS_MAX_STACK];
    wmls_val_t    vars[WMLS_VAR_POOL];
    wmls_frame_t  frame[WMLS_MAX_FRAMES];
    uint8_t       sp, frames, vars_used;
    uint8_t       error;                /* WMLS_E_*, 0 while running */
    uint8_t       new_context;          /* WMLBrowser.newContext() was called */
    const char   *referer;              /* who called this run (URL.getReferer) */
    uint32_t      steps;
    int32_t       rng;                  /* Lang.seed()'s sequence, 0: none */
    wmls_val_t    result;               /* the return value, or a fatal
                                           error's description */
    uint16_t      rt_used;
    char          rt[WMLS_RT_POOL];     /* strings the script makes */
#if defined(__riscv)
    /* wmls_compile works in a VM's memory (compile.c), its jmp_buf with
     * it: RISC-V's C library has a 304-byte, 8-aligned one where Xtensa's
     * is 68 bytes, so the difference comes on top and the compiler has
     * the same room as on ESP32 */
    _Alignas(8) uint8_t jmp_room[sizeof(jmp_buf) > 68 ? sizeof(jmp_buf) - 68 : 1];
#endif
} wmls_vm_t;

/* WMLScript: 12.3 Fatal Errors */
enum {
    WMLS_E_NONE = 0,
    WMLS_E_VERIFY,                      /* 12.3.1.1 Verification Failed */
    WMLS_E_LIBRARY,                     /* 12.3.1.2 Fatal Library Function Error */
    WMLS_E_ARGS,                        /* 12.3.1.3 Invalid Function Arguments */
    WMLS_E_EXTERNAL,                    /* 12.3.1.4 External Function Not Found */
    WMLS_E_LOAD,                        /* 12.3.1.5 Unable to Load Compilation Unit */
    WMLS_E_ACCESS,                      /* 12.3.1.6 Access Violation */
    WMLS_E_UNDERFLOW,                   /* 12.3.1.7 Stack Underflow */
    WMLS_E_ABORT,                       /* 12.3.2.1 Programmed Abort */
    WMLS_E_STACK,                       /* 12.3.3.1 Stack Overflow */
    WMLS_E_MEMORY,                      /* 12.3.3.2 Out of Memory */
    WMLS_E_STOPPED,                     /* 12.3.4.1 User Initiated */
    WMLS_E_EXIT                         /* Lang.exit(): not an error */
};

/* Run extern function `name` of unit, whose URL is url, with argc
 * arguments: 0 when it returned (vm->result), else the fatal error */
int wmls_exec(wmls_vm_t *vm, const wmls_unit_t *unit, const char *name,
              const char *url, const wmls_val_t *args, int argc);
/* ... with the arguments of a URL call as written (WML 1.3: 10.3.1 after
 * substitution): bit k of quoted set for an argument written in quotes
 * (a string); the others read as numbers where they are ones */
int wmls_exec_text(wmls_vm_t *vm, const wmls_unit_t *unit, const char *name,
                   const char *url, const char *const *args, int argc,
                   unsigned quoted);

/* A value as text (WMLScript: 6.8.2) into buf (32 bytes at least for a
 * number); "" for invalid */
const char *wmls_to_text(const wmls_val_t *val, char *buf);
/* A string made while the script runs, in its pool; NULL when it is full
 * (the VM's error is then set) */
const char *wmls_new_string(wmls_vm_t *vm, const char *str, int len);

/* Floats for a device that has them (WMLScript: 13; the default 1) */
void wmls_set_float(int supported);
int  wmls_float(void);

/* The referer the next run reports (URL.getReferer): one run only */
void wmls_set_referer(const char *url);

/* WMLScript: 7.1.7 Character Set Resolution: the charset the next
 * unit's text is in, given outside it (HTTP / WSP); one compile or load
 * takes it */
void    wmls_set_charset(uint8_t cs);
uint8_t wmls_take_charset(void);

/* ---- Compiling and loading ----
 * Both replace what the unit held; 0 on success.  The compiler uses the
 * VM given as its scratch (a slot's own VM: it is not running). */
int wmls_compile(wmls_unit_t *unit, wmls_vm_t *scratch, const char *src, int len);
int wmls_load(wmls_unit_t *unit, const uint8_t *bytecode, int len);
/* WMLScript: 11.1 Integrity Check: every instruction of every function
 * is whole and refers to what exists; 0 when it does */
int wmls_verify(const wmls_unit_t *unit);

/* ---- What the host provides ---- */
int  wmls_host_tick(void);              /* nonzero: stop the script */
int  wmls_host_browser(void);           /* is a WML browser there? */
const char *wmls_host_getvar(const char *name);
int  wmls_host_setvar(const char *name, const char *value);    /* 1 if set */
void wmls_host_go(const char *url);
void wmls_host_prev(void);
void wmls_host_newcontext(void);
void wmls_host_refresh(void);
/* The current deck's URL (NULL: none) and its card's name in *card */
const char *wmls_host_card(const char **card);
void wmls_host_alert(const char *message);
int  wmls_host_confirm(const char *message, const char *ok, const char *cancel);
void wmls_host_prompt(const char *message, const char *input, char *out, int cap);
void wmls_host_console(const char *text, int newline);
/* URL.loadString: the content's length into *body, or -status for a
 * failed load (its HTTP status, WMLScript Libraries: 10.14), -1 when
 * the URL's scheme cannot be loaded (invalid) */
int  wmls_host_load(const char *url, const char *type, const char **body);
/* An external function (WMLScript: 6.4.2.2) of the unit at url, as the
 * script names it (relative to caller_url, the calling unit's; NULL
 * when that is unknown): 0 with its result, else a WMLS_E_* error */
int  wmls_host_call(const char *url, const char *caller_url, const char *func,
                    const wmls_val_t *args, int argc, wmls_val_t *result);

#endif /* WAP_WMLS_H */
