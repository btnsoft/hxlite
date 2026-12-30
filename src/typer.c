/* Expressions, functions and field bodies.
 *
 * type_expr() is the dispatcher: one case per syntax node, turning an Expr into a TExpr. Every
 * type_* function takes the expectation of its place as a WithType:
 *   W_NOVALUE  a statement, the value is dropped,
 *   W_VALUE    a value of any type,
 *   W_TYPE     a value for a place of type w.t. This only guides inference: the caller still has
 *              to coerce() the result.
 * WithType.implicit marks a value that is returned without a written "return", as in arrow
 * functions.
 *
 * Almost everything here can leave through FAIL (longjmp). State of the compiler that is changed
 * around a call is put back by hand on success only; attempt() in access.c restores it for errors
 * that are caught.
 *
 * Sections: string interpolation, literals, blocks and variables, initializers of static locals,
 * functions, arrays and maps, objects, new, calls, loops, branches, casts and type tests and
 * metadata, dispatcher, field bodies, constant folding. */
#include "typer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* The type of an expression that never gives a value, such as "return" or "throw". */
static Type *any_type(Compiler *c, WithType w) {
    return w.k == W_NOVALUE ? c->t_dyn : ty_mono(c);
}

/* ---- string interpolation ---- */

static bool is_ident_char(char ch, bool first) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' ||
           (!first && ch >= '0' && ch <= '9');
}

/* Appends to a chain of additions: *chain becomes `*chain + part`. */
static void add_part(Compiler *c, Expr **chain, Expr *part) {
    if (!*chain) {
        *chain = part;
        return;
    }
    Expr *sum = mk_expr(c->k, E_BINOP, pos_union((*chain)->pos, part->pos));
    sum->op = OP_ADD;
    sum->a = *chain;
    sum->b = part;
    *chain = sum;
}

/* Moves the collected text into the chain. Empty text is only added with force, which makes the
 * whole chain an addition of strings even if it starts with a number. */
static void add_text(Compiler *c, Expr **chain, Buf *text, Pos p, bool force) {
    if (!text->n && !force)
        return;
    Expr *string = mk_expr(c->k, E_STRING, p);
    string->name = atom_n(c->at, text->n ? text->s : "", text->n);
    text->n = 0;
    add_part(c, chain, string);
}

/* The place of a part of a formatted string: Haxe counts the bytes of the value from the opening
 * quote on, but the characters of the source. */
static int text_place(const Pos *str, int off) {
    const SrcFile *f = str->f;
    size_t at = (size_t)str->lo + 1;
    if (!f)
        return str->lo;
    for (; off > 0 && at < f->len; off--) {
        do {
            at++;
        } while (at < f->len && ((unsigned char)f->text[at] & 0xC0) == 0x80);
    }
    return (int)at;
}

/* Whether the value at offset i of the string is found at offset i after the opening quote in
 * the source: nothing is escaped and all of it is ASCII. A macro may attach a caller's location
 * to different text. */
static bool text_is_source(const Expr *e) {
    const char *s = e->name->s;
    size_t n = e->name->len;
    const SrcFile *source = e->pos.f;
    bool exact = source && source->text && e->pos.lo >= 0 && (size_t)e->pos.hi <= source->len &&
                 (size_t)(e->pos.hi - e->pos.lo) == n + 2 &&
                 !memcmp(source->text + e->pos.lo + 1, s, n);
    for (size_t i = 0; exact && i < n; i++)
        exact = (unsigned char)s[i] < 0x80;
    return exact;
}

/* Parses the code between the braces of "${...}", bytes from..to of the value of the string.
 * code_lo is where errors in it are reported when the source text itself cannot be used. */
static Expr *parse_interpolated(Compiler *c, Expr *e, bool exact, size_t from, size_t to,
                                int code_lo) {
    const SrcFile *source = e->pos.f;
    if (exact) {
        /* parse from a file that ends at the closing brace, keeping offsets */
        int base = e->pos.lo + 1;
        SrcFile *f = ANEW(CA(c), SrcFile);
        *f = *source;
        f->len = (size_t)(base + (int)to);
        return parse_expr_string(c->k, f, c->defs, base + (int)from, true);
    }
    SrcFile *f = src_new(CA(c), source ? source->path : "?",
                         arena_strndup(CA(c), e->name->s + from, to - from), to - from);
    f->outer = e->pos.f;
    f->shift = code_lo;
    f->within = true;
    return parse_expr_string(c->k, f, c->defs, 0, true);
}

/* 'text $name ${expr}' becomes a chain of additions. "$$" stands for one dollar, and a dollar
 * before anything else for itself. */
Expr *format_string(Compiler *c, Expr *e) {
    const char *s = e->name->s;
    size_t n = e->name->len, i = 0;
    if (!memchr(s, '$', n)) {
        Expr *plain = ANEW(CA(c), Expr);
        *plain = *e;
        plain->flag = 0;
        return plain;
    }
    Expr *chain = NULL;
    Buf text; /* read but not yet part of the chain */
    buf_init(&text, c->k->mem);
    int dollars = 0; /* "$$" seen so far */
    bool exact = text_is_source(e);
#define PLACE(o) text_place(&e->pos, (int)(o))
    while (i < n) {
        if (s[i] != '$' || i + 1 == n) {
            buf_putc(&text, s[i++]);
            continue;
        }
        char next = s[i + 1];
        if (next == '$') {
            buf_putc(&text, '$');
            i += 2;
            dollars++;
            continue;
        }
        if (next == '{') {
            size_t from = i + 2, end = from;
            int depth = 1;
            for (; end < n; end++) {
                if (s[end] == '{')
                    depth++;
                else if (s[end] == '}' && --depth == 0)
                    break;
            }
            Pos brace = e->pos;
            brace.lo = PLACE(i + 1);
            brace.hi = PLACE(i + 2);
            if (end >= n) {
                buf_free(&text);
                FAIL(c, "PARSE_UNEXPECTED", brace, "Unclosed brace");
            }
            size_t first = from;
            while (first < end &&
                   (s[first] == ' ' || s[first] == '\t' || s[first] == '\n' || s[first] == '\r'))
                first++;
            Pos code = e->pos;
            code.lo = PLACE(from);
            code.hi = PLACE(end);
            if (first == end) {
                buf_free(&text);
                FAIL(c, "PARSE_EXPR", code, "Expression cannot be empty");
            }
            add_text(c, &chain, &text, e->pos, !chain);
            add_part(c, &chain, parse_interpolated(c, e, exact, from, end, code.lo));
            i = end + 1;
            continue;
        }
        if (is_ident_char(next, true)) {
            size_t end = i + 1;
            while (end < n && is_ident_char(s[end], end == i + 1))
                end++;
            add_text(c, &chain, &text, e->pos, !chain);
            Pos place = e->pos;
            place.lo = PLACE(i + 1) - dollars; /* names after a "$$" are placed one too early */
            place.hi = PLACE(end) - dollars;
            Expr *name = mk_expr(c->k, E_IDENT, place);
            name->name = atom_n(c->at, s + i + 1, end - i - 1);
            add_part(c, &chain, name);
            i = end;
            continue;
        }
        buf_putc(&text, s[i++]);
    }
#undef PLACE
    add_text(c, &chain, &text, e->pos, !chain);
    buf_free(&text);
    return chain;
}

/* ---- literals ---- */

/* Decimal, 0x and 0b integers with the suffixes i32, i64 and u32. Without a suffix, hexadecimal
 * and binary ones may use all 32 bits, and what does not fit becomes a Float, except for
 * hexadecimal ones with more than eight digits. */
TExpr *type_integer_literal(Compiler *c, Expr *e) {
    const char *text = e->name->s;
    const char *suffix = e->suffix ? e->suffix->s : NULL;
    bool neg = *text == '-';
    const char *digits = text + neg;
    bool hex = digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X');
    bool bin = digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B');
    const unsigned radix = hex ? 16 : bin ? 2 : 10;
    uint64_t v = 0;    /* without the sign */
    bool over = false; /* v has wrapped around */
    for (const char *q = digits + (hex || bin ? 2 : 0); *q; q++) {
        unsigned digit = *q <= '9' ? (unsigned)(*q - '0') : (unsigned)((*q | 32) - 'a' + 10);
        if (v > (UINT64_MAX - digit) / radix)
            over = true;
        v = v * radix + digit;
    }

    if (suffix && !strcmp(suffix, "i64")) {
        if (hex && (over || strlen(text) > 18))
            FAIL(c, "INVALID_VALUE", e->pos, "Invalid hexadecimal integer");
        if (over)
            FAIL(c, "INVALID_VALUE", e->pos, "Int64.of_string");
        if (!hex && !bin && v > (uint64_t)INT64_MAX + neg)
            FAIL(c, "INVALID_VALUE", e->pos, "Int64.of_string");
        uint64_t bits = neg ? (uint64_t)0 - v : v;
        Decl *i64 = std_type(c, "haxe.Int64");
        TExpr **halves = arena_alloc(CA(c), sizeof *halves * 2);
        halves[0] = tx_int(c, (int32_t)(uint32_t)(bits >> 32), e->pos);
        halves[1] = tx_int(c, (int32_t)(uint32_t)bits, e->pos);
        return call_static(c, i64, "make", halves, 2, e->pos);
    }
    if (suffix && !strcmp(suffix, "u32")) {
        if (hex && (over || strlen(digits) > 10))
            FAIL(c, "INVALID_VALUE", e->pos, "Invalid hexadecimal integer");
        if (!hex && !bin && (over || v > (uint64_t)INT32_MAX + neg))
            FAIL(c, "TYPE_MISMATCH", e->pos, "Float should be UInt");
        TExpr *x = tx_int(c, (int32_t)(neg ? 0u - (uint32_t)v : (uint32_t)v), e->pos);
        x->t = ty_inst(c, std_type(c, "UInt"), NULL);
        return x;
    }
    if (suffix && strcmp(suffix, "i32"))
        FAIL(c, "INVALID_VALUE", e->pos, "%s is not a valid integer suffix", suffix);

    const uint64_t largest = hex || bin ? 0xFFFFFFFFu : neg ? 2147483648u : 2147483647u;
    bool fits = !over && v <= largest;
    if (!suffix && hex && strlen(text) > 10 && *text == '0')
        FAIL(c, "INVALID_VALUE", e->pos, "Invalid hexadecimal integer");
    if (!fits) {
        if (suffix)
            FAIL(c, "INVALID_VALUE", e->pos, "Cannot represent %s with a 32 bit integer", text);
        TExpr *x = tx(c, X_FLOAT, c->t_float, e->pos);
        size_t used;
        x->f = hex || bin ? (double)v : hx_strtod(CA(c)->mem, text, strlen(text), &used);
        return x;
    }
    uint32_t bits = (uint32_t)v;
    if (neg)
        bits = 0u - bits;
    return tx_int(c, (int32_t)bits, e->pos);
}

static TExpr *type_float(Compiler *c, Expr *e) {
    if (e->suffix && strcmp(e->suffix->s, "f64"))
        FAIL(c, "INVALID_VALUE", e->pos, "%s is not a valid float suffix", e->suffix->s);
    TExpr *x = tx(c, X_FLOAT, c->t_float, e->pos);
    const char *text = e->name->s;
    size_t used;
    /* only macros can write the first three */
    if (!strcmp(text, "nan"))
        x->f = NAN;
    else if (!strcmp(text, "inf") || !strcmp(text, "infinity"))
        x->f = HUGE_VAL;
    else
        x->f = hx_strtod(CA(c)->mem, text, e->name->len, &used);
    x->s2 = as_written(c, e); /* for macros */
    return x;
}

/* ---- blocks and variables ---- */

/* Statements and branches answer for their own errors, not for the argument around them. */
TExpr *type_apart(Compiler *c, Expr *e, WithType w) {
    Atom *arg = c->arg_name;
    if (!c->k->caught)
        c->arg_name = NULL;
    TExpr *r = type_expr(c, e, w);
    c->arg_name = arg;
    return r;
}

/* The body of a branch or loop: its variables end with it. */
TExpr *body_expr(Compiler *c, Expr *e, WithType w) {
    Local *save = c->locals;
    TExpr *r = type_apart(c, e, w);
    c->locals = save;
    return r;
}

/* The block type_vars() makes of "var a, b;" or one marked with @:mergeBlock: its statements
 * belong to the block around it. The empty block of a static local has v set and stays. */
static bool is_split_vars(TExpr *e) {
    return e->k == X_BLOCK && e->flag == 1 && !e->v;
}

typedef struct Statement {
    Expr *e;
    WithType want;
    TExpr *out;
} Statement;

static void type_statement(Compiler *c, void *ud) {
    Statement *s = ud;
    s->out = s->e->k == E_VARS ? type_expr(c, s->e, s->want) : type_apart(c, s->e, s->want);
}

/* What stands for a statement with an error, or NULL. A function keeps its name and the block its
 * value, so that nobody complains that they are missing. */
static TExpr *broken_statement(Compiler *c, const Statement *s) {
    if (s->e->k == E_FUNCTION && s->e->flag == FK_NAMED)
        add_local(c, s->e->name, c->t_dyn, s->e->npos)->declared = true;
    if (s->want.k == W_NOVALUE)
        return NULL;
    TExpr *value = tx_null(c, s->e->pos);
    value->t = c->t_dyn;
    return value;
}

/* Types e as if it were the only statement of a block. */
static TExpr *type_alone(Compiler *c, Expr *e, WithType w) {
    Statement s = {.e = e, .want = w};
    if (recover(c, type_statement, &s) || (s.out = broken_statement(c, &s)))
        return s.out;
    return tx_block(c, NULL, 0, c->t_void, e->pos);
}

/* The last statement gives the block its type and gets its expectation. The caller restores the
 * locals. */
static TExpr *type_block(Compiler *c, Expr *e, WithType w) {
    int n = e->args.n;
    VEC(TExpr *) out = {0};
    Type *t = c->t_void;
    for (int i = 0; i < n; i++) {
        Statement s = {.e = e->args.v[i], .want = i == n - 1 ? w : WNONE};
        if (!recover(c, type_statement, &s) && !(s.out = broken_statement(c, &s)))
            continue;
        TExpr *x = s.out;
        t = x->t;
        if (is_split_vars(x)) {
            for (int k = 0; k < x->nargs; k++)
                VPUSH(CA(c), &out, x->args[k]);
        } else {
            VPUSH(CA(c), &out, x);
        }
    }
    return tx_block(c, out.v, out.n, t, e->pos);
}

/* what is "Variable", "Argument" or "Function". Names with a leading ` are made by the compiler. */
static void check_var_name(Compiler *c, Atom *name, Pos p, const char *what) {
    if (name->s[0] == '$')
        FAIL(c, "PARSE_IDENTIFIER", p, "%s names starting with a dollar are not allowed: \"%s\"",
             what, name->s);
    if ((!is_ident_char(name->s[0], true) && name->s[0] != '`') || !strcmp(name->s, "abstract"))
        FAIL(c, "PARSE_IDENTIFIER", p, "\"%s\" is not a valid %s name.", name->s,
             what[0] == 'V' ? "variable" : "function argument");
}

/* A declaration statement: v starts with init, or without a value when it is NULL. */
static TExpr *tx_var(Compiler *c, Var *v, TExpr *init, Pos p) {
    TExpr *decl = tx(c, X_VAR, c->t_void, p);
    decl->v = v;
    decl->a = init;
    return decl;
}

/* The same for a variable the compiler itself fills in before anything reads it. */
static TExpr *tx_filled_var(Compiler *c, Var *v, TExpr *init, Pos p) {
    TExpr *decl = tx_var(c, v, init, p);
    v->declared = true;
    return decl;
}

/* "static var x" in a function becomes a static field of the class with the name of the function
 * in front. The variable that stands for it in the function refers to the field through
 * Var.stat. The empty block left in place of the declaration has v set, so is_split_vars() does
 * not take it for a list of variables. */
static TExpr *declare_static_local(Compiler *c, VarDecl *v, Type *t, TExpr *init, Pos p) {
    Field *around = c->sc->field;
    Decl *d = c->sc->cls;
    Atom *name = ATOM(c, hx_sprintf(c->k, "%s_%s", around ? around->name->s : "", v->name->s));
    if (decl_static(c, d, name))
        FAIL(c, "DUPLICATE_NAME", v->pos,
             "The expanded name of this local (%s) conflicts with another static field", name->s);
    Field *f = new_field(c, name, t, v->pos, F_VAR);
    f->owner = d;
    f->scope = c->sc;
    f->seq = d->statics.n; /* declaration order within the enclosing field */
    f->flags = FF_STATIC | FF_LOCAL_STATIC;
    f->flags |= (v->is_final ? FF_FINAL : 0) | (init ? FF_HAS_INIT : 0);
    f->read = ACC_NORMAL;
    f->write = v->is_final ? ACC_NEVER : ACC_NORMAL;
    f->body = BODY_DONE;
    f->expr = init;
    f->meta = v->meta;
    VPUSH(CA(c), &d->statics, f);

    Var *l = add_local(c, v->name, t, v->pos);
    l->stat = f;
    f->local = l;
    TExpr *r = tx_block(c, NULL, 0, c->t_void, p);
    r->flag = 1;
    r->v = l;
    return r;
}

/* ---- initializers of static locals ---- */

/* Haxe checks a static local after inlining, once all bodies are known to be right (see flow.c).
 * Parameters and final returns disappear, but a read or write of a temporary still needs a local.
 * An InitCall is an inline call being looked through; `up` leads to the calls around it. */
typedef struct InitCall {
    struct InitCall *up;
    TFunc *fn;
    Pos pos;       /* of the outermost call: errors in the body are reported there */
    int *reads;    /* reads of each parameter; [nargs] counts `this`, -1 without a receiver */
    bool detached; /* local function called outside its enclosing method */
} InitCall;

static _Noreturn void fail_static_local(Compiler *c, Pos p) {
    FAIL(c, "STATIC_INIT", p, "Accessing local variables in static initialization is not allowed");
}

static void check_init_expr(Compiler *c, TExpr *e, InitCall *call);
static bool is_pattern_literal(Compiler *c, TExpr *e, bool top);

/* The function whose body replaces a call to callee, or NULL when the call stays. */
static TFunc *inlined_callee(Compiler *c, TExpr *callee) {
    if (callee->k == X_LOCAL)
        return callee->v->inl;
    if (callee->k == X_FUNC && callee->fn->name)
        return callee->fn;
    Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || f->kind != F_METHOD || (f->meth != M_INLINE && callee->flag2 != CALL_INLINE))
        return NULL;
    type_field_body(c, f);
    return f->expr && f->expr->k == X_FUNC ? f->expr->fn : NULL;
}

static bool is_write(TExpr *e) {
    return (e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP)) ||
           (e->k == X_UNOP && (e->op == OP_INCR || e->op == OP_DECR));
}

static bool is_open_call(const InitCall *call, const TFunc *fn) {
    for (; call; call = call->up) {
        if (call->fn == fn)
            return true;
    }
    return false;
}

/* Whether evaluating e does more than give a value. An argument with side effects must run once
 * before the expanded body. call is the inline body that e belongs to; a return is harmless in
 * there. */
static bool has_effect(Compiler *c, TExpr *e, InitCall *call) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_CALL || e->k == X_NEW) {
        Field *f = e->k == X_NEW ? e->fld : e->a->k == X_FIELD ? e->a->fld : NULL;
        TFunc *fn = e->k == X_CALL ? inlined_callee(c, e->a) : NULL;
        if (fn) {
            if (is_open_call(call, fn))
                return true;
            InitCall inner = {.up = call, .fn = fn};
            hx_enter(c->k, e->pos);
            bool effect = has_effect(c, fn->body, &inner);
            hx_leave(c->k);
            if (effect)
                return true;
        } else if ((!f || !f->owner || !pure_field(f)) && !fold_const(c, e)) {
            return true;
        }
    }
    bool checked_cast = e->k == X_CAST && e->flag;
    if (is_write(e) || checked_cast || e->k == X_THROW || (e->k == X_RETURN && !call) ||
        e->k == X_BREAK || e->k == X_CONTINUE)
        return true;
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (has_effect(c, iter_children(e, i), call))
            return true;
    }
    return false;
}

bool tx_has_effect(Compiler *c, TExpr *e) {
    return has_effect(c, e, NULL);
}

/* The empty function that a call statement stands for, when nothing but its receiver and
 * arguments can be left of the call. *ft is the type of the function as it is called. */
static TFunc *find_empty_inline(Compiler *c, TExpr *e, Type **ft) {
    TExpr *callee = e->a;
    Field *f = callee && callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || f->kind != F_METHOD || f->meth != M_INLINE || !f->owner || f->owner->k != D_CLASS ||
        f->owner->flags & DF_STD || f->flags & (FF_OVERLOAD | FF_GENERIC) || f == f->owner->ctor ||
        !f->expr || f->expr->k != X_FUNC || !is_void(c, e->t))
        return NULL;
    TFunc *fn = f->expr->fn;
    if (!fn->body || fn->body->k != X_BLOCK || fn->body->nargs || fn->nargs != e->nargs)
        return NULL;
    *ft = ty_follow(c, callee->t);
    if ((*ft)->k != TY_FUN || (*ft)->fn.n != e->nargs)
        return NULL;
    for (int i = 0; i < fn->nargs; i++) {
        if (fn->args[i].opt || fn->args[i].v->is_rest || !e->args[i])
            return NULL;
    }
    /* -D no-inline does not reach what has to be inlined */
    if (!(f->flags & FF_EXTERN) && callee->flag2 != CALL_INLINE) {
        for (Define *d = c->defs; d; d = d->next) {
            if (!strcmp(d->name->s, "no-inline"))
                return NULL;
        }
    }
    return fn;
}

/* Empty inline methods discard their parameters, but a receiver or an argument with effects
 * still runs exactly once, in left-to-right order. Keep the caller's expressions and use the
 * instantiated parameter types. Returns e itself when the call has to stay. */
static TExpr *inline_empty_call(Compiler *c, TExpr *e) {
    Type *ft;
    TFunc *fn = find_empty_inline(c, e, &ft);
    if (!fn)
        return e;

    /* index 0 is the receiver, the arguments follow; NULL for what can be dropped */
    TExpr **items = arena_alloc(CA(c), sizeof *items * (size_t)(e->nargs + 2));
    bool effects = false, reads = false;
    for (int i = -1; i < e->nargs; i++) {
        TExpr *arg = i < 0 ? e->a->a : e->args[i];
        bool keep = has_effect(c, arg, NULL);
        items[i + 1] = keep ? arg : NULL;
        effects |= keep;
        if (arg && !keep && !is_literal(arg) && arg->k != X_THIS && arg->k != X_LOCAL &&
            arg->k != X_TYPE)
            reads = true;
    }
    /* An effect can change what another argument reads. Leave those calls intact until we can
     * prove which reads need temporaries. */
    if (effects && reads)
        return e;

    int n = 0;
    for (int i = -1; i < e->nargs; i++) {
        TExpr *arg = items[i + 1];
        if (!arg)
            continue;
        Var *v = new_var(c, i < 0 ? ATOM(c, "_this") : fn->args[i].v->name,
                         i < 0 ? arg->t : ft->fn.a[i].t, e->pos);
        items[n++] = tx_var(c, v, arg, e->pos);
    }
    items[n++] = tx(c, X_NULL, ty_mono(c), e->pos);
    return tx_block(c, items, n, e->t, e->pos);
}

/* Checks argument i of an expanded call (i == nargs: the receiver) after its body has been
 * counted in call->reads. slot is NULL for an argument that was left out. */
