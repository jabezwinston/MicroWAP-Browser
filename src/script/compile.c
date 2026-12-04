/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 23-Mar-2026
 *
 * MicroWAP Browser - The WMLScript compiler (WMLScript: 6, 7)
 *
 * Source text to the unit's bytecode in one pass (after a scan for the
 * functions' names, so a call may precede the function).  Code grows up
 * from the arena's start and the string constants down from its end;
 * at the end the strings move up to the code and the constant table goes
 * above them.  A forward jump is emitted in its wide form and patched:
 * the jumps to one label are a list threaded through their operands.
 *
 * WMLS_STRICT adds the compile-time errors WAP-193 requires of a
 * compiler (wmlsc); the browser compiles what it can.
 */
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "script/wmls.h"
#include "script/insn.h"
#include "text/charset.h"
#include "text/utf8.h"
#include "text/dom.h"
#include "text/url.h"

#if FEATURE_WMLS

/* ---- Tokens ---- */
enum {
    T_EOF, T_IDENT, T_INT, T_FLOAT, T_STRING, T_PUNCT,
    /* words: their index in `words` + T_WORD */
    T_WORD
};

/* The words: keywords first (never names), then the pragma words and
 * the reserved words (names only in the browser: WMLScript: 6.1.6) */
static const char words[] =
    "var\0" "if\0" "else\0" "while\0" "for\0" "break\0" "continue\0" "return\0"
    "function\0" "extern\0" "use\0" "typeof\0" "isvalid\0" "div\0" "true\0"
    "false\0" "invalid\0"
    /* pragma words */
    "access\0" "agent\0" "domain\0" "equiv\0" "header\0" "http\0" "meta\0"
    "name\0" "path\0" "url\0" "user\0"
    /* reserved for future use (WMLScript: 6.1.7) */
    "case\0" "catch\0" "class\0" "const\0" "debugger\0" "default\0" "delete\0"
    "do\0" "enum\0" "export\0" "import\0" "in\0" "lib\0" "new\0" "null\0"
    "private\0" "public\0" "sizeof\0" "struct\0" "super\0" "switch\0"
    "this\0" "throw\0" "try\0" "void\0" "with\0";
enum {
    W_VAR, W_IF, W_ELSE, W_WHILE, W_FOR, W_BREAK, W_CONTINUE, W_RETURN,
    W_FUNCTION, W_EXTERN, W_USE, W_TYPEOF, W_ISVALID, W_DIV, W_TRUE,
    W_FALSE, W_INVALID,
    W_ACCESS, W_AGENT, W_DOMAIN, W_EQUIV, W_HEADER, W_HTTP, W_META,
    W_NAME, W_PATH, W_URL, W_USER,
    W_RESERVED                      /* and after it */
};
#define W_KEYWORDS W_ACCESS         /* below it: never a name */

/* Punctuators, longest first where one starts another */
static const char puncts[] =
    ">>>=\0" "<<=\0" ">>=\0" ">>>\0" "div=\0" "==\0" "!=\0" "<=\0" ">=\0" "&&\0"
    "||\0" "++\0" "--\0" "+=\0" "-=\0" "*=\0" "/=\0" "%=\0" "&=\0" "|=\0"
    "^=\0" "<<\0" ">>\0" "{\0" "}\0" "(\0" ")\0" ";\0" ",\0" "=\0" "?\0" ":\0"
    "<\0" ">\0" "+\0" "-\0" "*\0" "/\0" "%\0" "&\0" "|\0" "^\0" "~\0" "!\0"
    ".\0" "#\0";
enum {
    P_USHR_ASG, P_SHL_ASG, P_SHR_ASG, P_USHR, P_DIV_ASG, P_EQ, P_NE, P_LE, P_GE,
    P_AND, P_OR, P_INC, P_DEC, P_ADD_ASG, P_SUB_ASG, P_MUL_ASG, P_FDIV_ASG,
    P_REM_ASG, P_AND_ASG, P_OR_ASG, P_XOR_ASG, P_SHL, P_SHR, P_LBRACE, P_RBRACE,
    P_LPAREN, P_RPAREN, P_SEMI, P_COMMA, P_ASSIGN, P_QUESTION, P_COLON, P_LT,
    P_GT, P_ADD, P_SUB, P_MUL, P_FDIV, P_REM, P_BAND, P_BOR, P_BXOR, P_TILDE,
    P_NOT, P_DOT, P_HASH
};

typedef struct {
    uint8_t     kind;               /* T_* (a word: T_WORD + its W_*) */
    uint8_t     punct;              /* T_PUNCT: its P_* */
    uint8_t     big;                /* T_INT past maxInt: 1 = 2^31, 2 more */
    const char *start;              /* where it starts in the source */
    const char *at;                 /* its text (a string: inside the quotes) */
    int         len;
    int32_t     num;
    double      real;
} token_t;

/* ---- The compiler's state, in the scratch VM ---- */

typedef struct {
    const char *name;
    uint8_t     len, args;
} func_ref_t;

typedef struct {
    const char *name;
    uint8_t     len;
} name_ref_t;

typedef struct {
    const char *name;
    uint8_t     len;
    uint16_t    url;                /* the URL's constant */
} url_ref_t;

/* A label: the forward jumps to it, threaded through their operands */
typedef uint16_t label_t;

typedef struct loop_s {
    label_t        brk;             /* break's jumps */
    label_t        cont;            /* continue's (a for loop) */
    uint16_t       top;             /* continue's target (a while loop) */
    int            is_for;
    struct loop_s *outer;
} loop_t;

#define OPSTACK 48
typedef struct {
    uint8_t  op;                    /* the instruction */
    uint8_t  prec;
    uint16_t patch;                 /* && / ||: their jump's operand */
} pending_t;

#define URL_PRAGMAS 8

typedef struct {
    jmp_buf      fail;
    wmls_unit_t *unit;
    const char  *src, *end, *pos;
    token_t      tok, next;         /* the token and the one after it */
    uint16_t     str_low;           /* strings use [str_low, cap) */
    uint8_t      depth;             /* statement and expression nesting */
    uint8_t      name_len;          /* the name take_name took */
    uint8_t      vars, funcs, urls, ops;
    uint8_t      seen_access, seen_function, seen_extern;
    uint8_t      cs;            /* the source's charset (7.1.7) */
    loop_t      *loop;
    func_ref_t   func[WMLS_MAX_FUNCS];
    name_ref_t   var[WMLS_MAX_VARS];
    url_ref_t    url[URL_PRAGMAS];
    pending_t    pend[OPSTACK];
    uint8_t      const_type[WMLS_MAX_CONSTS];
    uint32_t     const_bits[WMLS_MAX_CONSTS];
} compiler_t;

