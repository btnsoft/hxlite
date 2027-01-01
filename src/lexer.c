/* Haxe lexer.
 *
 * raw_token() reads one token from the text. active_token() sits on top of it, carries out the
 * directives (#if, #elseif, #else, #end, #error, #line) and only lets through what is switched
 * on. The parser calls lex_peek(), which keeps up to LOOKAHEAD tokens.
 *
 * Sections: names of tokens, set-up, characters, strings, numbers and patterns, raw tokens,
 * conditions, directives, lookahead, markup.
 *
 * Scan functions take the offset of what they read and return the offset behind it. Every
 * mistake leaves through hx_fail(), a longjmp. */
#include "lexer.h"

#include <stdio.h>
#include <stdlib.h>

/* ---- names of tokens ---- */

/* ORDER KEYWORD: in the order of K_FUNCTION .. K_OVERLOAD. */
static const char *const keywords[T_KW_LAST - T_KW_FIRST + 1] = {
    "function", "class", "var", "if", "else", "while", "do", "for", "break",
    "continue", "return", "extends", "implements", "import", "switch", "case", "default",
    "static", "public", "private", "try", "catch", "new", "this", "throw", "extern", "enum",
    "in", "interface", "untyped", "cast", "override", "typedef", "dynamic", "package",
    "inline", "using", "null", "true", "false", "abstract", "macro", "final", "operator",
    "overload",
};

/* Marks the atoms of keywords with their token kind, raw_token() finds it there. */
void lex_keywords(AtomTable *t) {
    for (int i = 0; i < (int)(sizeof keywords / sizeof *keywords); i++)
        atom(t, keywords[i])->kw = T_KW_FIRST + i;
}

/* ORDER OPERATOR: the text, the compound assignment, the precedence and the name in macros. */
const OpInfo op_info[OP_COUNT] = {
    [OP_NONE]      = {"",    "",      PREC_ASSIGN,    NULL},
    [OP_ADD]       = {"+",   "+=",    PREC_SUM,       "OpAdd"},
    [OP_MULT]      = {"*",   "*=",    PREC_PRODUCT,   "OpMult"},
    [OP_DIV]       = {"/",   "/=",    PREC_PRODUCT,   "OpDiv"},
    [OP_SUB]       = {"-",   "-=",    PREC_SUM,       "OpSub"},
    [OP_ASSIGN]    = {"=",   "",      PREC_ASSIGN,    "OpAssign"},
    [OP_EQ]        = {"==",  "",      PREC_COMPARE,   "OpEq"},
    [OP_NEQ]       = {"!=",  "",      PREC_COMPARE,   "OpNotEq"},
    [OP_GT]        = {">",   "",      PREC_COMPARE,   "OpGt"},
    [OP_GTE]       = {">=",  "",      PREC_COMPARE,   "OpGte"},
    [OP_LT]        = {"<",   "",      PREC_COMPARE,   "OpLt"},
    [OP_LTE]       = {"<=",  "",      PREC_COMPARE,   "OpLte"},
    [OP_AND]       = {"&",   "&=",    PREC_BITS,      "OpAnd"},
    [OP_OR]        = {"|",   "|=",    PREC_BITS,      "OpOr"},
    [OP_XOR]       = {"^",   "^=",    PREC_BITS,      "OpXor"},
    [OP_BOOL_AND]  = {"&&",  "&&=",   PREC_BOOL_AND,  "OpBoolAnd"},
    [OP_BOOL_OR]   = {"||",  "||=",   PREC_BOOL_OR,   "OpBoolOr"},
    [OP_SHL]       = {"<<",  "<<=",   PREC_SHIFT,     "OpShl"},
    [OP_SHR]       = {">>",  ">>=",   PREC_SHIFT,     "OpShr"},
    [OP_USHR]      = {">>>", ">>>=",  PREC_SHIFT,     "OpUShr"},
    [OP_MOD]       = {"%",   "%=",    PREC_MODULO,    "OpMod"},
    [OP_INTERVAL]  = {"...", "",      PREC_INTERVAL,  "OpInterval"},
    [OP_ARROW]     = {"=>",  "",      PREC_ARROW,     "OpArrow"},
    [OP_IN]        = {"in",  "",      PREC_IN,        "OpIn"},
    [OP_NULL_COAL] = {"??",  "?\?=",  PREC_NULL_COAL, "OpNullCoal"},
    /* unary */
    [OP_INCR]      = {"++",  "",      PREC_ASSIGN,    "OpIncrement"},
    [OP_DECR]      = {"--",  "",      PREC_ASSIGN,    "OpDecrement"},
    [OP_NOT]       = {"!",   "",      PREC_ASSIGN,    "OpNot"},
    [OP_NEG]       = {"-",   "",      PREC_ASSIGN,    "OpNeg"},
    [OP_NEGBITS]   = {"~",   "",      PREC_ASSIGN,    "OpNegBits"},
    [OP_SPREAD]    = {"...", "",      PREC_ASSIGN,    "OpSpread"},
};

/* An operator as it is written, alone or with the = of a compound assignment. */
const char *op_str(int op) {
    const OpInfo *info = &op_info[op & (OP_ASSIGN_OP - 1)];
    return op & OP_ASSIGN_OP ? info->compound : info->text;
}

char *tok_str(Core *c, const Token *t) {
    /* ORDER TOKEN: T_SEMI .. T_RPAREN */
    static const char *const punct[] = {
        ";", ":", ",", ".", "?.", "?", "@", "->", "...", "[", "]", "{", "}", "(", ")",
    };
    switch (t->kind) {
    case T_EOF: return hx_sprintf(c, "<end of file>");
    case T_IDENT: return hx_sprintf(c, "%s", t->a->s);
    case T_INT: return hx_sprintf(c, "%s", t->a->s);
    case T_FLOAT: return hx_sprintf(c, "%s", t->a->s);
    case T_DOLLAR: return hx_sprintf(c, "$%s", t->a->s);
    case T_STR: return hx_sprintf(c, "\"%s\"", t->a->s);
    case T_SSTR: return hx_sprintf(c, "\"%s\"", t->a->s);
    case T_REGEX: return hx_sprintf(c, "~/%s/%s", t->a->s, t->suffix->s);
    case T_SHARP: return hx_sprintf(c, "#%s", t->a->s);
    case T_BINOP: return hx_sprintf(c, "%s", op_str(t->op));
    case T_UNOP: return hx_sprintf(c, "%s", op_str(t->op));
    default: break;
    }
    if (t->kind >= T_KW_FIRST)
        return hx_sprintf(c, "keyword \"%s\"", keywords[t->kind - T_KW_FIRST]);
    return hx_sprintf(c, "%s", punct[t->kind - T_SEMI]);
}

/* What stands behind the backslash when a character has to be escaped, 0 when it does not. */
static char escape_letter(char ch) {
    switch (ch) {
    case '\n': return 'n';
    case '\t': return 't';
    case '\r': return 'r';
    case '"': return '"';
    case '\\': return '\\';
    default: return 0;
    }
}

/* The token as it would be written. */
char *tok_shown(Core *c, const Token *t) {
    if (t->kind != T_STR && t->kind != T_SSTR)
        return tok_str(c, t);
    /* padded so that there is room for escaping every character */
    char *text = hx_sprintf(c, "\"%*s\"", (int)t->a->len * 2, "");
    char *out = text + 1;
    for (const char *s = t->a->s; *s; s++) {
        char letter = escape_letter(*s);
        if (letter)
            *out++ = '\\';
        *out++ = letter ? letter : *s;
    }
    *out++ = '"';
    *out = 0;
    return text;
}