static void check_init_arg(Compiler *c, InitCall *call, TExpr **slot, int i) {
    TExpr *arg = slot ? *slot : NULL;
    TExpr *def = i < call->fn->nargs ? call->fn->args[i].def : NULL;
    int reads = call->reads[i];
    if (!reads && arg && !has_effect(c, arg, NULL)) {
        /* Discarded arguments may mention the enclosing method's locals. */
        if ((!call->up || call->up->detached) && !is_literal(arg)) {
            *slot = tx_null(c, arg->pos);
            (*slot)->t = arg->t;
        }
        return;
    }
    bool repeated = reads > 1 && arg && arg->k != X_LOCAL && arg->k != X_NULL &&
                    (!fold_value(c, arg) || !is_pattern_literal(c, arg, true));
    check_init_expr(c, arg, call->up);
    if (!reads)
        return;
    if (!arg || arg->k == X_NULL)
        arg = def;
    else if (def && def->k != X_NULL)
        fail_static_local(c, arg->pos);
    /* A null argument, an effect or multiple reads of a non-literal require a temporary, and the
     * expanded body would read that temporary. */
    if (!arg || arg->k == X_NULL || repeated || has_effect(c, arg, NULL))
        fail_static_local(c, call->pos);
}

/* Looks through a call that is inlined. False when the call stays and is checked like any
 * expression. */
static bool check_init_call(Compiler *c, TExpr *e, InitCall *outer) {
    TExpr *callee = e->a;
    TFunc *fn = inlined_callee(c, callee);
    if (!fn || is_open_call(outer, fn))
        return false;
    Pos p = outer ? outer->pos : e->pos;
    InitCall call = {
        .up = outer,
        .fn = fn,
        .pos = p,
        .reads = arena_alloc(CA(c), sizeof(int) * (size_t)(fn->nargs + 1)),
        .detached = callee->k != X_FIELD && (!outer || outer->detached),
    };
    if (!callee->a)
        call.reads[fn->nargs] = -1;
    hx_enter(c->k, p);
    check_init_expr(c, fn->body, &call);
    hx_leave(c->k);

    if (callee->a)
        check_init_arg(c, &call, &callee->a, fn->nargs);
    for (int i = 0; i < fn->nargs; i++)
        check_init_arg(c, &call, i < e->nargs ? &e->args[i] : NULL, i);
    for (int i = fn->nargs; i < e->nargs; i++)
        check_init_expr(c, e->args[i], outer);
    /* A local inline call cannot fetch its closure from the enclosing method when the static is
     * initialized. Keep declarations inside callees. */
    if (call.detached && callee->k == X_LOCAL) {
        e->a = tx(c, X_FUNC, callee->t, callee->pos);
        e->a->fn = fn;
    }
    return true;
}

/* Counts the read when v is a parameter of one of the calls around it. */
static bool count_param_read(InitCall *call, const Var *v) {
    for (; call; call = call->up) {
        for (int i = 0; i < call->fn->nargs; i++) {
            if (call->fn->args[i].v == v) {
                call->reads[i]++;
                return true;
            }
        }
    }
    return false;
}

/* Fails when e needs a local, `this` or a jump of the enclosing method. */
static void check_init_expr(Compiler *c, TExpr *e, InitCall *call) {
    if (!e)
        return;
    Pos p = call ? call->pos : e->pos;
    if (e->k == X_CALL && check_init_call(c, e, call))
        return;
    if (e->k == X_VAR && e->v->inl) {
        if (!call || call->detached) {
            e->k = X_NOP;
            e->a = NULL;
        }
        return;
    }
    if (e->k == X_LOCAL && count_param_read(call, e->v))
        return;
    if (call && is_write(e) && e->a->k == X_LOCAL)
        fail_static_local(c, e->a->pos);
    /* a compound expression that keeps a part in a temporary of the compiler */
    if (e->k == X_BLOCK && e->nargs == 3 && e->args[2]->k == X_LOCAL &&
        e->args[2]->v->name->s[0] == '`')
        fail_static_local(c, p);
    if (e->k == X_LOCAL || e->k == X_FUNC ||
        (e->k == X_FIELD && e->fld && e->fld->flags & FF_LOCAL_STATIC))
        fail_static_local(c, p);
    if (e->k == X_THIS && call && call->reads[call->fn->nargs] >= 0) {
        call->reads[call->fn->nargs]++;
        return;
    }
    if (e->k == X_THIS || e->k == X_SUPER)
        FAIL(c, "STATIC_INIT", p, "Accessing `this` in static initialization is not allowed");
    if ((!call && e->k == X_RETURN) || e->k == X_BREAK || e->k == X_CONTINUE)
        FAIL(c, "STATIC_INIT", p,
             "This kind of control flow in static initialization is not allowed");
    int n = child_count(e);
    for (int i = 0; i < n; i++)
        check_init_expr(c, iter_children(e, i), call);
}

void check_static_init(Compiler *c, TExpr *e) {
    check_init_expr(c, e, NULL);
}

/* The initializer of a variable of type t, converted to it. */
static TExpr *type_var_init(Compiler *c, VarDecl *v, Type *t, Pos p) {
    bool loop = c->fn->in_loop;
    if (v->is_static)
        c->fn->in_loop = false;
    TExpr *init = type_expr(c, v->init, WTYPE(t));
    if (init->k == X_SUPER)
        FAIL(c, "INVALID_VALUE", init->pos, "Cannot use super as value");
    init = coerce(c, init, t, p);
    c->fn->in_loop = loop;
    if (is_void(c, t))
        FAIL(c, "INVALID_VALUE", v->pos, "Variables of type Void are not allowed");
    return init;
}

typedef struct VarStatement {
    Expr *e;
    VarDecl *v;
    TExpr *out;
} VarStatement;

static void type_var(Compiler *c, void *ud) {
    VarStatement *s = ud;
    Expr *e = s->e;
    VarDecl *v = s->v;
    check_var_name(c, v->name, v->pos, "Variable");
    Type *t = v->type ? load_ctype(c, c->sc, v->type) : ty_mono(c);
    if (!v->type)
        VPUSH(CA(c), &c->open_monos, ((OpenMono){t, e->pos}));
    if (v->type && !v->init && is_void(c, t))
        FAIL(c, "INVALID_VALUE", v->pos, "Variables of type Void are not allowed");
    TExpr *init = v->init ? type_var_init(c, v, t, e->pos) : NULL;

    /* Haxe 4.3.7 specializes @:generic methods before promoting local statics. Their copies
     * are ordinary locals, so the initializer must stay in the body where new T(...) can
     * acquire its constructor. */
    bool was_static = false;
    if (v->is_static && !(c->sc->field && (c->sc->field->flags & FF_GENERIC))) {
        if (!c->sc->cls || !TEMPLATE(c->sc->cls)) {
            s->out = declare_static_local(c, v, t, init, e->pos);
            return;
        }
        /* A generic class still checks the initializer in the template. Its specialized
         * bodies have no shared static field. */
        was_static = init != NULL;
    }
    Var *l = add_local(c, v->name, t, v->pos);
    l->was_static = was_static;
    l->meta = v->meta;
    l->is_final = v->is_final;
    l->declared = init != NULL;
    s->out = tx_var(c, l, init, e->pos);
    if (ty_follow(c, t)->k == TY_MONO)
        VPUSH(CA(c), &c->open_vars, l);
}

/* "var a = 1, b;" is one declaration, or a block of them that type_block() spreads out. A variable
 * with an error is Dynamic, so that its uses are no errors as well. */
static TExpr *type_vars(Compiler *c, Expr *e) {
    int n = e->vars.n;
    TExpr **out = arena_alloc(CA(c), sizeof *out * (size_t)n);
    for (int i = 0; i < n; i++) {
        VarStatement s = {.e = e, .v = &e->vars.v[i]};
        if (recover(c, type_var, &s)) {
            out[i] = s.out;
            continue;
        }
        Var *l = add_local(c, s.v->name, c->t_dyn, s.v->pos);
        l->declared = true;
        out[i] = tx_var(c, l, NULL, e->pos);
    }
    if (n == 1)
        return out[0];
    TExpr *split = tx_block(c, out, n, c->t_void, e->pos);
    split->flag = 1;
    return split;
}

/* ---- functions ---- */

/* Whether e is written as a constant. Says nothing about whether fold_const() can compute it. */
bool is_const_expr(TExpr *e) {
    switch (e->k) {
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
    case X_NULL:
        return true;
    case X_CAST:
    case X_PAREN:
        return is_const_expr(e->a);
    case X_FIELD:
        return e->flag == FA_ENUM || (e->fld && e->fld->flags & FF_ENUM_VALUE);
    case X_UNOP:
        return e->op != OP_INCR && e->op != OP_DECR && is_const_expr(e->a);
    case X_BINOP:
        return !(e->op & OP_ASSIGN_OP) && e->op != OP_ASSIGN && is_const_expr(e->a) &&
               is_const_expr(e->b);
    default:
        return false;
    }
}

/* Whether null is an operand of a calculation in e. */
static bool uses_null(TExpr *e) {
    while (e->k == X_CAST || e->k == X_PAREN)
        e = e->a;
    if (e->k != X_BINOP && e->k != X_UNOP)
        return false;
    for (int i = 0; i < 2; i++) {
        TExpr *operand = i ? e->b : e->a;
        while (operand && (operand->k == X_CAST || operand->k == X_PAREN))
            operand = operand->a;
        if (operand && (operand->k == X_NULL || uses_null(operand)))
            return true;
    }
    return false;
}

static TExpr *fold_default(Compiler *c, TExpr *e);

/* The value of a parameter of type t that a call leaves out, NULL when it cannot be left out. */
static TExpr *default_value(Compiler *c, FunArg *a, Type *t) {
    if (!a->value)
        return a->opt ? tx_null(c, a->pos) : NULL;
    Local *save = c->locals;
    bool in = c->in_default;
    const int nerrors = c->k->errors.n;
    c->in_default = true;
    TExpr *e = type_expr(c, a->value, WTYPE(t));
    e = coerce(c, e, t, a->value->pos);
    c->in_default = in;
    c->locals = save;
    if (c->k->errors.n > nerrors) /* there is no value to look at */
        return tx_null(c, a->pos);

    TExpr *constant;
    if (is_const_expr(e)) {
        /* kept as written; what folds to a value that is no literal for Haxe is refused */
        TExpr *folded = e->k == X_FIELD ? e : fold_const(c, e);
        bool refused = folded && is_literal(folded) && !is_pattern_literal(c, e, true);
        constant = refused ? NULL : e;
    } else {
        constant = fold_default(c, e);
        if (constant && !is_literal(constant) && constant->k != X_THIS &&
            !(constant->k == X_FIELD && is_const_expr(constant)))
            constant = NULL;
    }
    if (!constant || uses_null(e))
        FAIL(c, "INVALID_VALUE", a->value->pos, "Default argument value should be constant");
    return constant;
}

/* A function whose signature is known and whose body is about to be typed. */
typedef struct FnSpec {
    Func *f;
    TArg *args; /* argument types */
    Type *ret;
    Expr *body;
    bool is_static;
    bool is_ctor;
    bool is_impl; /* instance function of an abstract, `this` is a variable */
    Atom *name;
    bool loop_around; /* see FnCtx.loop_around */
} FnSpec;

/* Calls inside of local functions do not count. */
static bool has_super_call(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_CALL && e->a->k == X_SUPER)
        return true;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (has_super_call(iter_children(e, i)))
            return true;
    }
    return false;
}

static bool is_rest_type(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    return t->k == TY_INST && same_type_path(t->i.d, "haxe.Rest");
}

static void check_missing_return(Compiler *c, void *ud) {
    TFunc *fn = ud;
    missing_return(c, fn->body, fn->ret);
}

/* Types the parameters and the body of a function in a context of its own. self is the receiver
 * of an abstract's function, passed as the first argument, or NULL. */
static TFunc *type_body(Compiler *c, FnSpec *s, Pos p, Var *self) {
    TFunc *tf = ANEW(CA(c), TFunc);
    FnCtx *outer = c->fn;
    Local *save = c->locals;
    FnCtx fc = {
        .up = outer,
        .ret = s->ret,
        .is_static = s->is_static,
        .is_ctor = s->is_ctor,
        .is_impl = s->is_impl,
        .loop_around = s->loop_around,
        .depth = outer ? outer->depth + 1 : 1,
        .fn = tf,
    };
    const int n = s->f->args.n, off = self ? 1 : 0;
    tf->depth = fc.depth;
    tf->ret = s->ret;
    tf->name = s->name;
    tf->nargs = n + off;
    tf->args = arena_alloc(CA(c), sizeof *tf->args * (size_t)(n + 2));
    TFunArg *params = tf->args + off; /* those that are written */
    if (self) {
        self->fdepth = fc.depth;
        self->is_arg = self->declared = true;
        tf->args[0].v = self;
    }

    /* Defaults come first: they belong to the new function but cannot see its parameters. */
    for (int i = 0; i < n; i++) {
        FunArg *a = &s->f->args.v[i];
        check_var_name(c, a->name, a->pos, "Argument");
        params[i].opt = s->args[i].opt;
        c->fn = &fc;
        params[i].def = default_value(c, a, s->args[i].t);
        c->fn = outer;
    }
    c->fn = &fc;
    for (int i = 0; i < n; i++) {
        FunArg *a = &s->f->args.v[i];
        Var *v = add_arg(c, a->name, s->args[i].t, a->pos);
        v->is_arg = v->declared = true;
        v->meta = a->meta;
        v->is_rest = is_rest_type(c, v->type);
        params[i].v = v;
    }

    tf->body = s->body->k == E_BLOCK ? type_expr(c, s->body, WNONE) : type_apart(c, s->body, WNONE);
    Type *ret = ty_follow(c, s->ret);
    if (ret->k == TY_MONO && !fc.saw_return)
        unify_or_fail(c, ret, c->t_void, p);
    else if (!is_void(c, ret))
        recover(c, check_missing_return, tf);
    c->fn = outer;
    c->locals = save;
    return tf;
}

/* The declared type of a parameter. "?x" and "x = null" make it nullable. */
static Type *arg_type(Compiler *c, Scope *sc, FunArg *a) {
    Type *t = a->type ? load_ctype(c, sc, a->type) : ty_mono(c);
    if (a->opt || (a->value && a->value->k == E_IDENT && !strcmp(a->value->name->s, "null")))
        t = ty_null(c, t);
    return t;
}

/* A type that was written wins over the expected one. */
static void infer_arg(Compiler *c, Type *mine, Type *want, Pos p) {
    if (ty_follow(c, mine)->k == TY_MONO)
        unify_or_fail(c, want, mine, p);
}

/* Reads "ignoredByInference" or "ignoredByInference = true/false"; the last one decides. */
static bool is_ignored_by_inference(Field *f) {
    bool ignored = false;
    for (Meta *m = f->meta; m; m = m->next) {
        if (strcmp(m->name->s, ":from"))
            continue;
        for (int i = 0; i < m->params.n; i++) {
            Expr *key = m->params.v[i], *value = NULL;
            if (key->k == E_BINOP && key->op == OP_ASSIGN) {
                value = key->b;
                key = key->a;
            }
            if (key->k != E_IDENT || strcmp(key->name->s, "ignoredByInference"))
                continue;
            if (!value || (value->k == E_IDENT && !strcmp(value->name->s, "true")))
                ignored = true;
            else if (value->k == E_IDENT && !strcmp(value->name->s, "false"))
                ignored = false;
        }
    }
    return ignored;
}

/* What a value converted to the abstract t by one of its "from" declarations looks like, NULL
 * when the candidate does not apply. An eligible conversion must return this exact abstract
 * instance. Its input is resolved without binding unknowns in the expected type just by looking:
 * the trail is always undone. */
Type *abstract_from_hint(Compiler *c, Type *t, AbsCast candidate) {
    Field *f = candidate.f;
    if (!f)
        return ty_apply(c, &t->i.d->params, t->i.p, candidate.t);
    /* @:from(ignoredByInference) permits a cast but does not guide inference. */
    if (f->meth == M_MACRO || (c->sc && f == c->sc->field) || is_ignored_by_inference(f))
        return NULL;
    Type *ft = ty_follow(c, inst_params(c, &f->params, field_type(c, f), NULL));
    if (ft->k != TY_FUN || ft->fn.n != 1)
        return NULL;
    int mark = trail_mark(c);
    Type *input = NULL;
    if (ty_eq(c, ft->fn.ret, t, EQ_STRICT))
        input = ty_snapshot(c, ft->fn.a[0].t);
    trail_undo(c, mark);
    return input;
}

enum { MAX_HINTS = 60 };

/* Appends the types an abstract accepts, in the order of their declaration. out has room for
 * MAX_HINTS. */
static void add_from_hints(Compiler *c, Type *t, Type **out, int *n) {
    Decl *d = t->i.d;
    ensure(c, d, PH_FIELDS);
    for (int i = 0; i < d->from.n && *n < MAX_HINTS; i++) {
        Type *input = abstract_from_hint(c, t, d->from.v[i]);
        if (input)
            out[(*n)++] = input;
    }
}

/* An abstract that is defined by a type of the program or library, not by the language. */
static bool is_defined_abstract(const Type *t) {
    return t->k == TY_INST && t->i.d->k == D_ABSTRACT && !(t->i.d->flags & DF_CORE);
}

/* A part of one of several hints: it cannot settle anything, so what is unknown inside becomes
 * Dynamic. NULL for a part that is unknown as a whole. */
static Type *hint_part(Compiler *c, Type *t) {
    return ty_resolve(t)->k == TY_MONO ? NULL : ty_without_monos(c, t);
}

static Type *common_part(Compiler *c, Type *common, Type *t) {
    t = hint_part(c, t);
    return common && t && ty_eq(c, common, t, EQ_STRICT) ? common : NULL;
}

/* The function type with n parameters on which all hints agree. A part they disagree about, or
 * that is still unknown, is NULL. Abstracts among the hints add their own hints to the end of
 * the list. */
static Type *common_function_hint(Compiler *c, Type **hints, int nhints, int n) {
    Type *common = NULL;
    for (int i = 0; i < nhints; i++) {
        Type *hint = ty_follow(c, hints[i]);
        if (is_defined_abstract(hint))
            add_from_hints(c, hint, hints, &nhints);
        if (hint->k != TY_FUN || hint->fn.n != n)
            continue;
        TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(n + 1));
        for (int j = 0; j < n; j++) {
            args[j] = hint->fn.a[j];
            args[j].t = common ? common_part(c, common->fn.a[j].t, args[j].t)
                               : hint_part(c, args[j].t);
        }
        Type *ret = common ? common_part(c, common->fn.ret, hint->fn.ret)
                           : hint_part(c, hint->fn.ret);
        common = ty_new(c, TY_FUN);
        common->fn.a = args;
        common->fn.n = n;
        common->fn.ret = ret;
    }
    return common;
}

/* Gives the parameters and result of a local function that were written without a type those of the
 * function expected in its place. arrow: a Void result is taken over as well. */
static void infer_from(Compiler *c, Type *want, TArg *args, int n, Type *ret, bool arrow, Pos p,
                       int depth) {
    Type *t = ty_follow(c, want);
    if (depth > 8)
        return;
    if (t->k == TY_FUN && t->fn.n == n) {
        for (int i = 0; i < n; i++)
            infer_arg(c, args[i].t, t->fn.a[i].t, p);
        Type *want_ret = ty_follow(c, t->fn.ret);
        if (!(is_void(c, want_ret) && !arrow) && ty_follow(c, ret)->k == TY_MONO)
            unify_or_fail(c, ret, t->fn.ret, p);
        return;
    }
    if (!is_defined_abstract(t))
        return;

    Type *hints[MAX_HINTS];
    int nhints = 0;
    add_from_hints(c, t, hints, &nhints);
    if (nhints == 1) {
        infer_from(c, hints[0], args, n, ret, arrow, p, depth + 1);
        return;
    }
    Type *common = common_function_hint(c, hints, nhints, n);
    if (!common)
        return;
    for (int i = 0; i < n; i++) {
        Type *hint = common->fn.a[i].t;
        if (hint)
            infer_arg(c, args[i].t, hint, p);
    }
    Type *hint = common->fn.ret;
    if (hint && (arrow || !is_void(c, hint)) &&
        ty_follow(c, ret)->k == TY_MONO)
        unify_or_fail(c, ret, hint, p);
}

static bool uses_var(TExpr *e, Var *v) {
    if (!e)
        return false;
    if (e->k == X_LOCAL && e->v == v)
        return true;
    if (e->k == X_FUNC)
        return uses_var(e->fn->body, v);
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (uses_var(iter_children(e, i), v))
            return true;
    }
    return false;
}

/* The type parameters of "function name<T>(...)", put into a scope of their own that becomes
 * c->sc. */
static TParams *open_local_type_params(Compiler *c, Expr *e, WithType w) {
    Func *f = e->fn;
    if (e->flag != FK_NAMED)
        FAIL(c, "INVALID_DECLARATION", e->pos,
             "Type parameters not supported in unnamed local functions");
    if (w.k != W_NOVALUE)
        FAIL(c, "INVALID_DECLARATION", e->pos,
             "Type parameters are not supported for rvalue functions");
    for (int i = 0; i < f->params.n; i++) {
        if (f->params.v[i].def)
            FAIL(c, "INVALID_DECLARATION", f->params.v[i].def->pos,
                 "Default type parameters are only supported on types");
    }
    TParams *params = ANEW(CA(c), TParams);
    load_type_params(c, c->sc, &f->params, params, e->name->s, e->pos);
    for (int i = 0; i < params->n; i++)
        ensure(c, params->v[i].d, PH_HEADER);
    Scope *inner = ANEW(CA(c), Scope);
    *inner = *c->sc;
    inner->tps = tp_push(c, params, c->sc->tps);
    c->sc = inner;
    return params;
}

static TArg *load_local_args(Compiler *c, Func *f) {
    int n = f->args.n;
    TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        FunArg *a = &f->args.v[i];
        args[i].name = a->name;
        args[i].opt = a->opt || a->value;
        args[i].t = arg_type(c, c->sc, a);
        if (!is_rest_type(c, args[i].t))
            continue;
        if (a->opt)
            FAIL(c, "INVALID_DECLARATION", a->pos, "Rest argument cannot be optional");
        if (a->value)
            FAIL(c, "INVALID_DECLARATION", a->value->pos,
                 "Rest argument cannot have default value");
        if (i != n - 1)
            FAIL(c, "INVALID_DECLARATION", a->pos,
                 "Rest should only be used for the last function argument");
    }
    return args;
}

/* A named function is a variable that its own body can see: it is declared before the body is
 * typed. As a value it becomes a block that declares it and gives the variable. */
static TExpr *type_local_function(Compiler *c, Expr *e, WithType w) {
    Func *f = e->fn;
    Pos p = e->pos;
    bool named = e->flag == FK_NAMED;
    bool is_inline = e->flag2;
    if (named && e->name->s[0] == '$')
        check_var_name(c, e->name, e->npos, "Function");
    if (named)
        check_var_name(c, e->name, e->npos, "Variable");

    Scope *outer = c->sc;
    TParams *type_params = f->params.n ? open_local_type_params(c, e, w) : NULL;
    TArg *args = load_local_args(c, f);
    int n = f->args.n;
    Type *ret = f->ret ? load_ctype(c, c->sc, f->ret) : ty_mono(c);
    if (w.k == W_TYPE)
        infer_from(c, w.t, args, n, ret, e->flag == FK_ARROW, p, 0);
    else if (w.k == W_NOVALUE && !named && !c->fn_value_ok)
        FAIL(c, "INVALID_DECLARATION", p, "Unnamed lvalue functions are not supported");
    Type *ft = ty_fun(c, args, n, ret);
    Var *v = NULL;
    if (named) {
        v = add_local(c, e->name, ft, e->npos);
        v->tps = type_params;
        v->declared = true;
    }

    FnSpec spec = {
        .f = f,
        .args = args,
        .ret = ret,
        .body = f->body,
        .is_static = c->fn ? c->fn->is_static : true,
        .name = e->name,
        .loop_around = named && is_inline && c->fn && (c->fn->in_loop || c->fn->loop_around),
    };
    int opened = c->open_monos.n, lits = c->literals.n;
    TFunc *tf = type_body(c, &spec, p, NULL);
    close_literals(c, lits);
    close_open_monos(c, opened);
    c->sc = outer;
    TExpr *function = tx(c, X_FUNC, ft, p);
    function->fn = tf;
    if (!v)
        return function;

    v->is_fun = true;
    v->is_inline = is_inline;
    if (is_inline)
        v->inl = tf;
    if (uses_var(tf->body, v)) {
        if (is_inline)
            FAIL(c, "INLINE", e->pos, "Inline function cannot be recursive");
        v->mutated = true; /* reached through its own cell */
        v->self_rec = true;
    }
    TExpr *decl = tx_var(c, v, function, p);
    if (w.k == W_NOVALUE)
        return decl;
    TExpr **block = arena_alloc(CA(c), sizeof *block * 2);
    block[0] = decl;
    block[1] = tx_local(c, v, p);
    return tx_block(c, block, 2, v->type, p);
}