_Static_assert(sizeof(compiler_t) <= sizeof(wmls_vm_t),
               "the compiler works in a VM's memory");

static compiler_t *cc;              /* the compile running */

static void fail(void)
{
#if FEATURE_DEBUG_LOG
    int line = 1;
    for (const char *at = cc->src; at < cc->tok.at; at++)
        line += *at == '\n';
    WAP_LOG("wmls: compile error at line %d: '%.*s'\n", line,
            cc->tok.len ? cc->tok.len : 1, cc->tok.at);
#endif
    longjmp(cc->fail, 1);
}

static void strict_error(int bad)
{
    if (WMLS_STRICT && bad)
        fail();
}

/* ---- The lexer (WMLScript: 6.1, 7.1) ---- */

static int is_alpha(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static int is_hex(char ch)
{
    return is_digit(ch) || ((ch | 0x20) >= 'a' && (ch | 0x20) <= 'f');
}

static int hex_digit(char ch)
{
    if (is_digit(ch))
        return ch - '0';
    return (ch | 0x20) - 'a' + 10;
}

static int at_end(void)
{
    return cc->pos >= cc->end;
}

/* Past white space and comments (WMLScript: 6.1.2, 6.1.4) */
static void skip_space(void)
{
    while (!at_end())
    {
        char ch = *cc->pos;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f')
        {
            cc->pos++;
        }
        else if (ch == '/' && cc->pos + 1 < cc->end && cc->pos[1] == '/')
        {
            while (!at_end() && *cc->pos != '\n')
                cc->pos++;
        }
        else if (ch == '/' && cc->pos + 1 < cc->end && cc->pos[1] == '*')
        {
            cc->pos += 2;
            while (cc->pos + 1 < cc->end && !(cc->pos[0] == '*' && cc->pos[1] == '/'))
                cc->pos++;
            if (cc->pos + 1 >= cc->end)
                fail();                 /* a comment that does not end */
            cc->pos += 2;
        }
        else
        {
            return;
        }
    }
}

/* WMLScript: 6.1.5.1 Integer Literals, 6.1.5.2 Floating-Point Literals */
static void lex_number(token_t *tok)
{
    const char *at = cc->pos;
    int base = 10;
    if (at[0] == '0' && at + 1 < cc->end && (at[1] | 0x20) == 'x')
    {
        base = 16;
        at += 2;
        while (at < cc->end && is_hex(*at))
            at++;
    }
    else
    {
        while (at < cc->end && is_digit(*at))
            at++;
        int fraction = at < cc->end && *at == '.';
        int exponent = 0;
        if (fraction)
            for (at++; at < cc->end && is_digit(*at); at++)
                ;
        if (at < cc->end && (*at | 0x20) == 'e')
        {
            const char *exp = at + 1;
            if (exp < cc->end && (*exp == '+' || *exp == '-'))
                exp++;
            if (exp < cc->end && is_digit(*exp))
            {
                for (at = exp; at < cc->end && is_digit(*at); at++)
                    ;
                exponent = 1;
            }
        }
        if (fraction || exponent)
        {
            tok->kind = T_FLOAT;
            tok->real = strtod(cc->pos, NULL);
            /* past the float range: 12.4.2.2 an infinite constant */
            strict_error(tok->real > 3.40282347e38);
            cc->pos = at;
            return;
        }
        if (cc->pos[0] == '0' && at - cc->pos > 1)
        {
            base = 8;                   /* a leading 0: octal */
            for (const char *dig = cc->pos; dig < at; dig++)
                strict_error(*dig > '7');
        }
    }
    unsigned long long val = 0;
    for (const char *dig = cc->pos + (base == 16 ? 2 : 0); dig < at; dig++)
    {
        int digit = base == 16 ? hex_digit(*dig) : *dig - '0';
        if (digit >= base)
            break;
        if (val < (1ull << 40))
            val = val * (unsigned)base + (unsigned)digit;
    }
    tok->kind = T_INT;
    tok->num = (int32_t)(uint32_t)val;
    tok->big = 0;
    if (val > 2147483647ull)
        tok->big = val > 2147483648ull ? 2 : 1;
    cc->pos = at;
}

/* The next token into tok */
static void lex(token_t *tok)
{
    skip_space();
    memset(tok, 0, sizeof(*tok));
    tok->start = tok->at = cc->pos;
    if (at_end())
        return;                         /* T_EOF */
    char ch = *cc->pos;
    if (is_digit(ch) || (ch == '.' && cc->pos + 1 < cc->end && is_digit(cc->pos[1])))
    {
        lex_number(tok);
    }
    else if (is_alpha(ch))
    {
        const char *at = cc->pos;
        while (at < cc->end && (is_alpha(*at) || is_digit(*at)))
            at++;
        int len = (int)(at - cc->pos);
        int word = names_find(words, cc->pos, len);
        tok->kind = T_IDENT;
        if (word == W_DIV && at < cc->end && *at == '=' && !(at + 1 < cc->end && at[1] == '='))
        {
            tok->kind = T_PUNCT;
            tok->punct = P_DIV_ASG;
            at++;
        }
        else if (word >= 0)
        {
            tok->kind = (uint8_t)(T_WORD + word);
        }
        tok->len = (int)(at - cc->pos);
        cc->pos = at;
    }
    else if (ch == '"' || ch == '\'')
    {
        const char *at = cc->pos + 1;
        while (at < cc->end && *at != ch && *at != '\n')
            at += *at == '\\' && at + 1 < cc->end ? 2 : 1;
        if (at >= cc->end || *at != ch)
            fail();                     /* a string that does not end */
        tok->kind = T_STRING;
        tok->at = cc->pos + 1;
        tok->len = (int)(at - tok->at);
        cc->pos = at + 1;
    }
    else
    {
        const char *list = puncts;
        for (int idx = 0; *list; idx++)
        {
            int len = (int)strlen(list);
            if (cc->end - cc->pos >= len && !memcmp(cc->pos, list, (size_t)len))
            {
                tok->kind = T_PUNCT;
                tok->punct = (uint8_t)idx;
                tok->len = len;
                cc->pos += len;
                return;
            }
            list += len + 1;
        }
        fail();                         /* a character WMLScript does not use */
    }
}

static void advance(void)
{
    cc->tok = cc->next;
    lex(&cc->next);
}

static int is_punct(const token_t *tok, int punct)
{
    return tok->kind == T_PUNCT && tok->punct == punct;
}

static int at_punct(int punct)
{
    return is_punct(&cc->tok, punct);
}

static int at_word(int word)
{
    return cc->tok.kind == T_WORD + word;
}

static void expect(int punct)
{
    if (!at_punct(punct))
        fail();
    advance();
}

static int accept(int punct)
{
    if (!at_punct(punct))
        return 0;
    advance();
    return 1;
}

/* Is the token a name: an identifier, or in the browser a word that is
 * no keyword (WMLScript: 6.1.6, 6.1.7) */
static int is_name(const token_t *tok)
{
    if (tok->kind == T_IDENT)
        return 1;
    int word = tok->kind - T_WORD;
    return !WMLS_STRICT && tok->kind >= T_WORD && word >= W_KEYWORDS;
}

/* The name at the token: its text (its length in cc->name_len); it is
 * consumed */
static const char *take_name(void)
{
    if (!is_name(&cc->tok) || cc->tok.len > 255)
        fail();
    const char *name = cc->tok.at;
    cc->name_len = (uint8_t)cc->tok.len;
    advance();
    return name;
}

static int name_is(const char *name, uint8_t len, const char *other, uint8_t other_len)
{
    return len == other_len && !memcmp(name, other, len);
}

/* ---- Emitting ---- */

static void emit(uint8_t byte)
{
    wmls_unit_t *unit = cc->unit;
    if (unit->used >= cc->str_low)
        fail();                         /* out of room */
    unit->arena[unit->used++] = byte;
}

static void emit16(uint16_t val)
{
    emit((uint8_t)(val >> 8));
    emit((uint8_t)val);
}

static uint16_t here(void)
{
    return cc->unit->used;
}

static uint16_t read16(uint16_t at)
{
    const uint8_t *code = cc->unit->arena;
    return (uint16_t)(code[at] << 8 | code[at + 1]);
}

static void write16(uint16_t at, uint16_t val)
{
    cc->unit->arena[at] = (uint8_t)(val >> 8);
    cc->unit->arena[at + 1] = (uint8_t)val;
}

/* A forward jump (OP_JUMP_FW_W / OP_TJUMP_FW_W) to label: the label with
 * it (labels stay in registers: nothing takes their address) */
static label_t jump_to(label_t label, uint8_t op)
{
    emit(op);
    uint16_t operand = here();
    emit16(label);
    return operand;
}

/* The label is here: every jump to it now lands */
static void place(label_t label)
{
    uint16_t target = here();
    for (uint16_t operand = label; operand != WMLS_NONE; )
    {
        uint16_t next = read16(operand);
        write16(operand, (uint16_t)(target - (operand + 2)));
        operand = next;
    }
}

/* A backward jump to `top` in the shortest form */
static void jump_back(uint16_t top)
{
    uint16_t offset = (uint16_t)(here() - top);
    if (offset <= 31)
    {
        emit((uint8_t)(OP_JUMP_BW_S | offset));
    }
    else if (offset <= 255)
    {
        emit(OP_JUMP_BW);
        emit((uint8_t)offset);
    }
    else
    {
        emit(OP_JUMP_BW_W);
        emit16(offset);
    }
}

/* An instruction with a variable operand, short where it can be */
static void emit_var(uint8_t op, int var)
{
    if (op == OP_LOAD_VAR && var <= 31)
        emit((uint8_t)(OP_LOAD_VAR_S | var));
    else if (op == OP_STORE_VAR && var <= 15)
        emit((uint8_t)(OP_STORE_VAR_S | var));
    else if (op == OP_INCR_VAR && var <= 7)
        emit((uint8_t)(OP_INCR_VAR_S | var));
    else
    {
        emit(op);
        emit((uint8_t)var);
    }
}

/* ---- Constants ---- */

static int add_const(uint8_t type, uint32_t bits)
{
    for (int idx = 0; idx < cc->unit->consts; idx++)
        if (cc->const_type[idx] == type && cc->const_bits[idx] == bits && type != WMLS_STRING)
            return idx;
    if (cc->unit->consts >= WMLS_MAX_CONSTS)
        fail();
    int idx = cc->unit->consts++;
    cc->const_type[idx] = type;
    cc->const_bits[idx] = bits;
    return idx;
}

/* WMLScript: 6.1.5.3 String Literals: an escape sequence's character */
static uint32_t read_escape(const char **at, const char *end)
{
    char ch = *(*at)++;
    static const char simple[] = "'\"\\/bfnrt";
    static const char meant[] = "'\"\\/\b\f\n\r\t";
    const char *hit = strchr(simple, ch);
    if (ch && hit)
        return (uint8_t)meant[hit - simple];
    int digits = ch == 'x' ? 2 : ch == 'u' ? 4 : 0;
    if (digits && end - *at >= digits)
    {
        uint32_t cp = 0;
        for (int idx = 0; idx < digits; idx++)
        {
            if (!is_hex((*at)[idx]))
                fail();
            cp = cp << 4 | (uint32_t)hex_digit((*at)[idx]);
        }
        *at += digits;
        return cp;
    }
    if (ch >= '0' && ch <= '7')
    {
        /* octal: up to three digits, up to 0377 */
        uint32_t cp = (uint32_t)(ch - '0');
        int max = ch <= '3' ? 2 : 1;
        for (int idx = 0; idx < max && *at < end && **at >= '0' && **at <= '7'; idx++)
            cp = cp * 8 + (uint32_t)(*(*at)++ - '0');
        return cp;
    }
    strict_error(1);                    /* not an escape of 6.1.5.3 */
    return (uint8_t)ch;
}

/* A string to the top of the arena (decoded where the code ends, then
 * moved): its arena offset; the same one again when it is already there */
static uint16_t store_string(const char *src, int len, int escapes)
{
    wmls_unit_t *unit = cc->unit;
    char *free_at = (char *)unit->arena + unit->used;
    int room = cc->str_low - unit->used;
    int out = 0;
    for (const char *at = src; at < src + len; )
    {
        uint32_t cp;
        if (escapes && *at == '\\')
        {
            at++;
            cp = read_escape(&at, src + len);
        }
        else
        {
            at += cs_dec(cc->cs, at, (int)(src + len - at), &cp);
        }
        char seq[4];
        int seq_len = utf8_put(seq, 0, 4, cp ? cp : '?');
        if (out + seq_len + 1 > room)
            fail();
        memcpy(free_at + out, seq, (size_t)seq_len);
        out += seq_len;
    }
    /* the same string already up there? */
    for (uint16_t at = cc->str_low; at < unit->cap; )
    {
        const char *have = (const char *)unit->arena + at;
        int have_len = (int)strlen(have);
        if (have_len == out && !memcmp(have, free_at, (size_t)out))
            return at;
        at = (uint16_t)(at + have_len + 1);
    }
    if (out + 1 > room)
        fail();
    cc->str_low = (uint16_t)(cc->str_low - out - 1);
    memmove(unit->arena + cc->str_low, free_at, (size_t)out);
    unit->arena[cc->str_low + out] = '\0';
    return cc->str_low;
}

static int string_const(const char *src, int len, int escapes)
{
    uint16_t at = store_string(src, len, escapes);
    for (int idx = 0; idx < cc->unit->consts; idx++)
        if (cc->const_type[idx] == WMLS_STRING && cc->const_bits[idx] == at)
            return idx;
    if (cc->unit->consts >= WMLS_MAX_CONSTS)
        fail();
    int idx = cc->unit->consts++;
    cc->const_type[idx] = WMLS_STRING;
    cc->const_bits[idx] = at;
    return idx;
}

static void load_const(int idx)
{
    if (idx <= 15)
    {
        emit((uint8_t)(OP_LOAD_CONST_S | idx));
    }
    else if (idx <= 255)
    {
        emit(OP_LOAD_CONST);
        emit((uint8_t)idx);
    }
    else
    {
        emit(OP_LOAD_CONST_W);
        emit16((uint16_t)idx);
    }
}

static void load_int(int32_t num)
{
    if (num >= -1 && num <= 1)
        emit(num == -1 ? OP_CONST_M1 : (uint8_t)(OP_CONST_0 + num));
    else
        load_const(add_const(WMLS_INTEGER, (uint32_t)num));
}

/* ---- Names ---- */

static int find_var(const char *name, uint8_t len)
{
    for (int idx = 0; idx < cc->vars; idx++)
        if (name_is(cc->var[idx].name, cc->var[idx].len, name, len))
            return idx;
    return -1;
}

static int add_var(const char *name, uint8_t len)
{
    int have = find_var(name, len);
    if (have >= 0)
    {
        strict_error(1);                /* names are unique in a function (6.2.2) */
        return have;
    }
    if (cc->vars >= WMLS_MAX_VARS)
        fail();
    cc->var[cc->vars].name = name;
    cc->var[cc->vars].len = len;
    return cc->vars++;
}

static int find_func(const char *name, uint8_t len)
{
    for (int idx = 0; idx < cc->funcs; idx++)
        if (name_is(cc->func[idx].name, cc->func[idx].len, name, len))
            return idx;
    return -1;
}

static int find_url(const char *name, uint8_t len)
{
    for (int idx = 0; idx < cc->urls; idx++)
        if (name_is(cc->url[idx].name, cc->url[idx].len, name, len))
            return idx;
    return -1;
}

/* The libraries and their functions by name (WMLScript Libraries) */
static const char lib_names[] =
    "Lang\0" "Float\0" "String\0" "URL\0" "WMLBrowser\0" "Dialogs\0" "Console\0";
static const char *const lib_funcs[LIB_COUNT] = {
    "abs\0" "min\0" "max\0" "parseInt\0" "parseFloat\0" "isInt\0" "isFloat\0"
    "maxInt\0" "minInt\0" "float\0" "exit\0" "abort\0" "random\0" "seed\0"
    "characterSet\0",
    "int\0" "floor\0" "ceil\0" "pow\0" "round\0" "sqrt\0" "maxFloat\0" "minFloat\0",
    "length\0" "isEmpty\0" "charAt\0" "subString\0" "find\0" "replace\0"
    "elements\0" "elementAt\0" "removeAt\0" "replaceAt\0" "insertAt\0"
    "squeeze\0" "trim\0" "compare\0" "toString\0" "format\0",
    "isValid\0" "getScheme\0" "getHost\0" "getPort\0" "getPath\0"
    "getParameters\0" "getQuery\0" "getFragment\0" "getBase\0" "getReferer\0"
    "resolve\0" "escapeString\0" "unescapeString\0" "loadString\0",
    "getVar\0" "setVar\0" "go\0" "prev\0" "newContext\0" "getCurrentCard\0"
    "refresh\0",
    "prompt\0" "confirm\0" "alert\0",
    "print\0" "println\0",
};

/* ---- Expressions (WMLScript: 6.3, 7.3) ---- */

static void assignment(int want);
static void unary(void);

static void enter_nesting(void)
{
    if (++cc->depth > WMLS_MAX_PARSE_DEPTH)
        fail();
}

/* The arguments of a call in parentheses: how many */
static int arguments(void)
{
    int argc = 0;
    expect(P_LPAREN);
    if (!at_punct(P_RPAREN))
    {
        do
        {
            assignment(1);
            argc++;
        }
        while (accept(P_COMMA));
    }
    expect(P_RPAREN);
    return argc;
}

/* Lib.func(args) (WMLScript: 6.4.2.3), Unit#func(args) (6.4.2.2) or
 * func(args) (6.4.2.1): the callee, then the arguments of all three at
 * the one place, so that nesting costs the frames of unary() and
 * assignment() only */
static void call(const char *name, uint8_t len)
{
    int lib = -1, url = -1, func = -1;
    uint16_t name_const = 0;
    if (accept(P_DOT))
    {
        lib = names_find(lib_names, name, len);
        if (lib < 0 || !(FEATURE_WMLS_CONSOLE || lib != LIB_CONSOLE))
            fail();
        name = take_name();
        func = names_find(lib_funcs[lib], name, cc->name_len);
    }
    else if (accept(P_HASH))
    {
        url = find_url(name, len);
        name = take_name();
        name_const = (uint16_t)string_const(name, cc->name_len, 0);
    }
    else
    {
        func = find_func(name, len);
    }
    if (func < 0 && url < 0)
        fail();                         /* no such library function, unit or function */
    int argc = arguments();
    if (lib >= 0)
    {
        if (argc != wmls_lib_argc((unsigned)lib, (unsigned)func))
            fail();                     /* its arity */
        if (func <= 7)
        {
            emit((uint8_t)(OP_CALL_LIB_S | func));
        }
        else
        {
            emit(OP_CALL_LIB);
            emit((uint8_t)func);
        }
        emit((uint8_t)lib);
        return;
    }
    if (url >= 0)
    {
        uint16_t url_const = cc->url[url].url;
        if (url_const <= 255 && name_const <= 255)
        {
            emit(OP_CALL_URL);
            emit((uint8_t)url_const);
            emit((uint8_t)name_const);
        }
        else
        {
            emit(OP_CALL_URL_W);
            emit16(url_const);
            emit16(name_const);
        }
        emit((uint8_t)argc);
        return;
    }
    /* a local function takes as many as it has (the browser pads or drops) */
    int want = cc->func[func].args;
    strict_error(argc != want);         /* exactly its arguments (6.4.1) */
    for (; argc > want; argc--)
        emit(OP_POP);
    for (; argc < want; argc++)
        emit(OP_CONST_ES);
    if (func <= 7)
    {
        emit((uint8_t)(OP_CALL_S | func));
    }
    else
    {
        emit(OP_CALL);
        emit((uint8_t)func);
    }
}

/* A name in an expression: a variable, or a call */
static void name_expression(void)
{
    const char *name = take_name();
    uint8_t len = cc->name_len;
    if (at_punct(P_DOT) || at_punct(P_HASH) || at_punct(P_LPAREN))
    {
        call(name, len);
        return;
    }
    int var = find_var(name, len);
    if (var < 0)
        fail();                         /* not declared */
    if (at_punct(P_INC) || at_punct(P_DEC))
    {
        /* postfix: the value before */
        emit_var(OP_LOAD_VAR, var);
        emit_var(at_punct(P_INC) ? OP_INCR_VAR : OP_DECR_VAR, var);
        advance();
        return;
    }
    emit_var(OP_LOAD_VAR, var);
}

static void primary(void)
{
    token_t *tok = &cc->tok;
    if (tok->kind == T_INT)
    {
        strict_error(tok->big != 0);    /* past maxInt (6.1.5.1) */
        load_int(tok->num);
    }
    else if (tok->kind == T_FLOAT)
    {
        union {
            float    real;
            uint32_t bits;
        } conv;
        conv.real = (float)tok->real;
        load_const(add_const(WMLS_FLOAT, conv.bits));
    }
    else if (tok->kind == T_STRING)
    {
        if (tok->len == 0)
            emit(OP_CONST_ES);
        else
            load_const(string_const(tok->at, tok->len, 1));
    }
    else if (at_word(W_TRUE) || at_word(W_FALSE))
    {
        emit(at_word(W_TRUE) ? OP_CONST_TRUE : OP_CONST_FALSE);
    }
    else if (at_word(W_INVALID))
    {
        emit(OP_CONST_INVALID);
    }
    else if (at_punct(P_LPAREN))
    {
        advance();
        enter_nesting();
        assignment(1);
        while (accept(P_COMMA))
        {
            emit(OP_POP);
            assignment(1);
        }
        cc->depth--;
        expect(P_RPAREN);
        return;
    }
    else
    {
        name_expression();
        return;
    }
    advance();
}

/* ++name / --name: the value after */
static void prefix_step(int incr)
{
    advance();
    const char *name = take_name();
    int var = find_var(name, cc->name_len);
    if (var < 0)
        fail();
    emit_var(incr ? OP_INCR_VAR : OP_DECR_VAR, var);
    emit_var(OP_LOAD_VAR, var);
}

/* WMLScript:
 *  - 6.3.2 Arithmetic Operators (unary - + ~)
 *  - 6.3.3 Logical Operators (!)
 *  - 6.3.9 typeof Operator
 *  - 6.3.10 isvalid Operator */
static void unary(void)
{
    if (at_punct(P_INC) || at_punct(P_DEC))
    {
        prefix_step(at_punct(P_INC));
        return;
    }
    if (at_punct(P_SUB) && cc->next.kind == T_INT)
    {
        /* a negative literal: -2147483648 is minInt, not -(minInt) */
        advance();
        strict_error(cc->tok.big > 1);
        load_int((int32_t)(0u - (uint32_t)cc->tok.num));
        advance();
        return;
    }
    static const uint8_t prefix_op[] = { OP_UMINUS, OP_B_NOT, OP_NOT };
    int which = -1;
    if (at_punct(P_SUB))
        which = 0;
    else if (at_punct(P_TILDE))
        which = 1;
    else if (at_punct(P_NOT))
        which = 2;
    if (which >= 0 || at_punct(P_ADD) || at_word(W_TYPEOF) || at_word(W_ISVALID))
    {
        int word = cc->tok.kind - T_WORD;
        int plus = at_punct(P_ADD);
        advance();
        enter_nesting();
        unary();
        cc->depth--;
        if (which >= 0)
            emit(prefix_op[which]);
        else if (plus)
        {
            /* +x: the number it converts to (rule 5): x * 1 */
            emit(OP_CONST_1);
            emit(OP_MUL);
        }
        else
            emit(word == W_TYPEOF ? OP_TYPEOF : OP_ISVALID);
        return;
    }
    primary();
}

/* The binary operator at the token: its precedence << 8 | its
 * instruction (0: none).  && and || are 1 and 2 (they short-circuit). */
static int binary_op(void)
{
    static const uint8_t punct[] = {
        P_OR, P_AND, P_BOR, P_BXOR, P_BAND, P_EQ, P_NE, P_LT, P_GT, P_LE, P_GE,
        P_SHL, P_SHR, P_USHR, P_ADD, P_SUB, P_MUL, P_FDIV, P_REM
    };
    static const uint8_t opcode[] = {
        OP_SCOR, OP_SCAND, OP_B_OR, OP_B_XOR, OP_B_AND, OP_EQ, OP_NE, OP_LT, OP_GT,
        OP_LE, OP_GE, OP_B_LSHIFT, OP_B_RSSHIFT, OP_B_RSZSHIFT, OP_ADD, OP_SUB,
        OP_MUL, OP_DIV, OP_REM
    };
    static const uint8_t prec[] = { 1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 7, 8, 8, 8, 9, 9, 10, 10, 10 };
    if (at_word(W_DIV))
        return 10 << 8 | OP_IDIV;
    if (cc->tok.kind != T_PUNCT)
        return 0;
    for (unsigned idx = 0; idx < sizeof(punct); idx++)
        if (cc->tok.punct == punct[idx])
            return prec[idx] << 8 | opcode[idx];
    return 0;
}

/* An operator off the stack, emitted */
static void reduce(void)
{
    pending_t *top = &cc->pend[--cc->ops];
    if (top->op == OP_SCAND || top->op == OP_SCOR)
    {
        emit(OP_TOBOOL);
        place(top->patch);
    }
    else
    {
        emit(top->op);
    }
}

/* WMLScript: 6.3.2-6.3.5 the binary operators, by precedence with an
 * explicit operator stack (nesting takes no stack frames) */
static void binary(void)
{
    int base = cc->ops;
    unary();
    for (;;)
    {
        int found = binary_op();
        int prec = found >> 8;
        uint8_t op = (uint8_t)found;
        while (cc->ops > base && cc->pend[cc->ops - 1].prec >= prec && prec)
            reduce();
        if (!prec)
            break;
        if (cc->ops >= OPSTACK)
            fail();
        pending_t *entry = &cc->pend[cc->ops++];
        entry->op = op;
        entry->prec = (uint8_t)prec;
        entry->patch = WMLS_NONE;
        if (op == OP_SCAND || op == OP_SCOR)
        {
            emit(op);
            entry->patch = jump_to(WMLS_NONE, OP_TJUMP_FW_W);
        }
        advance();
        unary();
    }
    while (cc->ops > base)
        reduce();
}

/* WMLScript: 6.3.8 Conditional Operator */
static void conditional(int want)
{
    binary();
    if (at_punct(P_QUESTION))
    {
        advance();
        label_t other = jump_to(WMLS_NONE, OP_TJUMP_FW_W);
        enter_nesting();
        assignment(1);
        expect(P_COLON);
        label_t done = jump_to(WMLS_NONE, OP_JUMP_FW_W);
        place(other);
        assignment(1);
        cc->depth--;
        place(done);
    }
    if (!want)
        emit(OP_POP);
}

/* The assignment operator at the token: the binary operator it applies
 * (0: a plain =), -1 when it is none */
static int assign_op(const token_t *tok)
{
    static const uint8_t punct[] = {
        P_ASSIGN, P_ADD_ASG, P_SUB_ASG, P_MUL_ASG, P_FDIV_ASG, P_DIV_ASG, P_REM_ASG,
        P_SHL_ASG, P_SHR_ASG, P_USHR_ASG, P_AND_ASG, P_OR_ASG, P_XOR_ASG
    };
    static const uint8_t opcode[] = {
        0, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_IDIV, OP_REM, OP_B_LSHIFT,
        OP_B_RSSHIFT, OP_B_RSZSHIFT, OP_B_AND, OP_B_OR, OP_B_XOR
    };
    if (tok->kind != T_PUNCT)
        return -1;
    for (unsigned idx = 0; idx < sizeof(punct); idx++)
        if (tok->punct == punct[idx])
            return opcode[idx];
    return -1;
}

/* WMLScript: 6.3.1 Assignment Operators; `want`: leave its value */
static void assignment(int want)
{
    int op = assign_op(&cc->next);
    if (op < 0 || !is_name(&cc->tok))
    {
        conditional(want);
        return;
    }
    const char *name = take_name();
    int var = find_var(name, cc->name_len);
    if (var < 0)
        fail();
    advance();                          /* the operator */
    enter_nesting();
    if (op == OP_ADD || op == OP_SUB)
    {
        assignment(1);
        emit(op == OP_ADD ? OP_ADD_ASG : OP_SUB_ASG);
        emit((uint8_t)var);
    }
    else
    {
        if (op)
            emit_var(OP_LOAD_VAR, var);
        assignment(1);
        if (op)
            emit((uint8_t)op);
        emit_var(OP_STORE_VAR, var);
    }
    cc->depth--;
    if (want)
        emit_var(OP_LOAD_VAR, var);
}

/* An Expression: assignments joined by commas (6.3.7); `want`: leave
 * the last one's value */
static void expression(int want)
{
    assignment(want);
    while (accept(P_COMMA))
    {
        if (want)
            emit(OP_POP);
        assignment(want);
    }
}

/* An expression whose value goes unused (a statement, a for loop's
 * update): name++ and ++name are then the one step */
static void discarded(void)
{
    uint16_t start = here();
    expression(0);
    wmls_insn_t first, second;
    const uint8_t *code = cc->unit->arena + start;
    int len = here() - start;
    int first_len = wmls_decode(code, len, &first);
    if (!first_len || first_len >= len)
        return;
    int second_len = wmls_decode(code + first_len, len - first_len, &second);
    if (first_len + second_len + 1 != len || code[len - 1] != OP_POP)
        return;
    if (first.arg != second.arg)
        return;
    int is_step = second.op == OP_INCR_VAR || second.op == OP_DECR_VAR;
    int load_step = first.op == OP_LOAD_VAR && is_step;         /* name++ */
    int step_load = second.op == OP_LOAD_VAR &&
                    (first.op == OP_INCR_VAR || first.op == OP_DECR_VAR);  /* ++name */
    if (!load_step && !step_load)
        return;
    uint8_t step = load_step ? second.op : first.op;
    cc->unit->used = start;
    emit_var(step, first.arg);
}

/* ---- Statements (WMLScript: 6.5, 7.3) ---- */

static void statement(void);

/* a [= e], b ... (6.5.4: an initialiser is a ConditionalExpression) */
static void declarations(void)
{
    do
    {
        const char *name = take_name();
        int var = add_var(name, cc->name_len);
        if (accept(P_ASSIGN))
        {
            if (WMLS_STRICT)
                conditional(1);
            else
                assignment(1);
            emit_var(OP_STORE_VAR, var);
        }
    }
    while (accept(P_COMMA));
}

WAP_NOINLINE
static void var_statement(void)
{
    advance();
    declarations();
    expect(P_SEMI);
}

/* ( expression ): a condition, its jump when false */
static label_t condition(void)
{
    expect(P_LPAREN);
    expression(1);
    expect(P_RPAREN);
    return jump_to(WMLS_NONE, OP_TJUMP_FW_W);
}

/* if ... else if ... else: a chain is one level, however long */
WAP_NOINLINE
static void if_statement(void)
{
    label_t done = WMLS_NONE;
    for (;;)
    {
        advance();                      /* if */
        label_t other = condition();
        statement();
        if (!at_word(W_ELSE))
        {
            place(other);
            break;
        }
        advance();
        done = jump_to(done, OP_JUMP_FW_W);
        place(other);
        if (!at_word(W_IF))
        {
            statement();
            break;
        }
    }
    place(done);
}

/* Read again from a token (its start): the token and the next one */
static void reread(const char *start)
{
    cc->pos = start;
    lex(&cc->next);
    advance();
}

/* Past the tokens up to the ')' that closes the one open */
static void skip_to_paren(void)
{
    int open = 0;
    while (cc->tok.kind != T_EOF && !(open == 0 && at_punct(P_RPAREN)))
    {
        open += at_punct(P_LPAREN);
        open -= at_punct(P_RPAREN);
        advance();
    }
}

static void loop_body(loop_t *loop)
{
    loop->outer = cc->loop;
    cc->loop = loop;
    statement();
    cc->loop = loop->outer;
}

WAP_NOINLINE
static void while_statement(void)
{
    advance();
    loop_t loop = { WMLS_NONE, WMLS_NONE, here(), 0, NULL };
    loop.brk = condition();
    loop_body(&loop);
    jump_back(loop.top);
    place(loop.brk);
}

/* for ( [var] init ; cond ; update ) body */
WAP_NOINLINE
static void for_statement(void)
{
    advance();
    expect(P_LPAREN);
    if (at_word(W_VAR))
    {
        advance();
        declarations();
    }
    else if (!at_punct(P_SEMI))
    {
        discarded();
    }
    expect(P_SEMI);
    loop_t loop = { WMLS_NONE, WMLS_NONE, here(), 1, NULL };
    if (!at_punct(P_SEMI))
    {
        expression(1);
        loop.brk = jump_to(loop.brk, OP_TJUMP_FW_W);
    }
    expect(P_SEMI);
    /* the update runs after the body: its text is read again there */
    const char *update = cc->tok.start;
    skip_to_paren();
    expect(P_RPAREN);
    loop_body(&loop);
    place(loop.cont);
    const char *after = cc->tok.start;
    reread(update);
    if (!at_punct(P_RPAREN))
        discarded();
    reread(after);
    jump_back(loop.top);
    place(loop.brk);
}

WAP_NOINLINE
static void return_statement(void)
{
    advance();
    if (accept(P_SEMI))
    {
        emit(OP_RETURN_ES);
        return;
    }
    expression(1);
    expect(P_SEMI);
    emit(OP_RETURN);
}

static void statement(void)
{
    enter_nesting();
    if (at_punct(P_LBRACE))
    {
        advance();
        while (!at_punct(P_RBRACE))
            statement();
        advance();
    }
    else if (accept(P_SEMI))
    {
        /* the empty statement */
    }
    else if (at_word(W_VAR))
        var_statement();
    else if (at_word(W_IF))
        if_statement();
    else if (at_word(W_WHILE))
        while_statement();
    else if (at_word(W_FOR))
        for_statement();
    else if (at_word(W_BREAK) || at_word(W_CONTINUE))
    {
        int is_break = at_word(W_BREAK);
        if (!cc->loop)
            fail();                     /* 6.5.8, 6.5.9: inside a loop only */
        advance();
        expect(P_SEMI);
        loop_t *loop = cc->loop;
        if (is_break)
            loop->brk = jump_to(loop->brk, OP_JUMP_FW_W);
        else if (loop->is_for)
            loop->cont = jump_to(loop->cont, OP_JUMP_FW_W);     /* to the update */
        else
            jump_back(loop->top);
    }
    else if (at_word(W_RETURN))
        return_statement();
    else
    {
        discarded();
        expect(P_SEMI);
    }
    cc->depth--;
}

/* ---- Pragmas and functions (WMLScript: 6.7, 6.4.1) ---- */

static int pragma_string(void)
{
    if (cc->tok.kind != T_STRING)
        fail();
    int idx = string_const(cc->tok.at, cc->tok.len, 1);
    advance();
    return idx;
}

static wmls_pragma_t *new_pragma(uint8_t type)
{
    wmls_unit_t *unit = cc->unit;
    if (unit->pragmas >= WMLS_MAX_PRAGMAS)
        fail();
    wmls_pragma_t *pragma = &unit->pragma[unit->pragmas++];
    memset(pragma, 0, sizeof(*pragma));
    pragma->type = type;
    return pragma;
}

/* use access domain "d" [path "p"] | use access path "p" (6.7.2) */
static void access_pragma(void)
{
    strict_error(cc->seen_access);      /* one access pragma */
    cc->seen_access = 1;
    int seen = 0;
    while (at_word(W_DOMAIN) || at_word(W_PATH))
    {
        int type = at_word(W_PATH) ? PRAGMA_ACCESS_PATH : PRAGMA_ACCESS_DOMAIN;
        strict_error((seen >> type) != 0);  /* domain, then path, each once */
        seen |= 1 << type;
        advance();
        new_pragma((uint8_t)type)->arg[0] = (uint16_t)pragma_string();
    }
    if (!seen)
        fail();
}

/* use meta name / http equiv / user agent "p" "v" ["s"] (6.7.3): only a
 * user agent property goes to the bytecode */
static void meta_pragma(void)
{
    int user_agent = 0;
    if (at_word(W_NAME))
    {
        advance();
    }
    else if (at_word(W_HTTP))
    {
        advance();
        if (!at_word(W_EQUIV))
            fail();
        advance();
    }
    else if (at_word(W_USER))
    {
        advance();
        if (!at_word(W_AGENT))
            fail();
        advance();
        user_agent = 1;
    }
    else
    {
        fail();
    }
    int prop = pragma_string();
    int value = pragma_string();
    int scheme = cc->tok.kind == T_STRING ? pragma_string() : -1;
    if (!user_agent)
        return;
    wmls_pragma_t *pragma = new_pragma(scheme < 0 ? PRAGMA_UA_PROP : PRAGMA_UA_PROP_SCHEME);
    pragma->arg[0] = (uint16_t)prop;
    pragma->arg[1] = (uint16_t)value;
    if (scheme >= 0)
        pragma->arg[2] = (uint16_t)scheme;
}

static void pragma(void)
{
    strict_error(cc->seen_function);    /* pragmas come first (6.7) */
    advance();
    if (at_word(W_URL))
    {
        advance();
        const char *name = take_name();
        uint8_t len = cc->name_len;
        int have = find_url(name, len);
        strict_error(have >= 0);        /* one name, one unit (6.7.1) */
        if (have < 0 && cc->urls >= URL_PRAGMAS)
            fail();
        int idx = have >= 0 ? have : cc->urls++;
        cc->url[idx].name = name;
        cc->url[idx].len = len;
        cc->url[idx].url = (uint16_t)pragma_string();
    }
    else if (at_word(W_ACCESS))
    {
        advance();
        access_pragma();
    }
    else if (at_word(W_META))
    {
        advance();
        meta_pragma();
    }
    else
    {
        fail();
    }
    expect(P_SEMI);
}

/* [extern] function name ( params ) { body } [;] */
static void function(void)
{
    int is_extern = at_word(W_EXTERN);
    if (is_extern)
        advance();
    if (!at_word(W_FUNCTION))
        fail();
    advance();
    const char *name = take_name();
    uint8_t len = cc->name_len;
    int idx = find_func(name, len);
    wmls_func_t *func = &cc->unit->func[idx];
    cc->vars = 0;
    expect(P_LPAREN);
    if (!at_punct(P_RPAREN))
    {
        do
        {
            const char *param = take_name();
            add_var(param, cc->name_len);
        }
        while (accept(P_COMMA));
    }
    expect(P_RPAREN);
    func->args = cc->vars;
    func->code = here();
    func->name = is_extern ? store_string(name, len, 0) : WMLS_NONE;
    if (!at_punct(P_LBRACE))
        fail();
    cc->seen_extern |= (uint8_t)is_extern;
    statement();
    emit(OP_RETURN_ES);
    func->size = (uint16_t)(here() - func->code);
    func->vars = cc->vars;
    accept(P_SEMI);
}

/* Before compiling: every function's name and parameters, so a call
 * can come first (and two of one name are an error) */
static void scan_functions(void)
{
    for (advance(); cc->tok.kind != T_EOF; advance())
    {
        if (!at_word(W_FUNCTION))
            continue;
        advance();
        if (!is_name(&cc->tok))
            fail();
        const char *name = cc->tok.at;
        uint8_t len = (uint8_t)cc->tok.len;
        int have = find_func(name, len);
        strict_error(have >= 0);        /* names are unique (6.4.1) */
        if (cc->funcs >= WMLS_MAX_FUNCS)
            fail();
        advance();
        int args = 0;
        if (at_punct(P_LPAREN))
            for (advance(); !at_punct(P_RPAREN) && cc->tok.kind != T_EOF; advance())
                args += is_name(&cc->tok);
        cc->func[cc->funcs].name = name;
        cc->func[cc->funcs].len = len;
        cc->func[cc->funcs].args = (uint8_t)args;
        cc->funcs++;
    }
}

/* The strings up to the code, the constant table above them */
static void finish(void)
{
    wmls_unit_t *unit = cc->unit;
    int strings = unit->cap - cc->str_low;
    int table = WMLS_CONST_SIZE * unit->consts;
    if (unit->used + strings + table > unit->cap)
        fail();
    uint16_t shift = (uint16_t)(cc->str_low - unit->used);
    memmove(unit->arena + unit->used, unit->arena + cc->str_low, (size_t)strings);
    unit->used = (uint16_t)(unit->used + strings);
    for (int idx = 0; idx < unit->funcs; idx++)
        if (unit->func[idx].name != WMLS_NONE)
            unit->func[idx].name = (uint16_t)(unit->func[idx].name - shift);
    for (int idx = 0; idx < unit->consts; idx++)
    {
        uint32_t bits = cc->const_bits[idx];
        if (cc->const_type[idx] == WMLS_STRING)
            bits -= shift;
        uint8_t *entry = unit->arena + unit->cap - WMLS_CONST_SIZE * (idx + 1);
        entry[0] = cc->const_type[idx];
        for (int byte = 0; byte < 4; byte++)
            entry[1 + byte] = (uint8_t)(bits >> (8 * byte));
    }
}

int wmls_compile(wmls_unit_t *unit, wmls_vm_t *scratch, const char *src, int len)
{
    compiler_t *outer = cc;
    cc = (compiler_t *)(void *)scratch;
    memset(cc, 0, sizeof(*cc));
    wmls_unit_bind(unit, unit->arena, unit->cap);
    cc->unit = unit;
    cc->cs = wmls_take_charset();
    cc->str_low = unit->cap;
    int status = -1;
    if (setjmp(cc->fail) == 0)
    {
        cc->src = cc->pos = src;
        cc->end = src + len;
        lex(&cc->next);
        scan_functions();
        unit->funcs = cc->funcs;
        cc->pos = src;
        lex(&cc->next);
        advance();
        while (cc->tok.kind != T_EOF)
        {
            if (at_word(W_USE))
            {
                pragma();
                continue;
            }
            cc->seen_function = 1;
            function();
        }
        strict_error(!cc->seen_extern); /* something to call (6.4.1) */
        finish();
        status = wmls_verify(unit);
    }
    if (status)
        wmls_unit_bind(unit, unit->arena, unit->cap);
    cc = outer;
    return status;
}

#endif /* FEATURE_WMLS */