/* ---- set-up ---- */

/* The value of a define or NULL. comp_define() enters a name in every spelling with - and _. */
Atom *define_get(Define *d, Atom *name) {
    for (; d; d = d->next) {
        if (d->name == name)
            return d->value;
    }
    return NULL;
}

/* Starts at the beginning of the file, behind a byte order mark and a "#!" line. */
void lex_init(Lexer *l, Core *c, SrcFile *f, Define *defs) {
    memset(l, 0, sizeof *l);
    l->c = c;
    l->f = f;
    l->defs = defs;
    if (f->len >= 3 && memcmp(f->text, "\xef\xbb\xbf", 3) == 0)
        l->off = 3;
    if (l->off + 1 < (int)f->len && f->text[l->off] == '#' && f->text[l->off + 1] == '!') {
        while (l->off < (int)f->len && f->text[l->off] != '\n' && f->text[l->off] != '\r')
            l->off++;
    }
}

void lex_at(Lexer *l, int off) {
    l->off = off;
    l->qh = l->qn = 0;
}

static Pos at(Lexer *l, int lo, int hi) {
    Pos p = {l->f, lo, hi};
    return p;
}

/* ---- characters ---- */

static bool ident_start(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool digit(int c) {
    return c >= '0' && c <= '9';
}

static bool hexdigit(int c) {
    return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int hexval(int c) {
    return digit(c) ? c - '0' : (c | 32) - 'a' + 10;
}

/* The byte at an offset, -1 behind the end. */
static int ch(Lexer *l, int i) {
    return i < (int)l->f->len ? (unsigned char)l->f->text[i] : -1;
}

static int scan_ident(Lexer *l, int i) {
    while (ident_start(ch(l, i)) || digit(ch(l, i)))
        i++;
    return i;
}

static int scan_line(Lexer *l, int i) {
    while (ch(l, i) >= 0 && ch(l, i) != '\n' && ch(l, i) != '\r')
        i++;
    return i;
}

/* The rest of a comment, i is the offset behind its opening. */
static int scan_comment(Lexer *l, int i) {
    int start = i - 2;
    for (;; i++) {
        if (ch(l, i) < 0)
            hx_fail(l->c, "LEX_COMMENT", at(l, start, start), "Unclosed comment");
        if (ch(l, i) == '*' && ch(l, i + 1) == '/')
            return i + 2;
    }
}

/* ---- strings ---- */

static int scan_double_quoted(Lexer *l, int start) {
    for (int i = start + 1;; i++) {
        int c = ch(l, i);
        if (c < 0)
            hx_fail(l->c, "LEX_STRING", at(l, start, start), "Unterminated string");
        if (c == '\\' && (ch(l, i + 1) == '"' || ch(l, i + 1) == '\\'))
            i++;
        else if (c == '"')
            return i + 1;
    }
}

static int scan_single_quoted(Lexer *l, int start);

/* "${ code }" inside of a string, start is the offset of "$". Quotes and comments in the code
 * hide their braces, strings in it may hold code again. */
static int scan_interpolation(Lexer *l, int start) {
    int i = start + 2;
    int depth = 0;
    for (;;) {
        int c = ch(l, i);
        if (c < 0)
            hx_fail(l->c, "LEX_STRING", at(l, start, start), "Unclosed code string");
        if (c == '"') {
            i = scan_double_quoted(l, i);
        } else if (c == '\'') {
            i = scan_single_quoted(l, i);
        } else if (c == '/' && ch(l, i + 1) == '*') {
            i = scan_comment(l, i + 2);
        } else if (c == '/' && ch(l, i + 1) == '/') {
            i = scan_line(l, i);
        } else {
            i++;
            if (c == '{')
                depth++;
            else if (c == '}' && depth-- == 0)
                return i;
        }
    }
}

/* Unlike in the other kind of string, "$$" stands for a dollar and "${" opens code. */
static int scan_single_quoted(Lexer *l, int start) {
    hx_enter(l->c, at(l, start, start));
    int i = start + 1;
    for (;;) {
        int c = ch(l, i);
        int next = ch(l, i + 1);
        if (c < 0)
            hx_fail(l->c, "LEX_STRING", at(l, start, start), "Unterminated string");
        if (c == '\\' && (next == '\'' || next == '\\')) {
            i += 2;
        } else if (c == '\'') {
            hx_leave(l->c);
            return i + 1;
        } else if (c == '$' && next == '$') {
            i += 2;
        } else if (c == '$' && next == '{') {
            i = scan_interpolation(l, i);
        } else {
            i++;
        }
    }
}

/* The text of a string literal between its quotes, while its escapes are replaced. */
typedef struct Literal {
    Lexer *l;
    int start;              /* offset of the opening quote */
    const char *s;
    int n;
} Literal;

/* c is the character behind the backslash, i its index. */
static _Noreturn void bad_escape(const Literal *lit, int c, int i, const char *msg) {
    char shown[8];
    const char *named = c ? strchr("\nn\tt\rr\bb\\\\\"\"\'\'", c) : NULL;
    if (named && (c < 32 || c == '\\' || c == '"' || c == '\''))
        snprintf(shown, sizeof shown, "\\%c", named[1]);
    else
        snprintf(shown, sizeof shown, c < 32 || c > 126 ? "\\%03d" : "%c", c & 255);
    int where = lit->start + i;
    hx_fail(lit->l->c, "LEX_ESCAPE", at(lit->l, where, where), "Invalid escape sequence \\%s%s%s",
            shown, msg ? ". " : "", msg ? msg : "");
}

/* \NNN with three octal digits, i is the index of the first. */
static char octal_escape(const Literal *lit, int i) {
    const char *s = lit->s;
    int code = 0;
    for (int k = 0; k < 3; k++) {
        if (i + k >= lit->n || s[i + k] < '0' || s[i + k] > '7')
            bad_escape(lit, (unsigned char)s[i], i, NULL);
        code = code * 8 + (s[i + k] - '0');
    }
    if (code > 127) {
        char msg[96];
        snprintf(msg, sizeof msg,
                 "Values greater than \\177 are not allowed. Use \\u00%02x instead.",
                 (unsigned)code);
        bad_escape(lit, (unsigned char)s[i], i, msg);
    }
    return (char)code;
}

/* \xNN, i is the index of the x. */
static char hex_escape(const Literal *lit, int i) {
    const char *s = lit->s;
    if (i + 2 >= lit->n || !hexdigit(s[i + 1]) || !hexdigit(s[i + 2]))
        bad_escape(lit, 'x', i, "Must be followed by a hexadecimal sequence.");
    int code = hexval(s[i + 1]) * 16 + hexval(s[i + 2]);
    if (code > 127) {
        char msg[96];
        snprintf(msg, sizeof msg,
                 "Values greater than \\x7f are not allowed. Use \\u00%c%c instead.", s[i + 1],
                 s[i + 2]);
        bad_escape(lit, 'x', i, msg);
    }
    return (char)code;
}

/* \uNNNN or \u{N...}, i is the index of the u. *last receives the index of its last character. */
static uint32_t unicode_escape(const Literal *lit, int i, int *last) {
    static const char malformed[] =
        "Must be followed by a hexadecimal sequence enclosed in curly brackets.";
    const char *s = lit->s;
    const int n = lit->n;
    uint32_t code = 0;
    int k = 1;
    if (i + 1 < n && s[i + 1] == '{') {
        k = 2;
        while (i + k < n && hexdigit(s[i + k]) && code <= 0x10ffff)
            code = code * 16 + (uint32_t)hexval(s[i + k++]);
        if (code > 0x10ffff)
            bad_escape(lit, 'u', i,
                       "Maximum allowed value for unicode escape sequence is \\u{10FFFF}");
        if (k == 2 || i + k >= n || s[i + k] != '}')
            bad_escape(lit, 'u', i, malformed);
        k++;
    } else {
        for (; k <= 4; k++) {
            if (i + k >= n || !hexdigit(s[i + k]))
                bad_escape(lit, 'u', i, malformed);
            code = code * 16 + (uint32_t)hexval(s[i + k]);
        }
    }
    if (code >= 0xd800 && code < 0xe000)
        bad_escape(lit, 'u', i, "UTF-16 surrogates are not allowed in strings.");
    *last = i + k - 1;
    return code;
}

/* The value of the string literal that takes up lo .. hi, quotes included. */
static Atom *unescape(Lexer *l, int lo, int hi) {
    const Literal lit = {.l = l, .start = lo, .s = l->f->text + lo + 1, .n = hi - lo - 2};
    const char *s = lit.s;
    Buf b;
    buf_init(&b, l->c->mem);
    for (int i = 0; i < lit.n; i++) {
        if (s[i] != '\\') {
            buf_putc(&b, s[i]);
            continue;
        }
        if (++i >= lit.n)
            break;
        int c = (unsigned char)s[i];
        switch (c) {
        case 'n':
            buf_putc(&b, '\n');
            break;
        case 'r':
            buf_putc(&b, '\r');
            break;
        case 't':
            buf_putc(&b, '\t');
            break;
        case '"':
        case '\'':
        case '\\':
            buf_putc(&b, (char)c);
            break;
        case '0':
        case '1':
        case '2':
        case '3':
            buf_putc(&b, octal_escape(&lit, i));
            i += 2;
            break;
        case 'x':
            buf_putc(&b, hex_escape(&lit, i));
            i += 2;
            break;
        case 'u': {
            uint32_t code = unicode_escape(&lit, i, &i);
            buf_utf8(&b, code);
            break;
        }
        default:
            bad_escape(&lit, c, i, NULL);
        }
    }
    Atom *a = atom_n(l->c->atoms, b.n ? b.s : "", b.n);
    buf_free(&b);
    return a;
}

/* ---- numbers and patterns ---- */

/* digit ("_"? digit)* */
static int scan_digits(Lexer *l, int i, bool hex) {
    for (;;) {
        bool separated = ch(l, i) == '_';
        int d = ch(l, separated ? i + 1 : i);
        if (!(hex ? hexdigit(d) : digit(d)))
            return i;
        i += separated ? 2 : 1;
    }
}

/* The digits without their separators, which macro constants may carry as well. */
Atom *numeric_text(Core *c, const char *s, size_t len) {
    if (!memchr(s, '_', len))
        return atom_n(c->atoms, s, len);
    char *plain = arena_alloc(&c->arena, len + 1);
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] != '_')
            plain[n++] = s[i];
    }
    return atom_n(c->atoms, plain, n);
}