/* ---- arrays and maps ---- */

/* T when t is a structure with iterator():{next():T}, written out or as Iterable<T>; NULL
 * otherwise. */
static Type *iterable_param(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    if (t->k != TY_ANON || t->an->status > AS_CONST || t->an->f.n != 1)
        return NULL;
    Field *iterator = anon_field(t->an, ATOM(c, "iterator"));
    if (!iterator)
        return NULL;
    Type *ft = ty_follow(c, field_type(c, iterator));
    if (ft->k != TY_FUN)
        return NULL;
    Type *it = ty_follow(c, ft->fn.ret);
    if (it->k != TY_ANON)
        return NULL;
    Field *next = anon_field(it->an, ATOM(c, "next"));
    if (!next)
        return NULL;
    Type *nt = ty_follow(c, field_type(c, next));
    return nt->k == TY_FUN ? nt->fn.ret : NULL;
}

/* The type expected of each element of an array written in a place of type t, NULL when nothing
 * is known. *dyn is set when elements without a common type are fine there. */
static Type *element_hint(Compiler *c, Type *t, bool *dyn, int depth) {
    t = ty_follow(c, t);
    if (t->k == TY_DYN && !t->dyn) {
        *dyn = true;
        return c->t_dyn;
    }
    if (t->k == TY_ANON)
        return iterable_param(c, t);
    if (t->k != TY_INST || depth > 6)
        return NULL;
    if (same_type_path(t->i.d, "Any") && t->i.d->flags & DF_STD) {
        *dyn = true;
        return c->t_dyn;
    }
    if (t->i.d == c->d_array) {
        Type *element = ty_follow(c, t->i.p[0]);
        if (element->k == TY_MONO)
            return NULL;
        if (ty_is_dyn(c, element))
            *dyn = true;
        return t->i.p[0];
    }
    if (!is_defined_abstract(t))
        return NULL;

    /* an abstract helps only when a single one of its conversions does */
    Type *hints[MAX_HINTS], *found = NULL;
    int nhints = 0, hits = 0;
    add_from_hints(c, t, hints, &nhints);
    for (int i = 0; i < nhints; i++) {
        Type *element = element_hint(c, hints[i], dyn, depth + 1);
        if (element) {
            found = element;
            hits++;
        }
    }
    return hits == 1 ? found : NULL;
}

static TExpr *type_array_decl(Compiler *c, Expr *e, WithType w) {
    bool dyn = false;
    Type *hint = w.k == W_TYPE ? element_hint(c, w.t, &dyn, 0) : NULL;
    TExpr *r = tx(c, X_ARRAYDECL, NULL, e->pos);
    r->args = arena_alloc(CA(c), sizeof *r->args * (size_t)(e->args.n + 1));
    r->nargs = e->args.n;
    for (int i = 0; i < e->args.n; i++) {
        TExpr *x = type_expr(c, e->args.v[i], hint ? WTYPE(hint) : WVAL);
        r->args[i] = hint ? coerce(c, x, hint, x->pos) : x;
        check_value(c, r->args[i]);
    }
    Type *element = hint;
    if (!element) {
        element = min_type_opt(c, r->args, r->nargs);
        if (!element && (dyn || c->untyped))
            element = c->t_dyn;
        if (!element)
            min_type(c, r->args, r->nargs, e->pos, true); /* reports what does not fit */
        for (int i = 0; i < r->nargs; i++)
            r->args[i] = coerce_min(c, r->args[i], element, r->args[i]->pos);
    }
    r->t = ty_inst1(c, c->d_array, element);
    return r;
}

/* The key and value types when t is Map or one of the classes behind it. */
static bool map_params(Compiler *c, Type *t, Type **key, Type **value) {
    t = ty_follow(c, t);
    if (t->k != TY_INST)
        return false;
    const char *path = t->i.d->path->s;
    if (!strcmp(path, "haxe.ds.Map") || !strcmp(path, "haxe.ds.ObjectMap") ||
        !strcmp(path, "haxe.ds.EnumValueMap")) {
        *key = t->i.p[0];
        *value = t->i.p[1];
        return true;
    }
    if (!strcmp(path, "haxe.ds.IntMap")) {
        *key = c->t_int;
        *value = t->i.p[0];
        return true;
    }
    if (!strcmp(path, "haxe.ds.StringMap")) {
        *key = c->t_string;
        *value = t->i.p[0];
        return true;
    }
    return false;
}

/* Both the same literal. Other expressions are never the same. */
bool same_const(TExpr *a, TExpr *b) {
    if (a->k != b->k)
        return false;
    switch (a->k) {
    case X_INT:
    case X_BOOL:
        return a->i == b->i;
    case X_STRING:
        return a->s == b->s;
    case X_FLOAT:
        return a->f == b->f;
    case X_NULL:
        return true;
    default:
        return false;
    }
}

static bool is_literal_key(const Expr *e) {
    while (e->k == E_UNOP)
        e = e->a;
    if (e->k == E_IDENT)
        return !strcmp(e->name->s, "null") || !strcmp(e->name->s, "true") ||
               !strcmp(e->name->s, "false");
    return e->k == E_INT || e->k == E_FLOAT || e->k == E_STRING;
}

/* The smallest common type. The last entry is the one the others are measured against. */
static Type *min_type_from_last(Compiler *c, TExpr **v, int n, Pos p) {
    TExpr **back = arena_alloc(CA(c), sizeof *back * (size_t)(n + 1));
    for (int i = 0; i < n; i++)
        back[i] = v[n - 1 - i];
    return min_type(c, back, n, p, false);
}

/* [k => v, ...] becomes {var map = new Map(); map.set(k, v); ... map}. Without an expected map
 * type the entries are typed first and converted to their common types afterwards. */
TExpr *type_map_decl(Compiler *c, Expr *e, WithType w) {
    int n = e->args.n;
    Type *tk = NULL, *tv = NULL;
    bool expected = w.k == W_TYPE && map_params(c, w.t, &tk, &tv);
    TExpr **keys = arena_alloc(CA(c), sizeof *keys * (size_t)n);
    TExpr **values = arena_alloc(CA(c), sizeof *values * (size_t)n);
    for (int i = 0; i < n; i++) {
        Expr *entry = e->args.v[i];
        /* fails with the reason why "inline" cannot stand here */
        if (entry->k == E_META && entry->meta && !strcmp(entry->meta->name->s, ":inline"))
            type_expr(c, entry, WVAL);
        if (entry->k != E_BINOP || entry->op != OP_ARROW)
            FAIL(c, "PARSE_UNEXPECTED", entry->pos, "Expected a => b");
        keys[i] = type_expr(c, entry->a, expected ? WTYPE(tk) : WVAL);
        for (int j = 0; j < i; j++) {
            if (is_literal_key(entry->a) && is_literal_key(e->args.v[j]->a) &&
                same_const(keys[j], keys[i]))
                FAIL(c, "DUPLICATE_NAME", keys[i]->pos, "Duplicate key\nPreviously defined here");
        }
        if (expected)
            keys[i] = coerce(c, keys[i], tk, entry->a->pos);
        values[i] = type_expr(c, entry->b, expected ? WTYPE(tv) : WVAL);
        if (expected)
            values[i] = coerce(c, values[i], tv, entry->b->pos);
    }
    if (!expected) {
        tk = min_type_from_last(c, keys, n, e->pos);
        tv = min_type_from_last(c, values, n, e->pos);
    }
    if (is_void(c, tv) || is_void(c, tk))
        FAIL(c, "INVALID_VALUE", e->pos, "Cannot use Void as value");

    Decl *d = std_type(c, "haxe.ds.Map");
    ensure(c, d, PH_FIELDS);
    Type **params = arena_alloc(CA(c), sizeof *params * 2);
    params[0] = tk;
    params[1] = tv;
    Type *map_type = ty_inst(c, d, params);
    TExpr *empty = tx(c, X_NEW, map_type, e->pos);
    empty->owner = d;
    empty->fld = d->ctor;
    /* Only insertions need a temporary. An empty map can initialize a local static directly,
     * just like an explicit constructor call. */
    if (!n)
        return empty;

    Var *map = new_var(c, ATOM(c, "`map"), map_type, e->pos);
    TExpr **block = arena_alloc(CA(c), sizeof *block * (size_t)(n + 2));
    block[0] = tx_filled_var(c, map, empty, e->pos);
    Field *set = decl_member(c, d, ATOM(c, "set"));
    field_type(c, set);
    for (int i = 0; i < n; i++) {
        TExpr **args = arena_alloc(CA(c), sizeof *args * 3);
        args[0] = tx_local(c, map, e->pos);
        args[1] = coerce(c, keys[i], tk, expected ? keys[i]->pos : e->pos);
        args[2] = coerce(c, values[i], tv, expected ? values[i]->pos : e->pos);
        TExpr *put = tx_static(c, set, e->pos);
        put->t = ty_apply(c, &d->params, params, put->t);
        block[i + 1] = tx_call(c, put, args, 3, c->t_void, e->pos);
        block[i + 1]->flag = 1;
    }
    block[n + 1] = tx_local(c, map, e->pos);
    return tx_block(c, block, n + 2, map_type, e->pos);
}

/* Copies the syntax of a comprehension down to the expressions that give an element, and
 * replaces each of those by a call that adds it to target: target.push(e), or target.set(k, v)
 * for "k => v". Sets *map for the latter. */
static Expr *collect_elements(Compiler *c, Expr *e, Expr *target, bool *map) {
    Expr *copy = ANEW(CA(c), Expr);
    *copy = *e;
    switch (e->k) {
    case E_FOR:
    case E_WHILE:
        copy->b = collect_elements(c, e->b, target, map);
        return copy;
    case E_IF:
        copy->b = collect_elements(c, e->b, target, map);
        if (e->c)
            copy->c = collect_elements(c, e->c, target, map);
        return copy;
    case E_PAREN:
        copy->a = collect_elements(c, e->a, target, map);
        return copy;
    case E_BLOCK:
        if (!e->args.n) {
            /* {} is an empty object here */
            copy->k = E_OBJECT;
            e = copy;
            break;
        }
        copy->args.v = arena_alloc(CA(c), sizeof *copy->args.v * (size_t)e->args.n);
        memcpy(copy->args.v, e->args.v, sizeof *copy->args.v * (size_t)e->args.n);
        copy->args.v[e->args.n - 1] = collect_elements(c, e->args.v[e->args.n - 1], target, map);
        return copy;
    default:
        break;
    }

    Expr *call = mk_expr(c->k, E_CALL, e->pos), *method = mk_expr(c->k, E_FIELD, e->pos);
    method->a = target;
    method->npos = e->pos;
    call->a = method;
    if (e->k == E_BINOP && e->op == OP_ARROW) {
        *map = true;
        method->name = ATOM(c, "set");
        VPUSH(CA(c), &call->args, e->a);
        VPUSH(CA(c), &call->args, e->b);
    } else {
        method->name = ATOM(c, "push");
        VPUSH(CA(c), &call->args, e);
    }
    return call;
}

/* [for (x in xs) e] becomes {var arr = []; for (x in xs) arr.push(e); arr}. */
static TExpr *type_comprehension(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    Var *v = new_var(c, ATOM(c, "`arr"), ty_mono(c), p);
    v->declared = true;
    Expr *target = mk_expr(c->k, E_TYPED, p);
    target->flag = 1; /* typed as a local reference each time */
    target->typed = v;
    bool map = false;
    Expr *body = collect_elements(c, e->args.v[0], target, &map);

    Expr *empty;
    if (map) {
        empty = mk_expr(c->k, E_NEW, p);
        empty->path = ANEW(CA(c), TypePath);
        VPUSH(CA(c), &empty->path->pack, ATOM(c, "haxe"));
        VPUSH(CA(c), &empty->path->pack, ATOM(c, "ds"));
        empty->path->name = ATOM(c, "Map");
        empty->path->pos = p;
    } else {
        empty = mk_expr(c->k, E_ARRAYDECL, p);
    }
    TExpr *init = type_expr(c, empty, w);
    unify_or_fail(c, v->type, init->t, p);
    TExpr *loop = type_expr(c, body, WNONE);
    TExpr **block = arena_alloc(CA(c), sizeof *block * 3);
    block[0] = tx_var(c, v, init, p);
    block[1] = loop;
    block[2] = tx_local(c, v, p);
    return tx_block(c, block, 3, v->type, p);
}

/* ---- objects ---- */

static bool is_valid_ident(const char *s) {
    if (!is_ident_char(*s, true))
        return false;
    for (s++; *s; s++) {
        if (!is_ident_char(*s, false))
            return false;
    }
    return true;
}

/* What the place of an object literal says about its fields. */
typedef enum ObjKind {
    OK_PLAIN, /* nothing */
    OK_ANON,  /* a structure: names and types, the names have to match */
    OK_CLASS, /* a class with @:structInit: the parameters of its constructor */
    OK_DYN,   /* Dynamic<T>: every field has the type T */
    OK_FAILED /* several conversions of an abstract apply */
} ObjKind;

/* *out receives the followed type that the answer is about. */
static ObjKind object_hint(Compiler *c, Type *t, Type **out, int depth) {
    t = ty_follow(c, t);
    *out = t;
    if (t->k == TY_ANON)
        return t->an->status > AS_CONST ? OK_PLAIN : OK_ANON;
    if (t->k == TY_DYN && t->dyn)
        return OK_DYN;
    if (t->k != TY_INST || depth > 6)
        return OK_PLAIN;
    if (is_defined_abstract(t)) {
        Type *hints[MAX_HINTS], *found = NULL;
        ObjKind found_kind = OK_PLAIN;
        int nhints = 0, hits = 0;
        add_from_hints(c, t, hints, &nhints);
        for (int i = 0; i < nhints; i++) {
            Type *hint;
            ObjKind kind = object_hint(c, hints[i], &hint, depth + 1);
            if (kind != OK_PLAIN) {
                found = hint;
                found_kind = kind;
                hits++;
            }
        }
        if (!hits)
            return OK_PLAIN;
        *out = found;
        return hits == 1 ? found_kind : OK_FAILED;
    }
    if (t->i.d->k == D_CLASS && meta_has(t->i.d->meta, ":structInit"))
        return OK_CLASS;
    return OK_PLAIN;
}

/* The constructor a class provides or inherits, NULL when there is none. *owner is the instance
 * type that declares it. */
Field *find_ctor(Compiler *c, Type *t, Type **owner) {
    for (int i = 0; i < 100 && t; i++) {
        Decl *d = t->i.d;
        ensure(c, d, PH_FIELDS);
        if (!d->ctor && meta_has(d->meta, ":structInit") && d->k == D_CLASS)
            struct_init_ctor(c, d);
        if (d->ctor) {
            *owner = t;
            return d->ctor;
        }
        t = d->super ? ty_apply(c, &d->params, t->i.p, d->super) : NULL;
    }
    return NULL;
}

/* "this.f = f;", or "if (f != null) this.f = f;" for a field with an initializer of its own. */
static Expr *struct_init_assignment(Compiler *c, Field *f) {
    Expr *target = mk_expr(c->k, E_FIELD, f->npos), *assign = mk_expr(c->k, E_BINOP, f->npos);
    target->a = mk_ident(c->k, "this", f->npos);
    target->name = f->name;
    target->npos = f->npos;
    assign->op = OP_ASSIGN;
    assign->a = target;
    assign->b = mk_ident(c->k, f->name->s, f->npos);
    if (f->write == ACC_CALL || f->write == ACC_NEVER) {
        Expr *marked = mk_expr(c->k, E_META, f->npos);
        marked->meta = ANEW(CA(c), Meta);
        /* any variable can be filled in here */
        marked->meta->name = ATOM(c, f->write == ACC_CALL ? ":bypassAccessor" : "fill in");
        marked->meta->pos = f->npos;
        marked->a = target;
        assign->a = marked;
    }
    if (!f->ast->init)
        return assign;
    Expr *given = mk_expr(c->k, E_IF, f->npos);
    Expr *test = mk_expr(c->k, E_BINOP, f->npos);
    test->op = OP_NEQ;
    test->a = mk_ident(c->k, f->name->s, f->npos);
    test->b = mk_ident(c->k, "null", f->npos);
    given->a = test;
    given->b = assign;
    return given;
}

/* Adds the parameters of the inherited constructor that have no field here, and returns the
 * super call. */
static Expr *struct_init_super(Compiler *c, Decl *d, Func *fn, Field *super_ctor, Type *owner) {
    Expr *call = mk_expr(c->k, E_CALL, d->npos);
    call->a = mk_ident(c->k, "super", d->npos);
    Type *ft = ty_follow(c, field_type_in(c, super_ctor, owner));
    for (int i = 0; ft->k == TY_FUN && i < ft->fn.n; i++) {
        const TArg *param = &ft->fn.a[i];
        CType *type = ANEW(CA(c), CType);
        type->k = CT_TYPED;
        type->pos = d->npos;
        type->typed = param->t;
        FunArg arg = {.name = param->name, .pos = d->npos, .type = type, .opt = param->opt};
        bool own = false;
        for (int k = 0; k < fn->args.n; k++)
            own |= fn->args.v[k].name == arg.name;
        if (!own)
            VPUSH(CA(c), &fn->args, arg);
        VPUSH(CA(c), &call->args, mk_ident(c->k, arg.name->s, d->npos));
    }
    return call;
}

/* @:structInit without a constructor takes every variable by name. The constructor is made as
 * syntax and typed like a written one. */
void struct_init_ctor(Compiler *c, Decl *d) {
    Func *fn = ANEW(CA(c), Func);
    Expr *body = mk_expr(c->k, E_BLOCK, d->npos);
    for (int i = 0; i < d->fields.n; i++) {
        Field *f = d->fields.v[i];
        if (f->kind != F_VAR || !f->ast || !field_is_physical(f))
            continue;
        FunArg arg = {.name = f->name, .pos = f->npos, .type = f->ast->type};
        arg.opt = f->flags & FF_OPTIONAL || f->ast->init;
        VPUSH(CA(c), &fn->args, arg);
        VPUSH(CA(c), &body->args, struct_init_assignment(c, f));
    }
    if (d->super) {
        Type *owner;
        Field *super_ctor = find_ctor(c, d->super, &owner);
        if (super_ctor)
            VPUSH(CA(c), &body->args, struct_init_super(c, d, fn, super_ctor, owner));
    }
    fn->body = body;

    FieldDecl *fd = ANEW(CA(c), FieldDecl);
    fd->name = ATOM(c, "new");
    fd->pos = fd->npos = d->npos;
    fd->kind = FD_FUN;
    fd->fn = fn;
    fd->flags = AC_PRIVATE;
    Field *f = new_field(c, fd->name, NULL, d->npos, F_METHOD);
    f->flags = 0;
    f->ast = fd;
    f->owner = d;
    f->scope = scope_new(c, d->mod, d, f, tp_push(c, &d->params, NULL));
    d->ctor = f;
}

/* The declared type of a field of an object literal, NULL when the place does not name it. */
static Type *object_field_hint(Compiler *c, ObjKind kind, Type *hint, Type *ctor_type, Atom *name,
                               bool *is_final) {
    if (kind == OK_DYN)
        return hint->dyn;
    if (kind == OK_ANON) {
        Field *q = anon_field(hint->an, name);
        if (!q)
            return NULL;
        Type *t = field_type(c, q);
        *is_final = q->flags & FF_FINAL;
        return t;
    }
    Type *t = NULL;
    for (int i = 0; kind == OK_CLASS && i < ctor_type->fn.n; i++) {
        if (ctor_type->fn.a[i].name == name)
            t = ctor_type->fn.a[i].t;
    }
    return t;
}

/* The value of a field converted to its declared type. The literal gets exactly that type and
 * not the one its value happens to have, so that later uses of the object see what was declared. */
static TExpr *coerce_object_field(Compiler *c, TExpr *x, Type *t) {
    bool gains_null = ty_is_null(c, t) && !ty_is_null(c, x->t);
    x = coerce(c, x, t, x->pos);
    if (ty_eq(c, x->t, t, EQ_STRICT) && !gains_null)
        return x;
    if (c->cross && gains_null && !is_never_null(c, x->t) && x->k != X_NULL)
        return x;
    if (x->k == X_FUNC || (c->cross && x->k != X_NULL))
        return cast_expr(c, x, t, x->pos);
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *x;
    copy->t = t;
    return copy;
}

/* Fails when the structure or constructor asks for fields that the literal, of type t, does not
 * have. */
static void require_object_fields(Compiler *c, ObjKind kind, Type *hint, Type *ctor_type, Type *t,
                                  Pos p) {
    VEC(Atom *) missing = {0};
    if (kind == OK_ANON) {
        for (int i = 0; i < hint->an->f.n; i++) {
            Field *f = hint->an->f.v[i];
            if (!(f->flags & FF_OPTIONAL) && !anon_field(t->an, f->name))
                VPUSH(CA(c), &missing, f->name);
        }
    } else {
        for (int i = 0; i < ctor_type->fn.n; i++) {
            const TArg *param = &ctor_type->fn.a[i];
            if (!param->opt && !anon_field(t->an, param->name))
                VPUSH(CA(c), &missing, param->name);
        }
    }
    if (!missing.n)
        return;

    /* names are listed in descending order */
    for (int i = 0; i < missing.n; i++) {
        for (int j = i + 1; j < missing.n; j++) {
            if (strcmp(missing.v[i]->s, missing.v[j]->s) < 0) {
                Atom *swap = missing.v[i];
                missing.v[i] = missing.v[j];
                missing.v[j] = swap;
            }
        }
    }
    Buf b;
    buf_init(&b, c->k->mem);
    for (int i = 0; i < missing.n; i++) {
        if (i)
            buf_puts(&b, ", ");
        buf_puts(&b, missing.v[i]->s);
    }
    char *names = arena_strndup(CA(c), b.s, b.n);
    buf_free(&b);
    FAIL(c, "MISSING_FIELD", p,
         missing.n == 1 ? "Object requires field %s%s" : "Object requires fields: %s%s", names,
         arg_note(c));
}

/* Turns a literal into a call of the @:structInit constructor: evaluate in written order, then
 * pass by position. */
static TExpr *object_to_new(Compiler *c, TExpr *object, Type *t, Field *ctor, Type *ctor_type,
                            Pos p) {
    const int n = object->nargs, nparams = ctor_type->fn.n;
    TExpr **block = arena_alloc(CA(c), sizeof *block * (size_t)(n + 1));
    int nblock = 0;
    TExpr *r = tx(c, X_NEW, t, p);
    r->owner = t->i.d;
    r->fld = ctor;
    r->nargs = nparams;
    r->args = arena_alloc(CA(c), sizeof *r->args * (size_t)(nparams + 1));
    for (int i = 0; i < n; i++) {
        TExpr *decl;
        TExpr *value = temp_var(c, object->args[i], &decl);
        if (decl)
            block[nblock++] = decl;
        for (int j = 0; j < nparams; j++) {
            if (ctor_type->fn.a[j].name == object->names[i])
                r->args[j] = value;
        }
    }
    for (int j = 0; j < nparams; j++) {
        if (!r->args[j])
            r->args[j] = tx_null(c, p);
    }
    if (!nblock)
        return r;
    block[nblock++] = r;
    return tx_block(c, block, nblock, t, p);
}

