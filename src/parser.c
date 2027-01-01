/* Recursive descent parser for the Haxe 4.3 grammar.
 *
 * Every function implements one rule, which its comment gives in EBNF: "x"? is optional, x* any
 * number, x ("," x)* a list. Unless a comment says otherwise, a rule starts with the token
 * ahead and has consumed all of its own tokens when the function returns.
 *
 * Helpers that only look: peek, peek_ahead, at, at_op, at_word, at_name, starts_expr, may_start.
 * Helpers that consume the token ahead, whatever it is: next, skip.
 * Helpers that consume it when it fits: accept, accept_op.
 * Helpers that consume it when it fits and fail otherwise: expect, require, semicolon.
 * Failing means hx_fail(), a longjmp to the caller of the compiler. The first mistake is the
 * only one, so messages and places follow the order in which the reference parser reads; some
 * code below reads on for no other reason.
 *
 * Sections: tokens, nodes, types, metadata, functions, expressions, operands, operators,
 * fields, type declarations, entry points. */
#include "ast.h"

#include <stdio.h>

typedef struct Parser {
    Core *c;
    Lexer lx;
    int last_kind;          /* the token consumed last and its place */
    Pos last;
    int docs;               /* number of the last documentation comment given away */
    bool shut;              /* the last expression ended in a block or the like */
} Parser;

/* The parser of the function at hand is always p. */
#define ARENA (&p->c->arena)

/* ---- tokens ---- */

static Pos make_pos(Parser *p, int lo, int hi) {
    return (Pos){p->lx.f, lo, hi};
}

static Token *peek(Parser *p) {
    return p->lx.qn ? &p->lx.q[p->lx.qh] : lex_peek(&p->lx, 0);
}

/* The token k places behind the one ahead. */
static Token *peek_ahead(Parser *p, int k) {
    return lex_peek(&p->lx, k);
}

static Pos token_pos(Parser *p, const Token *t) {
    return make_pos(p, t->lo, t->hi);
}

static Pos next_pos(Parser *p) {
    return token_pos(p, peek(p));
}

static bool at(Parser *p, int kind) {
    return peek(p)->kind == kind;
}

static bool at_op(Parser *p, int op) {
    return peek(p)->kind == T_BINOP && peek(p)->op == op;
}

static bool at_keyword(Parser *p) {
    return peek(p)->kind >= T_KW_FIRST;
}

static bool is_word(const Token *t, const char *word) {
    return t->kind == T_IDENT && !strcmp(t->a->s, word);
}

/* Words such as "is", "as", "to" and "from" are identifiers with a meaning in some places. */
static bool at_word(Parser *p, const char *word) {
    return is_word(peek(p), word);
}

static void skip(Parser *p) {
    Token *t = peek(p);
    p->last_kind = t->kind;
    p->last = token_pos(p, t);
    p->lx.qh = (p->lx.qh + 1) % LOOKAHEAD;
    p->lx.qn--;
}

static Token next(Parser *p) {
    Token t = *peek(p);
    skip(p);
    return t;
}

static bool accept(Parser *p, int kind) {
    if (!at(p, kind))
        return false;
    skip(p);
    return true;
}

static bool accept_op(Parser *p, int op) {
    if (!at_op(p, op))
        return false;
    skip(p);
    return true;
}

/* The token ahead does not fit. */
static _Noreturn void fail_unexpected(Parser *p) {
    Token *t = peek(p);
    const Pos pos = token_pos(p, t);
    if (pos.f && (t->kind == T_INT || t->kind == T_FLOAT))      /* with separators and suffix */
        hx_fail(p->c, "PARSE_UNEXPECTED", pos, "Unexpected %.*s", (int)(pos.hi - pos.lo),
                pos.f->text + pos.lo);
    hx_fail(p->c, "PARSE_UNEXPECTED", pos, "Unexpected %s", tok_shown(p->c, t));
}

/* Something else had to stand where the token ahead is. */
static _Noreturn void fail_expected(Parser *p, const char *what) {
    hx_fail(p->c, strstr(what, "expr") ? "PARSE_EXPR" : "PARSE_UNEXPECTED", next_pos(p),
            "Expected %s", what);
}

/* Consumes a token of this kind or tells what was expected. */
static Pos expect(Parser *p, int kind, const char *what) {
    if (!at(p, kind))
        fail_expected(p, what);
    skip(p);
    return p->last;
}

/* The same inside of a construct that cannot be anything else any more: then the reference
 * parser complains about the token that is there. */
static Pos require(Parser *p, int kind) {
    if (!at(p, kind))
        fail_unexpected(p);
    skip(p);
    return p->last;
}

/* ";", which may be left out behind "}". */
static Pos semicolon(Parser *p) {
    if (accept(p, T_SEMI) || p->last_kind == T_RBRACE)
        return p->last;
    hx_fail(p->c, "PARSE_SEMICOLON", next_pos(p), "Missing ;");
}

/* The last documentation comment so far, wherever it stood, goes to the next declaration that
 * asks. Each is given away once. */
static Atom *take_doc(Parser *p) {
    const Token *t = peek(p);
    if (t->docno <= p->docs)
        return NULL;
    p->docs = t->docno;
    return t->doc;
}

/* An identifier or $name, which reification fills in. */
static bool at_name(Parser *p) {
    return at(p, T_IDENT) || at(p, T_DOLLAR);
}

static Atom *dollar_name(Parser *p, const Token *t) {
    return atom(p->c->atoms, hx_sprintf(p->c, "$%s", t->a->s));
}

static Atom *token_name(Parser *p, const Token *t) {
    return t->kind == T_DOLLAR ? dollar_name(p, t) : t->a;
}

static Atom *require_name(Parser *p) {
    if (!at_name(p))
        fail_unexpected(p);
    Token t = next(p);
    return token_name(p, &t);
}

/* Keywords that may stand between the dots of a path. */
static bool is_path_keyword(int kind) {
    return kind == K_MACRO || kind == K_EXTERN || kind == K_FUNCTION;
}