/* "_"? kind digit+, for example "_i64". Without one the offset stays and t->suffix is not set. */
static int scan_suffix(Lexer *l, int i, const char *kinds, Token *t) {
    int from = ch(l, i) == '_' ? i + 1 : i;
    if (ch(l, from) < 0 || !strchr(kinds, ch(l, from)) || !digit(ch(l, from + 1)))
        return i;
    int end = from + 1;
    while (digit(ch(l, end)))
        end++;
    t->suffix = atom_n(l->c->atoms, l->f->text + from, (size_t)(end - from));
    return end;
}

/* The suffix of an integer that starts at start and whose digits end at i. */
static int scan_int_suffix(Lexer *l, int start, int i, Token *t) {
    int end = scan_suffix(l, i, "iu", t);
    if (t->suffix && strcmp(t->suffix->s, "i32") && strcmp(t->suffix->s, "u32") &&
        strcmp(t->suffix->s, "i64"))
        hx_fail(l->c, "LEX_NUMBER", at(l, start, end), "%s is not a valid integer suffix",
                t->suffix->s);
    return end;
}

/* 0x digits, or digits with an optional fraction and exponent. The dot of "1." is left to the
 * parser: "1.foo" is a field of 1 and "1..." starts a range. */
static int scan_number(Lexer *l, int start, Token *t) {
    int i = start;
    if (ch(l, i) == '0' && ch(l, i + 1) == 'x' && hexdigit(ch(l, i + 2))) {
        i = scan_digits(l, i + 2, true);
        t->kind = T_INT;
        t->a = numeric_text(l->c, l->f->text + start, (size_t)(i - start));
        return scan_int_suffix(l, start, i, t);
    }

    bool is_float = false;
    if (digit(ch(l, i)))
        i = ch(l, i) == '0' ? i + 1 : scan_digits(l, i, false);     /* a leading 0 stands alone */
    if (ch(l, i) == '.' && digit(ch(l, i + 1))) {
        i = scan_digits(l, i + 1, false);
        is_float = true;
    }
    int e = i;
    if (!is_float && ch(l, e) == '.')       /* 1.e5 */
        e++;
    if (ch(l, e) == 'e' || ch(l, e) == 'E') {
        e++;
        if (ch(l, e) == '+' || ch(l, e) == '-')
            e++;
        if (digit(ch(l, e))) {
            i = scan_digits(l, e, false);
            is_float = true;
        }
    }
    t->kind = is_float ? T_FLOAT : T_INT;
    t->a = numeric_text(l->c, l->f->text + start, (size_t)(i - start));

    int end = scan_suffix(l, i, "f", t);
    if (end != i) {
        t->kind = T_FLOAT;
        if (strcmp(t->suffix->s, "f64"))
            hx_fail(l->c, "LEX_NUMBER", at(l, start, end), "%s is not a valid float suffix",
                    t->suffix->s);
        return end;
    }
    return is_float ? i : scan_int_suffix(l, start, i, t);
}

static bool four_hexdigits(Lexer *l, int i) {
    return hexdigit(ch(l, i)) && hexdigit(ch(l, i + 1)) && hexdigit(ch(l, i + 2)) &&
           hexdigit(ch(l, i + 3));
}

/* ~/pattern/options, start is the offset of "~". The escapes of the pattern are left to the
 * regular expression compiler, apart from \/ and those for control characters. */
static int scan_regex(Lexer *l, int start, Token *t) {
    int i = start + 2;
    Buf b;
    buf_init(&b, l->c->mem);
    for (;;) {
        int c = ch(l, i);
        if (c < 0 || c == '\n' || c == '\r')
            hx_fail(l->c, "LEX_REGEX", at(l, start, start), "Unterminated regular expression");
        if (c == '/')
            break;
        if (c != '\\') {
            buf_putc(&b, (char)c);
            i++;
            continue;
        }
        c = ch(l, i + 1);
        if (c == '/') {
            buf_putc(&b, '/');
        } else if (c == 'r') {
            buf_putc(&b, '\r');
        } else if (c == 'n') {
            buf_putc(&b, '\n');
        } else if (c == 't') {
            buf_putc(&b, '\t');
        } else if (c > 0 && strchr("\\$.*+^|{}[]()?-0123456789wWbBsSdDx", c)) {
            buf_put(&b, l->f->text + i, 2);
        } else if ((c == 'u' || c == 'U') && four_hexdigits(l, i + 2)) {
            buf_put(&b, l->f->text + i, 6);
            i += 4;
        } else {
            hx_fail(l->c, "LEX_CHAR", at(l, i + 1, i + 1), "Invalid character '\\'");
        }
        i += 2;
    }
    t->kind = T_REGEX;
    t->a = atom_n(l->c->atoms, b.n ? b.s : "", b.n);
    buf_free(&b);

    int options = ++i;
    while (ch(l, i) > 0 && strchr("gimsu", ch(l, i)))
        i++;
    if (ch(l, i) >= 'a' && ch(l, i) <= 'z')
        hx_fail(l->c, "LEX_REGEX", at(l, i, i), "Invalid regular expression option");
    t->suffix = atom_n(l->c->atoms, l->f->text + options, (size_t)(i - options));
    return i;
}

