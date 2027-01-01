/* Tokens and conditional compilation.
 * The lexer turns one source file into tokens and leaves out what #if switches off.
 * All offsets (lo, hi, off) count bytes from the start of SrcFile.text; hi is exclusive.
 * Atoms belong to the atom table of the Core, everything else to its arena. */
#ifndef HXL_LEXER_H
#define HXL_LEXER_H
#include "common.h"

/* ORDER OPERATOR: the operators of Haxe.
 * A new one is recognized in scan_symbol() and described in op_info, both in lexer.c.
 * code.c relies on OP_EQ .. OP_LTE being consecutive. */
typedef enum Op {
    OP_NONE,
    OP_ADD, OP_MULT, OP_DIV, OP_SUB, OP_ASSIGN,
    OP_EQ, OP_NEQ, OP_GT, OP_GTE, OP_LT, OP_LTE,
    OP_AND, OP_OR, OP_XOR, OP_BOOL_AND, OP_BOOL_OR,
    OP_SHL, OP_SHR, OP_USHR, OP_MOD,
    OP_INTERVAL, OP_ARROW, OP_IN, OP_NULL_COAL,
    /* unary */
    OP_INCR, OP_DECR, OP_NOT, OP_NEG, OP_NEGBITS, OP_SPREAD,
    OP_COUNT,
    OP_ASSIGN_OP = 64       /* flag: compound assignment with the operator in the low bits */
} Op;

/* How tight a binary operator binds, the tightest first. Operators of one level are grouped from
 * the left, those from PREC_ARROW on from the right. */
typedef enum Precedence {
    PREC_IN,                /* "in" takes the operand in front and everything behind it */
    PREC_MODULO,
    PREC_PRODUCT,
    PREC_SUM,
    PREC_SHIFT,
    PREC_BITS,
    PREC_NULL_COAL,
    PREC_COMPARE,
    PREC_INTERVAL,
    PREC_BOOL_AND,
    PREC_BOOL_OR,
    PREC_ARROW,
    PREC_ASSIGN,
    PREC_ANY = 100          /* as a limit: every operator goes on */
} Precedence;

/* What the lexer, the parser and the macros know about an operator. */
typedef struct OpInfo {
    const char *text;       /* as it is written */
    const char *compound;   /* with the = of a compound assignment, "" when there is none */
    Precedence precedence;  /* of no meaning for unary operators */
    const char *macro_name; /* in haxe.macro.Expr.Binop or Unop */
} OpInfo;
extern const OpInfo op_info[OP_COUNT]; /* ORDER OPERATOR */

/* ORDER TOKEN: tok_str() spells T_SEMI .. T_RPAREN from a table in this order.
 * ORDER KEYWORD: the keywords table of lexer.c lists K_FUNCTION .. K_OVERLOAD in this order. */
typedef enum Tok {
    T_EOF,
    T_IDENT,
    T_DOLLAR,               /* $name, used by reification */
    T_INT,
    T_FLOAT,
    T_STR,                  /* "double quoted" */
    T_SSTR,                 /* 'single quoted', may hold interpolations */
    T_REGEX,                /* ~/pattern/options */
    T_SHARP,                /* #name; the parser only sees the misplaced ones */
    T_BINOP,                /* Token.op holds the operator */
    T_UNOP,                 /* ++ -- ! ~ */
    T_SEMI, T_COLON, T_COMMA, T_DOT, T_QDOT /* ?. */, T_QUESTION, T_AT, T_ARROW, T_SPREAD,
    T_LBRACK, T_RBRACK, T_LBRACE, T_RBRACE, T_LPAREN, T_RPAREN,
    T_KW_FIRST,             /* every kind from here on is a keyword */
    K_FUNCTION = T_KW_FIRST, K_CLASS, K_VAR, K_IF, K_ELSE, K_WHILE, K_DO, K_FOR, K_BREAK,
    K_CONTINUE, K_RETURN, K_EXTENDS, K_IMPLEMENTS, K_IMPORT, K_SWITCH, K_CASE, K_DEFAULT,
    K_STATIC, K_PUBLIC, K_PRIVATE, K_TRY, K_CATCH, K_NEW, K_THIS, K_THROW, K_EXTERN, K_ENUM,
    K_IN, K_INTERFACE, K_UNTYPED, K_CAST, K_OVERRIDE, K_TYPEDEF, K_DYNAMIC, K_PACKAGE,
    K_INLINE, K_USING, K_NULL, K_TRUE, K_FALSE, K_ABSTRACT, K_MACRO, K_FINAL, K_OPERATOR,
    K_OVERLOAD, T_KW_LAST = K_OVERLOAD
} Tok;

typedef struct Token {
    int kind;               /* Tok */
    int op;                 /* Op, for T_BINOP and T_UNOP */
    Atom *a;                /* identifier, keyword, literal text or string value */
    Atom *suffix;           /* numeric suffix or regex options */
    Atom *doc;              /* the last documentation comment before it, wherever that stood */
    int docno;              /* how many documentation comments there were until then */
    int lo, hi;
    int prev_hi;            /* end of the previous token */
} Token;

/* A name given with -D, a list with the newest first. */
typedef struct Define {
    Atom *name, *value;
    struct Define *next;
} Define;

#define LOOKAHEAD 8
typedef struct Lexer {
    Core *c;
    SrcFile *f;
    Define *defs;
    int off;                /* where the next token is read, behind the lookahead */
    Token q[LOOKAHEAD];     /* ring of tokens read ahead: qn of them from qh on */
    int qh, qn;
    int last_hi;
    int *cond;              /* offsets of the open #if blocks, innermost last */
    int ncond, ccond;
    int cond_deep;          /* parentheses open in the condition being read */
    int cond_idle;          /* > 0: only the form of the condition matters, not its value */
    const char *cond_bad;   /* what is wrong with it, reported at the closing parenthesis */
    Pos cond_bad_at;
    Atom *doc;              /* the last documentation comment, see Token.doc */
    int docno;
} Lexer;

void lex_keywords(AtomTable *t);
Atom *numeric_text(Core *c, const char *s, size_t len);
void lex_init(Lexer *l, Core *c, SrcFile *f, Define *defs);
/* Drops the lookahead and goes on at the offset. */
void lex_at(Lexer *l, int off);
/* The token k places ahead, k < LOOKAHEAD. A token keeps its place in the ring until LOOKAHEAD
 * more have been read, so it may still be looked at right after it was consumed. */
Token *lex_peek(Lexer *l, int k);
#ifndef HXL_SINGLE_FILE
Token lex_next(Lexer *l);
#endif
Atom *define_get(Define *d, Atom *name);
const char *op_str(int op);
/* A token for messages: string literals as they are, or (shown) with their escapes. */
char *tok_str(Core *c, const Token *t);
char *tok_shown(Core *c, const Token *t);
/* Scans an XML-like literal starting at '<'. Returns its end offset. */
int lex_markup(Lexer *l, int start);
#endif