static TExpr *type_object(Compiler *c, Expr *e, WithType w) {
    Type *hint = NULL;
    ObjKind kind = w.k == W_TYPE ? object_hint(c, w.t, &hint, 0) : OK_PLAIN;
    if (kind == OK_ANON && hint->an->f.n == 0)
        kind = OK_PLAIN;
    Field *ctor = NULL; /* OK_CLASS only, like its type */
    Type *ctor_type = NULL;
    if (kind == OK_CLASS) {
        Type *owner = NULL;
        ctor = find_ctor(c, hint, &owner);
        if (!ctor)
            FAIL(c, "CONSTRUCTOR", e->pos, "%s does not have a constructor", decl_str(hint->i.d));
        ctor_type = ty_follow(c, field_type_in(c, ctor, owner));
    }
    const bool names_known = kind == OK_ANON || kind == OK_CLASS;

    int n = e->fields.n;
    TExpr *r = tx(c, X_OBJECT, NULL, e->pos);
    Type *t = ty_anon(c, AS_CONST);
    VPUSH(CA(c), &c->literals, t->an);
    r->t = t;
    r->nargs = n;
    r->args = arena_alloc(CA(c), sizeof *r->args * (size_t)(n + 1));
    r->names = arena_alloc(CA(c), sizeof *r->names * (size_t)(n + 1));
    int extra = -1; /* a field nobody asked for; the last one is reported first */
    for (int i = 0; i < n; i++) {
        ObjField *f = &e->fields.v[i];
        for (int j = 0; j < i; j++) {
            if (r->names[j] == f->name)
                FAIL(c, "DUPLICATE_FIELD", f->pos, "Duplicate field in object declaration : %s",
                     f->name->s);
        }
        /* a quoted name that is no identifier exists at run time only */
        bool valid = is_valid_ident(f->name->s);
        bool is_final = false;
        Type *want = object_field_hint(c, kind, hint, ctor_type, f->name, &is_final);
        TExpr *x = type_expr(c, f->e, want ? WTYPE(want) : WVAL);
        if (want) {
            x = coerce_object_field(c, x, want);
        } else {
            if (is_void(c, x->t))
                FAIL(c, "INVALID_VALUE", x->pos,
                     "Fields of type Void are not allowed in structures");
            if (valid && names_known)
                extra = i;
        }
        r->names[i] = f->name;
        r->args[i] = x;
        if (valid) {
            Field *q = new_field(c, f->name, x->t, f->pos, F_VAR);
            q->read = q->write = ACC_NORMAL;
            if (is_final)
                q->flags |= FF_FINAL;
            VPUSH(CA(c), &t->an->f, q);
        }
    }

    if (names_known && !c->untyped) {
        require_object_fields(c, kind, hint, ctor_type, t, e->pos);
        if (extra >= 0) {
            c->pr_monos.n = 0;
            FAIL(c, "EXTRA_FIELD", e->fields.v[extra].pos, "%s has extra field %s%s", ty_str(c, t),
                 r->names[extra]->s, arg_note(c));
        }
    }
    return kind == OK_CLASS ? object_to_new(c, r, hint, ctor, ctor_type, e->pos) : r;
}

/* ---- new ---- */

/* Whether "new A()" of an abstract without a constructor builds the type below it. */
static bool forwards_new(Decl *d) {
    if (d->k != D_ABSTRACT || d->ctor || !d->under)
        return false;
    if (meta_has(d->meta, ":forward.new") || meta_has(d->meta, ":forwardNew"))
        return true;
    Meta *m = meta_find(d->meta, ":forward");
    for (int i = 0; m && i < m->params.n; i++) {
        if (m->params.v[i]->name && !strcmp(m->params.v[i]->name->s, "new"))
            return true;
    }
    return false;
}

/* What builds a value of an abstract: its constructor, or a static function of the name one is kept
 * under. NULL when there is neither. */
static Field *find_abstract_ctor(Compiler *c, Decl *d) {
    if (d->ctor || d->k != D_ABSTRACT || d->flags & DF_CORE)
        return d->ctor;
    Field *f = decl_static(c, d, ATOM(c, "_new"));
    return f && f->owner == d && f->kind == F_METHOD && f->meth != M_MACRO ? f : NULL;
}

/* new T() with a type parameter T. Only @:generic functions and classes know the class, and T
 * needs a constraint that says how it is constructed: haxe.Constructible or {function
 * new(...):Void;}. */
static TExpr *type_new_param(Compiler *c, Expr *e, Type *t) {
    Pos p = e->pos;
    Decl *d = t->i.d;
    ensure(c, d, PH_HEADER);
    Decl *from = d;
    for (int g = 0; g < 20 && from->cons.n; g++) { /* S:T inherits what T promises */
        Type *q = ty_follow(c, from->cons.v[0]);
        if (q->k != TY_INST || q->i.d->k != D_PARAM)
            break;
        from = q->i.d;
        ensure(c, from, PH_HEADER);
    }
    for (int i = 0; i < from->cons.n; i++) {
        Type *q = ty_follow(c, from->cons.v[i]);
        bool constructible = q->k == TY_INST && same_type_path(q->i.d, "haxe.Constructible");
        /* the older form: a structure with a constructor */
        Field *made = q->k == TY_ANON ? anon_field(q->an, atom(c->at, "new")) : NULL;
        if (!constructible && !made)
            continue;
        if (!is_generic_param(c, d))
            break;
        Type *ft = ty_follow(c, constructible ? q->i.p[0] : field_type(c, made));
        int n = 0;
        TExpr **args = ft->k == TY_FUN ? call_args(c, &e->args, ft, &n, p, "new") : NULL;
        return new_param(c, t, args, n, p);
    }
    if (!is_generic_param(c, d))
        FAIL(c, "CONSTRUCTOR", p, "Only generic type parameters can be constructed");
    FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", ty_str(c, t));
}

TExpr *type_new(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    Decl *named = resolve_path(c, c->sc, e->path, e->path->pos);
    ExprVec *outer_args = c->new_args;
    c->new_args = &e->args;
    Type *t = load_tpath(c, c->sc, e->path, true);
    c->new_args = outer_args;
    t = ty_follow(c, t);
    /* parameters that are not written are inferred */
    if (e->path->params.n == 0 && named && t->k == TY_INST && t->i.d == named && named->params.n)
        t = inst_params(c, &named->params, named->self, NULL);
    if (t->k == TY_INST && t->i.d->k == D_INTERFACE)
        FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", ty_str(c, t));
    if (t->k != TY_INST || t->i.d->k == D_ENUM)
        FAIL(c, "CONSTRUCTOR", p, "%s cannot be constructed",
             t == c->t_dyn ? "Dynamic<Unknown<0>>" : ty_str(c, t));

    Decl *d = t->i.d;
    if (d->k == D_PARAM)
        return type_new_param(c, e, t);
    if (d->k == D_ABSTRACT) {
        ensure(c, d, d->flags & DF_CORE && d->flags & DF_STD ? PH_HEADER : PH_FIELDS);
        if (forwards_new(d)) {
            Type *under = ty_follow(c, ty_apply(c, &d->params, t->i.p, d->under));
            if (under->k == TY_INST)
                return cast_expr(c, construct(c, under, &e->args, p), t, p);
        }
        if (!find_abstract_ctor(c, d)) {
            if (d->flags & DF_CORE)
                FAIL(c, "CONSTRUCTOR", p, "%s cannot be constructed", ty_str(c, t));
            if (same_type_path(d, "haxe.Constructible"))
                FAIL(c, "CONSTRUCTOR", p, "Cannot construct %s", ty_str(c, t));
            FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", decl_str(d));
        }
    }
    TExpr *r = construct(c, t, &e->args, p);
    if (!e->path->params.n && r->k == X_NEW && d == named && (d->flags & DF_GENERIC))
        generic_constructor(c, r, w.k == W_TYPE ? w.t : NULL);
    return r;
}

/* The first overload of a constructor whose parameters take the arguments. Each one is tried
 * under attempt(), which takes back what a failed one has inferred. Returns the converted
 * arguments and fails with the reasons of all candidates when none fits. */
static TExpr **choose_ctor(Compiler *c, Field *first, Type *owner, bool super_call, ExprVec *args,
                           Pos p, Field **chosen, int *n) {
    Refusals no = {0};
    for (int i = -1; i < first->overloads.n; i++) {
        Field *candidate = i < 0 ? first : first->overloads.v[i];
        Type *ft =
            super_call ? field_type_in(c, candidate, owner) : inst_method(c, candidate, owner);
        CtorTry call = {.args = args, .ft = ft, .p = p};
        if (attempt(c, ctor_try, &call)) {
            *chosen = candidate;
            *n = call.n;
            return call.out;
        }
        note_refusal(c, &no);
    }
    fail_no_overload(c, &no, args, p);
}

/* new of a class or abstract whose type is known. */
TExpr *construct(Compiler *c, Type *t, ExprVec *args, Pos p) {
    Decl *d = t->i.d;
    if (d->k == D_ABSTRACT && !(d->flags & DF_CORE))
        ensure(c, d, PH_FIELDS);
    if (forwards_new(d)) {
        Type *under = ty_follow(c, ty_apply(c, &d->params, t->i.p, d->under));
        if (under->k == TY_INST)
            return cast_expr(c, construct(c, under, args, p), t, p);
    }
    Type *owner = t;
    Field *f = d->k == D_ABSTRACT ? find_abstract_ctor(c, d) : find_ctor(c, t, &owner);
    if (!f)
        FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", decl_str(d));
    if (d->flags & DF_ABSTRACT)
        FAIL(c, "CONSTRUCTOR", p, "%s is abstract and cannot be constructed", decl_str(d));
    if (owner->i.d == d && !can_access(c, owner->i.d, f, t) &&
        !(c->sc->cls && ty_super(c, c->sc->cls->self, d)))
        FAIL(c, "PRIVATE_ACCESS", p, "Cannot access private constructor of %s", decl_str(d));
    if (f->flags & FF_EXTERN && d->flags & DF_EXTERN && f->meth == M_INLINE && !f->ast->fn->body)
        FAIL(c, "INLINE", p, "Extern constructor could not be inlined");

    int n = 0;
    TExpr **typed_args;
    Field *used = f;
    if (f->overloads.n) {
        typed_args = choose_ctor(c, f, owner, false, args, p, &used, &n);
    } else {
        Type *ft = ty_follow(c, inst_method(c, f, f->flags & FF_STATIC ? NULL : owner));
        typed_args = call_args(c, args, ft, &n, p, "new");
    }
    /* the constructor of an abstract is a function that returns the value */
    if (d->k == D_ABSTRACT && !(d->flags & DF_MULTITYPE))
        return tx_call(c, tx_static(c, used, p), typed_args, n, t, p);
    TExpr *r = tx(c, X_NEW, t, p);
    if (used->meth == M_INLINE && c->sc && c->sc->field)
        c->sc->field->flags |= FF_INLINE_NEW;
    r->owner = d;
    r->fld = used;
    r->args = typed_args;
    r->nargs = n;
    return r;
}

/* One overload under attempt(); ud is a CtorTry. */
void ctor_try(Compiler *c, void *ud) {
    CtorTry *call = ud;
    call->out = call_args(c, call->args, call->ft, &call->n, call->p, "new");
}

/* C.new used as a value: a function that builds an instance. */
TExpr *ctor_closure(Compiler *c, Decl *d, Pos p) {
    ensure(c, d, PH_FIELDS);
    Type *t = inst_params(c, &d->params, d->self, NULL), *owner = t;
    if (d->flags & DF_ABSTRACT)
        FAIL(c, "CONSTRUCTOR", p, "%s is abstract and cannot be constructed", decl_str(d));
    if (forwards_new(d) && ty_follow(c, d->under)->k == TY_INST) {
        TExpr *under = ctor_closure(c, ty_follow(c, d->under)->i.d, p);
        Type *ut = ty_follow(c, under->t);
        return cast_expr(c, under, ty_fun(c, ut->fn.a, ut->fn.n, t), p);
    }
    Field *f = d->k == D_ABSTRACT ? find_abstract_ctor(c, d) : find_ctor(c, t, &owner);
    /* one that struct_init_ctor() made, at the name of the class, does not count */
    if (!f || (d->ctor == f && meta_has(d->meta, ":structInit") && f->ast->pos.lo == d->npos.lo))
        FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", decl_str(d));
    if (owner->i.d == d && !can_access(c, owner->i.d, f, t))
        FAIL(c, "PRIVATE_ACCESS", p, "Cannot access private constructor of %s", decl_str(d));

    Type *ft = ty_follow(c, inst_method(c, f, f->flags & FF_STATIC ? NULL : owner));
    int n = ft->fn.n;
    TFunc *fn = ANEW(CA(c), TFunc);
    fn->depth = (c->fn ? c->fn->depth : 0) + 1;
    fn->ret = t;
    fn->nargs = n;
    fn->args = arena_alloc(CA(c), sizeof *fn->args * (size_t)(n + 1));
    memset(fn->args, 0, sizeof *fn->args * (size_t)(n + 1));
    TExpr **passed = arena_alloc(CA(c), sizeof *passed * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        const TArg *param = &ft->fn.a[i];
        Var *v = new_var(c, param->name ? param->name : ATOM(c, "a"), param->t, p);
        v->fdepth = fn->depth;
        v->is_arg = v->declared = true;
        fn->args[i].v = v;
        fn->args[i].opt = param->opt;
        passed[i] = tx(c, X_LOCAL, v->type, p);
        passed[i]->v = v;
    }
    TExpr *made;
    if (d->k == D_ABSTRACT && !(d->flags & DF_MULTITYPE)) {
        made = tx_call(c, tx_static(c, f, p), passed, n, t, p);
    } else {
        made = tx(c, X_NEW, t, p);
        made->owner = d;
        made->fld = f;
        made->args = passed;
        made->nargs = n;
    }
    fn->body = tx(c, X_RETURN, c->t_dyn, p);
    fn->body->a = made;

    /* nothing may be left out of such a call; null still means the default */
    TArg *params = arena_alloc(CA(c), sizeof *params * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        params[i] = ft->fn.a[i];
        if (!is_rest_type(c, params[i].t))
            params[i].opt = false;
    }
    TExpr *closure = tx(c, X_FUNC, ty_fun(c, params, n, t), p);
    closure->fn = fn;
    return closure;
}

/* ---- calls ---- */

/* `this` is needed by the function being typed and so by all functions around it. */
static void mark_uses_this(Compiler *c) {
    for (FnCtx *f = c->fn; f; f = f->up) {
        if (f->fn)
            f->fn->uses_this = true;
    }
}

/* What f.bind() calls later. A receiver or function value is evaluated now and kept in a
 * variable, whose declaration is stored in *decl; otherwise *decl is NULL. */
static TExpr *keep_callee(Compiler *c, TExpr *e, TExpr **decl, Pos p) {
    *decl = NULL;
    bool is_method = e->k == X_FIELD && e->fld && e->fld->kind == F_METHOD;
    if (is_method && e->a && e->fld->meth != M_DYNAMIC) {
        TExpr *callee = ANEW(CA(c), TExpr);
        *callee = *e;
        callee->a = fixed_var(c, e->a, decl);
        return callee;
    }
    bool is_static_method = is_method && !e->a;
    if (is_static_method || e->k == X_FUNC || (e->k == X_LOCAL && e->v->is_fun))
        return e;
    Var *v = new_var(c, ATOM(c, "`bind"), e->t, p);
    *decl = tx_var(c, v, e, p);
    return tx_local(c, v, p);
}

/* The closure made for f.bind() reads the callee of the function around it. */
static void capture_callee(Compiler *c, TExpr *callee, TFunc *fn) {
    if (callee->k == X_LOCAL)
        callee->v->captured = true;
    if (callee->k != X_FIELD || !callee->a)
        return;
    if (callee->a->k == X_LOCAL)
        callee->a->v->captured = true;
    if (callee->a->k == X_THIS) {
        mark_uses_this(c);
        fn->uses_this = true;
    }
}

/* f.bind(x, _, y): evaluates the given arguments now and returns a function of those that are
 * missing or written as "_". Optional parameters at the end that are not given are dropped. */
TExpr *type_bind(Compiler *c, TExpr *e, Type *ft, ExprVec *args, Pos p) {
    int n = ft->fn.n;
    if (args->n > n)
        FAIL(c, "CALL_ARITY", p, "Too many callback arguments");
    VEC(TExpr *) block = {0}; /* declarations of what is evaluated now, the closure at the end */
    TExpr *decl;
    TExpr *callee = keep_callee(c, e, &decl, p);
    if (decl)
        VPUSH(CA(c), &block, decl);

    TFunc *fn = ANEW(CA(c), TFunc);
    fn->depth = c->fn->depth + 1;
    fn->ret = ft->fn.ret;
    fn->args = arena_alloc(CA(c), sizeof *fn->args * (size_t)(n + 1));
    TArg *params = arena_alloc(CA(c), sizeof *params * (size_t)(n + 1)); /* parallel to fn->args */
    TExpr **passed = arena_alloc(CA(c), sizeof *passed * (size_t)(n + 1));
    int npassed = 0;
    for (int i = 0; i < n; i++) {
        TArg *a = &ft->fn.a[i];
        bool rest = is_rest_type(c, a->t); /* stays a rest parameter */
        Expr *given = i < args->n ? args->v[i] : NULL;
        bool hole = given && given->k == E_IDENT && !strcmp(given->name->s, "_");
        if (!given && a->opt && !rest) {
            passed[npassed++] = pos_infos_type(c, a->t) ? pos_infos(c, p) : tx_null(c, p);
            continue;
        }
        Var *v;
        Pos at = p;
        if (!given || hole) {
            bool has_name = a->name && a->name->len;
            Atom *name = has_name ? a->name : ATOM(c, hx_sprintf(c->k, "a%d", i + 1));
            v = new_var(c, name, a->opt && !rest ? ty_null(c, a->t) : a->t, p);
            v->fdepth = fn->depth;
            v->is_arg = v->declared = true;
            fn->args[fn->nargs].v = v;
            fn->args[fn->nargs].opt = a->opt;
            params[fn->nargs] = (TArg){.name = v->name, .opt = a->opt, .t = v->type};
            fn->nargs++;
        } else {
            at = given->pos;
            TExpr *value = coerce(c, type_expr(c, given, WTYPE(a->t)), a->t, at);
            v = new_var(c, ATOM(c, "`arg"), a->t, at);
            v->captured = true;
            decl = tx_var(c, v, value, at);
            VPUSH(CA(c), &block, decl);
        }
        TExpr *read = tx(c, X_LOCAL, v->type, at);
        read->v = v;
        passed[npassed++] = read;
    }
    capture_callee(c, callee, fn);

    TExpr *call = tx_call(c, callee, passed, npassed, ft->fn.ret, p);
    fn->body = call;
    if (!is_void(c, ft->fn.ret)) {
        fn->body = tx(c, X_RETURN, c->t_dyn, p);
        fn->body->a = call;
    }
    TExpr *closure = tx(c, X_FUNC, ty_fun(c, params, fn->nargs, ft->fn.ret), p);
    closure->fn = fn;
    if (!block.n)
        return closure;
    VPUSH(CA(c), &block, closure);
    return tx_block(c, block.v, block.n, closure->t, p);
}

/* @:toString e: the conversion happens at the call, see type_meta(). */
static Expr *trace_arg(Compiler *c, Expr *e) {
    Expr *marked = mk_expr(c->k, E_META, e->pos);
    marked->meta = ANEW(CA(c), Meta);
    marked->meta->name = ATOM(c, ":toString");
    marked->meta->pos = e->pos;
    marked->a = e;
    return marked;
}

/* trace(v, ...) becomes haxe.Log.trace(v, {fileName: ..., customParams: [...]}). */
static TExpr *type_trace(Compiler *c, Expr *e) {
    /* Resolve haxe.Log.trace in the caller's scope, including shadowing. */
    Pos p = e->a->pos;
    Expr *log = mk_expr(c->k, E_FIELD, p), *trace = mk_expr(c->k, E_FIELD, p);
    log->a = mk_ident(c->k, "haxe", p);
    log->name = ATOM(c, "Log");
    trace->a = log;
    trace->name = ATOM(c, "trace");
    log->npos = trace->npos = p;
    Acc target = type_access(c, trace, MODE_CALL, WVAL);

    TExpr *pos = pos_infos(c, p);
    Expr *info = mk_expr(c->k, E_OBJECT, p);
    for (int i = 0; i < pos->nargs; i++) {
        ObjField f = {.name = pos->names[i], .pos = p, .e = typed_code(c, pos->args[i])};
        VPUSH(CA(c), &info->fields, f);
    }
    if (e->args.n > 1) {
        Expr *params = mk_expr(c->k, E_ARRAYDECL, p);
        for (int i = 1; i < e->args.n; i++)
            VPUSH(CA(c), &params->args, trace_arg(c, e->args.v[i]));
        ObjField f = {.name = ATOM(c, "customParams"), .pos = p, .e = params};
        VPUSH(CA(c), &info->fields, f);
    }
    Expr *args[] = {trace_arg(c, e->args.v[0]), info};
    ExprVec given = {.v = args, .n = 2};
    return acc_call(c, &target, &given, WNONE, p);
}

/* super(...) in a constructor */
static TExpr *type_super_call(Compiler *c, Expr *e) {
    Pos p = e->pos;
    if (!c->fn || !c->fn->is_ctor || c->fn->up || c->sc->cls->k == D_ABSTRACT)
        FAIL(c, "INVALID_ACCESS", p, "Cannot call super constructor outside class constructor");
    Decl *d = c->sc->cls;
    if (!d->super)
        FAIL(c, "INVALID_ACCESS", p, "Current class does not have a super");
    Type *owner = NULL;
    Field *f = find_ctor(c, d->super, &owner);
    if (!f)
        FAIL(c, "CONSTRUCTOR", p, "%s does not have a constructor", decl_str(d->super->i.d));
    int n = 0;
    TExpr **args;
    if (f->overloads.n)
        args = choose_ctor(c, f, owner, true, &e->args, p, &f, &n);
    else
        args = call_args(c, &e->args, inst_method(c, f, owner), &n, p, "new");
    TExpr *callee = tx(c, X_SUPER, d->super, p);
    callee->fld = f;
    callee->owner = owner->i.d;
    mark_uses_this(c);
    return tx_call(c, callee, args, n, c->t_void, p);
}

static bool is_chain_link(const Expr *e) {
    return e->k == E_FIELD || e->k == E_CALL || e->k == E_ARRAY;
}

/* x?.a.b evaluates to null when x is null; the whole trailing chain is skipped. Copies the chain
 * with hole in place of x, which is stored in *host. An inner safe access is handled when the
 * host itself is typed. */
static Expr *split_safe_chain(Compiler *c, Expr *e, Expr **host, Expr *hole) {
    Expr *copy = ANEW(CA(c), Expr);
    *copy = *e;
    if (e->k == E_FIELD && e->flag == 1) {
        *host = e->a;
        copy->a = hole;
        copy->flag = 0;
        return copy;
    }
    if (is_chain_link(e)) {
        copy->a = split_safe_chain(c, e->a, host, hole);
        return *host ? copy : e;
    }
    return e;
}

/* f.bind(..) makes a function even of null, the chain ends there. Types the part before ".bind". */
static bool ends_in_bind(Compiler *c, Expr *e) {
    return e->k == E_CALL && e->a->k == E_FIELD && !strcmp(e->a->name->s, "bind") &&
           ty_follow(c, type_expr(c, e->a->a, WVAL)->t)->k == TY_FUN;
}

/* Whether e is a chain with a "?." that decides about the rest of it. Looks at the syntax first,
 * because ends_in_bind() has to type a part of the chain. */
static bool has_safe_access(Compiler *c, Expr *e) {
    Expr *q = e;
    while (q && is_chain_link(q) && !(q->k == E_FIELD && q->flag == 1))
        q = q->a;
    if (!q || !is_chain_link(q))
        return false;
    for (; e && is_chain_link(e); e = e->a) {
        if (ends_in_bind(c, e))
            return false;
        if (e->k == E_FIELD && e->flag == 1)
            return true;
    }
    return false;
}