/* ---- raw tokens ---- */

/* White space and comments. Remembers the text of a documentation comment for the declarations
 * that ask for it. */
static int scan_blank(Lexer *l, int i) {
    for (;;) {
        int c = ch(l, i);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            i++;
        } else if (c == '/' && ch(l, i + 1) == '/') {
            i = scan_line(l, i);
        } else if (c == '/' && ch(l, i + 1) == '*') {
            int end = scan_comment(l, i + 2);
            if (ch(l, i + 2) == '*' && end - i > 4) {       /* but not the empty comment */
                int from = i + 3;
                int to = end - 2;
                if (to > from && ch(l, to - 1) == '*')
                    to--;
                l->doc = atom_n(l->c->atoms, l->f->text + from, (size_t)(to - from));
                l->docno++;
            }
            i = end;
        } else {
            return i;
        }
    }
}

/* These fill in a token and hand back the offset behind it. */
static inline int set_punct(Token *t, int kind, int end) {
    t->kind = kind;
    return end;
}

static inline int set_binop(Token *t, int op, int end) {
    t->kind = T_BINOP;
    t->op = op;
    return end;
}

static inline int set_assign(Token *t, int op, int end) {
    return set_binop(t, op | OP_ASSIGN_OP, end);
}

static inline int set_unop(Token *t, int op, int end) {
    t->kind = T_UNOP;
    t->op = op;
    return end;
}

/* ORDER OPERATOR: operators, punctuation, strings, patterns, #name and $name. The longest
 * operator wins, except behind ">": "Array<Array<Int>>" ends in two of them, so the parser
 * joins adjacent ones where an operator may stand. */
static int scan_symbol(Lexer *l, int i, Token *t) {
    const int c = ch(l, i);
    const int d = ch(l, i + 1);
    const int e = ch(l, i + 2);
    switch (c) {
    case '+':
        if (d == '+')
            return set_unop(t, OP_INCR, i + 2);
        if (d == '=')
            return set_assign(t, OP_ADD, i + 2);
        return set_binop(t, OP_ADD, i + 1);
    case '-':
        if (d == '-')
            return set_unop(t, OP_DECR, i + 2);
        if (d == '=')
            return set_assign(t, OP_SUB, i + 2);
        if (d == '>')
            return set_punct(t, T_ARROW, i + 2);
        return set_binop(t, OP_SUB, i + 1);
    case '~':
        if (d == '/')
            return scan_regex(l, i, t);
        return set_unop(t, OP_NEGBITS, i + 1);
    case '%':
        if (d == '=')
            return set_assign(t, OP_MOD, i + 2);
        return set_binop(t, OP_MOD, i + 1);
    case '&':
        if (d == '&' && e == '=')
            return set_assign(t, OP_BOOL_AND, i + 3);
        if (d == '&')
            return set_binop(t, OP_BOOL_AND, i + 2);
        if (d == '=')
            return set_assign(t, OP_AND, i + 2);
        return set_binop(t, OP_AND, i + 1);
    case '|':
        if (d == '|' && e == '=')
            return set_assign(t, OP_BOOL_OR, i + 3);
        if (d == '|')
            return set_binop(t, OP_BOOL_OR, i + 2);
        if (d == '=')
            return set_assign(t, OP_OR, i + 2);
        return set_binop(t, OP_OR, i + 1);
    case '^':
        if (d == '=')
            return set_assign(t, OP_XOR, i + 2);
        return set_binop(t, OP_XOR, i + 1);
    case '*':
        if (d == '=')
            return set_assign(t, OP_MULT, i + 2);
        return set_binop(t, OP_MULT, i + 1);
    case '/':
        if (d == '=')
            return set_assign(t, OP_DIV, i + 2);
        return set_binop(t, OP_DIV, i + 1);
    case '<':
        if (d == '<' && e == '=')
            return set_assign(t, OP_SHL, i + 3);
        if (d == '<')
            return set_binop(t, OP_SHL, i + 2);
        if (d == '=')
            return set_binop(t, OP_LTE, i + 2);
        return set_binop(t, OP_LT, i + 1);
    case '>':
        return set_binop(t, OP_GT, i + 1);
    case '=':
        if (d == '=')
            return set_binop(t, OP_EQ, i + 2);
        if (d == '>')
            return set_binop(t, OP_ARROW, i + 2);
        return set_binop(t, OP_ASSIGN, i + 1);
    case '!':
        if (d == '=')
            return set_binop(t, OP_NEQ, i + 2);
        return set_unop(t, OP_NOT, i + 1);
    case '?':
        if (d == '?' && e == '=')
            return set_assign(t, OP_NULL_COAL, i + 3);
        if (d == '?')
            return set_binop(t, OP_NULL_COAL, i + 2);
        if (d == '.')
            return set_punct(t, T_QDOT, i + 2);
        return set_punct(t, T_QUESTION, i + 1);
    case '.':
        if (d == '.' && e == '.')
            return set_punct(t, T_SPREAD, i + 3);
        return set_punct(t, T_DOT, i + 1);
    case ';': return set_punct(t, T_SEMI, i + 1);
    case ':': return set_punct(t, T_COLON, i + 1);
    case ',': return set_punct(t, T_COMMA, i + 1);
    case '[': return set_punct(t, T_LBRACK, i + 1);
    case ']': return set_punct(t, T_RBRACK, i + 1);
    case '{': return set_punct(t, T_LBRACE, i + 1);
    case '}': return set_punct(t, T_RBRACE, i + 1);
    case '(': return set_punct(t, T_LPAREN, i + 1);
    case ')': return set_punct(t, T_RPAREN, i + 1);
    case '@': return set_punct(t, T_AT, i + 1);
    case '"': {
        int end = scan_double_quoted(l, i);
        t->a = unescape(l, i, end);
        return set_punct(t, T_STR, end);
    }
    case '\'': {
        int end = scan_single_quoted(l, i);
        t->a = unescape(l, i, end);
        return set_punct(t, T_SSTR, end);
    }
    case '#': {
        if (!ident_start(d))
            hx_fail(l->c, "LEX_CHAR", at(l, i, i + 1), "Invalid character '#'");
        int end = scan_ident(l, i + 1);
        t->a = atom_n(l->c->atoms, l->f->text + i + 1, (size_t)(end - i - 1));
        return set_punct(t, T_SHARP, end);
    }
    case '$': {     /* the name may be empty or start with a digit */
        int end = scan_ident(l, i + 1);
        t->a = atom_n(l->c->atoms, l->f->text + i + 1, (size_t)(end - i - 1));
        return set_punct(t, T_DOLLAR, end);
    }
    default:
        break;
    }
    if (c > 32 && c < 127)
        hx_fail(l->c, "LEX_CHAR", at(l, i, i + 1), "Invalid character '%c'", c);
    uint32_t code;
    int n = utf8_decode(l->f->text + i, l->f->len - (size_t)i, &code);
    hx_fail(l->c, "LEX_CHAR", at(l, i, i + n), "Invalid character 0x%.2X", (unsigned)code);
}