bool lower_ident(const char *s) {
    while (*s == '_')
        s++;
    if (!*s)
        return true;
    return (*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '$';
}

/* ---- nodes ---- */

Expr *mk_expr(Core *c, EKind k, Pos pos) {
    Expr *e = ANEW(&c->arena, Expr);
    e->k = (uint8_t)k;
    e->pos = pos;
    return e;
}

Expr *mk_ident(Core *c, const char *name, Pos p) {
    Expr *e = mk_expr(c, E_IDENT, p);
    e->name = atom(c->atoms, name);
    return e;
}

static Expr *mk_binop(Parser *p, int op, Expr *left, Expr *right) {
    Expr *e = mk_expr(p->c, E_BINOP, pos_union(left->pos, right->pos));
    e->op = (uint8_t)op;
    e->a = left;
    e->b = right;
    return e;
}

static Expr *mk_paren(Parser *p, Expr *in, Pos pos) {
    Expr *e = mk_expr(p->c, E_PAREN, pos);
    e->a = in;
    return e;
}

static Meta *mk_meta(Parser *p, const char *name, Pos pos) {
    Meta *m = ANEW(ARENA, Meta);
    m->name = atom(p->c->atoms, name);
    m->pos = pos;
    return m;
}

static Expr *mk_meta_expr(Parser *p, Meta *meta, Expr *in, Pos pos) {
    Expr *e = mk_expr(p->c, E_META, pos);
    e->meta = meta;
    e->a = in;
    return e;
}

/* The first metadata of this name or NULL. */
Meta *meta_find(Meta *m, const char *name) {
    for (; m; m = m->next) {
        if (!strcmp(m->name->s, name))
            return m;
    }
    return NULL;
}

/* ---- types ---- */

typedef VEC(FieldDecl *) FieldVec;

static Expr *expr(Parser *p);
static Expr *secure_expr(Parser *p);
static Expr *operand(Parser *p, bool *closed);
static Expr *operators(Parser *p, Expr *left, int limit, bool ternary);
static int binop_ahead(Lexer *l, int *width);
static int peek_binop(Parser *p, int *width);
static bool starts_expr(Parser *p);
static Expr *markup(Parser *p);
static Expr *literal(Parser *p);
static Expr *block_items(Parser *p, Pos start);
static Meta *metas(Parser *p);
static CType *any_type(Parser *p, bool allow_named);
static CType *complex_type(Parser *p);
static CType *type_hint(Parser *p);
static void class_fields(Parser *p, bool structure, FieldVec *out);
static TypeDecl *quoted_class(Parser *p);

/* The name of a declared type, with an uppercase first letter unless it is $name. False,
 * without consuming anything, when there is no name at all. */
static bool try_type_name(Parser *p, Atom **out, Pos *pos) {
    if (!at_name(p))
        return false;
    Token t = next(p);
    *pos = p->last;
    *out = token_name(p, &t);
    if (t.kind == T_IDENT && lower_ident(t.a->s))
        hx_fail(p->c, "PARSE_IDENTIFIER", p->last,
                "Type name should start with an uppercase letter");
    return true;
}

static void type_name(Parser *p, Atom **out, Pos *pos) {
    if (!try_type_name(p, out, pos))
        fail_unexpected(p);
}

/* "-" number, as one constant. Not read as an expression, which would take the ">" behind it
 * for an operator. */
static Expr *negative_constant(Parser *p) {
    int lo = next(p).lo;
    Token t = next(p);
    if (t.kind != T_INT && t.kind != T_FLOAT)
        fail_unexpected(p);
    Expr *e = mk_expr(p->c, t.kind == T_FLOAT ? E_FLOAT : E_INT, make_pos(p, lo, t.hi));
    e->name = atom(p->c->atoms, hx_sprintf(p->c, "-%s", t.a->s));
    return e;
}

/* typeArg = type | constant
 * The first token decides. */
static TypeArg type_arg(Parser *p) {
    bool closed;            /* of no interest: nothing continues the argument */
    switch (peek(p)->kind) {
    case T_IDENT:
    case T_DOLLAR:
    case T_LPAREN:
    case T_LBRACE:
    case T_QUESTION:
    case T_SPREAD:
        return (TypeArg){.t = complex_type(p)};
    case T_INT:
    case T_FLOAT:
    case T_STR:
    case T_SSTR:
    case T_REGEX:
    case K_TRUE:
    case K_FALSE:
        return (TypeArg){.e = literal(p)};
    case T_LBRACK:
    case T_UNOP:
        return (TypeArg){.e = operand(p, &closed)};
    case T_BINOP:
        if (at_op(p, OP_LT))
            return (TypeArg){.e = markup(p)};
        if (at_op(p, OP_SUB))
            return (TypeArg){.e = negative_constant(p)};
        fail_unexpected(p);
    default:
        return (TypeArg){.e = expr(p)};
    }
}

/* ("<" typeArg ("," typeArg)* ">")?
 * ">>" is no obstacle, the lexer leaves joining them to peek_binop(). */
static void type_args(Parser *p, TypePath *path) {
    if (!accept_op(p, OP_LT))
        return;
    if (at_op(p, OP_GT))
        fail_unexpected(p);
    do {
        TypeArg arg = type_arg(p);
        VPUSH(ARENA, &path->params, arg);
    } while (accept(p, T_COMMA));
    if (!at_op(p, OP_GT))
        fail_expected(p, ">");
    next(p);
}

/* typePath = (package ".")* Name ("." Sub)? typeArgs?
 * The first name with an uppercase letter ends the package. */
static void read_type_path(Parser *p, TypePath *path) {
    int lo = peek(p)->lo;
    for (;;) {
        bool in_package = path->pack.n > 0;
        if (!at_name(p) && !(in_package && is_path_keyword(peek(p)->kind)))
            fail_unexpected(p);
        Token t = next(p);
        Atom *name = token_name(p, &t);
        if (t.kind == T_DOLLAR || !lower_ident(name->s)) {
            path->name = name;
            break;
        }
        VPUSH(ARENA, &path->pack, name);
        if (accept(p, T_DOT))
            continue;
        if (at(p, T_SEMI))
            hx_fail(p->c, "PARSE_IDENTIFIER", p->last,
                    "Type name should start with an uppercase letter");
        fail_unexpected(p);
    }
    if (accept(p, T_DOT)) {
        if (!at(p, T_IDENT) || lower_ident(peek(p)->a->s))
            fail_unexpected(p);
        path->sub = next(p).a;
    }
    type_args(p, path);
    path->pos = make_pos(p, lo, p->last.hi);
}

static TypePath *type_path(Parser *p) {
    TypePath *path = ANEW(ARENA, TypePath);
    read_type_path(p, path);
    return path;
}

static CType *mk_type(Parser *p, CTKind k, Pos pos) {
    CType *t = ANEW(ARENA, CType);
    t->k = (uint8_t)k;
    t->pos = pos;
    return t;
}

static CType *mk_path_type(Parser *p, const char *pack, const char *name, Pos pos) {
    CType *t = mk_type(p, CT_PATH, pos);
    VPUSH(ARENA, &t->path.pack, atom(p->c->atoms, pack));
    t->path.name = atom(p->c->atoms, name);
    t->path.pos = pos;
    return t;
}

/* haxe.Rest<element>. Without a type the element is one to be inferred, see load_tpath(). */
static CType *rest_type(Parser *p, CType *element, Pos pos) {
    CType *t = mk_path_type(p, "haxe", "Rest", pos);
    TypeArg arg = {.t = element ? element : mk_path_type(p, "$", "_hx_mono", pos)};
    VPUSH(ARENA, &t->path.params, arg);
    return t;
}

/* The fields of a structure, up to and including "}":
 *   ("?"? name ":" type ",")* or the fields of a class
 * The first entry that does not start with a name switches to the notation of classes. */
static void structure_fields(Parser *p, CType *t) {
    while (!accept(p, T_RBRACE)) {
        bool optional = at(p, T_QUESTION);
        if (!optional && !at_name(p)) {
            FieldVec fields = {0};
            class_fields(p, true, &fields);
            for (int i = 0; i < fields.n; i++)
                VPUSH(ARENA, &t->fields, fields.v[i]);
            return;
        }
        FieldDecl *f = ANEW(ARENA, FieldDecl);
        int lo = peek(p)->lo;
        if (optional)
            next(p);
        f->name = require_name(p);
        f->npos = p->last;
        f->kind = FD_VAR;
        f->type = type_hint(p);
        if (!f->type)
            fail_unexpected(p);
        f->pos = make_pos(p, lo, p->last.hi);
        if (optional)
            f->meta = mk_meta(p, ":optional", f->npos);
        VPUSH(ARENA, &t->fields, f);

        if (at(p, T_RBRACE))
            continue;
        if (!accept(p, T_COMMA))
            fail_expected(p, ", or }");
        if (!at(p, T_RBRACE) && !at(p, T_QUESTION) && !at_name(p))
            fail_unexpected(p);
    }
}

/* "{" (">" typePath ",")* fields "}" */
static CType *structure_type(Parser *p) {
    int lo = next(p).lo;
    CType *t = mk_type(p, CT_ANON, make_pos(p, lo, lo + 1));
    while (accept_op(p, OP_GT)) {
        t->k = CT_EXTEND;
        if (at(p, T_RBRACE))
            break;
        TypePath *path = type_path(p);
        VPUSH(ARENA, &t->ext, path);
        if (!accept(p, T_COMMA))
            fail_expected(p, ",");
    }
    structure_fields(p, t);
    t->pos = make_pos(p, lo, p->last.hi);
    return t;
}

/* simpleType = "(" type ")" | structure | "?" simpleType | "..." simpleType
 *            | name ":" type        with allow_named
 *            | typePath */
static CType *simple_type(Parser *p, bool allow_named) {
    int lo = peek(p)->lo;
    switch (peek(p)->kind) {
    case T_LPAREN: {
        next(p);
        CType *in = complex_type(p);
        require(p, T_RPAREN);
        CType *t = mk_type(p, CT_PARENT, make_pos(p, lo, p->last.hi));
        t->ret = in;
        return t;
    }
    case T_LBRACE:
        return structure_type(p);
    case T_QUESTION: {
        next(p);
        CType *in = simple_type(p, allow_named);
        CType *t = mk_type(p, CT_OPTIONAL, make_pos(p, lo, p->last.hi));
        t->ret = in;
        return t;
    }
    case T_SPREAD: {
        next(p);
        CType *in = simple_type(p, allow_named);
        return rest_type(p, in->k == CT_NAMED ? in->ret : in, make_pos(p, lo, p->last.hi));
    }
    case T_IDENT:
    case T_DOLLAR:
        if (allow_named && peek_ahead(p, 1)->kind == T_COLON) {
            CType *t = mk_type(p, CT_NAMED, make_pos(p, lo, lo));
            t->name = require_name(p);
            next(p);
            t->ret = complex_type(p);
            t->pos = make_pos(p, lo, p->last.hi);
            return t;
        }
        break;
    default:
        break;
    }
    CType *t = mk_type(p, CT_PATH, (Pos){0});
    read_type_path(p, &t->path);
    t->pos = t->path.pos;
    return t;
}

/* parenType = "(" (namedType ("," namedType)* ","?)? ")" ("->" simpleType)?
 * One argument without a name is a type in parentheses and may continue; the same goes for
 * "(?name : type)" unless an arrow follows. *whole is set for a function type, which ends here. */
static CType *paren_type(Parser *p, bool *whole) {
    int lo = next(p).lo;
    CType *f = mk_type(p, CT_FUN, make_pos(p, lo, lo + 1));
    while (!at(p, T_RPAREN)) {
        CType *arg = any_type(p, true);
        VPUSH(ARENA, &f->args, arg);
        if (!accept(p, T_COMMA))
            break;
    }
    require(p, T_RPAREN);

    CType *only = f->args.n == 1 ? f->args.v[0] : NULL;
    bool optional_name = only && only->k == CT_OPTIONAL && only->ret->k == CT_NAMED;
    if (only && only->k != CT_NAMED && !(optional_name && at(p, T_ARROW))) {
        CType *t = mk_type(p, CT_PARENT, make_pos(p, lo, p->last.hi));
        t->ret = only;
        *whole = false;
        return t;
    }
    require(p, T_ARROW);
    f->ret = simple_type(p, false);
    f->pos = make_pos(p, lo, p->last.hi);
    *whole = true;
    return f;
}

/* type = (parenType | simpleType) ("->" type | "&" type)?
 * namedType is the same with allow_named, where simpleType may start with "name :". */
static CType *any_type(Parser *p, bool allow_named) {
    hx_enter(p->c, next_pos(p));
    bool whole = false;
    CType *t = at(p, T_LPAREN) ? paren_type(p, &whole) : simple_type(p, allow_named);
    if (whole) {
        hx_leave(p->c);
        return t;
    }
    if (accept(p, T_ARROW)) {
        CType *right = complex_type(p);
        CType *f = mk_type(p, CT_FUN, pos_union(t->pos, right->pos));
        VPUSH(ARENA, &f->args, t);
        if (right->k == CT_FUN) {       /* A -> B -> C is (A, B) -> C */
            for (int i = 0; i < right->args.n; i++)
                VPUSH(ARENA, &f->args, right->args.v[i]);
            f->ret = right->ret;
        } else {
            f->ret = right;
        }
        t = f;
    } else if (accept_op(p, OP_AND)) {
        CType *right = complex_type(p);
        CType *both = mk_type(p, CT_INTER, pos_union(t->pos, right->pos));
        VPUSH(ARENA, &both->args, t);
        if (right->k == CT_INTER) {
            for (int i = 0; i < right->args.n; i++)
                VPUSH(ARENA, &both->args, right->args.v[i]);
        } else {
            VPUSH(ARENA, &both->args, right);
        }
        t = both;
    }
    hx_leave(p->c);
    return t;
}

static CType *complex_type(Parser *p) {
    return any_type(p, false);
}

/* (":" type)?, NULL without one. */
static CType *type_hint(Parser *p) {
    return accept(p, T_COLON) ? complex_type(p) : NULL;
}

/* ("<" typeParam ("," typeParam)* ">")?   typeParam = metadata Name (":" type)? ("=" type)? */
static void type_params(Parser *p, TPDecls *out) {
    if (!accept_op(p, OP_LT))
        return;
    do {
        TypeParamDecl d = {0};
        d.meta = metas(p);
        if (!try_type_name(p, &d.name, &d.pos)) {
            if (out->n && !d.meta)
                fail_unexpected(p);
            fail_expected(p, d.meta ? "type name" : "type parameter");
        }
        if (accept(p, T_COLON))
            add_type_bound(ARENA, &d, complex_type(p), true);
        if (accept_op(p, OP_ASSIGN))
            d.def = complex_type(p);
        VPUSH(ARENA, out, d);
    } while (accept(p, T_COMMA));
    if (!accept_op(p, OP_GT))
        fail_unexpected(p);
}

/* ---- metadata ---- */

/* Whether an expression can start with this token. */
static bool may_start(const Token *t) {
    switch (t->kind) {
    case T_IDENT:
    case T_DOLLAR:
    case T_INT:
    case T_FLOAT:
    case T_STR:
    case T_SSTR:
    case T_REGEX:
    case T_UNOP:
    case T_LBRACK:
    case T_LBRACE:
    case T_LPAREN:
    case T_AT:
    case T_SPREAD:
    case K_MACRO:
    case K_VAR:
    case K_FINAL:
    case K_THIS:
    case K_ABSTRACT:
    case K_TRUE:
    case K_FALSE:
    case K_NULL:
    case K_CAST:
    case K_THROW:
    case K_NEW:
    case K_FUNCTION:
    case K_FOR:
    case K_IF:
    case K_RETURN:
    case K_BREAK:
    case K_CONTINUE:
    case K_WHILE:
    case K_DO:
    case K_SWITCH:
    case K_TRY:
    case K_UNTYPED:
    case K_INLINE:
        return true;
    case T_BINOP:
        return t->op == OP_SUB || t->op == OP_LT;       /* -x and <markup> */
    default:
        return false;
    }
}

/* Whether an expression follows. Looks only, with one exception for the sake of messages: a
 * parenthesis with nothing usable behind it counts as read, so the caller, who cannot go on
 * without an expression, reports the token behind it. */
static bool starts_expr(Parser *p) {
    if (at(p, T_LPAREN)) {
        int k = 1;
        while (k < 3 && peek_ahead(p, k)->kind == T_LPAREN)
            k++;
        Token *t = peek_ahead(p, k);
        if (!may_start(t) && t->kind != T_RPAREN && t->kind != T_QUESTION) {
            while (k--)
                next(p);
            return false;
        }
    }
    return may_start(peek(p));
}

/* "@" ":"? word ("." word)* ("(" (expr ("," expr)*)? ")")?   without blanks up to the "(" */
static Meta *meta_entry(Parser *p) {
    int lo = next(p).lo;
    Buf name;
    buf_init(&name, p->c->mem);
    int end = p->last.hi;           /* where the next part has to start */
    if (at(p, T_COLON) && peek(p)->lo == end) {
        next(p);
        end = p->last.hi;
        buf_putc(&name, ':');
    }
    for (;;) {
        if (!(at(p, T_IDENT) || at_keyword(p)) || peek(p)->lo != end)
            fail_unexpected(p);
        buf_puts(&name, next(p).a->s);
        if (!at(p, T_DOT) || peek(p)->lo != p->last.hi)
            break;
        next(p);
        end = p->last.hi;
        buf_putc(&name, '.');
    }
    Meta *m = mk_meta(p, buf_cstr(&name), make_pos(p, lo, p->last.hi));
    buf_free(&name);

    if (at(p, T_LPAREN) && peek(p)->lo == p->last.hi) {
        next(p);
        while (starts_expr(p)) {
            VPUSH(ARENA, &m->params, expr(p));
            if (!accept(p, T_COMMA))
                break;
        }
        expect(p, T_RPAREN, ")");
    }
    return m;
}

/* metadata = metaEntry* */
static Meta *metas(Parser *p) {
    Meta *head = NULL;
    Meta **tail = &head;
    while (at(p, T_AT)) {
        *tail = meta_entry(p);
        tail = &(*tail)->next;
    }
    return head;
}

/* ---- functions ---- */

/* parameter = metadata ("?" | "...")? name (":" type)? ("=" expr)?
 * False when there is none. */
static bool parameter(Parser *p, FunArg *out) {
    FunArg arg = {0};
    arg.meta = metas(p);
    bool rest = false;
    int lo = peek(p)->lo;
    if (accept(p, T_QUESTION))
        arg.opt = true;
    else
        rest = accept(p, T_SPREAD);
    if (!at_name(p)) {
        if (arg.opt || rest || (arg.meta && !at(p, T_RPAREN)))
            fail_unexpected(p);
        return false;
    }
    arg.name = require_name(p);
    arg.pos = p->last;
    arg.type = type_hint(p);
    if (rest)
        arg.type = rest_type(p, arg.type, make_pos(p, lo, p->last.hi));
    if (accept_op(p, OP_ASSIGN))
        arg.value = expr(p);
    *out = arg;
    return true;
}

/* The rest of a parameter list: (parameter ("," parameter)* ","?)? ")" */
static void parameters(Parser *p, Func *f) {
    FunArg arg;
    while (parameter(p, &arg)) {
        VPUSH(ARENA, &f->args, arg);
        if (!accept(p, T_COMMA))
            break;
    }
    require(p, T_RPAREN);
}

/* Behind "function": name? typeParams "(" parameters ")" (":" type)? expr
 * lo is where the expression starts, at "inline" or "function". */
static Expr *function_expr(Parser *p, int lo, bool is_inline) {
    Expr *e = mk_expr(p->c, E_FUNCTION, make_pos(p, lo, lo));
    Func *f = e->fn = ANEW(ARENA, Func);
    e->flag = FK_ANON;
    e->flag2 = is_inline;
    if (at_name(p)) {
        e->flag = FK_NAMED;
        e->name = require_name(p);
        e->npos = p->last;
    }
    type_params(p, &f->params);
    require(p, T_LPAREN);
    parameters(p, f);
    f->ret = type_hint(p);
    f->body = secure_expr(p);
    e->pos = make_pos(p, lo, f->body->pos.hi);
    return e;
}

/* Arrow functions are noticed late: "(a, b)" and "x" are read as expressions until the comma
 * or the arrow shows up. The functions below turn those back into parameters. */

/* Behind "->". lo is where the parameters start. */
static Expr *arrow_body(Parser *p, Func *f, int lo) {
    bool plain = f->args.n == 1 && !f->args.v[0].opt;
    Expr *value = plain ? secure_expr(p) : expr(p);     /* they differ in their messages */
    Expr *ret = mk_expr(p->c, E_RETURN, value->pos);
    ret->a = value;
    f->body = mk_meta_expr(p, mk_meta(p, ":implicitReturn", value->pos), ret, value->pos);

    for (int i = 0; i < f->args.n; i++) {
        const FunArg *arg = &f->args.v[i];
        const char *name = arg->name->s;
        if (!strcmp(name, "true") || !strcmp(name, "false") || !strcmp(name, "null") ||
            !strcmp(name, "super"))
            hx_fail(p->c, "PARSE_IDENTIFIER", arg->pos,
                    arg->pos.lo == lo ? "Invalid argument name"
                                      : "\"%s\" is not a valid function argument name.",
                    name);
    }
    for (int i = 0; i < f->args.n; i++) {
        if (f->args.v[i].meta)
            hx_fail(p->c, "PARSE_UNEXPECTED", f->args.v[i].meta->pos,
                    "Metadata on arrow function arguments is not allowed");
    }

    Expr *e = mk_expr(p->c, E_FUNCTION, make_pos(p, lo, value->pos.hi));
    e->flag = FK_ARROW;
    e->fn = f;
    return e;
}

/* Whether e reads as "name" or "name : type". Fills in name, place and type. */
static bool is_arrow_name(Expr *e, FunArg *arg) {
    if (e->k == E_CHECKTYPE) {
        arg->type = e->t;
        e = e->a;
    }
    if (e->k != E_IDENT)
        return false;
    arg->name = e->name;
    arg->pos = e->pos;
    return true;
}

/* "name", "name : type" or "name = value", also in parentheses. */
static FunArg arrow_param(Parser *p, Expr *e) {
    FunArg arg = {0};
    if (e->k == E_PAREN)
        e = e->a;
    if (e->k == E_BINOP && e->op == OP_ASSIGN) {
        arg.opt = true;
        arg.value = e->b;
        e = e->a;
    }
    if (!is_arrow_name(e, &arg))
        fail_unexpected(p);
    return arg;
}

/* Inside of the parentheses: parameters ")" "->" expr, behind those already in f. */
static Expr *arrow_rest(Parser *p, Func *f, int lo) {
    parameters(p, f);
    require(p, T_ARROW);
    return arrow_body(p, f, lo);
}

/* At the "->" behind the only parameter e. */
static Expr *arrow_from(Parser *p, Expr *e) {
    FunArg probe = {0};
    Expr *in = e->k == E_PAREN ? e->a : e;
    if (in->k == E_BINOP && in->op == OP_ASSIGN)
        in = in->a;
    if (!is_arrow_name(in, &probe)) {       /* reported behind the body */
        next(p);
        (void)secure_expr(p);
        fail_unexpected(p);
    }
    Func *f = ANEW(ARENA, Func);
    FunArg arg = arrow_param(p, e);
    VPUSH(ARENA, &f->args, arg);
    next(p);
    return arrow_body(p, f, e->pos.lo);
}

/* ---- expressions ---- */

/* ORDER OPERATOR: how tight a binary operator binds, the smallest number tightest. Operators
 * of one level are grouped from the left, those from PREC_ARROW on from the right. */
enum {
    PREC_IN = 0,            /* "in" takes the operand in front and everything behind it */
    PREC_ARROW = 11,
    PREC_ASSIGN = 12,
    PREC_ANY = 100          /* as a limit: every operator goes on */
};

static int precedence(int op) {
    if (op & OP_ASSIGN_OP)
        return PREC_ASSIGN;
    switch (op) {
    case OP_IN:
        return PREC_IN;
    case OP_MOD:
        return 1;
    case OP_MULT:
    case OP_DIV:
        return 2;
    case OP_ADD:
    case OP_SUB:
        return 3;
    case OP_SHL:
    case OP_SHR:
    case OP_USHR:
        return 4;
    case OP_OR:
    case OP_AND:
    case OP_XOR:
        return 5;
    case OP_NULL_COAL:
        return 6;
    case OP_EQ:
    case OP_NEQ:
    case OP_GT:
    case OP_LT:
    case OP_GTE:
    case OP_LTE:
        return 7;
    case OP_INTERVAL:
        return 8;
    case OP_BOOL_AND:
        return 9;
    case OP_BOOL_OR:
        return 10;
    case OP_ARROW:
        return PREC_ARROW;
    default:
        return PREC_ASSIGN;
    }
}

/* At "<": an XML-like literal, kept as text under @:markup. The lexer reads it as a whole and
 * goes on behind it. */
static Expr *markup(Parser *p) {
    int lo = peek(p)->lo;
    int hi = lex_markup(&p->lx, lo);
    Expr *text = mk_expr(p->c, E_STRING, make_pos(p, lo, hi));
    text->name = atom_n(p->c->atoms, p->lx.f->text + lo, (size_t)(hi - lo));
    lex_at(&p->lx, hi);
    p->lx.last_hi = hi;
    p->last = text->pos;
    p->last_kind = T_STR;
    return mk_meta_expr(p, mk_meta(p, ":markup", text->pos), text, text->pos);
}

static EKind constant_kind(int token) {
    switch (token) {
    case T_INT:
        return E_INT;
    case T_FLOAT:
        return E_FLOAT;
    case T_REGEX:
        return E_REGEX;
    case T_STR:
    case T_SSTR:
        return E_STRING;
    default:
        return E_IDENT;
    }
}

/* Any constant, name or keyword that stands for a value. */
static Expr *literal(Parser *p) {
    Token t = next(p);
    Expr *e = mk_expr(p->c, constant_kind(t.kind), p->last);
    e->name = token_name(p, &t);
    e->suffix = t.suffix;
    e->flag = t.kind == T_SSTR;
    return e;
}

/* The word "var" behind "final", which started at start. */
static void refuse_final_var(Parser *p, Pos start) {
    if (at(p, K_VAR))
        hx_fail(p->c, "INVALID_MODIFIER", pos_union(start, next_pos(p)),
                "`final var` is not supported, use `final` instead");
}

/* variable = metadata name (":" type)? ("=" expr)? */
static VarDecl variable(Parser *p, bool is_final) {
    VarDecl v = {.is_final = is_final};
    v.meta = metas(p);
    if (!at_name(p) && at_keyword(p))
        hx_fail(p->c, "PARSE_IDENTIFIER", next_pos(p),
                "Keyword %s cannot be used as variable name", peek(p)->a->s);
    v.name = require_name(p);
    v.pos = p->last;
    v.type = type_hint(p);
    if (accept_op(p, OP_ASSIGN))
        v.init = secure_expr(p);
    return v;
}

/* ("var" | "final") variable ("," variable)*   only one without multi, where the comma belongs
 * to what is around the expression */
static Expr *variables(Parser *p, bool multi) {
    Token word = next(p);
    bool is_final = word.kind == K_FINAL;
    if (is_final)
        refuse_final_var(p, p->last);
    Expr *e = mk_expr(p->c, E_VARS, make_pos(p, word.lo, word.hi));
    if (multi && !at(p, T_AT) && !at_name(p) && !at_keyword(p))
        hx_fail(p->c, "PARSE_IDENTIFIER", p->last, "Missing variable identifier");
    do {
        VarDecl v = variable(p, is_final);
        VPUSH(ARENA, &e->vars, v);
    } while (multi && accept(p, T_COMMA));
    return e;
}

/* blockItem = "static"? variables ";" | "inline" function ";" | markup ";"? | expr ";" */
static Expr *block_item(Parser *p) {
    int lo = peek(p)->lo;
    bool is_static = accept(p, K_STATIC);
    if (at(p, K_VAR) || at(p, K_FINAL)) {
        Expr *e = variables(p, true);
        for (int i = 0; is_static && i < e->vars.n; i++)
            e->vars.v[i].is_static = true;
        e->pos.hi = semicolon(p).hi;
        return e;
    }
    if (is_static)
        fail_expected(p, "var or final");

    Expr *e;
    if (at(p, K_INLINE) && peek_ahead(p, 1)->kind == K_FUNCTION) {
        next(p);
        next(p);
        e = function_expr(p, lo, true);
    } else if (at_op(p, OP_LT)) {
        e = markup(p);
        accept(p, T_SEMI);
        return e;
    } else {
        e = expr(p);
    }
    semicolon(p);
    return e;
}

/* blockItem* as an E_BLOCK, whose place starts with start. The brackets are up to the caller. */
static Expr *block_items(Parser *p, Pos start) {
    Expr *block = mk_expr(p->c, E_BLOCK, start);
    while (at(p, K_STATIC) || starts_expr(p)) {
        Expr *e = block_item(p);
        VPUSH(ARENA, &block->args, e);
        block->pos = pos_union(block->pos, e->pos);
    }
    return block;
}

/* Behind "{": (key ":" expr ("," key ":" expr)* ","?)?   key = name | string
 * Only the first key may be $name. The caller has seen it and its colon. */
static Expr *object_fields(Parser *p, int lo) {
    Expr *e = mk_expr(p->c, E_OBJECT, make_pos(p, lo, lo));
    bool missing_colon = false;     /* reported behind the fields that follow */
    while (at(p, T_IDENT) || (at(p, T_DOLLAR) && !e->fields.n) || at(p, T_STR) || at(p, T_SSTR)) {
        ObjField f = {0};
        Token key = next(p);
        f.quoted = key.kind == T_STR || key.kind == T_SSTR;
        f.name = token_name(p, &key);
        f.pos = p->last;
        if (!e->fields.n)
            expect(p, T_COLON, ":");
        else if (!accept(p, T_COLON))
            missing_colon = true;
        f.e = secure_expr(p);
        VPUSH(ARENA, &e->fields, f);
        if (!accept(p, T_COMMA))
            break;
    }
    if (missing_colon)
        fail_expected(p, ":");
    return e;
}

/* Behind "(": (expr ("," expr)* ","?)? ")" */
static void call_args(Parser *p, ExprVec *out) {
    while (starts_expr(p)) {
        Expr *arg = expr(p);
        VPUSH(ARENA, out, arg);
        if (!accept(p, T_COMMA))
            break;
    }
    if (!accept(p, T_RPAREN))
        fail_expected(p, out->n ? ", or )" : "expression or )");
}

/* At "." or "?.": the name of a field, which has to follow without a blank unless it is $name.
 * An integer with nothing usable behind its dot is the float "1.". */
static Expr *field_expr(Parser *p, Expr *host) {
    bool safe = next(p).kind == T_QDOT;
    Pos dot = p->last;
    Token *t = peek(p);
    bool adjacent = t->lo == dot.hi;
    bool is_name = t->kind == T_IDENT || is_path_keyword(t->kind) || t->kind == K_NEW;
    if (t->kind != T_DOLLAR && !(adjacent && is_name)) {
        if (host->k != E_INT || host->suffix || host->pos.hi != dot.lo)
            fail_unexpected(p);
        host->k = E_FLOAT;
        host->name = atom(p->c->atoms, hx_sprintf(p->c, "%s.", host->name->s));
        host->pos.hi = dot.hi;
        return host;
    }
    Token name = next(p);
    Expr *e = mk_expr(p->c, E_FIELD, make_pos(p, host->pos.lo, p->last.hi));
    e->a = host;
    e->name = token_name(p, &name);
    e->npos = p->last;
    e->flag = safe;
    return e;
}

/* e ("." name | "?." name | "(" args ")" | "[" expr "]" | "++" | "--" | "!")*
 * and "$name{ expr }" of reification. What cannot be written to is refused by the typer. */
static Expr *postfix(Parser *p, Expr *e) {
    for (;;) {
        switch (peek(p)->kind) {
        case T_LBRACE: {
            if (e->k != E_IDENT || e->name->s[0] != '$')
                return e;
            next(p);
            Expr *in = expr(p);
            require(p, T_RBRACE);
            Meta *meta = mk_meta(p, e->name->s, e->pos);
            e = mk_meta_expr(p, meta, in, make_pos(p, e->pos.lo, p->last.hi));
            break;
        }
        case T_DOT:
        case T_QDOT:
            e = field_expr(p, e);
            break;
        case T_LPAREN: {
            next(p);
            Expr *call = mk_expr(p->c, E_CALL, e->pos);
            call->a = e;
            call_args(p, &call->args);
            call->pos.hi = p->last.hi;
            e = call;
            break;
        }
        case T_LBRACK: {
            next(p);
            Expr *element = mk_expr(p->c, E_ARRAY, e->pos);
            element->a = e;
            element->b = secure_expr(p);
            expect(p, T_RBRACK, "]");
            element->pos.hi = p->last.hi;
            e = element;
            break;
        }
        case T_UNOP: {
            int op = peek(p)->op;
            if (op != OP_INCR && op != OP_DECR && op != OP_NOT)
                return e;
            next(p);
            Expr *u = mk_expr(p->c, E_UNOP, make_pos(p, e->pos.lo, p->last.hi));
            u->op = (uint8_t)op;
            u->flag = 1;
            u->a = e;
            e = u;
            break;
        }
        default:
            return e;
        }
    }
}

/* At the word "is" behind e: "is" type */
static Expr *is_expr(Parser *p, Expr *e) {
    next(p);
    Expr *is = mk_expr(p->c, E_IS, e->pos);
    is->a = e;
    is->t = complex_type(p);
    is->pos.hi = p->last.hi;
    return is;
}

/* ---- operands ----
 *
 * One function for each form that is more than a line. They start at the token that names the
 * form; start is its place. */

/* Behind "(e :": either the check "(e : type)" or the first parameter of an arrow function. */
static Expr *typed_paren(Parser *p, Expr *e, int lo) {
    CType *type = type_hint(p);
    if (accept(p, T_RPAREN)) {
        Expr *check = mk_expr(p->c, E_CHECKTYPE, make_pos(p, lo, p->last.hi));
        check->a = e;
        check->t = type;
        return mk_paren(p, check, check->pos);
    }
    FunArg arg = {0};
    if (!is_arrow_name(e, &arg))
        fail_unexpected(p);
    arg.type = type;
    if (accept_op(p, OP_ASSIGN)) {
        arg.opt = true;
        arg.value = expr(p);
    }
    Func *f = ANEW(ARENA, Func);
    VPUSH(ARENA, &f->args, arg);
    if (accept(p, T_RPAREN)) {
        require(p, T_ARROW);
        return arrow_body(p, f, lo);
    }
    require(p, T_COMMA);
    return arrow_rest(p, f, lo);
}

/* "(" expr ")" | "(" expr ":" type ")" | "(" parameters ")" "->" expr
 * The three are told apart behind the first expression. */
static Expr *paren_expr(Parser *p) {
    int lo = next(p).lo;
    if (accept(p, T_RPAREN)) {
        require(p, T_ARROW);
        return arrow_body(p, ANEW(ARENA, Func), lo);
    }
    if (at(p, T_QUESTION))          /* a leading "...r" is read as an expression */
        return arrow_rest(p, ANEW(ARENA, Func), lo);

    Expr *e = expr(p);
    if (accept(p, T_RPAREN))
        return mk_paren(p, e, make_pos(p, lo, p->last.hi));
    if (at(p, T_COLON))
        return typed_paren(p, e, lo);
    if (accept(p, T_COMMA)) {
        Func *f = ANEW(ARENA, Func);
        FunArg probe = {0};
        bool inner = e->k == E_PAREN || (e->k == E_BINOP && e->op == OP_ASSIGN);
        if (!is_arrow_name(inner ? e->a : e, &probe)) {     /* reported behind the function */
            parameters(p, f);
            if (accept(p, T_ARROW) && starts_expr(p))
                (void)expr(p);
            fail_unexpected(p);
        }
        FunArg arg = arrow_param(p, e);
        VPUSH(ARENA, &f->args, arg);
        return arrow_rest(p, f, lo);
    }
    /* "({ a; }.b)": the mistake is reported behind what still follows */
    Expr *closed = mk_paren(p, e, make_pos(p, lo, p->last.hi));
    operators(p, postfix(p, closed), PREC_ANY, true);
    fail_expected(p, ") or , or :");
}

/* pattern = ("var" | "final") name | expr */
static Expr *case_pattern(Parser *p) {
    if (!at(p, K_VAR) && !at(p, K_FINAL))
        return secure_expr(p);
    Token word = next(p);
    VarDecl v = {.is_final = word.kind == K_FINAL};
    if (v.is_final)
        refuse_final_var(p, p->last);
    v.name = require_name(p);
    v.pos = p->last;
    Expr *e = mk_expr(p->c, E_VARS, make_pos(p, word.lo, p->last.hi));
    VPUSH(ARENA, &e->vars, v);
    return e;
}

/* "case" pattern ("," pattern)* ("if" "(" expr ")")? ":" blockItem* */
static Case case_branch(Parser *p) {
    Case c = {0};
    next(p);
    c.pos = p->last;
    do {
        Expr *pattern = case_pattern(p);
        VPUSH(ARENA, &c.pats, pattern);
    } while (accept(p, T_COMMA));
    if (accept(p, K_IF)) {
        require(p, T_LPAREN);
        c.guard = expr(p);
        require(p, T_RPAREN);
    }
    Pos colon = expect(p, T_COLON, ":");
    Expr *body = block_items(p, c.pos);
    c.pos = pos_union(c.pos, colon);
    if (body->args.n) {
        c.body = body;
        c.pos = pos_union(c.pos, body->pos);
    }
    return c;
}

/* "switch" expr "{" (caseBranch | "default" ":" blockItem*)* "}" */
static Expr *switch_expr(Parser *p) {
    int lo = next(p).lo;
    Expr *e = mk_expr(p->c, E_SWITCH, make_pos(p, lo, lo));
    e->a = secure_expr(p);
    expect(p, T_LBRACE, "{");
    Pos last_default = {0};
    for (;;) {
        if (at(p, K_CASE)) {
            Case c = case_branch(p);
            VPUSH(ARENA, &e->cases, c);
        } else if (accept(p, K_DEFAULT)) {
            Pos word = p->last;
            Pos colon = require(p, T_COLON);
            Expr *body = block_items(p, word);
            if (e->has_default)
                hx_fail(p->c, "PARSE_UNEXPECTED", last_default, "Duplicate default");
            last_default = word;
            e->has_default = true;
            if (body->args.n)
                e->b = body;
            e->npos = body->args.n ? body->pos : colon;
        } else {
            break;
        }
    }
    expect(p, T_RBRACE, "}");
    e->pos.hi = p->last.hi;
    return e;
}

/* "macro" (":" type | class | variables | expr)
 * "macro.pack.Type" is a path. *closed is left alone in that case. */
static Expr *macro_expr(Parser *p, bool *closed) {
    int lo = next(p).lo;
    if (at(p, T_DOT))
        return postfix(p, mk_ident(p->c, "macro", p->last));
    Expr *e = mk_expr(p->c, E_MACRO, make_pos(p, lo, p->last.hi));
    if (accept(p, T_COLON)) {
        e->flag = MQ_TYPE;
        e->t = complex_type(p);
    } else if (at(p, K_CLASS) || at(p, K_INTERFACE)) {
        e->flag = MQ_CLASS;
        e->decl = quoted_class(p);
    } else {
        e->flag = MQ_EXPR;
        e->a = at(p, K_VAR) || at(p, K_FINAL) ? variables(p, true) : secure_expr(p);
    }
    e->pos.hi = p->last.hi;
    *closed = true;
    return e;
}

/* Whether the operators ahead, behind an operand, end in an assignment before anything that takes
 * the rest of the expression for itself. That can be any number of tokens away, more than the lexer
 * keeps: a copy of it runs ahead. */
static bool leads_to_assignment(Parser *p) {
    if (peek(p)->kind != T_BINOP)
        return false;
    Lexer ahead = p->lx;
    ahead.cond = arena_alloc(&p->c->arena, sizeof *ahead.cond * (size_t)(ahead.ncond + 1));
    if (ahead.ncond)
        memcpy(ahead.cond, p->lx.cond, sizeof *ahead.cond * (size_t)ahead.ncond);
    ahead.ccond = ahead.ncond;
    int depth = 0;
    for (;;) {
        int width = 1;
        switch (lex_peek(&ahead, 0)->kind) {
        case T_LPAREN:
        case T_LBRACK:
            depth++;
            break;
        case T_RPAREN:
        case T_RBRACK:
            if (depth-- == 0)
                return false;
            break;
        case T_BINOP: {
            const int level = precedence(binop_ahead(&ahead, &width));
            if (!depth && level == PREC_ASSIGN)
                return true;
            if (!depth && level == PREC_ARROW)
                return false;
            break;
        }
        case T_EOF:
            return false;
        case T_IDENT:
        case T_DOLLAR:
        case T_INT:
        case T_FLOAT:
        case T_STR:
        case T_SSTR:
        case T_REGEX:
        case T_UNOP:
        case T_DOT:
        case T_QDOT:
        case T_SPREAD:
        case K_THIS:
        case K_NULL:
        case K_TRUE:
        case K_FALSE:
        case K_NEW:
            break;
        default:
            if (!depth)
                return false;
        }
        ahead.qh = (ahead.qh + width) % LOOKAHEAD;
        ahead.qn -= width;
    }
}

/* metaEntry operand, and one step more when "is" or "->" follows. An assignment is marked as a
 * whole: "@m a + b = c" is @m (a + b = c). Any other operator takes the marked operand as its left
 * side. */
static Expr *meta_operand(Parser *p, bool *closed) {
    Pos start = next_pos(p);
    Meta *meta = meta_entry(p);
    if (!starts_expr(p))
        fail_expected(p, "expression");
    hx_enter(p->c, start);
    Expr *in = operand(p, closed);
    hx_leave(p->c);
    if (!*closed) {
        Token *t = peek(p);
        if (is_word(t, "is")) {
            in = is_expr(p, in);
        } else if (t->kind == T_ARROW) {
            in = arrow_from(p, in);
            *closed = true;
        } else if (leads_to_assignment(p)) {
            in = operators(p, in, PREC_ARROW, false);
            int width, op = peek_binop(p, &width);
            while (width--)
                skip(p);
            in = mk_binop(p, op, in, secure_expr(p));
            *closed = true;
        }
    }
    return mk_meta_expr(p, meta, in, make_pos(p, start.lo, in->pos.hi));
}

/* ("-" | "!" | "~" | "++" | "--" | "...") operand
 * A minus becomes part of a number. "-x -> x" is the negated function. */
static Expr *prefix_operand(Parser *p, bool *closed) {
    Token t = next(p);
    Pos start = p->last;
    int op = t.kind == T_SPREAD ? OP_SPREAD : t.kind == T_BINOP ? OP_NEG : t.op;
    if (!starts_expr(p))
        fail_unexpected(p);
    hx_enter(p->c, start);
    Expr *in = operand(p, closed);
    if (!*closed && at(p, T_ARROW)) {
        in = arrow_from(p, in);
        *closed = true;
    }
    hx_leave(p->c);

    if (op == OP_NEG && (in->k == E_INT || in->k == E_FLOAT)) {
        const char *digits = in->name->s;
        in->name = atom(p->c->atoms, *digits == '-' ? digits + 1 : hx_sprintf(p->c, "-%s", digits));
        in->pos.lo = start.lo;
        return in;
    }
    Expr *e = mk_expr(p->c, E_UNOP, make_pos(p, start.lo, in->pos.hi));
    e->op = (uint8_t)op;
    e->a = in;
    return e;
}

/* "{" objectFields "}" | "{" blockItem* "}"
 * It is an object when a key and a colon follow. */
static Expr *brace_operand(Parser *p, bool *closed) {
    int lo = next(p).lo;
    Pos start = p->last;
    bool is_key = at_name(p) || at(p, T_STR) || at(p, T_SSTR);
    if (is_key && peek_ahead(p, 1)->kind == T_COLON) {
        Expr *e = object_fields(p, lo);
        expect(p, T_RBRACE, "}");
        e->pos.hi = p->last.hi;
        return postfix(p, e);
    }
    Expr *e = block_items(p, start);
    expect(p, T_RBRACE, "}");
    e->pos = make_pos(p, lo, p->last.hi);
    *closed = true;
    return e;
}

/* "cast" expr | "cast" "(" expr "," type ")" | "cast" "(" expr ":" type ")" */
static Expr *cast_operand(Parser *p) {
    next(p);
    Pos start = p->last;
    Expr *e = mk_expr(p->c, E_CAST, start);
    if (!at(p, T_LPAREN)) {
        e->a = secure_expr(p);
        e->pos.hi = e->a->pos.hi;
        return postfix(p, e);
    }

    int paren_lo = next(p).lo;
    Expr *in = expr(p);
    if (accept(p, T_COMMA)) {
        e->a = in;
        e->t = complex_type(p);
        require(p, T_RPAREN);
        e->pos.hi = p->last.hi;
        return postfix(p, e);
    }
    if (at(p, T_COLON)) {
        /* what follows belongs to the converted value: cast (x : T).y is (cast (x : T)).y */
        Expr *check = mk_expr(p->c, E_CHECKTYPE, start);
        check->t = type_hint(p);
        check->a = in;
        require(p, T_RPAREN);
        check->pos = make_pos(p, start.lo, p->last.hi);
        e->pos.hi = p->last.hi;
        e->a = mk_paren(p, check, e->pos);
        return postfix(p, e);
    }
    require(p, T_RPAREN);
    /* the operand continues, operators included: cast (x).y + 1 is cast ((x).y + 1) */
    in = postfix(p, mk_paren(p, in, make_pos(p, paren_lo, p->last.hi)));
    in = at(p, T_ARROW) ? arrow_from(p, in) : operators(p, in, PREC_ANY, true);
    e->a = in;
    e->pos.hi = in->pos.hi;
    return e;
}

/* "new" typePath "(" args ")" */
static Expr *new_operand(Parser *p) {
    next(p);
    Expr *e = mk_expr(p->c, E_NEW, p->last);
    e->path = type_path(p);
    expect(p, T_LPAREN, "(");
    call_args(p, &e->args);
    e->pos.hi = p->last.hi;
    return postfix(p, e);
}

/* "[" (expr ("," expr)* ","?)? "]" */
static Expr *array_operand(Parser *p) {
    next(p);
    Expr *e = mk_expr(p->c, E_ARRAYDECL, p->last);
    while (!at(p, T_RBRACK)) {
        if (!starts_expr(p))
            fail_expected(p, "expression");
        Expr *element = expr(p);
        VPUSH(ARENA, &e->args, element);
        if (!accept(p, T_COMMA) && !at(p, T_RBRACK))
            fail_expected(p, ", or ]");
    }
    next(p);
    e->pos.hi = p->last.hi;
    return postfix(p, e);
}

/* "inline" expr. The word belongs to the first operand, so in "inline f() + 1" the mark moves
 * down to the call, while an assignment is marked as a whole. */
static Expr *inline_operand(Parser *p) {
    next(p);
    Pos start = p->last;
    Expr *whole = secure_expr(p);
    Expr *in = whole;
    Expr *up = NULL;
    while (in->k == E_TERNARY || (in->k == E_BINOP && precedence(in->op) != PREC_ASSIGN)) {
        in->pos.lo = start.lo;
        up = in;
        in = in->a;
    }
    Expr *marked = mk_meta_expr(p, mk_meta(p, ":inline", start), in,
                                make_pos(p, start.lo, in->pos.hi));
    if (!up)
        return marked;
    up->a = marked;
    return whole;
}

/* "for" "(" expr ")" expr | "while" "(" expr ")" expr, and "if" up to its "else" */
static Expr *head_and_body(Parser *p, EKind k) {
    next(p);
    Expr *e = mk_expr(p->c, k, p->last);
    require(p, T_LPAREN);
    e->a = secure_expr(p);
    expect(p, T_RPAREN, ")");
    e->b = secure_expr(p);
    e->pos.hi = e->b->pos.hi;
    return e;
}

/* "if" "(" expr ")" expr (";"? "else" expr)? */
static Expr *if_operand(Parser *p) {
    Expr *e = head_and_body(p, E_IF);
    if (at(p, T_SEMI) && peek_ahead(p, 1)->kind == K_ELSE)
        next(p);
    if (accept(p, K_ELSE)) {
        e->c = secure_expr(p);
        e->pos.hi = e->c->pos.hi;
    }
    return e;
}

/* "do" expr "while" "(" expr ")" */
static Expr *do_operand(Parser *p) {
    next(p);
    Expr *e = mk_expr(p->c, E_WHILE, p->last);
    e->b = secure_expr(p);
    expect(p, K_WHILE, "while");
    require(p, T_LPAREN);
    e->a = secure_expr(p);
    expect(p, T_RPAREN, ")");
    e->pos.hi = p->last.hi;
    return e;
}

/* "catch" "(" name (":" type)? ")" expr */
static Catch catch_branch(Parser *p) {
    Catch c = {0};
    next(p);
    c.pos = p->last;
    require(p, T_LPAREN);
    c.name = require_name(p);
    c.npos = p->last;
    c.type = type_hint(p);
    if (!at(p, T_RPAREN)) {
        if (c.type)
            fail_unexpected(p);
        hx_fail(p->c, "PARSE_UNEXPECTED", next_pos(p), "Missing type declaration");
    }
    next(p);
    c.body = secure_expr(p);
    c.pos = pos_union(c.pos, c.body->pos);
    return c;
}

/* "try" expr catchBranch* */
static Expr *try_operand(Parser *p) {
    next(p);
    Expr *e = mk_expr(p->c, E_TRY, p->last);
    e->a = secure_expr(p);
    e->pos.hi = e->a->pos.hi;
    while (at(p, K_CATCH)) {
        Catch c = catch_branch(p);
        e->pos.hi = c.body->pos.hi;
        VPUSH(ARENA, &e->catches, c);
    }
    return e;
}

/* One operand with its prefix and postfix operators. *closed is set for forms that read like
 * statements: no postfix or binary operator can continue them. */
static Expr *operand(Parser *p, bool *closed) {
    Expr *e;
    *closed = false;
    switch (peek(p)->kind) {
    case T_IDENT:
    case T_DOLLAR:
    case T_INT:
    case T_FLOAT:
    case T_STR:
    case T_SSTR:
    case T_REGEX:
    case K_THIS:
    case K_ABSTRACT:
    case K_TRUE:
    case K_FALSE:
    case K_NULL:
        return postfix(p, literal(p));
    case T_AT:
        return meta_operand(p, closed);
    case T_BINOP:
        if (at_op(p, OP_LT)) {
            *closed = true;
            return markup(p);
        }
        return prefix_operand(p, closed);
    case T_UNOP:
    case T_SPREAD:
        return prefix_operand(p, closed);
    case T_LBRACE:
        return brace_operand(p, closed);
    case T_LPAREN:
        e = paren_expr(p);
        *closed = e->k == E_FUNCTION;
        return *closed ? e : postfix(p, e);
    case T_LBRACK:
        return array_operand(p);
    case K_NEW:
        return new_operand(p);
    case K_CAST:
        return cast_operand(p);
    case K_MACRO:
        return macro_expr(p, closed);
    default:
        break;
    }

    *closed = true;
    switch (peek(p)->kind) {
    case K_VAR:
    case K_FINAL:
        return variables(p, false);
    case K_FUNCTION: {
        int lo = next(p).lo;
        return function_expr(p, lo, false);
    }
    case K_INLINE:
        return inline_operand(p);
    case K_IF:
        return if_operand(p);
    case K_FOR:
        return head_and_body(p, E_FOR);
    case K_WHILE:
        e = head_and_body(p, E_WHILE);
        e->flag = 1;
        return e;
    case K_DO:
        return do_operand(p);
    case K_SWITCH:
        return switch_expr(p);
    case K_TRY:
        return try_operand(p);
    case K_RETURN:
        next(p);
        e = mk_expr(p->c, E_RETURN, p->last);
        if (starts_expr(p)) {
            e->a = expr(p);
            e->pos.hi = e->a->pos.hi;
        }
        return e;
    case K_BREAK:
        next(p);
        return mk_expr(p->c, E_BREAK, p->last);
    case K_CONTINUE:
        next(p);
        return mk_expr(p->c, E_CONTINUE, p->last);
    case K_THROW:       /* unlike elsewhere, the place stays that of the word */
        next(p);
        e = mk_expr(p->c, E_THROW, p->last);
        e->a = expr(p);
        return e;
    case K_UNTYPED:
        next(p);
        e = mk_expr(p->c, E_UNTYPED, p->last);
        e->a = secure_expr(p);
        e->pos.hi = e->a->pos.hi;
        return e;
    default:
        fail_unexpected(p);
    }
}

/* ---- operators ---- */

/* The binary operator ahead or OP_NONE, and how many tokens it takes up. Nothing is consumed.
 * The lexer hands over every ">" alone because of type parameters, so ">=", ">>", ">>=", ">>>"
 * and ">>>=" are put together here from tokens without blanks in between. */
static int binop_ahead(Lexer *l, int *width) {
    Token *t = lex_peek(l, 0);
    *width = 1;
    if (t->kind == T_SPREAD)
        return OP_INTERVAL;
    if (t->kind == K_IN)
        return OP_IN;
    if (t->kind != T_BINOP)
        return OP_NONE;
    if (t->op != OP_GT)
        return t->op;

    static const int shifts[] = {OP_NONE, OP_GT, OP_SHR, OP_USHR};      /* by the number of ">" */
    int hi = t->hi;
    for (int n = 1;; n++) {
        *width = n;
        Token *behind = lex_peek(l, n);
        if (behind->kind != T_BINOP || behind->lo != hi)
            return shifts[n];
        if (behind->op == OP_ASSIGN) {
            *width = n + 1;
            return n == 1 ? OP_GTE : shifts[n] | OP_ASSIGN_OP;
        }
        if (behind->op != OP_GT || n == 3)
            return shifts[n];
        hi = behind->hi;
    }
}

static int peek_binop(Parser *p, int *width) {
    return binop_ahead(&p->lx, width);
}

/* Whether the integer at this place is written in decimal digits without a suffix. */
static bool is_decimal(Parser *p, Pos number) {
    const char *text = p->lx.f->text;
    for (int i = number.lo; i < number.hi; i++) {
        if (text[i] != '_' && (text[i] < '0' || text[i] > '9'))
            return false;
    }
    return true;
}

static Expr *sub_expr(Parser *p, int limit, bool ternary);

/* What follows an operand: binary operators that bind tighter than limit, "is", "->" and, with
 * ternary set, "? :". */
static Expr *operators(Parser *p, Expr *left, int limit, bool ternary) {
    for (;;) {
        Token *t = peek(p);
        if (t->kind == T_ARROW)
            return arrow_from(p, left);
        if (is_word(t, "is")) {
            left = postfix(p, is_expr(p, left));
            continue;
        }
        if (t->kind == T_QUESTION) {
            if (!ternary)
                return left;
            next(p);
            Expr *e = mk_expr(p->c, E_TERNARY, left->pos);
            e->a = left;
            e->b = expr(p);
            expect(p, T_COLON, ":");
            e->c = expr(p);
            e->pos.hi = e->c->pos.hi;
            return e;
        }

        int width;
        int op = peek_binop(p, &width);
        if (op == OP_NONE)
            return left;
        int prec = precedence(op);
        if (prec >= limit)
            return left;
        /* The reference lexer treats decimal digits immediately followed by "..." as one
           IntInterval token. Its right side uses expr, while a separate range operator uses
           secure_expr. */
        Pos previous = p->last;
        bool compact = op == OP_INTERVAL && p->last_kind == T_INT && previous.hi == t->lo;
        while (width--)
            skip(p);
        if (prec == PREC_IN && !starts_expr(p))
            fail_unexpected(p);
        if (compact && !starts_expr(p) && is_decimal(p, previous))
            fail_unexpected(p);

        bool takes_rest = prec == PREC_IN || prec >= PREC_ARROW;
        Expr *right = sub_expr(p, takes_rest ? PREC_ANY : prec, prec >= PREC_ARROW);
        left = mk_binop(p, op, left, right);
        if (p->shut)            /* nothing goes on behind a block */
            return left;
        if (takes_rest && !(prec == PREC_IN && ternary && at(p, T_QUESTION)))
            return left;
    }
}

/* An operand and the operators behind it, see operators(). */
static Expr *sub_expr(Parser *p, int limit, bool ternary) {
    if (!starts_expr(p))
        fail_expected(p, "expression");
    hx_enter(p->c, next_pos(p));
    bool closed;
    Expr *e = operand(p, &closed);
    p->shut = closed;
    if (!closed)
        e = operators(p, e, limit, ternary);
    hx_leave(p->c);
    return e;
}

/* A whole expression. expr and secure_expr have the names of the rules of the reference parser
 * and only differ when there is none: the first reports the token that is there instead, the
 * second that an expression was expected. */
static Expr *expr(Parser *p) {
    if (!starts_expr(p))
        fail_unexpected(p);
    return sub_expr(p, PREC_ANY, true);
}

static Expr *secure_expr(Parser *p) {
    return sub_expr(p, PREC_ANY, true);
}

/* ---- fields ---- */

/* The AC_* flag of a modifier, 0 for any other token. check_access() names them again. */
static int access_flag(int kind) {
    switch (kind) {
    case K_STATIC: return AC_STATIC;
    case K_MACRO: return AC_MACRO;
    case K_PUBLIC: return AC_PUBLIC;
    case K_PRIVATE: return AC_PRIVATE;
    case K_OVERRIDE: return AC_OVERRIDE;
    case K_DYNAMIC: return AC_DYNAMIC;
    case K_INLINE: return AC_INLINE;
    case K_EXTERN: return AC_EXTERN;
    case K_ABSTRACT: return AC_ABSTRACT;
    case K_OVERLOAD: return AC_OVERLOAD;
    case K_FINAL: return AC_FINAL;
    default: return 0;
    }
}

/* Consumes a modifier of a field. In front of "var" and "function" a repeated one is accepted
 * here and found later, with the declaration. strict is for "final" and what stands behind it:
 * there the reference parser refuses a second "final" and the same modifier twice in a row. */
static void take_access(Parser *p, FieldDecl *f, int flag, bool strict) {
    next(p);
    if (strict && f->flags & flag && flag == AC_FINAL)
        hx_fail(p->c, "PARSE_UNEXPECTED", p->last, "Unexpected keyword \"final\"");
    if (strict && f->access.n && f->access.v[f->access.n - 1].k == flag)
        hx_fail(p->c, "INVALID_MODIFIER", p->last, "Duplicate access modifier %s",
                tok_str(p->c, peek(p)));        /* names the token behind it */
    f->flags |= flag;
    Access a = {flag, p->last};
    VPUSH(ARENA, &f->access, a);
}

/* ("=" (markup ";"? | expr ";") | ";"), NULL without a value. */
static Expr *field_init(Parser *p) {
    Expr *e = NULL;
    if (accept_op(p, OP_ASSIGN)) {
        if (at_op(p, OP_LT)) {
            e = markup(p);
            accept(p, T_SEMI);
            return e;
        }
        e = expr(p);
    }
    semicolon(p);
    return e;
}

/* How a property is read or written: a name, "default", "null" or "dynamic". */
static Atom *accessor_name(Parser *p) {
    if (!at(p, T_IDENT) && !at(p, K_DYNAMIC) && !at(p, K_DEFAULT) && !at(p, K_NULL))
        fail_unexpected(p);
    return next(p).a;
}

/* Behind the name of a variable: ("(" accessor "," accessor ")")? (":" type)? fieldInit
 * The parentheses only with allow_property. */
static void variable_field(Parser *p, FieldDecl *f, bool allow_property) {
    f->kind = FD_VAR;
    if (allow_property && accept(p, T_LPAREN)) {
        f->kind = FD_PROP;
        f->get = accessor_name(p);
        f->gpos = p->last;
        require(p, T_COMMA);
        f->set = accessor_name(p);
        f->spos = p->last;
        require(p, T_RPAREN);
    }
    f->type = type_hint(p);
    f->init = field_init(p);
}

/* Behind "function": (name | "new") typeParams "(" parameters ")" (":" type)? expr? ";" */
static void function_field(Parser *p, FieldDecl *f) {
    f->kind = FD_FUN;
    f->name = at(p, K_NEW) ? next(p).a : require_name(p);
    f->npos = p->last;
    f->fn = ANEW(ARENA, Func);
    type_params(p, &f->fn->params);
    require(p, T_LPAREN);
    parameters(p, f->fn);
    f->fn->ret = type_hint(p);
    if (starts_expr(p))
        f->fn->body = expr(p);
    semicolon(p);
}

/* "?"? name, false without either. The mark is for the fields of structures only. */
static bool optional_name(Parser *p, FieldDecl *f, bool structure) {
    bool optional = accept(p, T_QUESTION);
    Pos mark = p->last;
    if (!optional && !at_name(p))
        return false;
    f->name = require_name(p);
    f->npos = p->last;
    if (!optional)
        return true;
    if (f->npos.lo != mark.hi)
        hx_fail(p->c, "PARSE_UNEXPECTED", mark, "Invalid usage of ?, use ?%s instead", f->name->s);
    if (!structure)
        hx_fail(p->c, "PARSE_UNEXPECTED", f->npos, "?var syntax is only allowed in structures");
    Meta *m = mk_meta(p, ":optional", f->npos);
    m->next = f->meta;
    f->meta = m;
    return true;
}

/* field = metadata modifier* ("var" name variableField
 *                            | "final" name variableField
 *                            | "final" modifier* "function" functionField
 *                            | "function" functionField)
 * NULL when there is none. */
static FieldDecl *class_field(Parser *p, bool structure) {
    FieldDecl *f = ANEW(ARENA, FieldDecl);
    f->doc = take_doc(p);
    f->meta = metas(p);
    int lo = peek(p)->lo;
    int flag;
    while ((flag = access_flag(peek(p)->kind)) != 0 && flag != AC_FINAL)
        take_access(p, f, flag, false);

    if (accept(p, K_VAR)) {
        if (!optional_name(p, f, structure)) {
            if (at_keyword(p))
                hx_fail(p->c, "PARSE_IDENTIFIER", next_pos(p), "Unexpected keyword \"%s\"",
                        peek(p)->a->s);
            fail_unexpected(p);
        }
        variable_field(p, f, true);
    } else if (at(p, K_FINAL)) {
        take_access(p, f, AC_FINAL, true);
        refuse_final_var(p, p->last);
        if (optional_name(p, f, structure)) {
            variable_field(p, f, false);
        } else {
            while ((flag = access_flag(peek(p)->kind)) != 0)
                take_access(p, f, flag, true);
            require(p, K_FUNCTION);
            function_field(p, f);
        }
    } else if (accept(p, K_FUNCTION)) {
        function_field(p, f);
    } else {
        if (f->access.n)
            fail_unexpected(p);
        return NULL;
    }
    f->pos = make_pos(p, lo, p->last.hi);
    return f;
}

/* Behind "{": field* "}" */
static void class_fields(Parser *p, bool structure, FieldVec *out) {
    FieldDecl *f;
    while ((f = class_field(p, structure)) != NULL)
        VPUSH(ARENA, out, f);
    expect(p, T_RBRACE, "}");
}

/* ---- type declarations ---- */

/* The same for a declaration, whose "{" is consumed. */
static void add_fields(Parser *p, TypeDecl *d, bool structure) {
    FieldVec fields = {0};
    class_fields(p, structure, &fields);
    for (int i = 0; i < fields.n; i++)
        VPUSH(ARENA, &d->fields, fields.v[i]);
}

/* ("extends" typePath | "implements" typePath)* "{" field* "}" */
static void class_body(Parser *p, TypeDecl *d, bool quoted) {
    for (;;) {
        if (accept(p, K_EXTENDS)) {
            TypePath *path = type_path(p);
            VPUSH(ARENA, &d->extends, path);
        } else if (accept(p, K_IMPLEMENTS)) {
            TypePath *path = type_path(p);
            VPUSH(ARENA, &d->implements, path);
        } else {
            break;
        }
    }
    if (!accept(p, T_LBRACE)) {
        if (quoted)
            fail_unexpected(p);
        fail_expected(p, "extends or implements or {");
    }
    add_fields(p, d, quoted);
}

/* Behind "macro": ("class" | "interface") Name? typeParams classBody */
static TypeDecl *quoted_class(Parser *p) {
    TypeDecl *d = ANEW(ARENA, TypeDecl);
    Token word = next(p);
    d->k = word.kind == K_INTERFACE ? TD_INTERFACE : TD_CLASS;
    if (!try_type_name(p, &d->name, &d->npos))
        d->name = atom(p->c->atoms, "");
    type_params(p, &d->params);
    class_body(p, d, true);
    d->pos = make_pos(p, word.lo, p->last.hi);
    return d;
}

/* Behind "import" or "using": word ("." word)* ";"
 * and for an import: ".*" at the end, or ("as" | "in") name */
static void import_path(Parser *p, TypeDecl *d) {
    const bool is_import = d->k == TD_IMPORT;
    if (!at(p, T_IDENT))
        fail_expected(p, "identifier");
    for (;;) {
        Token t = next(p);
        PathPart part = {t.a, p->last};
        VPUSH(ARENA, &d->import, part);
        if (!accept(p, T_DOT))
            break;
        if (at(p, T_IDENT) || is_path_keyword(peek(p)->kind))
            continue;
        if (is_import && accept_op(p, OP_MULT)) {
            d->import_all = true;
            break;
        }
        if (is_import)          /* the missing semicolon is reported before the missing name */
            semicolon(p);
        fail_expected(p, "identifier");
    }
    if (is_import && !d->import_all && (at(p, K_IN) || at_word(p, "as"))) {
        next(p);
        if (!at(p, T_IDENT))
            fail_unexpected(p);
        d->alias = next(p).a;
        d->alias_pos = p->last;
    }
    if (!accept(p, T_SEMI))
        fail_expected(p, is_import ? ". or ; or as" : ". or ;");
}

/* metadata Name typeParams ("(" (ctorArg ("," ctorArg)* ","?)? ")")? (":" type)? ";"
 * ctorArg = "?"? name ":" type
 * NULL when there is none. */
static EnumCtorDecl *enum_constructor(Parser *p) {
    EnumCtorDecl *ctor = ANEW(ARENA, EnumCtorDecl);
    ctor->doc = take_doc(p);
    ctor->meta = metas(p);
    if (!at(p, T_IDENT))
        return NULL;
    Token name = next(p);
    ctor->name = name.a;
    ctor->npos = p->last;
    type_params(p, &ctor->params);
    if (accept(p, T_LPAREN)) {
        while (at(p, T_QUESTION) || at(p, T_IDENT)) {
            FunArg arg = {0};
            arg.opt = accept(p, T_QUESTION);
            if (!at(p, T_IDENT))
                fail_unexpected(p);
            arg.name = next(p).a;
            arg.pos = p->last;
            arg.type = type_hint(p);
            if (!arg.type)
                fail_unexpected(p);
            VPUSH(ARENA, &ctor->args, arg);
            if (!accept(p, T_COMMA))
                break;
        }
        require(p, T_RPAREN);
    }
    ctor->ret = type_hint(p);
    semicolon(p);
    ctor->pos = make_pos(p, name.lo, p->last.hi);
    return ctor;
}

/* "{" enumConstructor* "}" */
static void enum_body(Parser *p, TypeDecl *d) {
    require(p, T_LBRACE);
    EnumCtorDecl *ctor;
    while ((ctor = enum_constructor(p)) != NULL)
        VPUSH(ARENA, &d->ctors, ctor);
    require(p, T_RBRACE);
}

/* Behind the name: typeParams ("(" type ")")? ("from" type | "to" type)* "{" field* "}" */
static void abstract_body(Parser *p, TypeDecl *d) {
    type_params(p, &d->params);
    if (accept(p, T_LPAREN)) {
        d->type = complex_type(p);
        require(p, T_RPAREN);
    }
    for (;;) {
        bool to = at_word(p, "to");
        if (!to && !at_word(p, "from"))
            break;
        next(p);
        CType *t = complex_type(p);
        if (to)
            VPUSH(ARENA, &d->to, t);
        else
            VPUSH(ARENA, &d->from, t);
    }
    if (!accept(p, T_LBRACE))
        fail_expected(p, "{ or to or from");
    add_fields(p, d, false);
}

/* Fails at the first modifier of the declaration that is not among the allowed AC_* flags. */
static void check_access(Parser *p, const TypeDecl *d, int allowed, const char *what) {
    static const struct {
        int flag;
        const char *name;
    } names[] = {
        {AC_STATIC, "static"},     {AC_MACRO, "macro"},       {AC_PUBLIC, "public"},
        {AC_PRIVATE, "private"},   {AC_OVERRIDE, "override"}, {AC_DYNAMIC, "dynamic"},
        {AC_INLINE, "inline"},     {AC_EXTERN, "extern"},     {AC_ABSTRACT, "abstract"},
        {AC_OVERLOAD, "overload"}, {AC_FINAL, "final"},
    };
    for (int i = 0; i < d->access.n; i++) {
        const Access *a = &d->access.v[i];
        if (a->k & allowed)
            continue;
        for (size_t j = 0; j < sizeof names / sizeof *names; j++) {
            if (names[j].flag == a->k)
                hx_fail(p->c, "INVALID_MODIFIER", a->pos, "%s modifier is not supported for %s",
                        names[j].name, what);
        }
    }
}

/* The modifiers in front of a type or module level field. */
static void declaration_access(Parser *p, TypeDecl *d) {
    int flag;
    while ((flag = access_flag(peek(p)->kind)) != 0 && flag != AC_OVERRIDE) {
        if (flag == AC_ABSTRACT) {
            /* "abstract Name" declares an abstract, "abstract class" is a modifier */
            int behind = peek_ahead(p, 1)->kind;
            if (behind == T_IDENT || behind == T_DOLLAR)
                return;
            if (d->flags & AC_ABSTRACT)
                fail_unexpected(p);
        }
        next(p);
        Access a = {flag, p->last};
        d->flags |= flag;
        VPUSH(ARENA, &d->access, a);
    }
}

/* A module level field: "var" name variableField | "function" functionField
 *                     | "final" name variableField     where "final" was read as a modifier
 * It becomes the only field of a TD_FIELD and takes over what stood in front of it. */
static void module_field(Parser *p, TypeDecl *d, int lo) {
    FieldDecl *f = ANEW(ARENA, FieldDecl);
    int allowed = AC_PRIVATE | AC_EXTERN | AC_MACRO | AC_DYNAMIC | AC_INLINE | AC_OVERLOAD;
    if (at(p, K_VAR) || at(p, K_FUNCTION)) {
        bool is_function = next(p).kind == K_FUNCTION;
        if (at_keyword(p))
            fail_unexpected(p);
        if (is_function) {
            function_field(p, f);
        } else {
            f->name = require_name(p);
            f->npos = p->last;
            variable_field(p, f, true);
        }
    } else {
        bool behind_final = d->access.n && d->access.v[d->access.n - 1].k == AC_FINAL;
        if (!behind_final || !at_name(p)) {
            if (d->flags & AC_FINAL)
                refuse_final_var(p, p->last);
            fail_unexpected(p);
        }
        f->name = require_name(p);
        f->npos = p->last;
        variable_field(p, f, false);
        allowed |= AC_FINAL;
    }
    check_access(p, d, allowed, "module-level fields");

    f->doc = d->doc;
    f->meta = d->meta;
    f->flags = d->flags;
    for (int i = 0; i < d->access.n; i++)
        VPUSH(ARENA, &f->access, d->access.v[i]);
    f->pos = make_pos(p, lo, p->last.hi);
    d->k = TD_FIELD;
    d->name = f->name;
    d->npos = f->npos;
    VPUSH(ARENA, &d->fields, f);
}

/* declaration = ("import" | "using") importPath
 *             | metadata modifier* (class | interface | enum | typedef | abstract | moduleField)
 * NULL when only metadata or modifiers are left at the end of the file. */
static TypeDecl *declaration(Parser *p, bool after_type) {
    TypeDecl *d = ANEW(ARENA, TypeDecl);
    int lo = peek(p)->lo;
    if (at(p, K_IMPORT) || at(p, K_USING)) {
        d->k = next(p).kind == K_IMPORT ? TD_IMPORT : TD_USING;
        import_path(p, d);
        d->pos = make_pos(p, lo, p->last.hi);
        if (after_type)
            hx_fail(p->c, "PARSE_UNEXPECTED", d->pos,
                    "import and using may not appear after a declaration");
        return d;
    }

    d->doc = take_doc(p);
    d->meta = metas(p);
    if (d->meta && at(p, T_EOF))
        return NULL;
    declaration_access(p, d);
    if (d->access.n && at(p, T_EOF))
        return NULL;

    lo = peek(p)->lo;           /* the place starts at the word behind the modifiers */
    const int word = peek(p)->kind;
    if (d->flags & AC_ABSTRACT && word != K_CLASS && word != K_INTERFACE)
        fail_unexpected(p);
    switch (word) {
    case K_CLASS:
    case K_INTERFACE:
        next(p);
        d->k = word == K_CLASS ? TD_CLASS : TD_INTERFACE;
        type_name(p, &d->name, &d->npos);
        type_params(p, &d->params);
        class_body(p, d, false);
        check_access(p, d, AC_PRIVATE | AC_EXTERN | AC_FINAL | AC_ABSTRACT, "classes");
        break;
    case K_ENUM:
        next(p);
        if (accept(p, K_ABSTRACT)) {
            d->k = TD_ABSTRACT;
            d->flags |= AC_ENUM;
            type_name(p, &d->name, &d->npos);
            abstract_body(p, d);
            check_access(p, d, AC_PRIVATE | AC_EXTERN, "abstracts");
            break;
        }
        d->k = TD_ENUM;
        type_name(p, &d->name, &d->npos);
        type_params(p, &d->params);
        enum_body(p, d);
        check_access(p, d, AC_PRIVATE | AC_EXTERN, "enums");
        break;
    case K_TYPEDEF:
        next(p);
        d->k = TD_TYPEDEF;
        type_name(p, &d->name, &d->npos);
        type_params(p, &d->params);
        if (!accept_op(p, OP_ASSIGN))
            fail_unexpected(p);
        d->type = complex_type(p);
        accept(p, T_SEMI);
        check_access(p, d, AC_PRIVATE | AC_EXTERN, "enums");
        break;
    case K_ABSTRACT:
        next(p);
        d->k = TD_ABSTRACT;
        type_name(p, &d->name, &d->npos);
        abstract_body(p, d);
        check_access(p, d, AC_PRIVATE | AC_EXTERN, "abstracts");
        break;
    default:
        module_field(p, d, lo);
        break;
    }
    d->pos = make_pos(p, lo, p->last.hi);
    return d;
}

/* ---- entry points ---- */

static void parser_init(Parser *p, Core *c, SrcFile *f, Define *defs) {
    memset(p, 0, sizeof *p);
    p->c = c;
    lex_init(&p->lx, c, f, defs);
}

/* "package" (word ("." word)*)? ";"   all of them starting in lowercase */
static void package_path(Parser *p, ModuleDecl *m) {
    while (at(p, T_IDENT) || is_path_keyword(peek(p)->kind)) {
        if (at(p, T_IDENT) && !lower_ident(peek(p)->a->s)) {
            if (m->pack.n == 0)
                hx_fail(p->c, "PARSE_IDENTIFIER", next_pos(p),
                        "Package name must start with a lowercase character");
            break;              /* what is wrong then is the missing semicolon */
        }
        VPUSH(ARENA, &m->pack, next(p).a);
        if (!accept(p, T_DOT))
            break;
        if (!at(p, T_IDENT) && !is_path_keyword(peek(p)->kind))
            fail_unexpected(p);
    }
    semicolon(p);
}

/* module = package? declaration* */
ModuleDecl *parse_module(Core *c, SrcFile *f, Define *defs) {
    Parser parser, *p = &parser;
    parser_init(p, c, f, defs);
    ModuleDecl *m = ANEW(ARENA, ModuleDecl);
    if (accept(p, K_PACKAGE))
        package_path(p, m);
    bool after_type = false;
    while (!at(p, T_EOF)) {
        TypeDecl *d = declaration(p, after_type);
        if (!d)
            break;
        if (d->k != TD_IMPORT && d->k != TD_USING)
            after_type = true;
        VPUSH(ARENA, &m->decls, d);
    }
    return m;
}

Expr *parse_expr_string(Core *c, SrcFile *f, Define *defs, int lo, bool allow_seq) {
    Parser parser, *p = &parser;
    parser_init(p, c, f, defs);
    lex_at(&p->lx, lo);
    if (at(p, T_EOF))
        hx_fail(c, "PARSE_EXPR", next_pos(p), "Expected expression");
    Expr *e = expr(p);
    if (allow_seq && accept(p, T_SEMI)) {
        Expr *block = mk_expr(c, E_BLOCK, e->pos);
        VPUSH(ARENA, &block->args, e);
        Expr *rest = block_items(p, e->pos);
        for (int i = 0; i < rest->args.n; i++)
            VPUSH(ARENA, &block->args, rest->args.v[i]);
        e = block;
    }
    if (!at(p, T_EOF))
        fail_unexpected(p);
    return e;
}