/* host?.rest becomes {var safe = host; if (safe != null) safe.rest else null}. */
static TExpr *type_safe(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    Expr *host = NULL, *hole = mk_expr(c->k, E_TYPED, p);
    Expr *rest = split_safe_chain(c, e, &host, hole);
    TExpr *value = type_expr(c, host, WVAL);
    Var *safe = new_var(c, ATOM(c, "`safe"), value->t, value->pos);
    TExpr *decl = tx_filled_var(c, safe, value, p);
    hole->typed = tx_local(c, safe, value->pos);
    hole->pos = host->pos;
    TExpr *x = type_expr(c, rest, w);
    bool statement = is_void(c, x->t);

    TExpr *test = tx(c, X_IF, statement ? c->t_void : ty_null(c, x->t), p);
    TExpr *read = tx_local(c, safe, p);
    test->a = tx_binop(c, OP_NEQ, read, tx_null(c, p), c->t_bool, p);
    test->b = x;
    if (!statement) {
        test->c = tx_null(c, p);
        test->c->t = test->t;
    }
    TExpr **block = arena_alloc(CA(c), sizeof *block * 2);
    block[0] = decl;
    block[1] = test;
    return tx_block(c, block, 2, test->t, p);
}

/* Calls of names with a meaning of their own, NULL for all others. */
static TExpr *type_builtin_call(Compiler *c, Expr *e) {
    const char *name = e->a->name->s;
    if (!strcmp(name, "trace") && e->args.n >= 1) {
        if (define_get(c->defs, ATOM(c, "no-traces")))
            return tx(c, X_NOP, c->t_void, e->pos);
        return type_trace(c, e);
    }
    if (!strcmp(name, "super"))
        return type_super_call(c, e);
    if (!strcmp(name, "$type") && e->args.n == 1) {
        TExpr *x = type_expr(c, e->args.v[0], WVAL);
        c->pr_monos.n = 0;
        warn(c, c->sc, "WInfo", x->pos, "%s", ty_str(c, x->t));
        return x;
    }
    if (!strcmp(name, "__unprotect__") && e->args.n == 1)
        return type_expr(c, e->args.v[0], WVAL);
    return NULL;
}

/* f.bind(...) of a function and value.match(pattern) of an enum. They have to know the type of
 * what is in front of the dot, so any other method with these names is called from here too.
 * NULL for other names. */
static TExpr *type_bind_or_match(Compiler *c, Expr *e, WithType w) {
    Expr *f = e->a;
    bool is_bind = !strcmp(f->name->s, "bind");
    if (!is_bind && !(!strcmp(f->name->s, "match") && e->args.n == 1))
        return NULL;
    TExpr *host = type_expr(c, f->a, WVAL);
    if (is_bind) {
        Type *t = ty_follow(c, host->t);
        if (t->k == TY_FUN)
            return type_bind(c, host, t, &e->args, e->pos);
    } else if (has_enum_match(c, host->t)) {
        return type_match(c, f->a, e->args.v[0], e->pos);
    }
    Acc a = field_access(c, host, f->name, f->pos, f->npos, MODE_CALL);
    return acc_call(c, &a, &e->args, w, e->pos);
}

/* inline_at is where "inline" stands when the call must be inlined, NULL for an ordinary call. */
static TExpr *type_call(Compiler *c, Expr *e, WithType w, const Pos *inline_at) {
    Expr *f = e->a;
    Pos p = e->pos;
    TExpr *special = NULL;
    if (f->k == E_IDENT)
        special = type_builtin_call(c, e);
    else if (f->k == E_FIELD && !(f->a->k == E_IDENT && !strcmp(f->a->name->s, "super")))
        special = type_bind_or_match(c, e, w);
    if (special)
        return special;

    /* A bare null is rejected, but (null) and (null:Dynamic) are ordinary expressions. Their
     * call fails at run time and can be caught. */
    if (f->k == E_IDENT && !strcmp(f->name->s, "null"))
        FAIL(c, "NOT_CALLABLE", f->pos, "This expression cannot be called");
    Acc a;
    if (!expected_ctor(c, f, w, &a))
        a = type_access(c, f, MODE_CALL, f->k == E_IDENT ? w : WVAL);
    if (inline_at) {
        p.lo = inline_at->lo;
        if (a.k == A_EXPR && a.e->k == X_LOCAL && !a.e->v->is_inline)
            FAIL(c, "INLINE", p, "Cannot force inline on local functions");
        if (a.f && a.f->flags & FF_ABSTRACT)
            FAIL(c, "INLINE", p, "Cannot force inline on abstract method");
        if (a.f && a.k == A_FIELD && a.f->kind == F_METHOD)
            check_inlinable(c, a.f, a.owner, p);
    }
    return acc_call(c, &a, &e->args, w, p);
}

/* "inline f()" is refused when a subclass may provide another body. That is known only when all
 * classes are, so the question is kept in Compiler.inline_checks. */
void check_inlinable(Compiler *c, Field *f, Type *owner, Pos p) {
    bool may_be_overridden = !(f->flags & FF_STATIC || !owner || owner->k != TY_INST || !f->owner ||
                               f->owner->k != D_CLASS);
    VPUSH(CA(c), &c->inline_checks, ((InlineCheck){f, p, may_be_overridden}));
}

/* ---- loops ---- */

/* Takes "v in e" and "k => v in e" apart; the parser may have grouped the latter either way.
 * *key is NULL for the first form. */
static bool split_loop_head(Expr *head, Expr **key, Expr **value, Expr **subject) {
    *key = NULL;
    if (head->k == E_BINOP && head->op == OP_IN) {
        if (head->a->k == E_BINOP && head->a->op == OP_ARROW) {
            *key = head->a->a;
            *value = head->a->b;
        } else {
            *value = head->a;
        }
        *subject = head->b;
        return true;
    }
    if (head->k == E_BINOP && head->op == OP_ARROW && head->b->k == E_BINOP &&
        head->b->op == OP_IN) {
        *key = head->a;
        *value = head->b->a;
        *subject = head->b->b;
        return true;
    }
    return false;
}

/* host.name() */
static TExpr *call_method0(Compiler *c, TExpr *host, const char *name, Pos p) {
    Acc a = field_access(c, host, ATOM(c, name), p, p, MODE_CALL);
    ExprVec none = {0};
    return acc_call(c, &a, &none, WVAL, p);
}

/* The call host.name() tried under attempt(); out is the call when it is fine. */
typedef struct MethodTry {
    TExpr *host;
    const char *name;
    TExpr *out;
} MethodTry;

static void try_method0(Compiler *c, void *ud) {
    MethodTry *t = ud;
    Pos p = t->host->pos;
    Acc a;
    if (!try_field(c, t->host, ATOM(c, t->name), p, p, MODE_CALL, &a) || a.k == A_RESOLVE ||
        a.k == A_DYNFIELD)
        FAIL(c, "NOT_ITERABLE", p, "no field");
    ExprVec none = {0};
    t->out = acc_call(c, &a, &none, WVAL, p);
}

/* After get_iterator() found nothing: if there is such a member after all, says what is wrong
 * with it. */
static void report_bad_iterator(Compiler *c, TExpr *e, const char *name) {
    Type *t = ty_follow(c, e->t), *owner;
    Atom *a = ATOM(c, name);
    bool exists = false;
    if (t->k == TY_ANON)
        exists = anon_field(t->an, a) != NULL;
    else if (t->k == TY_INST && (t->i.d->k == D_CLASS || t->i.d->k == D_INTERFACE))
        exists = class_field(c, t, a, &owner) != NULL;
    if (exists) {
        MethodTry call = {e, name, NULL};
        try_method0(c, &call);
    }
}

/* A value usable as an iterator: e itself, or the result of its method name ("iterator" or
 * "keyValueIterator"). *elem receives the type of the elements. NULL, with nothing inferred,
 * when e has no such method. */
static TExpr *get_iterator(Compiler *c, TExpr *e, const char *name, Type **elem) {
    Type *el = ty_mono(c);
    Type *iterator = ty_inst1(c, c->d_iterator, el);
    Type *t = ty_follow(c, e->t);
    int mark = trail_mark(c);
    TExpr *as;
    if (t->k != TY_MONO && can_coerce(c, e, iterator, &as) &&
        (as->implicit || ty_under(c, t)->k != TY_DYN)) {
        *elem = el;
        if (as->implicit)
            return as;
        return t->k == TY_INST && t->i.d->k == D_ABSTRACT ? cast_expr(c, e, iterator, e->pos) : e;
    }
    trail_undo(c, mark);
    MethodTry call = {e, name, NULL};
    if (t->k == TY_MONO || !attempt(c, try_method0, &call))
        return NULL;
    Type *made = ty_follow(c, call.out->t);
    if (made->k == TY_DYN || made->k == TY_MONO)
        FAIL(c, "NOT_ITERABLE", e->pos,
             "You can't iterate on a Dynamic value, please specify Iterator or Iterable");
    if (!ty_unify(c, call.out->t, iterator))
        FAIL(c, "NOT_ITERABLE", e->pos, "Field iterator has an invalid type");
    *elem = el;
    return call.out;
}

static TExpr *tx_while(Compiler *c, TExpr *cond, TExpr **body, int n, Pos p) {
    TExpr *loop = tx(c, X_WHILE, c->t_void, p);
    loop->flag = 1;
    loop->op = 1;
    loop->a = cond;
    loop->b = tx_block(c, body, n, c->t_void, p);
    return loop;
}

/* i++ or ++i */
static TExpr *tx_increment(Compiler *c, Var *i, bool postfix, Pos p) {
    TExpr *inc = tx(c, X_UNOP, c->t_int, p);
    inc->op = OP_INCR;
    inc->flag = postfix;
    inc->a = tx_local(c, i, p);
    return inc;
}

/* Adds the number of nodes in e to *n. False when the body cannot be repeated because of a jump. */
static bool count_body_nodes(TExpr *e, int *n) {
    if (!e)
        return true;
    if (e->k == X_BREAK || e->k == X_CONTINUE)
        return false;
    ++*n;
    int count = child_count(e);
    for (int i = 0; i < count; i++) {
        if (!count_body_nodes(iter_children(e, i), n))
            return false;
    }
    return true;
}

/* A few constant rounds are written out one after the other, so the body surely runs. The limit
 * is on nodes after writing them out. */
static bool can_unroll(TExpr *body, int64_t rounds) {
    int n = body->k == X_BLOCK && !body->nargs ? 0 : 1;
    return rounds >= 0 && count_body_nodes(body, &n) && n * rounds <= 250;
}

/* Whether it makes no difference when e is evaluated. */
static bool is_settled(const TExpr *e) {
    if (e->k == X_ARRAYDECL || e->k == X_OBJECT) {
        for (int i = 0; i < e->nargs; i++) {
            if (!is_settled(e->args[i]))
                return false;
        }
        return true;
    }
    return is_literal(e) || e->k == X_TYPE;
}

/* Element number i of an array written in place, counted from `from`. Its parts are evaluated in
 * the round that needs them. */
static TExpr *select_element(Compiler *c, TExpr *arr, int from, Var *i, Type *t, Pos p) {
    if (from == arr->nargs - 1)
        return arr->args[from];
    TExpr *r = tx(c, X_IF, t, p);
    r->a = tx_binop(c, OP_EQ, tx_local(c, i, p), tx_int(c, from, p), c->t_bool, p);
    r->b = arr->args[from];
    r->c = select_element(c, arr, from + 1, i, t, p);
    return r;
}

static TExpr *type_loop_body(Compiler *c, Expr *body) {
    bool old = c->fn->in_loop;
    c->fn->in_loop = true;
    TExpr *r = body_expr(c, body, WNONE);
    c->fn->in_loop = old;
    return r;
}

/* An indexed class with a length and no iterator is walked like an array. */
static bool is_counted_class(Compiler *c, Type *t) {
    Type *owner;
    Field *length = class_field(c, t, ATOM(c, "length"), &owner);
    if (!length || class_field(c, t, ATOM(c, "iterator"), &owner))
        return false;
    return ty_is(c, field_type(c, length), c->d_int);
}

/* A for loop whose head has been typed. Each loop_over_* function returns the block that
 * replaces it: the hidden variables, then an X_WHILE. They type the body only after its
 * variables are declared, and leave it to type_for() to forget these variables. */
typedef struct ForLoop {
    Pos p;
    Expr *key; /* identifiers; key is NULL without "k => v" */
    Expr *value;
    TExpr *subject; /* what follows "in" */
    Type *t;        /* its followed type */
    Expr *body;
} ForLoop;

/* {init; while (cond) {...}} */
static TExpr *tx_loop_block(Compiler *c, TExpr *init, TExpr *loop, Pos p) {
    TExpr **block = arena_alloc(CA(c), sizeof *block * 2);
    block[0] = init;
    block[1] = loop;
    return tx_block(c, block, 2, c->t_void, p);
}

/* A generator finds it named after the variable of the loop, unless its methods are inline. */
static Atom *iterator_name(Compiler *c, const ForLoop *f, Type *t) {
    t = ty_follow(c, t);
    if (!c->cross)
        return ATOM(c, "`it");
    if (t->k == TY_INST && t->i.d->k == D_CLASS) {
        const Field *next = class_field(c, t, ATOM(c, "next"), NULL);
        const Field *has_next = class_field(c, t, ATOM(c, "hasNext"), NULL);
        if (next && has_next && next->meth == M_INLINE && has_next->meth == M_INLINE)
            return ATOM(c, "`it");
    }
    return f->value->name;
}

/* {var it = iter; while (it.hasNext()) {var v = it.next(); body}}. The condition is typed after the
 * body. to_bool: hasNext() belongs to an abstract and may give a type that converts to Bool. */
static TExpr *loop_with_iterator(Compiler *c, const ForLoop *f, TExpr *iter, Type *elem,
                                 bool to_bool) {
    Pos p = f->p;
    Var *it = new_var(c, iterator_name(c, f, iter->t), iter->t, p);
    TExpr *init = tx_filled_var(c, it, iter, p);
    Var *v = add_local(c, f->value->name, elem, f->value->pos);
    TExpr *body = type_loop_body(c, f->body);
    TExpr **round = arena_alloc(CA(c), sizeof *round * 2);
    round[0] = tx_filled_var(c, v, call_method0(c, tx_local(c, it, p), "next", p), f->value->pos);
    round[1] = body;
    TExpr *cond = call_method0(c, tx_local(c, it, p), "hasNext", p);
    if (to_bool)
        cond = coerce(c, cond, c->t_bool, p);
    return tx_loop_block(c, init, tx_while(c, cond, round, 2, p), p);
}

/* for (k => v in x): the iterator gives structures with a key and a value. */
static TExpr *loop_over_pairs(Compiler *c, const ForLoop *f) {
    static const char *const names[] = {"key", "value"};
    Pos p = f->p;
    TExpr *subject = f->subject;
    Type *kt = ty_mono(c), *vt = ty_mono(c);
    Type *want = ty_anon(c, AS_CLOSED);
    VPUSH(CA(c), &want->an->f, new_field(c, ATOM(c, "key"), kt, p, F_VAR));
    VPUSH(CA(c), &want->an->f, new_field(c, ATOM(c, "value"), vt, p, F_VAR));
    for (int i = 0; i < 2; i++)
        want->an->f.v[i]->read = want->an->f.v[i]->write = ACC_NORMAL;

    Type *elem = NULL;
    TExpr *iter = get_iterator(c, subject, "keyValueIterator", &elem);
    if (!iter) {
        if (ty_under(c, f->t)->k == TY_DYN || f->t->k == TY_MONO)
            FAIL(c, "NOT_ITERABLE", subject->pos,
                 "You can't iterate on a Dynamic value, please specify KeyValueIterator or "
                 "KeyValueIterable");
        report_bad_iterator(c, subject, "keyValueIterator");
        FAIL(c, "FIELD_NOT_FOUND", subject->pos, "%s has no field keyValueIterator",
             ty_str(c, subject->t));
    }
    Type *pair = ty_follow(c, elem);
    if ((pair->k == TY_INST || pair->k == TY_ANON) && !ty_unify_quiet(c, elem, want)) {
        /* name the field that is missing; anything else is told by unify_or_fail() below */
        c->pr_monos.n = 0;
        for (int i = 0; i < 2; i++) {
            Type *owner;
            Atom *name = ATOM(c, names[i]);
            bool missing;
            if (pair->k == TY_ANON)
                missing = !anon_field(pair->an, name);
            else
                missing = pair->i.d->k == D_ENUM || pair->i.d->flags & DF_CORE ||
                          !class_field(c, pair, name, &owner);
            if (missing)
                FAIL(c, "FIELD_NOT_FOUND", subject->pos, "%s has no field %s", ty_str(c, elem),
                     names[i]);
        }
    }
    unify_or_fail(c, elem, want, subject->pos);

    Var *it = new_var(c, ATOM(c, "`it"), iter->t, p);
    TExpr *init = tx_filled_var(c, it, iter, p);
    Var *kv = new_var(c, ATOM(c, "`kv"), elem, p);
    TExpr *get_key = type_field_access(c, tx_local(c, kv, p), ATOM(c, "key"), p);
    TExpr *get_value = type_field_access(c, tx_local(c, kv, p), ATOM(c, "value"), p);
    /* unifying with Dynamic has told kt and vt nothing */
    if (ty_follow(c, kt)->k == TY_MONO)
        kt = get_key->t;
    if (ty_follow(c, vt)->k == TY_MONO)
        vt = get_value->t;
    Var *key = add_local(c, f->key->name, kt, f->key->pos);
    Var *value = add_local(c, f->value->name, vt, f->value->pos);
    key->no_write = value->no_write = false;
    TExpr *body = type_loop_body(c, f->body);
    TExpr **round = arena_alloc(CA(c), sizeof *round * 4);
    round[0] = tx_filled_var(c, kv, call_method0(c, tx_local(c, it, p), "next", p), p);
    round[1] = tx_filled_var(c, key, get_key, f->key->pos);
    round[2] = tx_filled_var(c, value, get_value, f->value->pos);
    round[3] = body;
    TExpr *cond = call_method0(c, tx_local(c, it, p), "hasNext", p);
    return tx_loop_block(c, init, tx_while(c, cond, round, 4, p), p);
}

/* for (v in from...to): counts without an IntIterator. `to` is evaluated once. */
static TExpr *loop_over_range(Compiler *c, const ForLoop *f) {
    Pos p = f->p;
    TExpr *from = f->subject->args[0], *to = f->subject->args[1];
    const bool constant = from->k == X_INT && to->k == X_INT;
    if (constant && from->i > to->i)
        FAIL(c, "NOT_ITERABLE", p, "Cannot iterate backwards");
    TExpr **out = arena_alloc(CA(c), sizeof *out * 3);
    int n = 0;
    Var *i = new_var(c, ATOM(c, "`i"), c->t_int, p), *limit = NULL;
    out[n++] = tx_filled_var(c, i, from, p);
    if (c->cross && !ty_is(c, ty_strip_null(c, ty_follow(c, to->t)), c->d_int))
        to = cast_expr(c, to, c->t_int, to->pos);
    if (to->k != X_INT) {
        limit = new_var(c, ATOM(c, "`n"), c->cross && ty_is_null(c, to->t) ? to->t : c->t_int, p);
        out[n++] = tx_filled_var(c, limit, to, p);
    }
    Var *v = add_local(c, f->value->name, c->t_int, f->value->pos);
    v->no_write = true;
    TExpr *body = type_loop_body(c, f->body);
    bool unroll = constant && can_unroll(body, (int64_t)to->i - from->i);
    if (unroll && from->i == to->i)
        return tx_block(c, out, 0, c->t_void, p);

    TExpr *inc = tx_increment(c, i, true, p);
    i->mutated = true;
    TExpr **round = arena_alloc(CA(c), sizeof *round * 2);
    round[0] = tx_filled_var(c, v, inc, f->value->pos);
    round[1] = body;
    TExpr *at = tx_local(c, i, p);
    TExpr *end = limit ? tx_local(c, limit, p) : to;
    TExpr *loop = tx_while(c, tx_binop(c, OP_LT, at, end, c->t_bool, p), round, 2, p);
    loop->i = unroll; /* flow.c takes the body for certain to run */
    out[n++] = loop;
    return tx_block(c, out, n, c->t_void, p);
}

/* The variable a loop reads its array from: a new one, unless the array is in one already. The body
 * may give that another array, with which the loop goes on. */
static Var *looped_var(Compiler *c, const TExpr *arr, TExpr **out, int *n, Pos p) {
    if (arr->k == X_LOCAL)
        return arr->v;
    Var *v = new_var(c, ATOM(c, "`a"), arr->t, p);
    out[(*n)++] = tx_filled_var(c, v, (TExpr *)arr, p);
    return v;
}

/* for (v in arr) with an index and arr[i]. The length is read again in every round, as the body
 * may change the array. A short array written in place needs no array: its elements are
 * evaluated round by round. */
static TExpr *loop_over_array(Compiler *c, const ForLoop *f, TExpr *arr, Type *elem) {
    Pos p = f->p;
    Var *a = NULL;
    Var *i = new_var(c, ATOM(c, "`i"), c->t_int, p);
    i->mutated = true;
    Var *v = add_local(c, f->value->name, elem, f->value->pos);
    TExpr *body = type_loop_body(c, f->body);
    bool unroll = arr->k == X_ARRAYDECL && can_unroll(body, arr->nargs);
    bool in_place = unroll && !is_settled(arr);
    TExpr **out = arena_alloc(CA(c), sizeof *out * 3);
    int n = 0;
    if (unroll && !arr->nargs)
        return tx_block(c, out, 0, c->t_void, p);

    out[n++] = tx_filled_var(c, i, tx_int(c, 0, p), p);
    TExpr *length;
    if (in_place) {
        length = tx_int(c, arr->nargs, p);
    } else {
        a = looped_var(c, arr, out, &n, p);
        length = type_field_access(c, tx_local(c, a, p), ATOM(c, "length"), p);
        length->ncases = f->t->i.d->k != D_CLASS || f->t->i.d == c->d_array;
    }
    TExpr *inc = tx_increment(c, i, false, p);
    TExpr *element;
    if (in_place) {
        element = select_element(c, arr, 0, i, elem, p);
    } else {
        element = tx(c, X_ARRAY, elem, p);
        element->a = tx_local(c, a, p);
        element->b = tx_local(c, i, p);
    }
    TExpr **round = arena_alloc(CA(c), sizeof *round * 3);
    round[0] = tx_filled_var(c, v, element, f->value->pos);
    round[1] = inc;
    round[2] = body;
    TExpr *cond = tx_binop(c, OP_LT, tx_local(c, i, p), length, c->t_bool, p);
    TExpr *loop = tx_while(c, cond, round, 3, p);
    loop->i = unroll;
    out[n++] = loop;
    return tx_block(c, out, n, c->t_void, p);
}

/* Indexed abstracts: length plus @:arrayAccess. NULL when f->t is none. */
static TExpr *loop_over_indexed_abstract(Compiler *c, const ForLoop *f) {
    Pos p = f->p;
    Decl *d = f->t->i.d;
    ensure(c, d, PH_FIELDS);
    if (!decl_member(c, d, ATOM(c, "get_length")) || !d->arr.n)
        return NULL;
    Var *i = new_var(c, ATOM(c, "`i"), c->t_int, p);
    TExpr **out = arena_alloc(CA(c), sizeof *out * 3);
    int n = 0;
    out[n++] = tx_filled_var(c, i, tx_int(c, 0, p), p);
    Var *a = looped_var(c, f->subject, out, &n, p);
    i->mutated = true;
    TExpr *host = tx_local(c, a, p);
    TExpr *element = type_array_abs(c, f->subject->t, host, tx_local(c, i, p), NULL, p);
    Var *v = add_local(c, f->value->name, element->t, f->value->pos);
    TExpr *body = type_loop_body(c, f->body);
    TExpr **round = arena_alloc(CA(c), sizeof *round * 3);
    round[0] = tx_filled_var(c, v, element, f->value->pos);
    round[1] = tx_increment(c, i, false, p);
    round[2] = body;
    bool old = c->priv_access;
    c->priv_access = true; /* the loop may use a private getter */
    TExpr *at = tx_local(c, i, p);
    TExpr *length = call_method0(c, tx_local(c, a, p), "get_length", p);
    out[n++] = tx_while(c, tx_binop(c, OP_LT, at, length, c->t_bool, p), round, 3, p);
    c->priv_access = old;
    return tx_block(c, out, n, c->t_void, p);
}