/* Reads the token at l->off and moves on behind it. */
static Token raw_token(Lexer *l) {
    Token t = {0};
    int i = scan_blank(l, l->off);
    t.lo = i;
    int c = ch(l, i);
    if (c < 0) {
        t.kind = T_EOF;
        t.lo = i = (int)l->f->len;
    } else if (ident_start(c)) {
        i = scan_ident(l, i);
        t.a = atom_n(l->c->atoms, l->f->text + t.lo, (size_t)(i - t.lo));
        t.kind = t.a->kw ? t.a->kw : T_IDENT;
    } else if (digit(c) || (c == '.' && digit(ch(l, i + 1)))) {
        i = scan_number(l, i, &t);
    } else {
        i = scan_symbol(l, i, &t);
    }
    t.hi = i;
    l->off = i;
    return t;
}

/* ---- conditions ----
 *
 * What follows #if and #elseif is evaluated while it is read. Grammar:
 *
 *   condition = primary                          as short as possible: "#if a && b" ends at a
 *   primary   = name | "version" "(" string ")" | string | number | "-" number
 *             | "!" primary | "(" expr ")"
 *   expr      = primary (operator primary)*      by the levels of cond_level()
 *
 * Other expressions are read to the end and then refused, so that the message is about the
 * whole of them. Since the text ends anywhere, tokens are read with raw_token() and given back
 * by resetting l->off. */

typedef struct Cond {
    enum { C_NULL, C_BOOL, C_NUM, C_STR, C_VER } k;
    double n;               /* C_BOOL, C_NUM */
    const char *s;          /* C_STR */
    int64_t ver[3];         /* C_VER */
    const char *pre;        /* C_VER: what stands behind the "-", or "" */
} Cond;

/* A define counts as true whatever its value, "0" and "" included. */
static bool truthy(const Cond *c) {
    switch (c->k) {
    case C_NULL: return false;
    case C_BOOL: return c->n != 0;
    case C_NUM: return c->n != 0;
    default: return true;
    }
}

/* The largest number in a version, that of an Int in the Haxe compiler. */
#define MAX_VERSION ((INT64_C(1) << 62) - 1)

/* major.minor.patch[-prerelease]. False when the text has another form. */
static bool read_version(const char *s, Cond *out) {
    for (int i = 0; i < 3; i++) {
        if (!digit(*s))
            return false;
        for (; digit(*s); s++) {
            const int value = *s - '0';
            if (out->ver[i] > (MAX_VERSION - value) / 10)
                return false;
            out->ver[i] = out->ver[i] * 10 + value;
        }
        if (i < 2 && *s++ != '.')
            return false;
    }
    if (*s == '-' && s[1])
        out->pre = s + 1;
    return *out->pre || *s == 0;
}

static Cond parse_version(Lexer *l, const char *s, Pos p) {
    Cond c = {.k = C_VER, .pre = ""};
    if (!read_version(s, &c) && !l->cond_idle)
        hx_fail(l->c, "BAD_DIRECTIVE", p,
                "Invalid version string \"%s\". Should follow SemVer.", s);
    return c;
}

/* Digits count as numbers. A version without a prerelease comes after those with one. */
static int compare_prerelease(const char *a, const char *b) {
    if (!*a || !*b)
        return !*a && !*b ? 0 : !*a ? 1 : -1;
    while (*a && *b) {
        if (digit(*a) && digit(*b)) {
            char *a_end, *b_end;
            long long x = strtoll(a, &a_end, 10);
            long long y = strtoll(b, &b_end, 10);
            if (x != y)
                return x < y ? -1 : 1;
            a = a_end;
            b = b_end;
        } else {
            if (*a != *b)
                return *a < *b ? -1 : 1;
            a++;
            b++;
        }
    }
    return *a ? 1 : *b ? -1 : 0;
}

/* The value of a define, null when it is not there. */
static Cond define_value(Lexer *l, Atom *name) {
    Atom *v = define_get(l->defs, name);
    return v ? (Cond){.k = C_STR, .s = v->s} : (Cond){.k = C_NULL};
}

/* The parts of a dotted name such as target.sys behind its first one. No blanks in between. */
static void skip_name_parts(Lexer *l) {
    while (ch(l, l->off) == '.' && ident_start(ch(l, l->off + 1))) {
        l->off++;
        raw_token(l);
    }
}

/* Like raw_token(), with a dotted name as one token. */
static Token cond_token(Lexer *l) {
    Token t = raw_token(l);
    if (t.kind == T_IDENT || t.kind >= T_KW_FIRST) {
        skip_name_parts(l);
        t.hi = l->off;
    }
    return t;
}

/* The token that does not fit has been read, the one behind it is reported. */
static _Noreturn void unexpected_next(Lexer *l) {
    Token t = raw_token(l);
    hx_fail(l->c, "PARSE_UNEXPECTED", at(l, t.lo, t.hi), "Unexpected %s", tok_shown(l->c, &t));
}

static const char bad_condition[] = "Invalid condition expression";
static const char bad_conditional[] = "Invalid conditional expression";

/* Notes a mistake that is reported once the parentheses around it are complete. The first one
 * stays. A bad_condition is a matter of its value and does not count while that is idle. */
static void note_mistake(Lexer *l, Pos p, const char *text) {
    if (l->cond_bad || (l->cond_idle && text == bad_condition))
        return;
    l->cond_bad = text;
    l->cond_bad_at = p;
}

/* Decimal or 0x digits of a T_INT or T_FLOAT. */
static double number_value(Lexer *l, const Atom *a) {
    if (a->s[0] != '0' || (a->s[1] | 32) != 'x')
        return hx_strtod(l->c->arena.mem, a->s, a->len, NULL);
    double v = 0;
    for (const char *s = a->s + 2; hexdigit(*s); s++)
        v = v * 16 + hexval(*s);
    return v;
}

/* Where an operand stands decides which mistakes are possible and how they are reported. */
typedef enum Place {
    BEHIND_IF,              /* right behind #if or #elseif */
    BEHIND_OPEN,            /* the first one of an expression, or behind a prefix operator */
    BEHIND_OPERATOR         /* the right side of an operator, or behind metadata */
} Place;

static Cond cond_expr(Lexer *l, int level, Pos *p);
static Cond cond_operand(Lexer *l, Place place, Pos *p);

/* "(a, b)" or "[a]" behind an operand, read for its form. Returns the closing token. */
static Token cond_arguments(Lexer *l, bool index) {
    const int close = index ? T_RBRACK : T_RPAREN;
    int here = l->off;
    Token t = raw_token(l);
    if (t.kind == close)
        return t;
    l->off = here;
    for (;;) {
        Pos argument;
        cond_expr(l, 0, &argument);
        t = cond_token(l);
        if (t.kind != T_COMMA || index)
            break;
        here = l->off;
        t = cond_token(l);
        if (t.kind == close)        /* a comma may stand behind the last one */
            break;
        l->off = here;
    }
    if (t.kind != close)
        hx_fail(l->c, "PARSE_UNEXPECTED", at(l, t.lo, t.hi),
                index ? "Expected ]" : "Expected , or )");
    return t;
}

/* An operand with what may follow it. Within parentheses it is an expression like any other:
 * calls, fields and postfix operators are read and refused later. Outside of them the condition
 * ends right behind the operand. *p receives the place of all of it. */
static Cond cond_primary(Lexer *l, Place place, Pos *p) {
    hx_enter(l->c, at(l, l->off, l->off));
    Cond c = cond_operand(l, place, p);
    hx_leave(l->c);

    bool is_name = ident_start(ch(l, p->lo));
    while (l->cond_deep) {
        int here = l->off;
        Token t = raw_token(l);
        if (t.kind == T_UNOP && t.op == OP_NOT) {
            c = (Cond){.k = C_BOOL, .n = !truthy(&c)};
            is_name = false;
        } else if (t.kind == T_UNOP && t.op != OP_NEGBITS) {
            note_mistake(l, at(l, p->lo, t.hi), bad_condition);
        } else if (t.kind == T_LPAREN || t.kind == T_LBRACK) {
            bool index = t.kind == T_LBRACK;
            t = cond_arguments(l, index);
            note_mistake(l, at(l, p->lo, t.hi),
                         is_name && !index ? bad_condition : bad_conditional);
            is_name = false;
        } else if (t.kind == T_DOT) {
            t = raw_token(l);
            if (t.kind != T_IDENT)
                unexpected_next(l);
            note_mistake(l, at(l, p->lo, t.hi), bad_condition);
        } else {
            l->off = here;
            break;
        }
        p->hi = t.hi;
    }
    return c;
}

/* version("1.2.3") behind the word version, which is an ordinary name otherwise: then nothing
 * is consumed. */
static bool try_version_call(Lexer *l, Pos *p, Cond *out) {
    int here = l->off;
    if (raw_token(l).kind == T_LPAREN) {
        Token text = raw_token(l);
        Token close = raw_token(l);
        if ((text.kind == T_STR || text.kind == T_SSTR) && close.kind == T_RPAREN) {
            p->hi = close.hi;
            *out = parse_version(l, text.a->s, at(l, text.lo, text.hi));
            return true;
        }
    }
    l->off = here;
    return false;
}

/* The rest of an operand that starts with the name t. */
static Cond cond_name(Lexer *l, const Token *t, Pos *p) {
    Cond version;
    if (t->kind == T_IDENT && strcmp(t->a->s, "version") == 0 && try_version_call(l, p, &version))
        return version;
    skip_name_parts(l);
    p->hi = l->off;
    return define_value(l, atom_n(l->c->atoms, l->f->text + t->lo, (size_t)(l->off - t->lo)));
}

/* Behind "!". */
static Cond cond_not(Lexer *l, Pos *p) {
    int here = l->off;
    if (raw_token(l).kind == T_RPAREN)
        unexpected_next(l);
    l->off = here;
    Pos inner;
    Cond c = cond_primary(l, BEHIND_OPEN, &inner);
    p->hi = inner.hi;
    return (Cond){.k = C_BOOL, .n = !truthy(&c)};
}

/* Behind "@": metadata may stand in front of an expression, but means nothing here. */
static Cond cond_metadata(Lexer *l, Pos *p) {
    if (ch(l, l->off) == ':')
        l->off++;
    if (!ident_start(ch(l, l->off))) {
        raw_token(l);
        unexpected_next(l);
    }
    cond_token(l);
    Pos inner;
    if (ch(l, l->off) == '(')
        cond_primary(l, BEHIND_OPERATOR, &inner);
    cond_primary(l, BEHIND_OPERATOR, &inner);
    p->hi = inner.hi;
    note_mistake(l, *p, bad_conditional);
    return (Cond){.k = C_NULL};
}

/* Behind "-": any number of them in front of a number. */
static Cond cond_negative(Lexer *l, Pos *p) {
    bool negative = true;
    Token t = raw_token(l);
    for (; t.kind == T_BINOP && t.op == OP_SUB; t = raw_token(l))
        negative = !negative;
    if (t.kind == T_SEMI || t.kind == T_RPAREN || t.kind == T_BINOP || t.kind == T_COMMA ||
        t.kind == T_COLON)
        unexpected_next(l);
    p->hi = t.hi;
    if (t.kind != T_INT && t.kind != T_FLOAT) {
        if (!l->cond_idle)
            hx_fail(l->c, "BAD_DIRECTIVE", *p, "%s", bad_condition);
        return (Cond){.k = C_NULL};
    }
    double v = number_value(l, t.a);
    return (Cond){.k = C_NUM, .n = negative ? -v : v};
}

/* An array, map or block has no meaning here. The message covers all of it. */
static _Noreturn void refuse_brackets(Lexer *l, const Token *open) {
    Token t = *open;
    for (int depth = 1; depth;) {
        t = raw_token(l);
        if (t.kind == T_EOF)
            hx_fail(l->c, "BAD_DIRECTIVE", at(l, open->lo, open->hi),
                    "Unclosed conditional compilation block");
        if (t.kind == T_LBRACK || t.kind == T_LBRACE)
            depth++;
        else if (t.kind == T_RBRACK || t.kind == T_RBRACE)
            depth--;
    }
    hx_fail(l->c, "BAD_DIRECTIVE", at(l, open->lo, t.hi), "%s", bad_conditional);
}

/* Behind the token "(" at open: an expression and ")". Here the mistakes noted inside are
 * reported. */
static Cond cond_parentheses(Lexer *l, const Token *open, Pos *p) {
    Pos inner;
    l->cond_deep++;
    Cond c = cond_expr(l, 0, &inner);
    l->cond_deep--;
    Token t = cond_token(l);
    if (t.kind == T_QUESTION) {
        cond_expr(l, 0, &inner);
        Token colon = cond_token(l);
        if (colon.kind != T_COLON)
            hx_fail(l->c, "PARSE_EXPECTED", at(l, colon.lo, colon.hi), "Expected :");
        cond_expr(l, 0, &inner);
        note_mistake(l, at(l, open->hi, inner.hi), bad_conditional);
        t = cond_token(l);
    }
    if (t.kind == T_RBRACE)
        hx_fail(l->c, "PARSE_UNEXPECTED", at(l, t.lo, t.hi), "Unexpected }");
    if (t.kind != T_RPAREN && t.kind != T_COMMA && l->cond_deep)
        hx_fail(l->c, "PARSE_UNEXPECTED", at(l, t.lo, t.hi), "Expected ) or , or :");
    if (t.kind != T_RPAREN)
        unexpected_next(l);
    if (l->cond_bad)
        hx_fail(l->c, "BAD_DIRECTIVE", l->cond_bad_at, "%s", l->cond_bad);
    p->hi = t.hi;
    return c;
}

/* The token t at p cannot start an operand at this place. */
static _Noreturn void refuse_operand(Lexer *l, Place place, const Token *t, Pos p) {
    if (place == BEHIND_OPERATOR && t->kind == T_RPAREN)
        hx_fail(l->c, "PARSE_EXPR", p, "Expected expression");
    if (place != BEHIND_IF && t->kind == T_RBRACE)
        hx_fail(l->c, "PARSE_UNEXPECTED", p, "Unexpected }");
    if (t->kind == T_EOF)
        hx_fail(l->c, "BAD_DIRECTIVE", p, "Unclosed conditional compilation block");
    if (place == BEHIND_OPERATOR)
        hx_fail(l->c, "PARSE_EXPR", p, "Expected expression");
    if (place != BEHIND_IF)
        unexpected_next(l);
    hx_fail(l->c, "BAD_DIRECTIVE", p, "%s", bad_conditional);
}