/* Whether an abstract passes "iterator" on to the type below it: by name or because it forwards
 * all. */
static bool forwards_iterator(Compiler *c, Decl *d) {
    Meta *m = meta_find(d->meta, ":forward");
    bool forwards = m && !m->params.n;
    for (int i = 0; m && i < m->params.n; i++)
        forwards |= m->params.v[i]->name == ATOM(c, "iterator");
    return forwards;
}

/* The ways to walk through a value, in this order: Array; a class with an index and a length,
 * unless a static extension gives it an iterator; an abstract with hasNext() and next(); an
 * abstract that forwards the iterator of an Array; an iterator or iterable; an abstract with an
 * index and a length. */
static TExpr *loop_over_values(Compiler *c, const ForLoop *f) {
    TExpr *subject = f->subject, *iter = NULL;
    Type *t = f->t, *elem = NULL;
    if (t->k == TY_INST && t->i.d == c->d_array)
        return loop_over_array(c, f, subject, t->i.p[0]);
    Type *indexed = indexed_class(c, t, true);
    if (indexed && is_counted_class(c, t)) {
        iter = get_iterator(c, subject, "iterator", &elem);
        if (!iter)
            return loop_over_array(c, f, subject, indexed);
    } else if (is_defined_abstract(t)) {
        /* the loop keeps the value in a variable, so it may change itself */
        TExpr *kept = subject;
        if (subject->k != X_LOCAL)
            kept = tx_local(c, new_var(c, ATOM(c, "`it"), subject->t, subject->pos), subject->pos);
        MethodTry has_next = {kept, "hasNext", NULL}, next = {kept, "next", NULL};
        if (attempt(c, try_method0, &has_next) && attempt(c, try_method0, &next))
            return loop_with_iterator(c, f, subject, next.out->t, true);
        Type *under = ty_follow(c, ty_apply(c, &t->i.d->params, t->i.p, t->i.d->under));
        if (!c->cross && forwards_iterator(c, t->i.d) && under->k == TY_INST &&
            under->i.d == c->d_array)
            return loop_over_array(c, f, cast_expr(c, subject, under, subject->pos), under->i.p[0]);
    }
    if (!iter && t->k != TY_DYN && t->k != TY_MONO)
        iter = get_iterator(c, subject, "iterator", &elem);
    if (iter)
        return loop_with_iterator(c, f, iter, elem, false);
    if (t->k == TY_INST && t->i.d->k == D_ABSTRACT) {
        TExpr *r = loop_over_indexed_abstract(c, f);
        if (r)
            return r;
    }

    if (ty_under(c, t)->k == TY_DYN || t->k == TY_MONO)
        FAIL(c, "NOT_ITERABLE", subject->pos,
             "You can't iterate on a Dynamic value, please specify Iterator or Iterable");
    report_bad_iterator(c, subject, "iterator");
    if (ty_follow(c, subject->t)->k == TY_ANON)
        field_access(c, subject, ATOM(c, "iterator"), subject->pos, subject->pos, MODE_GET);
    FAIL(c, "FIELD_NOT_FOUND", subject->pos, "%s has no field iterator", ty_str(c, subject->t));
}

static void check_loop_name(Compiler *c, const Expr *name) {
    const char *s = name->name->s;
    if (!strcmp(s, "true") || !strcmp(s, "false") || !strcmp(s, "null") || !strcmp(s, "abstract"))
        FAIL(c, "PARSE_IDENTIFIER", name->pos, "\"%s\" is not a valid for variable name.", s);
}

/* for (v in e) and for (k => v in e). Every form becomes a while loop here; the code generator
 * knows no other. */
TExpr *type_for(Compiler *c, Expr *e) {
    ForLoop f = {.p = e->pos, .body = e->b};
    Expr *subject;
    if (!split_loop_head(e->a, &f.key, &f.value, &subject))
        FAIL(c, "PARSE_EXPR", e->a->pos, "For expression should be 'v in expr'");
    if (f.value->k != E_IDENT)
        FAIL(c, "PARSE_IDENTIFIER", f.value->pos, "Identifier expected");
    if (f.key && f.key->k != E_IDENT)
        FAIL(c, "PARSE_IDENTIFIER", f.key->pos, "Identifier expected");
    if (f.key)
        check_loop_name(c, f.key);
    check_loop_name(c, f.value);

    const int values = c->type_values.n;
    f.subject = type_expr(c, subject, WVAL);
    if (f.subject->k == X_TYPE)
        c->type_values.n = values; /* only its functions are used, if it has them */
    f.t = ty_follow(c, f.subject->t);

    Local *save = c->locals;
    TExpr *r;
    if (f.key)
        r = loop_over_pairs(c, &f);
    else if (f.subject->k == X_NEW && same_type_path(f.subject->owner, "IntIterator"))
        r = loop_over_range(c, &f);
    else
        r = loop_over_values(c, &f);
    c->locals = save;
    return r;
}

/* ---- branches ---- */

/* Whether the branches decide about the type themselves instead of being converted to the
 * expected one. */
static bool wants_min_type(Compiler *c, WithType w) {
    if (w.k == W_VALUE)
        return true;
    Type *t = ty_follow(c, w.t);
    return t->k == TY_MONO || is_void(c, t);
}

/* Gives every branch one type, converting them in place. Returns the type of the whole
 * expression. */
Type *join_branches(Compiler *c, TExpr **el, int n, WithType w, Pos p) {
    if (w.k == W_NOVALUE)
        return c->t_void;
    if (!wants_min_type(c, w)) {
        for (int i = 0; i < n; i++)
            el[i] = coerce(c, el[i], w.t, el[i]->pos);
        return w.t;
    }
    if (w.implicit) {
        /* an arrow function may end in a statement */
        for (int i = 0; i < n; i++) {
            if (is_void(c, el[i]->t))
                return c->t_void;
        }
    }
    Type *t = min_type(c, el, n, p, false);
    for (int i = 0; i < n; i++) {
        if (!dead_end(c, el[i]))
            el[i] = coerce_min(c, el[i], t, el[i]->pos);
    }
    return t;
}

static TExpr *type_if(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    TExpr *test = type_expr(c, e->a, WVAL);
    if (e->k == E_TERNARY && e->a->k == E_IDENT && test->k == X_NULL)
        FAIL(c, "TYPE_MISMATCH", test->pos, "Cannot use null as ternary condition");
    test = coerce(c, test, c->t_bool, p);
    TExpr *r = tx(c, X_IF, c->t_void, p);
    r->a = test;
    TExpr *branches[2];
    branches[0] = body_expr(c, e->b, w);
    if (!e->c) {
        /* without "else" there is no value, whatever is expected */
        r->b = branches[0];
        return r;
    }
    branches[1] = body_expr(c, e->c, w);
    r->t = join_branches(c, branches, 2, w, p);
    r->b = branches[0];
    r->c = branches[1];
    return r;
}

/* The condition of "do ... while" is typed after the body. */
static TExpr *type_while(Compiler *c, Expr *e) {
    const bool test_first = e->flag;
    TExpr *r = tx(c, X_WHILE, c->t_void, e->pos);
    r->flag = test_first;
    if (test_first)
        r->a = coerce(c, type_expr(c, e->a, WVAL), c->t_bool, e->pos);
    r->b = type_loop_body(c, e->b);
    r->flag2 = e->a->k == E_PAREN;
    if (!test_first)
        r->a = coerce(c, type_expr(c, e->a, WVAL), c->t_bool, e->a->pos);
    return r;
}

/* The abstracts of the language that have a type to test against at run time. */
static bool is_testable_core(const Compiler *c, const Decl *d) {
    return d == c->d_class || d == c->d_enum || d == c->d_int || d == c->d_float || d == c->d_bool;
}

/* The type a catch compares with at run time: t down to the class, enum or core type that
 * represents it, or Dynamic. before are the catches in front of this one. Fails for all that
 * cannot be tested. */
static Type *load_catch_type(Compiler *c, Expr *e, const Catch *clause, Type *t,
                             const TCatch *before, int nbefore) {
    Type *f = ty_follow(c, t);
    for (int g = 0; g < 10 && is_defined_abstract(f); g++) {
        ensure(c, f->i.d, PH_HEADER);
        f = ty_follow(c, ty_apply(c, &f->i.d->params, f->i.p, f->i.d->under));
    }
    if (f->k == TY_INST && f->i.d->k == D_PARAM && !is_generic_param(c, f->i.d))
        FAIL(c, "INVALID_DECLARATION", e->pos, "Cannot catch non-generic type parameter");
    for (int i = 0; f->k == TY_INST && i < f->i.d->params.n; i++) {
        if (!ty_is_dyn(c, ty_under(c, f->i.p[i])))
            FAIL(c, "INVALID_DECLARATION", clause->type ? clause->type->pos : clause->pos,
                 "Catch class parameter must be Dynamic");
    }
    bool testable = f->k == TY_DYN ||
                    (f->k == TY_INST && (f->i.d->k != D_ABSTRACT || is_testable_core(c, f->i.d)));
    if (!testable)
        FAIL(c, "INVALID_DECLARATION", clause->body->pos,
             "Catch type must be a class, an enum or Dynamic");
    for (int i = 0; i < nbefore; i++) {
        Type *earlier = before[i].t;
        if (earlier->k == TY_DYN || (f->k != TY_DYN && ty_unify_quiet(c, f, earlier)))
            FAIL(c, "INVALID_DECLARATION", clause->body->pos, "This block is unreachable");
    }
    return f;
}

static TExpr *type_try(Compiler *c, Expr *e, WithType w) {
    int n = e->catches.n;
    Local *outer = c->locals;
    TExpr *tried = type_alone(c, e->a, w);
    c->locals = outer;
    if (!n)
        return tried;
    if (!c->catch_support) {
        std_type(c, "haxe.Exception");
        std_type(c, "haxe.ValueException");
        c->catch_support = true;
    }
    TExpr *r = tx(c, X_TRY, NULL, e->pos);
    r->catches = arena_alloc(CA(c), sizeof *r->catches * (size_t)n);
    r->ncases = n;
    for (int i = 0; i < n; i++) {
        Catch *clause = &e->catches.v[i];
        Type *t;
        if (clause->type) {
            t = load_ctype(c, c->sc, clause->type);
        } else {
            ensure(c, std_type(c, "haxe.Exception"), PH_PARAMS);
            t = ty_inst(c, std_type(c, "haxe.Exception"), NULL);
        }
        r->catches[i].t = load_catch_type(c, e, clause, t, r->catches, i);
        Local *save = c->locals;
        Var *v = add_local(c, clause->name, t, clause->npos);
        v->declared = true;
        r->catches[i].v = v;
        r->catches[i].body = type_alone(c, clause->body, w);
        c->locals = save;
    }

    /* The order in which the types meet: an expected type is asked of the try before the
     * catches, otherwise the last catch comes first and the try last. */
    bool known = w.k == W_TYPE && ty_follow(c, w.t)->k != TY_MONO && !is_void(c, w.t);
    TExpr **meet = arena_alloc(CA(c), sizeof *meet * (size_t)(n + 1));
    const int try_at = known ? 0 : n, last_catch_at = known ? 1 : 0;
    meet[try_at] = tried;
    for (int i = 0; i < n; i++)
        meet[last_catch_at + n - 1 - i] = r->catches[i].body;
    r->t = join_branches(c, meet, n + 1, w, e->pos);
    r->a = meet[try_at];
    for (int i = 0; i < n; i++)
        r->catches[i].body = meet[last_catch_at + n - 1 - i];
    return r;
}

typedef struct ReturnValue {
    Expr *e;
    bool implicit;
    Pos p;
    TExpr *out;
} ReturnValue;

static void type_return_value(Compiler *c, void *ud) {
    ReturnValue *r = ud;
    Type *ret = c->fn->ret;
    WithType want = is_void(c, ret) ? WVAL : WTYPE(ret);
    want.implicit = r->implicit;
    if (r->implicit && is_void(c, ret))
        want = WNONE;
    c->fn_value_ok = true;
    TExpr *x = type_expr(c, r->e, want);
    if (x->k == X_SUPER)
        FAIL(c, "INVALID_VALUE", x->pos, "Cannot use super as value");
    r->out = r->implicit && is_void(c, ret) ? x : coerce(c, x, ret, r->p);
}

/* implicit: the result of an arrow function, which may be Void without being a statement. */
static TExpr *type_return(Compiler *c, Expr *e, WithType w, bool implicit) {
    Pos p = e->pos;
    FnCtx *f = c->fn;
    if (!f || f->in_init)
        FAIL(c, "RETURN_OUTSIDE", p, "Return outside function");
    TExpr *r = tx(c, X_RETURN, any_type(c, w), p);
    if (f->is_impl && f->is_ctor && !f->up) {
        /* the constructor of an abstract returns the value it has made */
        if (e->a)
            FAIL(c, "INVALID_VALUE", p, "Cannot return a value from constructor");
        r->a = tx_local(c, c->this_var, p);
        return r;
    }
    if (!e->a) {
        if (ty_follow(c, f->ret)->k == TY_MONO || !is_void(c, f->ret))
            unify_or_fail(c, c->t_void, f->ret, p);
        if (w.implicit || (w.k == W_TYPE && is_void(c, w.t)))
            r->t = c->t_void;
        return r;
    }

    ReturnValue value = {.e = e->a, .implicit = implicit, .p = p};
    bool old = c->fn_value_ok;
    bool ok = recover(c, type_return_value, &value);
    c->fn_value_ok = old;
    if (!ok) { /* the function still returns something, of a type that nobody knows */
        f->saw_return = true;
        r->a = tx_null(c, p);
        return r;
    }
    TExpr *x = value.out;
    if (implicit && is_void(c, f->ret))
        return x;
    f->saw_return = true;
    if (is_void(c, x->t) && is_void(c, f->ret)) {
        /* "return f();" of a Void call: {f(); return;} */
        if (x->k == X_NULL)
            FAIL(c, "INVALID_VALUE", p, "Cannot return `null` from Void-function");
        TExpr **block = arena_alloc(CA(c), sizeof *block * 2);
        block[0] = x;
        block[1] = r;
        return tx_block(c, block, 2, r->t, p);
    }
    r->a = x;
    return r;
}

/* ---- casts, type tests and metadata ---- */

/* The type cast(e, T) tests for at run time: T down to the class, enum or core type that
 * represents it. */
static Type *load_cast_type(Compiler *c, Type *t, Pos p) {
    Type *f = ty_follow(c, t);
    for (int g = 0; g < 20 && is_defined_abstract(f); g++) {
        ensure(c, f->i.d, PH_HEADER);
        if (f->i.d->flags & DF_MULTITYPE) {
            Type *chosen = multi_type(c, f, NULL);
            if (chosen) {
                f = chosen;
                continue;
            }
        }
        f = ty_follow(c, ty_apply(c, &f->i.d->params, f->i.p, f->i.d->under));
    }
    if (f->k == TY_INST && f->i.d->k == D_PARAM)
        FAIL(c, "INVALID_VALUE", p, "Can't cast to a type parameter");
    /* others with @:runtimeValue have a meaning for generators only */
    if (f->k != TY_INST || (f->i.d->k == D_ABSTRACT && !is_testable_core(c, f->i.d) &&
                            !(c->cross && meta_has(f->i.d->meta, ":runtimeValue"))))
        FAIL(c, "INVALID_VALUE", p, "Cast type must be a class or an enum");
    for (int i = 0; i < f->i.d->params.n; i++) {
        Type *param = ty_follow(c, f->i.p[i]);
        if (param->k != TY_MONO && !ty_is_dyn(c, param))
            FAIL(c, "INVALID_VALUE", p, "Cast type parameters must be Dynamic");
    }
    return f;
}

/* "cast e" trusts the program and fits any type, "cast(e, T)" is checked at run time. */
static TExpr *type_cast(Compiler *c, Expr *e) {
    if (!e->t)
        return cast_expr(c, type_expr(c, e->a, WVAL), ty_mono(c), e->pos);
    Type *t = load_ctype(c, c->sc, e->t);
    Type *tested = load_cast_type(c, t, e->t->pos);
    TExpr *x = type_expr(c, e->a, WVAL);
    check_value(c, x);
    TExpr *r = cast_expr(c, x, t, e->pos);
    r->flag = 1;
    r->d = tested->i.d;
    return r;
}

/* A type named as a value. Whether an abstract may be one is asked when all types are complete. */
static void note_type_value(Compiler *c, Decl *d, Pos p) {
    if (d->k == D_PARAM) {
        check_type_value(c, d, p);
        return;
    }
    VPUSH(CA(c), &c->type_values, ((TypeValueUse){d, p}));
}

/* "e is T". A typedef stands for the type it names. */
static TExpr *type_is(Compiler *c, Expr *e) {
    Pos tp = e->t->pos;
    if (e->t->k != CT_PATH)
        FAIL(c, "INVALID_VALUE", tp, "Unsupported type for `is` operator");
    if (e->t->path.params.n)
        FAIL(c, "INVALID_VALUE", tp, "Type parameters are not supported for the `is` operator");
    TExpr *x = type_expr(c, e->a, WVAL);
    check_value(c, x);
    Decl *d = resolve_path(c, c->sc, &e->t->path, tp);
    if (!d || (d->k == D_PARAM && !meta_has(d->meta, ":const")))
        FAIL(c, "TYPE_NOT_FOUND", tp, "Type not found : %s", e->t->path.name->s);
    if (d->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        if (t->k != TY_INST)
            FAIL(c, "INVALID_VALUE", tp, "%s is not a value", decl_str(d));
        d = t->i.d;
    }
    if (d == c->d_void || d == c->d_null)
        FAIL(c, "INVALID_VALUE", tp, "%s is not a value", decl_str(d));
    check_type_value(c, d, tp);
    TExpr *r = tx(c, X_ISTYPE, c->t_bool, e->pos);
    r->a = x;
    r->d = d;
    return r;
}

/* Abstracts have no runtime representation of their own. */
void check_type_value(Compiler *c, Decl *d, Pos p) {
    if (d->k == D_ABSTRACT && !meta_has(d->meta, ":runtimeValue") &&
        !(d->flags & DF_STD && d->flags & DF_CORE))
        FAIL(c, "ABSTRACT_TYPE", p, "Cannot use abstract as value");
    if (d->k == D_PARAM && !(meta_has(d->meta, ":const") && is_generic_param(c, d)))
        FAIL(c, "INVALID_VALUE", p,
             "Only @:const type parameters on @:generic classes can be used as value");
}

/* "inline f()" and "inline new T()" */
static TExpr *type_forced_inline(Compiler *c, Expr *e, WithType w) {
    Expr *in = e->a;
    if (in->k == E_CALL) {
        TExpr *r = type_call(c, in, w, &e->pos);
        if (r->k == X_CALL && r->a->k == X_FIELD && !r->a->flag2)
            r->a->flag2 = CALL_INLINE;
        return r;
    }
    if (in->k != E_NEW)
        FAIL(c, "INLINE", e->pos, "Call or function expected after inline keyword");
    Expr *moved = ANEW(CA(c), Expr);
    *moved = *in;
    moved->pos = e->pos;
    TExpr *r = type_new(c, moved, w);
    if (r->k != X_NEW)
        return r;
    r->flag = 1;
    r->pos = e->pos;
    if (c->sc && c->sc->field)
        c->sc->field->flags |= FF_INLINE_NEW;
    return r;
}

/* Metadata in front of an expression. Most names are for macros only and change nothing, like
 * ":this" around code produced by a macro that was called on a value. The parser expresses some
 * syntax as metadata too: ":inline", ":implicitReturn", ":markup". */
static TExpr *type_meta(Compiler *c, Expr *e, WithType w) {
    const char *name = e->meta->name->s;
    Expr *in = e->a;
    if (!strcmp(name, ":implicitReturn") && in->k == E_RETURN)
        return type_return(c, in, w, true);
    if (!strcmp(name, ":toString"))
        return own_string(c, type_expr(c, in, w));
    if (!strcmp(name, ":markup"))
        FAIL(c, "MACRO_CONTEXT", e->pos, "Markup literals must be processed by a macro");
    if (!strcmp(name, ":inline"))
        return type_forced_inline(c, e, w);
    if (!strcmp(name, ":privateAccess") || !strcmp(name, ":noPrivateAccess")) {
        bool old = c->priv_access;
        c->priv_access = name[1] == 'p';
        TExpr *r = type_expr(c, in, w);
        c->priv_access = old;
        return r;
    }
    if (!strcmp(name, ":bypassAccessor")) {
        int before = c->bypass++;
        TExpr *r = type_expr(c, in, w);
        check_bypass_used(c, e, before);
        return r;
    }
    if (!strcmp(name, ":nullSafety")) {
        const ExprVec *params = &e->meta->params;
        bool off = params->n && params->v[0]->k == E_IDENT && !strcmp(params->v[0]->name->s, "Off");
        TExpr *r = type_expr(c, in, w);
        if (!off)
            return r;
        /* parentheses with a flag tell nullsafe.c to skip what is inside */
        TExpr *unchecked = tx(c, X_PAREN, r->t, r->pos);
        unchecked->a = r;
        unchecked->flag = 1;
        return unchecked;
    }
    if (name[0] == '$')
        FAIL(c, "MACRO_CONTEXT", e->pos,
             "Reification %s is not allowed outside of `macro` expression", name);
    if (!strcmp(name, ":mergeBlock") && in->k == E_BLOCK) {
        /* the variables stay visible: they belong to the block around this one */
        TExpr *block = type_block(c, in, w);
        block->flag = 1;
        if (!c->reflect_expr)
            return block;
        TExpr *wrap = tx(c, X_PAREN, block->t, e->pos);
        wrap->annotation = e->meta;
        wrap->a = block;
        return wrap;
    }
    if (define_get(c->defs, ATOM(c, "retain-untyped-meta"))) {
        TExpr *r = type_expr(c, in, w);
        TExpr *wrap = tx(c, X_PAREN, r->t, e->pos);
        wrap->annotation = e->meta;
        wrap->a = r;
        return wrap;
    }
    return type_expr(c, in, w);
}

TExpr *type_field_access(Compiler *c, TExpr *e, Atom *name, Pos p) {
    Acc a = field_access(c, e, name, p, p, MODE_GET);
    return acc_get(c, &a, WVAL);
}

/* ---- dispatcher ---- */

static TExpr *copy_texpr(Compiler *c, const TExpr *e) {
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    return copy;
}

/* A single-quoted string may contain "$name" and "${code}". */
static TExpr *type_string(Compiler *c, Expr *e, WithType w) {
    const bool single_quoted = e->flag;
    if (!single_quoted || !e->name->len)
        return tx_str(c, e->name, e->pos);
    Expr *parts = format_string(c, e);
    TExpr *r = parts->k == E_STRING && !parts->flag ? tx_str(c, parts->name, e->pos)
                                                    : type_expr(c, parts, w);
    /* what a formatted string reports lies between its quotes */
    if (e->pos.hi - e->pos.lo > 2 && e->pos.f && e->pos.f->text[e->pos.lo] == '\'') {
        r->pos = e->pos;
        r->pos.lo++;
        r->pos.hi--;
    }
    return r;
}