/* The primary of the grammar above. *p receives its place. */
static Cond cond_operand(Lexer *l, Place place, Pos *p) {
    Token t = raw_token(l);
    *p = at(l, t.lo, t.hi);
    if (t.kind == T_IDENT || t.kind >= T_KW_FIRST)
        return cond_name(l, &t, p);
    if (t.kind == T_LPAREN)
        return cond_parentheses(l, &t, p);
    if (t.kind == T_STR || t.kind == T_SSTR)
        return (Cond){.k = C_STR, .s = t.a->s};
    if (t.kind == T_INT || t.kind == T_FLOAT)
        return (Cond){.k = C_NUM, .n = number_value(l, t.a)};
    if (t.kind == T_UNOP && t.op == OP_NOT)
        return cond_not(l, p);

    if (place != BEHIND_IF) {
        if (t.kind == T_AT)
            return cond_metadata(l, p);
        if (t.kind == T_UNOP) {
            Pos inner;
            cond_primary(l, BEHIND_OPEN, &inner);
            p->hi = inner.hi;
            note_mistake(l, *p, bad_condition);
            return (Cond){.k = C_NULL};
        }
        if (t.kind == T_BINOP && t.op == OP_SUB)
            return cond_negative(l, p);
        if (t.kind == T_LBRACK || t.kind == T_LBRACE)
            refuse_brackets(l, &t);
    }
    refuse_operand(l, place, &t, *p);
}

/* How tight an operator binds in a condition, -1 for a token that is none. ">=" arrives as
 * ">" and "=". */
static int cond_level(const Token *t) {
    if (t->kind != T_BINOP)
        return -1;
    switch (t->op) {
    case OP_BOOL_OR:
        return 1;
    case OP_BOOL_AND:
        return 2;
    case OP_EQ:
    case OP_NEQ:
    case OP_LT:
    case OP_LTE:
    case OP_GT:
        return 3;
    default:
        return -1;
    }
}

/* A value for messages. */
static const char *cond_text(Lexer *l, const Cond *c) {
    char num[48];
    switch (c->k) {
    case C_STR:
        return hx_sprintf(l->c, "string \"%s\"", c->s);
    case C_VER:
        return hx_sprintf(l->c, "version %d.%d.%d%s%s", c->ver[0], c->ver[1], c->ver[2],
                          *c->pre ? "-" : "", c->pre);
    case C_NULL:
        return "null";
    case C_BOOL:
        return c->n != 0 ? "bool true" : "bool false";
    case C_NUM:
        break;
    }
    hx_fmt_float(c->n, num);
    return hx_sprintf(l->c, "float %s%s", num, strpbrk(num, ".en") ? "" : ".");
}

/* Brings two values of different kinds together where that is possible: a string that holds a
 * number or a version is taken as one. pa and pb are their places. */
static void convert_sides(Lexer *l, Cond *a, Cond *b, Pos pa, Pos pb) {
    if ((a->k == C_STR && b->k == C_NUM) || (a->k == C_NUM && b->k == C_STR)) {
        Cond *text = a->k == C_STR ? a : b;
        size_t used, n = strlen(text->s);
        double v = hx_strtod(l->c->arena.mem, text->s, n, &used);
        if (n && used == n) {
            text->k = C_NUM;
            text->n = v;
        }
    } else if (a->k == C_VER && b->k == C_STR) {
        *b = parse_version(l, b->s, pb);
    } else if (a->k == C_STR && b->k == C_VER) {
        *a = parse_version(l, a->s, pa);
    }
}

/* < 0, 0 or > 0 for two values of the same kind, neither of them null. */
static int order_of(const Cond *a, const Cond *b) {
    if (a->k == C_NUM || a->k == C_BOOL)
        return a->n < b->n ? -1 : a->n > b->n;
    if (a->k == C_STR)
        return strcmp(a->s, b->s);
    for (int i = 0; i < 3; i++) {
        if (a->ver[i] != b->ver[i])
            return a->ver[i] < b->ver[i] ? -1 : 1;
    }
    return compare_prerelease(a->pre, b->pre);
}

static bool compare_result(int op, int order) {
    switch (op) {
    case OP_EQ: return order == 0;
    case OP_NEQ: return order != 0;
    case OP_LT: return order < 0;
    case OP_LTE: return order <= 0;
    case OP_GT: return order > 0;
    default: return order >= 0;
    }
}

/* a op b. Null and booleans may be compared with anything but versions: they only differ. */
static Cond cond_compare(Lexer *l, int op, Cond a, Cond b, Pos pa, Pos pb) {
    convert_sides(l, &a, &b, pa, pb);
    if (l->cond_idle)
        return (Cond){.k = C_BOOL};
    if (a.k == C_NULL || b.k == C_NULL)
        return (Cond){.k = C_BOOL, .n = op == OP_NEQ};
    if (a.k != b.k) {
        if ((a.k == C_BOOL || b.k == C_BOOL) && a.k != C_VER && b.k != C_VER)
            return (Cond){.k = C_BOOL, .n = op == OP_NEQ};
        const char *left = cond_text(l, &a);
        hx_fail(l->c, "BAD_DIRECTIVE", pos_union(pa, pb), "Cannot compare %s and %s", left,
                cond_text(l, &b));
    }
    return (Cond){.k = C_BOOL, .n = compare_result(op, order_of(&a, &b))};
}

/* Operands joined by operators that bind tighter than level. Reads both sides in any case, but
 * the right one is idle when the left one decides. *p receives the place of all of it. */
static Cond cond_expr(Lexer *l, int level, Pos *p) {
    Cond left = cond_primary(l, level > 0 ? BEHIND_OPERATOR : BEHIND_OPEN, p);
    for (;;) {
        int here = l->off;
        Token t = raw_token(l);
        int op = t.op;
        int op_level = cond_level(&t);
        Pos right_at;
        if (op_level < 0 && (t.kind == T_BINOP || t.kind == T_SPREAD)) {
            /* An operator without a meaning here. Those that bind less than any of ours would
               take the whole condition, so they are refused even in an idle one. */
            cond_primary(l, BEHIND_OPERATOR, &right_at);
            bool loose = op & OP_ASSIGN_OP || op == OP_ASSIGN || op == OP_ARROW;
            if (!l->cond_idle || (t.kind == T_BINOP && loose))
                hx_fail(l->c, "BAD_DIRECTIVE", pos_union(*p, right_at), "Unsupported operation");
            *p = pos_union(*p, right_at);
            continue;
        }
        if (op_level <= level) {        /* also when there is no operator */
            l->off = here;
            return left;
        }
        if (op == OP_GT && ch(l, l->off) == '=') {
            l->off++;
            op = OP_GTE;
        }

        bool known = (op == OP_BOOL_AND && !truthy(&left)) || (op == OP_BOOL_OR && truthy(&left));
        l->cond_idle += known;
        Cond right = cond_expr(l, op_level, &right_at);
        l->cond_idle -= known;
        if (op == OP_BOOL_AND)
            left = (Cond){.k = C_BOOL, .n = truthy(&left) && truthy(&right)};
        else if (op == OP_BOOL_OR)
            left = (Cond){.k = C_BOOL, .n = truthy(&left) || truthy(&right)};
        else
            left = cond_compare(l, op, left, right, *p, right_at);
        *p = pos_union(*p, right_at);
    }
}

static bool condition(Lexer *l) {
    Pos p;
    Cond c = cond_primary(l, BEHIND_IF, &p);
    return truthy(&c);
}