/* ~/pattern/options is new EReg(pattern, options). */
static TExpr *type_regex(Compiler *c, Expr *e) {
    Decl *d = std_type(c, "EReg");
    ensure(c, d, PH_FIELDS);
    TExpr *r = tx(c, X_NEW, d->self, e->pos);
    r->owner = d;
    r->fld = d->ctor;
    r->nargs = 2;
    r->args = arena_alloc(CA(c), sizeof *r->args * 2);
    r->args[0] = tx_str(c, e->name, e->pos);
    r->args[1] = tx_str(c, e->suffix ? e->suffix : ATOM(c, ""), e->pos);
    return r;
}

/* Reads a name, field or element. */
static TExpr *type_read(Compiler *c, Expr *e, WithType w) {
    Acc a = type_access(c, e, MODE_GET, w);
    if (e->k == E_IDENT && a.k == A_EXPR && a.e->k == X_SUPER && w.k != W_NOVALUE)
        FAIL(c, "INVALID_VALUE", e->pos, "Cannot use super as value");
    TExpr *r = acc_get(c, &a, w);
    if (r->k == X_TYPE)
        note_type_value(c, r->d, e->pos);
    return r;
}

static TExpr *type_ident(Compiler *c, Expr *e, WithType w) {
    if (e->name->s[0] == '$')
        FAIL(c, "MACRO_CONTEXT", e->pos, "Unknown identifier : %s", e->name->s);
    if (w.k != W_NOVALUE && !strcmp(e->name->s, "super") && (!c->sc->cls || !c->sc->cls->super))
        FAIL(c, "INVALID_VALUE", e->pos, "Cannot use super as value");
    return type_read(c, e, w);
}

/* "x".code is the number of the character, known at compile time. */
static bool is_char_code(const Expr *e) {
    return e->a->k == E_STRING && !strcmp(e->name->s, "code") && !e->flag;
}

static TExpr *type_char_code(Compiler *c, Expr *e) {
    const Atom *s = e->a->name;
    uint32_t cp = 0;
    if (utf8_count(s->s, s->len) != 1)
        FAIL(c, "INVALID_VALUE", e->a->pos, "String must be a single UTF8 char");
    utf8_decode(s->s, s->len, &cp);
    return tx_int(c, (int32_t)cp, e->pos);
}

/* A value cannot be assigned through "?.". Typing the target first reports its own mistakes
 * before that. */
static void refuse_safe_target(Compiler *c, Expr *e) {
    if (!has_safe_access(c, e->a))
        return;
    type_safe(c, e->a, WVAL);
    FAIL(c, "ASSIGN_TARGET", e->pos, "Invalid operation");
}

/* Parentheses around a plain literal only change its position, unless a macro wants to see them. */
static TExpr *type_paren(Compiler *c, Expr *e, WithType w) {
    TExpr *in = type_expr(c, e->a, w);
    TExpr *r;
    if (!c->reflect_expr && is_literal(in)) {
        r = copy_texpr(c, in);
        r->pos = e->pos;
        return r;
    }
    r = tx(c, X_PAREN, in->t, e->pos);
    r->a = in;
    return r;
}

/* [...] is a comprehension, a map or an array. [] is a map only where one is expected. */
static TExpr *type_brackets(Compiler *c, Expr *e, WithType w) {
    const Expr *first = e->args.n ? e->args.v[0] : NULL;
    if (e->args.n == 1 && (first->k == E_FOR || first->k == E_WHILE))
        return type_comprehension(c, e, w);
    if (first && first->k == E_BINOP && first->op == OP_ARROW)
        return type_map_decl(c, e, w);
    if (!first && w.k == W_TYPE) {
        Type *t = ty_follow(c, w.t);
        if (t->k == TY_INST && same_type_path(t->i.d, "haxe.ds.Map"))
            return type_map_decl(c, e, w);
    }
    return type_array_decl(c, e, w);
}

/* {} is an empty object as a value and an empty block as a statement. The body of an arrow
 * function is a block unless its result has a known type other than Void. */
static TExpr *type_braces(Compiler *c, Expr *e, WithType w) {
    if (!e->args.n && w.k != W_NOVALUE && !(w.implicit && wants_min_type(c, w)))
        return type_object(c, e, w);
    Local *save = c->locals;
    TExpr *r = type_block(c, e, w);
    c->locals = save;
    return r;
}

static TExpr *type_jump(Compiler *c, Expr *e, WithType w) {
    if (c->fn && !c->fn->in_loop && c->fn->loop_around)
        c->fn->fn->jumps = true;
    else if (!c->fn || !c->fn->in_loop)
        FAIL(c, "LOOP_CONTROL", e->pos, "%s outside loop", e->k == E_BREAK ? "Break" : "Continue");
    return tx(c, e->k == E_BREAK ? X_BREAK : X_CONTINUE, any_type(c, w), e->pos);
}

/* The value of untyped code fits every type. */
static TExpr *type_untyped(Compiler *c, Expr *e, WithType w) {
    bool old = c->untyped;
    c->untyped = true;
    if (c->sc && c->sc->field)
        c->sc->field->flags |= FF_UNTYPED;
    TExpr *in = type_expr(c, e->a, w);
    c->untyped = old;
    TExpr *r = copy_texpr(c, in);
    r->t = ty_mono(c);
    if (in->k == X_VAR)
        r->t = c->t_void;
    return r;
}

static TExpr *type_throw(Compiler *c, Expr *e, WithType w) {
    TExpr *value = type_apart(c, e->a, WVAL);
    check_value(c, value);
    TExpr *r = tx(c, X_THROW, any_type(c, w), e->pos);
    r->a = value;
    return r;
}

/* (e : T) */
static TExpr *type_check(Compiler *c, Expr *e) {
    Type *t = load_ctype(c, c->sc, e->t);
    TExpr *x = coerce(c, type_expr(c, e->a, WTYPE(t)), t, e->pos);
    if (x->k == X_NULL) {
        /* still the constant, now with the type it was given */
        TExpr *r = tx_null(c, e->pos);
        r->t = t;
        r->flag = 1; /* operators of the type apply to it */
        return r;
    }
    if (x->t != t || (is_literal(x) && x->fld)) /* the value of an inline variable is cast, too */
        return cast_expr(c, x, t, e->pos);
    TExpr *r = copy_texpr(c, x);
    r->pos = e->pos;
    return r;
}

/* Types an expression for a place that expects w. The result still has its own type; places of a
 * fixed type coerce() it. Nested expressions count against the depth limit of hx_enter(). */
TExpr *type_expr(Compiler *c, Expr *e, WithType w) {
    hx_enter(c->k, e->pos);
    TExpr *r;
    const bool fn_value_ok = c->fn_value_ok, arg_shown = c->arg_shown;
    if (e->k == E_BLOCK || e->k == E_FUNCTION || e->k == E_TRY || e->k == E_THROW ||
        e->k == E_RETURN || e->k == E_VARS)
        c->arg_shown = true;
    /* the permission for an unnamed function reaches it only through these */
    if (e->k != E_FUNCTION && e->k != E_PAREN && e->k != E_META)
        c->fn_value_ok = false;

    switch ((EKind)e->k) {
    /* constants and names */
    case E_INT:
        r = type_integer_literal(c, e);
        break;
    case E_FLOAT:
        r = type_float(c, e);
        break;
    case E_STRING:
        r = type_string(c, e, w);
        break;
    case E_REGEX:
        r = type_regex(c, e);
        break;
    case E_IDENT:
        r = type_ident(c, e, w);
        break;

    /* chains of fields, elements and calls */
    case E_FIELD:
        if (is_char_code(e)) {
            r = type_char_code(c, e);
            break;
        }
        if (e->name->s[0] == '$')
            FAIL(c, "MACRO_CONTEXT", e->pos, "Field names starting with $ are not allowed");
        /* fall through */
    case E_ARRAY:
        r = has_safe_access(c, e) ? type_safe(c, e, w) : type_read(c, e, w);
        break;
    case E_CALL:
        if (has_safe_access(c, e)) {
            r = type_safe(c, e, w);
            break;
        }
        r = type_call(c, e, w, NULL);
        if (w.k == W_NOVALUE && !c->is_macro && r->k == X_CALL)
            r = inline_empty_call(c, r);
        break;

    /* operators */
    case E_BINOP:
        if (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP)
            refuse_safe_target(c, e);
        r = type_binop(c, e, w);
        break;
    case E_UNOP:
        if (e->op == OP_INCR || e->op == OP_DECR)
            refuse_safe_target(c, e);
        r = type_unop(c, e, w);
        break;
    case E_PAREN:
        r = type_paren(c, e, w);
        break;
    case E_CAST:
        r = type_cast(c, e);
        break;
    case E_CHECKTYPE:
        r = type_check(c, e);
        break;
    case E_IS:
        r = type_is(c, e);
        break;

    /* composed values */
    case E_OBJECT:
        r = type_object(c, e, w);
        break;
    case E_ARRAYDECL:
        r = type_brackets(c, e, w);
        break;
    case E_NEW:
        r = type_new(c, e, w);
        break;
    case E_FUNCTION:
        c->fn_value_ok = false;
        r = type_local_function(c, e, fn_value_ok && w.k == W_NOVALUE ? WVAL : w);
        break;

    /* statements, most of them with a value */
    case E_VARS:
        r = type_vars(c, e);
        break;
    case E_BLOCK:
        r = type_braces(c, e, w);
        break;
    case E_FOR:
        r = type_for(c, e);
        break;
    case E_IF:
    case E_TERNARY:
        r = type_if(c, e, w);
        break;
    case E_WHILE:
        r = type_while(c, e);
        break;
    case E_SWITCH:
        r = type_switch(c, e, w);
        break;
    case E_TRY:
        r = type_try(c, e, w);
        break;
    case E_RETURN:
        r = type_return(c, e, w, false);
        break;
    case E_BREAK:
    case E_CONTINUE:
        r = type_jump(c, e, w);
        break;
    case E_THROW:
        r = type_throw(c, e, w);
        break;

    /* marked code and what macros give back */
    case E_UNTYPED:
        r = type_untyped(c, e, w);
        break;
    case E_META:
        r = type_meta(c, e, w);
        break;
    case E_MACRO:
        r = type_macro_quote(c, e, w);
        for (Expr *q = e; q->k == E_MACRO && q->a; q = q->a)
            r->pos = q->a->pos; /* it stands where the quoted part does */
        break;
    case E_TYPED:
        /* a Var with flag 1, a finished TExpr otherwise, with flag 2 a declaration without its value */
        r = e->flag == 1 ? tx_local(c, e->typed, e->pos) : e->typed;
        if (r->k == X_THROW || r->k == X_RETURN || r->k == X_BREAK || r->k == X_CONTINUE) {
            r = copy_texpr(c, r); /* may stand in several places, and fits any type in each */
            r->t = ty_mono(c);
        }
        if (e->flag == 2) {
            r = copy_texpr(c, r);
            r->a = coerce(c, type_expr(c, e->a, WTYPE(r->v->type)), r->v->type, e->a->pos);
        }
        break;
    default:
        FAIL(c, "UNSUPPORTED", e->pos, "Unsupported expression");
    }
    c->fn_value_ok = fn_value_ok;
    c->arg_shown = arg_shown;
    hx_leave(c->k);
    return r;
}

/* ---- field bodies ---- */

/* The order of the bodies: compile_all() takes class after class, those of an imported module
 * before those of the importing one, and within a module what was set up last first. A field can
 * be needed earlier than that: for the value of an inline variable, a type that is not written,
 * a macro, or because field_type() is asked for a method while bodies are being typed. Its body
 * is then typed in the middle of another one. So every body starts from a clean state and puts
 * that of the interrupted one back. */

/* What typing a field body replaces in the compiler. */
typedef struct BodyState {
    Scope *sc;
    FnCtx *fn;
    Local *locals;
    Type *this_type;
    Var *this_var;
    Atom *arg_name;
    bool untyped, priv_access, fn_value_ok, eq_under, in_default;
    int depth, bypass;
    int trying;
    /* lengths of lists: what lies above them belongs to this body */
    int cast_fields, open_monos, literals, trail, open_vars;
} BodyState;

static BodyState enter_field_body(Compiler *c, Field *f) {
    const BodyState outer = {
        .trying = begin_declaration(c),
        .sc = c->sc,
        .fn = c->fn,
        .locals = c->locals,
        .this_type = c->this_type,
        .this_var = c->this_var,
        .arg_name = c->arg_name,
        .untyped = c->untyped,
        .priv_access = c->priv_access,
        .fn_value_ok = c->fn_value_ok,
        .eq_under = c->eq_under,
        .in_default = c->in_default,
        .depth = c->k->depth,
        .bypass = c->bypass,
        .cast_fields = c->cast_fields.n,
        .open_monos = c->open_monos.n,
        .literals = c->literals.n,
        .trail = trail_mark(c),
        .open_vars = c->open_vars.n,
    };
    c->sc = f->scope;
    c->fn = NULL;
    c->locals = NULL;
    c->this_type = f->owner->self;
    c->this_var = NULL;
    c->arg_name = NULL;
    c->untyped = false;
    c->priv_access =
        meta_has(f->ast->meta, ":privateAccess") || meta_has(f->owner->meta, ":privateAccess");
    c->fn_value_ok = false;
    c->eq_under = false;
    c->in_default = false;
    c->k->depth = 0;
    c->bypass = 0;
    if (++c->depth_typing > 180)
        FAIL(c, "LIMIT", f->pos, "Too many nested declarations");
    return outer;
}

static void leave_field_body(Compiler *c, const BodyState *outer) {
    c->depth_typing--;
    c->trail.n = outer->trail; /* what this body settled is not part of the caller's attempts */
    c->sc = outer->sc;
    c->fn = outer->fn;
    c->locals = outer->locals;
    c->this_type = outer->this_type;
    c->this_var = outer->this_var;
    c->arg_name = outer->arg_name;
    c->untyped = outer->untyped;
    c->priv_access = outer->priv_access;
    c->fn_value_ok = outer->fn_value_ok;
    c->eq_under = outer->eq_under;
    c->in_default = outer->in_default;
    c->k->depth = outer->depth;
    c->bypass = outer->bypass;
    c->cast_fields.n = outer->cast_fields;
    end_declaration(c, outer->trying);
}

/* Whether a method of the program was written without a body where it needs one. */
static bool lacks_body(Compiler *c, Field *f) {
    const FieldDecl *fd = f->ast;
    Decl *d = f->owner;
    if (f->kind != F_METHOD || d->flags & (DF_STD | DF_CORE) || d->k == D_INTERFACE ||
        f->flags & (FF_ABSTRACT | FF_OVERLOAD))
        return false;
    if (f->flags & FF_EXTERN && f->meth != M_INLINE)
        return false;
    bool has_body = fd->fn->body != NULL;
    if (fd->fn->was_macro && !c->is_macro)
        has_body = !fd->fn->no_body || macro_has_body(c, d, f);
    if (has_body)
        return false;
    /* functions of an abstract that only declare an operator or a constructor of the type below */
    return !(d->k == D_ABSTRACT &&
             ((d->flags & DF_MULTITYPE && f == d->ctor) ||
              names_operator(meta_find(fd->meta, ":op")) || meta_has(fd->meta, ":arrayAccess") ||
              meta_has(fd->meta, ":resolve")));
}

static void check_may_have_init(Compiler *c, Field *f) {
    const FieldDecl *fd = f->ast;
    if (f->owner->flags & DF_STD)
        return;
    if (f->owner->flags & DF_EXTERN || fd->flags & AC_EXTERN) {
        if (!(f->flags & FF_STATIC))
            FAIL(c, "INVALID_DECLARATION", fd->pos, "on extern non-static variable");
        if (f->read != ACC_INLINE)
            FAIL(c, "INVALID_DECLARATION", fd->pos, "on extern non-inline variable");
    } else if (!field_is_physical(f)) {
        FAIL(c, "INVALID_DECLARATION", fd->pos, "on field that is not a real variable");
    }
}

/* The initializer of a variable. A value of an enum abstract is converted to the type below the
 * abstract, and an inline variable gets its constant. */
/* An Int constant that a field of type Float starts with becomes a Float. Other places keep the Int,
 * so that a product of it can overflow, as it does in Haxe. */
static TExpr *float_constant(Compiler *c, TExpr *e, Type *t) {
    if (e->k != X_INT || !ty_is(c, ty_strip_null(c, t), c->t_float->i.d))
        return e;
    char text[48];
    hx_fmt_float(e->i, text);
    TExpr *r = tx(c, X_FLOAT, t, e->pos);
    r->f = e->i;
    r->s2 = ATOM(c, text); /* macros see it without a point */
    return r;
}

static void type_field_init(Compiler *c, Field *f) {
    const FieldDecl *fd = f->ast;
    Decl *d = f->owner;
    const bool is_enum_value = f->flags & FF_ENUM_VALUE;
    TFunc holder = {0};
    FnCtx fc = {
        .is_static = f->flags & FF_STATIC,
        .in_init = true,
        .depth = 1,
        .fn = &holder,
        .ret = c->t_dyn,
    };
    c->fn = &fc;
    const int nerrors = c->k->errors.n;
    check_may_have_init(c, f);
    Type *want = is_enum_value ? d->under : f->type;
    TExpr *e = type_expr(c, fd->init, WTYPE(want));
    if (is_enum_value) {
        /* a value which has the type of the abstract already, such as another member */
        Type *has = ty_follow(c, e->t);
        TExpr *in = e;
        while (in->k == X_PAREN)
            in = in->a;
        if (in->k != X_BINOP && in->k != X_UNOP && has->k == TY_INST && has->i.d == d &&
            !ty_unify_quiet(c, has, want)) {
            TExpr *value = fold_const(c, e);
            if (value && value->k != X_NULL)
                e = cast_expr(c, e, want, e->pos); /* null keeps the type it was given */
        }
        if (f->read == ACC_INLINE && c->k->errors.n == nerrors && !fold_value(c, e))
            FAIL(c, "INLINE", fd->pos, "Inline variable initialization must be a constant value");
        if (fd->type)
            unify_or_fail(c, f->type, ty_inst_monos(c, d), fd->pos);
    }
    e = coerce(c, e, want, is_enum_value ? fd->init->pos : fd->pos);
    if (fc.this_at.f)
        FAIL(c, "INVALID_ACCESS", fc.this_at,
             "Cannot access this or other member field in variable initialization");
    if (is_void(c, f->type))
        FAIL(c, "INVALID_VALUE", fd->pos, "Fields of type Void are not allowed");
    if (!is_enum_value && fd->init->k != E_PAREN)
        e = float_constant(c, e, f->type);
    f->expr = e;
    if (c->k->errors.n > nerrors) { /* there is no value to look at */
        c->fn = NULL;
        return;
    }
    VPUSH(CA(c), &c->flows, ((FlowCheck){e, NULL, f->scope})); /* it may hold functions */
    if (f->read == ACC_INLINE) {
        f->constant = fold_value(c, e);
        if (!f->constant)
            FAIL(c, "INLINE", fd->pos, "Inline variable initialization must be a constant value");
        if (!is_enum_value)
            f->constant = float_constant(c, f->constant, f->type);
    }
    c->fn = NULL;
}

/* A function without a body can still have defaults to check. */
static void check_defaults(Compiler *c, Field *f) {
    Func *fn = f->ast->fn;
    TFunc holder = {0};
    FnCtx fc = {
        .is_static = f->flags & FF_STATIC,
        .depth = 1,
        .fn = &holder,
        .ret = c->t_dyn,
    };
    c->fn = &fc;
    for (int i = 0; i < fn->args.n && i < f->type->fn.n; i++)
        default_value(c, &fn->args.v[i], f->type->fn.a[i].t);
    c->fn = NULL;
}

/* {var this; body; return this;}: the constructor of an abstract owns "this" and returns it. */
static void wrap_abstract_ctor(Compiler *c, TFunc *tf, Var *self, Decl *d, Pos p) {
    self->fdepth = 1;
    TExpr **block = arena_alloc(CA(c), sizeof *block * 3);
    block[0] = tx_var(c, self, NULL, p);
    block[1] = tf->body;
    block[2] = tx(c, X_RETURN, c->t_dyn, p);
    block[2]->a = tx(c, X_LOCAL, self->type, p);
    block[2]->a->v = self;
    tf->body = tx_block(c, block, 3, c->t_void, p);
    tf->ret = d->self;
}

static void check_override_of(Compiler *c, void *ud) {
    check_overriding(c, ud);
}

static void type_method_body(Compiler *c, Field *f, const BodyState *outer) {
    const FieldDecl *fd = f->ast;
    Decl *d = f->owner;
    const bool is_static = f->flags & FF_STATIC;
    const bool is_ctor = f->name == ATOM(c, "new") && !is_static;
    const bool is_impl = d->k == D_ABSTRACT && !is_static;
    const bool is_abstract_ctor = is_ctor && is_impl;
    FnSpec spec = {
        .f = fd->fn,
        .args = f->type->fn.a,
        .ret = f->type->fn.ret,
        .body = fd->fn->body,
        .is_static = is_static,
        .name = f->name,
        .is_ctor = is_ctor,
        .is_impl = is_impl,
    };
    Var *self = NULL;
    if (is_impl) {
        self = new_var(c, ATOM(c, "this"), d->under ? d->under : d->self, f->npos);
        c->this_var = self;
    }
    TFunc *tf = type_body(c, &spec, f->pos, is_abstract_ctor ? NULL : self);
    if (is_abstract_ctor) {
        wrap_abstract_ctor(c, tf, self, d, f->pos);
    } else if (is_ctor) {
        Type *owner;
        if (d->super && find_ctor(c, d->super, &owner) && !has_super_call(tf->body))
            FAIL_LATER(c, "CONSTRUCTOR", fd->fn->body->pos, "Missing super constructor call");
    }
    f->expr = tx(c, X_FUNC, f->type, f->pos);
    f->expr->fn = tf;
    /* A method template is not executable. Its specializations are queued in generic_walk_field;
     * macro bodies are checked eagerly. */
    if (!(is_abstract_ctor && f->flags & FF_EXTERN) && (c->is_macro || !TEMPLATE_F(f)))
        VPUSH(CA(c), &c->flows, ((FlowCheck){tf->body, self, f->scope}));
    if (d->k == D_ABSTRACT && is_static && f->meth != M_MACRO && !fd->fn->was_macro &&
        meta_has(fd->meta, ":from")) {
        /* a conversion into the abstract has to give exactly the abstract */
        Type *made = ty_inst_monos(c, d), *ft = ty_follow(c, f->type);
        if (ft->k == TY_FUN && !ty_eq(c, ft->fn.ret, made, EQ_STRICT))
            FAIL(c, "TYPE_MISMATCH", fd->pos, "%s should be %s", ty_str(c, ft->fn.ret),
                 ty_str(c, made));
    }
    close_literals(c, outer->literals);
    close_open_monos(c, outer->open_monos);
    recover(c, check_override_of, f);
}

/* Types the initializer or function of a field into f->expr, once. While that runs f->body is 1:
 * a request for the same field returns at once, and whoever needs the result has to check for
 * it, as const_of() does. */
void type_field_body(Compiler *c, Field *f) {
    if (f->body || !f->ast || f->kind == F_CTOR)
        return;
    if (f->sig == SIG_NONE)
        field_type(c, f);
    if (f->body) /* the type was not written and came from the body */
        return;
    f->body = BODY_TYPING;
    const FieldDecl *fd = f->ast;
    Decl *d = f->owner;
    const BodyState outer = enter_field_body(c, f);
    if (lacks_body(c, f))
        FAIL(c, "INVALID_DECLARATION", f->pos,
             d->flags & DF_ABSTRACT && !(fd->flags & AC_STATIC)
                 ? "Function body or abstract modifier required"
                 : "Function body required");

    /* the library may have extern functions with a body, elsewhere it is not used */
    const bool body_unused =
        f->flags & FF_ABSTRACT ||
        (f->flags & FF_EXTERN && f->meth != M_INLINE && f != d->init && !(d->flags & DF_STD));
    if (f->kind == F_VAR) {
        if (fd->init)
            type_field_init(c, f);
    } else if (f->meth == M_MACRO && !c->is_macro) {
        /* its body belongs to the compiler for macros */
        if (!(d->flags & DF_STD))
            macro_require(c, d, f->pos);
    } else if (!fd->fn->body && f->type && f->type->k == TY_FUN) {
        check_defaults(c, f);
    } else if (fd->fn->body && !body_unused) {
        type_method_body(c, f, &outer);
    }

    leave_field_body(c, &outer);
    f->body = BODY_DONE;
    f->incomplete = false;
    for (int i = outer.open_vars; i < c->open_vars.n; i++) {
        const Var *v = c->open_vars.v[i];
        if (is_void(c, v->type))
            FAIL(c, "INVALID_VALUE", v->pos, "Variables of type Void are not allowed");
    }
    c->open_vars.n = outer.open_vars;
}