/* A condition that decides nothing has to be well formed, nobody asks for its value. */
static void condition_idle(Lexer *l) {
    l->cond_idle++;
    condition(l);
    l->cond_idle--;
}

/* ---- directives ---- */

/* Opens an active region, pos is the offset of its directive. */
static void cond_push(Lexer *l, int pos) {
    if (l->ncond == l->ccond)
        l->cond = vec_grow(&l->c->arena, l->cond, l->ncond, &l->ccond, sizeof *l->cond);
    l->cond[l->ncond++] = pos;
}

static _Noreturn void unknown_directive(Lexer *l, const Token *t) {
    static const char *const known[] = {"if", "elseif", "else", "end", "error", "line"};
    Atom *names[6];
    for (int i = 0; i < 6; i++)
        names[i] = atom(l->c->atoms, hx_sprintf(l->c, "#%s", known[i]));
    const char *written = hx_sprintf(l->c, "%.*s", t->hi - t->lo, l->f->text + t->lo);
    hx_fail(l->c, "BAD_DIRECTIVE", at(l, t->lo, t->hi), "Unknown token%s",
            hx_suggest(l->c, written, names, 6));
}

/* Skips an inactive region up to and including the directive that ends it: its #end or, with
 * test set, an #elseif that holds or an #else, which open an active region. start is the offset
 * of the directive that began the region. */
static void skip_to_branch(Lexer *l, int start, bool test) {
    int depth = 0;          /* #if inside of the region */
    for (;;) {
        Token t = raw_token(l);
        if (t.kind == T_EOF)
            hx_fail(l->c, "BAD_DIRECTIVE", at(l, start, start + 3),
                    "Unclosed conditional compilation block");
        if (t.kind != T_SHARP)
            continue;
        const char *name = t.a->s;
        if (!strcmp(name, "if")) {
            condition_idle(l);
            depth++;
        } else if (!strcmp(name, "end")) {
            if (depth-- == 0)
                return;
        } else if (!strcmp(name, "elseif")) {
            if (depth || !test) {
                condition_idle(l);
                continue;
            }
            bool on = condition(l);
            start = t.lo;       /* the last part that was tried is the open one */
            if (on) {
                cond_push(l, start);
                return;
            }
        } else if (!strcmp(name, "else")) {
            if (depth == 0 && test) {
                cond_push(l, t.lo);
                return;
            }
        } else if (strcmp(name, "error") && strcmp(name, "line")) {
            unknown_directive(l, &t);
        }
    }
}

/* The same, and documentation comments in the region are forgotten. */
static void skip_region(Lexer *l, int start, bool test) {
    Atom *doc = l->doc;
    int docno = l->docno;
    skip_to_branch(l, start, test);
    l->doc = doc;
    l->docno = docno;
}

/* The next token that is switched on. Carries out the directives in front of it. */
static Token active_token(Lexer *l) {
    for (;;) {
        Token t = raw_token(l);
        if (t.kind == T_EOF) {
            if (l->ncond) {
                int open = l->cond[l->ncond - 1];
                hx_fail(l->c, "BAD_DIRECTIVE", at(l, open, open + 3),
                        "Unclosed conditional compilation block");
            }
            return t;
        }
        if (t.kind != T_SHARP)
            return t;

        const char *name = t.a->s;
        const bool is_elseif = !strcmp(name, "elseif");
        if (!strcmp(name, "if")) {
            if (condition(l))
                cond_push(l, t.lo);
            else
                skip_region(l, t.lo, true);
        } else if (!strcmp(name, "end")) {
            if (l->ncond == 0)
                return t;       /* reported by the parser as unexpected */
            l->ncond--;
        } else if (is_elseif || !strcmp(name, "else")) {
            if (l->ncond == 0)
                return t;
            l->ncond--;
            if (is_elseif)
                condition_idle(l);
            skip_region(l, t.lo, false);        /* a branch was active, the others are not */
        } else if (!strcmp(name, "error")) {
            Token text = raw_token(l);
            if (text.kind == T_STR || text.kind == T_SSTR)
                hx_fail(l->c, "BAD_DIRECTIVE", at(l, text.lo, text.hi), "%s", text.a->s);
            hx_fail(l->c, "BAD_DIRECTIVE", at(l, t.lo, t.hi),
                    "Not implemented for current platform");
        } else if (!strcmp(name, "line")) {
            Token number = raw_token(l);
            if (number.kind != T_INT)
                hx_fail(l->c, "BAD_DIRECTIVE", at(l, number.lo, number.hi), "Unexpected %s",
                        tok_shown(l->c, &number));
            const double line = number_value(l, number.a);
            if (line > INT32_MAX)
                hx_fail(l->c, "BAD_DIRECTIVE", at(l, number.lo, number.hi),
                        "Line number %s is too large", number.a->s);
            src_mark_line(&l->c->arena, l->f, number.lo, (int)line);
        } else {
            unknown_directive(l, &t);
        }
    }
}

/* ---- lookahead ---- */

Token *lex_peek(Lexer *l, int k) {
    while (l->qn <= k) {
        Token t = active_token(l);
        t.doc = l->doc;
        t.docno = l->docno;
        t.prev_hi = l->last_hi;
        l->last_hi = t.hi;
        l->q[(l->qh + l->qn) % LOOKAHEAD] = t;
        l->qn++;
    }
    return &l->q[(l->qh + k) % LOOKAHEAD];
}

#ifndef HXL_SINGLE_FILE     /* the parser steps over tokens by itself */
Token lex_next(Lexer *l) {
    Token t = *lex_peek(l, 0);
    l->qh = (l->qh + 1) % LOOKAHEAD;
    l->qn--;
    return t;
}
#endif

/* ---- markup ---- */

static bool name_start(int c) {
    return c == '$' || c == ':' || c == '_' || ident_start(c) || c >= 0xc0;
}

static bool name_char(int c) {
    return name_start(c) || c == '-' || c == '.' || digit(c) || (c >= 0x80 && c < 0xc0);
}

/* The name of a tag, which may be empty. */
static int scan_tag_name(Lexer *l, int i) {
    if (name_start(ch(l, i))) {
        while (name_char(ch(l, i)))
            i++;
    }
    return i;
}

/* Only tags with the name of the outermost one are counted. The literal ends with the one that
 * closes it, be it "</name>" or the "/>" of the tag itself. */
int lex_markup(Lexer *l, int start) {
    int i = scan_tag_name(l, start + 1);
    const char *name = l->f->text + start + 1;
    const size_t len = (size_t)(i - start - 1);
    int depth = 0;          /* open tags of that name inside */
    bool open = len != 0;   /* in a tag of that name, where "/>" closes it; "<>" needs its "</>" */
    for (;;) {
        int c = ch(l, i);
        if (c < 0)
            hx_fail(l->c, "LEX_MARKUP", at(l, start, start + 1), "Unterminated markup literal");
        if (c == '<') {
            bool close = ch(l, i + 1) == '/';
            int from = i + (close ? 2 : 1);
            int end = scan_tag_name(l, from);
            bool same = (size_t)(end - from) == len && memcmp(l->f->text + from, name, len) == 0;
            if (close) {
                if (ch(l, end) == '>') {
                    end++;
                    open = false;
                    if (same && depth-- == 0)
                        return end;
                }
            } else {
                open = same;
                if (same)
                    depth++;
            }
            i = end;
        } else if (c == '/' && ch(l, i + 1) == '>') {
            i += 2;
            if (open && depth-- == 0)
                return i;
            open = false;
        } else {
            i++;
        }
    }
}