/* Value of an inline variable or enum abstract member, NULL when it has none that is known here. */
TExpr *const_of(Compiler *c, Field *f, Pos p) {
    if (f->body == BODY_TYPING) {
        if (f->flags & FF_ENUM_VALUE)
            return NULL;
        FAIL(c, "INLINE", p, "Recursive inline is not supported");
    }
    type_field_body(c, f);
    return f->constant;
}

/* ---- constant folding for inline values ---- */

/* fold() computes an expression from constants and returns NULL when that is not possible. It never
 * changes the tree. How far it goes depends on who asks:
 *   fold_const()    operators and inline functions whose arguments are constants,
 *   fold_value()    the value of an inline variable: also blocks, their variables and matches
 *                   (Compiler.folding),
 *   fold_default()  the default of a parameter: only what Haxe reduces to a literal
 *                   (FoldEnv.for_default). */

/* The known values of parameters and variables, the innermost first. */
typedef struct FoldEnv {
    Var *v;     /* NULL in the root made by fold_default() */
    TExpr *val; /* NULL until something is assigned */
    struct FoldEnv *up;
    bool for_default; /* the same in the whole list */
} FoldEnv;

static TExpr *fold(Compiler *c, TExpr *e, FoldEnv *env);
static bool is_for_default(const FoldEnv *env) {
    return env && env->for_default;
}

/* A constant with the properties of k, for the expression e. */
static TExpr *fold_result(Compiler *c, const TExpr *k, const TExpr *e) {
    TExpr *r = copy_texpr(c, k);
    r->t = e->t;
    return r;
}

/* Defaults may reduce a directly called function to a literal, but cannot
   run local declarations or assignments to obtain the value. */
static TExpr *fold_default(Compiler *c, TExpr *e) {
    FoldEnv root = {.for_default = true};
    return fold(c, e, &root);
}

/* The value of a return in tail position. A nested return may replace the value there. Do not
 * reduce a return inside an operand, an argument or an assignment. NULL when a condition is not
 * constant. */
static TExpr *find_returned_value(Compiler *c, TExpr *value, FoldEnv *env) {
    while (value) {
        if (value->k == X_RETURN || value->k == X_PAREN) {
            value = value->a;
        } else if (value->k == X_BLOCK && value->nargs == 1 && !value->flag) {
            value = value->args[0];
        } else if (value->k == X_IF && value->c) {
            TExpr *test = fold(c, value->a, env);
            if (!test || test->k != X_BOOL)
                return NULL;
            value = test->i ? value->b : value->c;
        } else {
            break;
        }
    }
    return value;
}

/* Runs a statement; false when it is not a compile time value. *env grows by the variables it
 * declares, *ret is set by a return, which ends the function. */
static bool fold_run(Compiler *c, TExpr *e, FoldEnv **env, TExpr **ret) {
    switch (e->k) {
    case X_NOP:
        return true;
    case X_BLOCK:
        for (int i = 0; i < e->nargs && !*ret; i++) {
            if (!fold_run(c, e->args[i], env, ret))
                return false;
            if (*ret && i + 1 < e->nargs && is_for_default(*env))
                return false;
        }
        return true;
    case X_RETURN: {
        TExpr *value = is_for_default(*env) ? find_returned_value(c, e->a, *env) : e->a;
        if (!value)
            return false;
        *ret = fold(c, value, *env);
        return *ret != NULL;
    }
    case X_IF: {
        TExpr *test = fold(c, e->a, *env);
        if (!test || test->k != X_BOOL)
            return false;
        if (test->i)
            return fold_run(c, e->b, env, ret);
        return !e->c || fold_run(c, e->c, env, ret);
    }
    case X_VAR: {
        if (is_for_default(*env))
            return false;
        if (c->folding && e->v->inl)
            return true; /* the body is evaluated at the call */
        FoldEnv *entry = ANEW(CA(c), FoldEnv);
        *entry = (FoldEnv){.v = e->v, .val = e->a ? fold(c, e->a, *env) : NULL, .up = *env};
        *env = entry;
        return !e->a || entry->val;
    }
    case X_BINOP: {
        if (is_for_default(*env) || e->op != OP_ASSIGN || e->a->k != X_LOCAL)
            return false;
        TExpr *value = fold(c, e->b, *env);
        if (!value)
            return false;
        for (FoldEnv *q = *env; q; q = q->up) {
            if (q->v == e->a->v) {
                q->val = value;
                return true;
            }
        }
        return false;
    }
    default:
        return is_for_default(*env) ? is_literal(e) : c->folding && fold(c, e, *env);
    }
}

bool is_literal(const TExpr *e) {
    return e->k == X_INT || e->k == X_FLOAT || e->k == X_STRING || e->k == X_BOOL || e->k == X_NULL;
}

/* What a literal looks like in a text; may point into b. NULL for anything else. */
static const char *literal_text(const TExpr *e, char b[48]) {
    switch (e->k) {
    case X_STRING:
        return e->s->s;
    case X_NULL:
        return "null";
    case X_BOOL:
        return e->i ? "true" : "false";
    case X_INT:
        snprintf(b, 48, "%d", (int)e->i);
        return b;
    case X_FLOAT:
        hx_fmt_float(e->f, b);
        return b;
    default:
        return NULL;
    }
}

static TExpr *fold_function(Compiler *c, TExpr *e, FoldEnv *env, TFunc *fn);

/* Math.ceil and Math.floor. Eval reduces a rounded Float modulo 2^31. Only ceil and floor on Float
 * constants in their respective open intervals become Int literals. */
static TExpr *fold_rounding(Compiler *c, TExpr *e, FoldEnv *env, bool up) {
    TExpr *arg = fold(c, e->args[0], env);
    if (!arg || arg->k != X_FLOAT)
        return NULL;
    if (is_const_expr(e->args[0]) && !is_pattern_literal(c, e->args[0], true))
        return NULL;
    double lo = (double)INT32_MIN - (up ? 1.0 : 0.0);
    double hi = (double)INT32_MAX + (up ? 0.0 : 1.0);
    if (!(arg->f > lo && arg->f < hi))
        return NULL;
    return tx_int(c, (int32_t)(up ? ceil(arg->f) : floor(arg->f)), e->pos);
}

static TExpr *fold_std_int(Compiler *c, TExpr *e, FoldEnv *env) {
    TExpr *arg = fold(c, e->args[0], env);
    if (!arg || arg->k == X_INT)
        return arg;
    if (arg->k != X_FLOAT || !(arg->f > -2147483649.0 && arg->f < 2147483648.0))
        return NULL;
    TExpr *r = fold_result(c, arg, e);
    r->k = X_INT;
    r->i = (int32_t)arg->f;
    return r;
}

static TExpr *fold_std_string(Compiler *c, TExpr *e, FoldEnv *env) {
    char buf[48];
    TExpr *arg = fold(c, e->args[0], env);
    if (is_for_default(env) && arg && (arg->k == X_FLOAT || arg->k == X_NULL))
        return NULL;
    const char *text = arg ? literal_text(arg, buf) : NULL;
    if (!text)
        return NULL;
    TExpr *r = fold_result(c, arg, e);
    r->k = X_STRING;
    r->s = ATOM(c, text);
    return r;
}

/* Math.ceil, Math.floor, Std.int, Std.string and inline functions of constants. */
static TExpr *fold_call(Compiler *c, TExpr *e, FoldEnv *env) {
    if (c->k->depth > 100)
        return NULL;
    TExpr *callee = e->a;
    while (callee->k == X_PAREN)
        callee = callee->a;
    if (is_for_default(env)) {
        if (callee->k == X_LOCAL)
            callee = fold(c, callee, env);
        if (!callee)
            return NULL;
        if (callee->k == X_FUNC)
            return fold_function(c, e, env, callee->fn);
    } else if (c->folding && callee->k == X_LOCAL && callee->v->inl) {
        return fold_function(c, e, env, callee->v->inl);
    }
    Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || !f->owner || f->kind != F_METHOD)
        return NULL;
    if (e->nargs == 1 && f->owner->flags & DF_STD && same_type_path(f->owner, "Math")) {
        bool up = !strcmp(f->name->s, "ceil");
        return up || !strcmp(f->name->s, "floor") ? fold_rounding(c, e, env, up) : NULL;
    }
    if (e->nargs == 1 && same_type_path(f->owner, "Std")) {
        if (!strcmp(f->name->s, "int"))
            return fold_std_int(c, e, env);
        if (!strcmp(f->name->s, "string"))
            return fold_std_string(c, e, env);
    }
    if (f->meth != M_INLINE)
        return NULL;
    /* A constant return value alone cannot discard evaluation of the receiver. */
    TExpr *host = callee->a;
    if (host && host->k != X_THIS && host->k != X_LOCAL && !(host->k == X_FIELD && !host->a))
        return NULL;
    type_field_body(c, f);
    if (f->body != BODY_DONE || !f->expr || f->expr->k != X_FUNC)
        return NULL;
    return fold_function(c, e, env, f->expr->fn);
}

/* Runs the body of fn with the arguments of the call e. */
static TExpr *fold_function(Compiler *c, TExpr *e, FoldEnv *env, TFunc *fn) {
    if (is_for_default(env) && (fn->uses_this || e->nargs > fn->nargs))
        return NULL;
    /* Local inline functions can capture variables from the enclosing block. */
    FoldEnv *inner = is_for_default(env) || e->a->k == X_LOCAL ? env : NULL;
    for (int i = 0; i < fn->nargs; i++) {
        const TFunArg *param = &fn->args[i];
        TExpr *value = i < e->nargs ? fold(c, e->args[i], env) : param->def;
        if (value && value->k == X_NULL && param->def)
            value = param->def;
        if (!value) {
            /* An unused pure argument can disappear even if its expression (such as a remainder)
             * would not itself make a valid default. */
            if (is_for_default(env) && i < e->nargs && is_const_expr(e->args[i]) &&
                !uses_var(fn->body, param->v) && fold_const(c, e->args[i]))
                continue;
            return NULL;
        }
        FoldEnv *entry = ANEW(CA(c), FoldEnv);
        *entry = (FoldEnv){param->v, value, inner, is_for_default(env)};
        inner = entry;
    }
    TExpr *ret = NULL;
    c->k->depth++;
    bool ok = fold_run(c, fn->body, &inner, &ret);
    c->k->depth--;
    return ok && ret ? fold_result(c, ret, e) : NULL;
}

/* Whether Haxe turns the operation on two literals into a literal, too. */
static bool is_literal_operation(int op, TExpr *a, TExpr *b) {
    if (op == OP_MOD)
        return false;
    if (op == OP_DIV && ((b->k == X_INT && !b->i) || (b->k == X_FLOAT && !b->f)))
        return false;
    if (a->k == X_STRING || b->k == X_STRING)
        return op != OP_ADD;
    if (a->k != X_INT || b->k != X_INT)
        return true;
    int64_t x = a->i, y = b->i, r = 0;
    if (op == OP_ADD)
        r = x + y;
    else if (op == OP_SUB)
        r = x - y;
    else if (op == OP_MULT)
        r = x * y;
    return r >= INT32_MIN && r <= INT32_MAX;
}

static bool is_number(const TExpr *e, double v) {
    return (e->k == X_INT && e->i == (int)v) || (e->k == X_FLOAT && e->f == v);
}

/* Adding nothing or multiplying by one leaves the other number as it was written. */
static Atom *kept_text(int op, const TExpr *a, const TExpr *b) {
    if (op != OP_ADD && op != OP_SUB && op != OP_MULT)
        return NULL;
    double neutral = op == OP_MULT;
    if (a->k == X_FLOAT && is_number(b, neutral))
        return a->s2;
    if (op != OP_SUB && b->k == X_FLOAT && is_number(a, neutral))
        return b->s2;
    return NULL;
}

static TExpr *fold_unop(Compiler *c, TExpr *e, FoldEnv *env) {
    TExpr *a = fold(c, e->a, env);
    if (!a)
        return NULL;
    TExpr *r = fold_result(c, a, e);
    if (e->op == OP_NEG && a->k == X_INT) {
        r->i = (int32_t)(0u - (uint32_t)a->i);
    } else if (e->op == OP_NEG && a->k == X_FLOAT) {
        r->f = -a->f;
        if (a->s2)
            r->s2 = *a->s2->s == '-' ? ATOM(c, a->s2->s + 1)
                                     : atom_join(c, ATOM(c, "-"), "", a->s2);
    } else if (e->op == OP_NOT && a->k == X_BOOL) {
        r->i = !a->i;
    } else if (e->op == OP_NEGBITS && a->k == X_INT) {
        r->i = ~a->i;
    } else {
        return NULL;
    }
    return r;
}

static bool set_int(TExpr *r, uint32_t bits) {
    r->k = X_INT;
    r->i = (int32_t)bits;
    return true;
}

static bool set_float(TExpr *r, double v) {
    r->k = X_FLOAT;
    r->f = v;
    return true;
}

static bool set_bool(TExpr *r, bool v) {
    r->k = X_BOOL;
    r->i = v;
    return true;
}

/* Stores a op b in r, false when the operator has no constant result. Like the VM: sums wrap
 * around, shifts use the lowest five bits, a division gives a Float and a remainder of zero NaN. */
static bool fold_int_op(TExpr *r, int op, int32_t a, int32_t b) {
    const uint32_t x = (uint32_t)a, y = (uint32_t)b;
    switch (op) {
    case OP_ADD: return set_int(r, x + y);
    case OP_SUB: return set_int(r, x - y);
    case OP_MULT: return set_int(r, x * y);
    case OP_DIV: return set_float(r, (double)a / (double)b);
    case OP_MOD:
        if (!b)
            return set_float(r, (double)NAN);
        return set_int(r, b == -1 ? 0u : (uint32_t)(a % b)); /* INT32_MIN % -1 is undefined in C */
    case OP_AND: return set_int(r, x & y);
    case OP_OR: return set_int(r, x | y);
    case OP_XOR: return set_int(r, x ^ y);
    case OP_SHL: return set_int(r, x << (y & 31));
    case OP_USHR: return set_int(r, x >> (y & 31));
    case OP_SHR: /* a shift of a negative number is left to the compiler by C */
        return set_int(r, (uint32_t)(a >= 0 ? a >> (y & 31) : ~(~a >> (y & 31))));
    case OP_EQ: return set_bool(r, a == b);
    case OP_NEQ: return set_bool(r, a != b);
    case OP_LT: return set_bool(r, a < b);
    case OP_LTE: return set_bool(r, a <= b);
    case OP_GT: return set_bool(r, a > b);
    case OP_GTE: return set_bool(r, a >= b);
    default: return false;
    }
}

/* The same when at least one of the numbers is a Float. */
static bool fold_float_op(TExpr *r, int op, double a, double b) {
    switch (op) {
    case OP_ADD: return set_float(r, a + b);
    case OP_SUB: return set_float(r, a - b);
    case OP_MULT: return set_float(r, a * b);
    case OP_DIV: return set_float(r, a / b);
    case OP_MOD: return set_float(r, fmod(a, b));
    case OP_EQ: return set_bool(r, a == b);
    case OP_NEQ: return set_bool(r, a != b);
    case OP_LT: return set_bool(r, a < b);
    case OP_LTE: return set_bool(r, a <= b);
    case OP_GT: return set_bool(r, a > b);
    case OP_GTE: return set_bool(r, a >= b);
    default: return false;
    }
}

/* At least one of the two is a string: compares two strings or joins them as text. */
static bool fold_string_op(Compiler *c, TExpr *r, int op, const TExpr *a, const TExpr *b) {
    if (a->k == b->k && (op == OP_EQ || op == OP_NEQ))
        return set_bool(r, (a->s == b->s) == (op == OP_EQ));
    if (op != OP_ADD)
        return false;
    char buf_a[48], buf_b[48];
    const char *x = literal_text(a, buf_a), *y = literal_text(b, buf_b);
    if (!x || !y)
        return false;
    size_t nx = a->k == X_STRING ? a->s->len : strlen(x);
    size_t ny = b->k == X_STRING ? b->s->len : strlen(y);
    char *both = arena_alloc(CA(c), nx + ny + 1);
    memcpy(both, x, nx);
    memcpy(both + nx, y, ny);
    r->k = X_STRING;
    r->s = atom_n(c->at, both, nx + ny);
    return true;
}

static TExpr *fold_binop(Compiler *c, TExpr *e, FoldEnv *env) {
    const int op = e->op;
    if (c->folding && op == OP_ASSIGN) {
        TExpr *returned = NULL;
        return fold_run(c, e, &env, &returned) ? fold(c, e->a, env) : NULL;
    }
    if (op == OP_ASSIGN || op & OP_ASSIGN_OP)
        return NULL;
    TExpr *a = fold(c, e->a, env);
    /* the right side may read what only a match has set */
    if (c->folding && a && a->k == X_BOOL && (op == OP_BOOL_AND || op == OP_BOOL_OR)) {
        const bool decided = op == OP_BOOL_AND ? !a->i : a->i != 0;
        return decided ? a : fold(c, e->b, env);
    }
    if (a && op == OP_NULL_COAL)
        return a->k == X_NULL ? fold(c, e->b, env) : a;
    TExpr *b = fold(c, e->b, env);
    if (!a || !b || (is_for_default(env) && !is_literal_operation(op, a, b)))
        return NULL;

    TExpr *r = fold_result(c, a, e);
    r->s2 = kept_text(op, a, b);
    const bool a_number = a->k == X_INT || a->k == X_FLOAT;
    const bool b_number = b->k == X_INT || b->k == X_FLOAT;
    if (a->k == X_INT && b->k == X_INT)
        return fold_int_op(r, op, a->i, b->i) ? r : NULL;
    if (a_number && b_number) {
        const double x = a->k == X_INT ? a->i : a->f, y = b->k == X_INT ? b->i : b->f;
        return fold_float_op(r, op, x, y) ? r : NULL;
    }
    const bool both_bool = a->k == X_BOOL && b->k == X_BOOL;
    if ((op == OP_EQ || op == OP_NEQ) && is_literal(a) && is_literal(b) &&
        (a->k == X_NULL || b->k == X_NULL || both_bool)) {
        const bool same = a->k == b->k && (a->k == X_NULL || !a->i == !b->i);
        set_bool(r, same == (op == OP_EQ));
        return r;
    }
    if (both_bool) {
        if (op != OP_BOOL_AND && op != OP_BOOL_OR)
            return NULL;
        set_bool(r, op == OP_BOOL_AND ? a->i && b->i : a->i || b->i);
        return r;
    }
    if (a->k == X_STRING || b->k == X_STRING)
        return fold_string_op(c, r, op, a, b) ? r : NULL;
    return NULL;
}

/* A match as the typer builds it: vals[0] is the condition of a case, the others set its
 * variables. */
static TExpr *fold_switch(Compiler *c, TExpr *e, FoldEnv *env) {
    if (!c->folding || e->flag2)
        return NULL;
    TExpr *returned = NULL;
    for (int i = 0; i < e->ncases; i++) {
        const TCase *k = &e->cases[i];
        for (int j = 1; j < k->n; j++) {
            if (!fold_run(c, k->vals[j], &env, &returned))
                return NULL;
        }
        TExpr *test = fold(c, k->vals[0], env);
        if (!test || test->k != X_BOOL)
            return NULL;
        if (test->i)
            return fold(c, k->body, env);
    }
    return e->c ? fold(c, e->c, env) : NULL;
}

static TExpr *fold_block(Compiler *c, TExpr *e, FoldEnv *env) {
    if (!c->folding)
        return e->nargs == 1 && !e->flag ? fold(c, e->args[0], env) : NULL;
    TExpr *returned = NULL;
    for (int i = 0; i < e->nargs - 1; i++) {
        if (!fold_run(c, e->args[i], &env, &returned) || returned)
            return NULL;
    }
    return e->nargs ? fold(c, e->args[e->nargs - 1], env) : NULL;
}

static TExpr *fold(Compiler *c, TExpr *e, FoldEnv *env) {
    switch (e->k) {
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
    case X_NULL:
    case X_TYPE:
        return e;
    case X_FUNC:
        return is_for_default(env) ? e : NULL;
    case X_THIS:
        /* Only an instance method or constructor has its own receiver. */
        return is_for_default(env) && c->fn && !c->fn->up && !c->fn->is_static ? e : NULL;
    case X_LOCAL:
        for (const FoldEnv *q = env; q; q = q->up) {
            if (q->v == e->v)
                return q->val;
        }
        return e->v->cval;
    case X_CAST:
        if (e->flag) /* checked at run time */
            return NULL;
        /* fall through */
    case X_PAREN: {
        TExpr *in = fold(c, e->a, env);
        return in ? fold_result(c, in, e) : NULL;
    }
    case X_UNOP:
        return fold_unop(c, e, env);
    case X_BINOP:
        return fold_binop(c, e, env);
    case X_FIELD:
        if (e->fld && e->fld->constant)
            return e->fld->constant;
        if (e->flag == FA_ENUM && e->fld && field_type(c, e->fld)->k != TY_FUN)
            return e;
        return NULL;
    case X_IF: {
        TExpr *test = fold(c, e->a, env);
        if (!test || test->k != X_BOOL || !e->c)
            return NULL;
        return fold(c, test->i ? e->b : e->c, env);
    }
    case X_BLOCK:
        return fold_block(c, e, env);
    case X_SWITCH:
        return fold_switch(c, e, env);
    case X_CALL:
        return fold_call(c, e, env);
    default:
        return NULL;
    }
}

/* e computed from literals, NULL when that is not possible. */
TExpr *fold_const(Compiler *c, TExpr *e) {
    return fold(c, e, NULL);
}

/* The value of an inline variable: blocks, their variables and matches are worked out as well. */
TExpr *fold_value(Compiler *c, TExpr *e) {
    const bool was = c->folding;
    c->folding = true;
    TExpr *r = fold(c, e, NULL);
    c->folding = was;
    return r;
}

/* Whether the value of an inline variable is a literal for patterns as well. Joined text,
 * remainders, sums that overflow and arithmetic on members of an enum abstract remain
 * expressions. top is false for an operand. */
static bool is_pattern_literal(Compiler *c, TExpr *e, bool top) {
    while (e->k == X_PAREN || (e->k == X_CAST && !e->flag))
        e = e->a;
    if (is_literal(e)) {
        /* fld names the inline variable a constant was taken from: ask about its initializer */
        if (!e->fld || !e->fld->expr)
            return true;
        return (top || !(e->fld->flags & FF_ENUM_VALUE)) &&
               is_pattern_literal(c, e->fld->expr, true);
    }
    switch (e->k) {
    case X_UNOP:
        return is_pattern_literal(c, e->a, false);
    case X_BINOP: {
        TExpr *a = fold_value(c, e->a);
        TExpr *b = fold_value(c, e->b);
        if (!a || !b)
            return false;
        if (!is_pattern_literal(c, e->a, false) || !is_pattern_literal(c, e->b, false))
            return false;
        return is_literal_operation(e->op, a, b);
    }
    default:
        return true;
    }
}

/* Whether an inline variable can be used in a pattern like the literal it stands for. */
bool literal_const(Compiler *c, Field *f) {
    return !f->expr || is_pattern_literal(c, f->expr, true);
}
