/* Pattern matching: `switch`, `e.match(p)` and everything about their patterns.
 *
 * type_switch() at the end of the file runs these phases, each with a section of its own:
 *
 *   1. subjects     The switched values are typed and kept in temporaries. `switch [a, b]` has two
 *                   subjects; their types travel together as a TY_FUN without a result (is_tuple).
 *   2. patterns     Every case is typed in the order of the source: its pattern becomes a Pat tree,
 *                   then the guard and the body are typed with the variables the pattern has bound.
 *   3. use          Patterns that no value can reach get a warning.
 *   4. coverage     All cases together become a decision tree. A walk over it finds values that no
 *                   case takes and reports MATCH_INCOMPLETE.
 *   5. lowering     The cases become conditions that are tried one after the other.
 *
 * What runs. Usually each case is one condition: the tests of its pattern, joined by &&, with the
 * assignments of the pattern variables among them where the value is at hand, and the guard at the
 * end. A guard that fails simply lets the next case try, and a guard behind `A | B` is asked again
 * for B. The code generator turns runs of such conditions into tables where it can.
 *
 * In some switches the tests of the source order would choose another case, or run an extractor or
 * a property at another time, than Haxe does. Its decision tree looks at one part of the subject
 * at a time. For these (Tree.ordered) the tree itself becomes code: it leaves the number of the
 * chosen case in a variable and the cases only compare that number.
 *
 * Everything lives in the arena of the compilation. Wrong patterns leave by FAIL. */
#include "typer.h"

#include <stdio.h>
#include <stdlib.h>

typedef enum PKind {
    P_ANY,    /* _ */
    P_VAR,    /* x: takes everything and binds it to v */
    P_BIND,   /* x = sub[0] */
    P_OR,     /* sub[0] | sub[1], both bind the same variables */
    P_TUPLE,  /* one pattern for each of several subjects */
    P_CON,    /* a test, see CKind, then the patterns for its parts */
    P_EXTRACT /* e => sub[0]: v is the `_` that e works on */
} PKind;

/* What a P_CON tests, called its constructor below. */
typedef enum CKind {
    C_CONST,  /* equals the constant e */
    C_ENUM,   /* made by the enum constructor f, sub are its arguments */
    C_STATIC, /* equals the read-only static f, whose value is no constant */
    C_TYPE,   /* equals the type e */
    C_FIELDS, /* has the fields names, which is known, so there is no test */
    C_ARRAY   /* has exactly n elements */
} CKind;

typedef struct Pat Pat;
struct Pat {
    PKind k;
    CKind ck;
    Pos pos;
    Pos at; /* where the value it is held against is said to be */
    Var *v;
    TExpr *e; /* constant, static read, type or extractor */
    Field *f; /* enum constructor or static */
    Atom **names;
    int *rank; /* where the type declares each of the names */
    Pat **sub;
    int n;
    Type *t; /* extractor result */
};

typedef VEC(Pat *) PatVec;
typedef VEC(Var *) VarVec;

/* ---- typing patterns ---- */

typedef struct PatternLocal {
    Atom *name;
    Var *v;
    Pos pos;
} PatternLocal;

typedef VEC(PatternLocal) PatternLocals;

/* Type parameters and the unknown types that stand for them while a case is typed. */
typedef struct OpenedParams {
    TParams *params;
    Type **monos;
} OpenedParams;

enum { MAX_OPENED_SCOPES = 32 };

typedef struct PCtx {
    Compiler *c;
    PatternLocals *bound;       /* variables of this alternative so far */
    PatternLocals *first_bound; /* right of `|`: those of the left side, which have to come again */
    Local *outer;               /* what extractors see: the locals around the switch */
    VarVec *vars;               /* every variable of the case, for its declarations */
    bool postfix;               /* e.match(p) binds nothing */
    bool reif;                  /* a macro pattern: positions are not compared */
    Pos subject;                /* of the case, for patterns that do not fit an Any */
    const OpenedParams *scopes; /* parameters of the enclosing functions and classes */
    int nscopes;
    VEC(OpenedParams) ctors; /* parameters of the generic constructors met */
} PCtx;

static Pat *type_pattern(PCtx *x, Expr *e, Type *t);

static Pat *new_pattern(Compiler *c, PKind k, Pos p) {
    Pat *r = ANEW(CA(c), Pat);
    r->k = k;
    r->pos = p;
    return r;
}

static Pat **new_subpatterns(Compiler *c, int n) {
    return arena_alloc(CA(c), sizeof(Pat *) * (size_t)(n + 1));
}

static Pat *new_const_pattern(Compiler *c, TExpr *value, Pos p) {
    Pat *r = new_pattern(c, P_CON, p);
    r->ck = C_CONST;
    r->e = value;
    return r;
}

static _Noreturn void reject_pattern(Compiler *c, Expr *e) {
    FAIL(c, ERR_PATTERN, e->pos, MSG_PATTERN_UNKNOWN, expr_text(c, e));
}

static PatternLocal *find_pattern_local(PatternLocals *locals, Atom *name) {
    if (!locals)
        return NULL;
    for (int i = 0; i < locals->n; i++) {
        if (locals->v[i].name == name)
            return &locals->v[i];
    }
    return NULL;
}

/* The variable a name in a pattern binds. Right of `|` it is the one the left side declared. */
static Var *bind_name(PCtx *x, Atom *name, Type *t, Pos p, bool is_final) {
    Compiler *c = x->c;
    if (x->postfix)
        FAIL(c, ERR_PATTERN, p, "Pattern variables are not allowed in .match patterns");
    const PatternLocal *earlier = find_pattern_local(x->bound, name);
    if (earlier)
        FAIL(c, ERR_PATTERN, earlier->pos, MSG_PATTERN_BOUND_TWICE, name->s);

    Var *v;
    if (x->first_bound) {
        const PatternLocal *first = find_pattern_local(x->first_bound, name);
        if (!first)
            FAIL(c, ERR_PATTERN, p, MSG_PATTERN_NOT_BOUND, name->s);
        v = first->v;
        unify_pattern(c, t, v->type, first->pos);
    } else {
        v = add_local(c, name, t, p);
        v->declared = true;
        VPUSH(CA(c), x->vars, v);
    }
    if (is_final)
        v->is_final = true;
    PatternLocal local = {name, v, p};
    VPUSH(CA(c), x->bound, local);
    return v;
}

/* Parentheses and conversions without a test at run time. */
static TExpr *strip_casts(TExpr *e) {
    while (e->k == X_PAREN || (e->k == X_CAST && !e->flag))
        e = e->a;
    return e;
}

/* Reads a typed expression as a constant pattern. NULL: not constant, *mutable: it is a field, but
 * one that may change. */
static Pat *read_constant(Compiler *c, TExpr *e, bool *mutable) {
    e = strip_casts(e);
    Pat *p = new_pattern(c, P_CON, e->pos);
    p->ck = C_CONST;
    p->e = e;
    switch (e->k) {
    case X_THIS: /* its type is checked first, then make_constructor_test() rejects it */
        return p;
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
    case X_NULL:
        /* the value of an inline variable counts only if it was written as a literal */
        return e->fld && !literal_const(c, e->fld) ? NULL : p;
    case X_TYPE:
        p->ck = C_TYPE;
        return p;
    case X_UNOP:
        p->e = fold_const(c, e);
        return p->e ? p : NULL;
    case X_FIELD: {
        Field *f = e->fld;
        if (e->flag == FA_ENUM) {
            p->ck = C_ENUM;
            p->e = NULL;
            p->f = f;
            warn_used(c, f, e->pos);
            return p;
        }
        bool fixed = e->flag == FA_STATIC && f && f->kind == F_VAR &&
                     (f->write == ACC_NEVER || f->flags & (FF_FINAL | FF_ENUM_VALUE));
        if (!fixed) {
            *mutable = true;
            return NULL;
        }
        if (f->constant) {
            p->e = f->constant;
            return p;
        }
        p->ck = C_STATIC;
        p->f = f;
        return p;
    }
    default:
        return NULL;
    }
}

/* An expression typed under attempt(), which undoes everything when it fails. */
typedef struct TypeTry {
    Expr *e;
    Type *t;
    Atom *name;
    TExpr *typed;
} TypeTry;

static void try_expression(Compiler *c, void *ud) {
    TypeTry *q = ud;
    q->typed = type_expr(c, q->e, WTYPE(q->t));
}

/* The name as a static of the expected type. */
static void try_static(Compiler *c, void *ud) {
    TypeTry *q = ud;
    Type *t = ty_follow(c, q->t);
    if (t->k != TY_INST)
        FAIL(c, ERR_NAME_UNKNOWN, q->e->pos, "no type");
    TExpr *host = type_type(c, t->i.d, q->e->pos);
    q->typed = type_field_access(c, host, q->name, q->e->pos);
}

/* Class<?> or Enum<?>, the type of d as a value. NULL if it has none at run time. */
static Type *type_of_declaration(Compiler *c, Decl *d) {
    for (int i = 0; i < 20 && d->k == D_TYPEDEF; i++) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        if (t->k != TY_INST)
            return NULL;
        d = t->i.d;
    }
    if (d->k == D_ENUM)
        return ty_inst1(c, c->d_enum, ty_mono(c));
    bool runtime_abstract =
        d->k == D_ABSTRACT && (meta_has(d->meta, ":runtimeValue") || d->flags & DF_STD);
    if (d->k == D_CLASS || d->k == D_INTERFACE || runtime_abstract)
        return ty_inst1(c, c->d_class, ty_mono(c));
    return NULL;
}

/* Types e as a constant of type t. NULL if it is none, or with quiet also if it cannot be typed. */
static Pat *type_constant_pattern(PCtx *x, Expr *e, Type *t, bool *mutable, bool quiet) {
    Compiler *c = x->c;
    TypeTry q = {.e = e, .t = t};
    bool untyped = c->typing.untyped;
    c->typing.untyped = true;
    bool ok = true;
    if (quiet)
        ok = attempt(c, try_expression, &q);
    else
        try_expression(c, &q);
    c->typing.untyped = untyped;
    if (!ok)
        return NULL;

    Pat *p = read_constant(c, q.typed, mutable);
    if (!p)
        return NULL;
    Type *found = q.typed->t;
    if (p->ck == C_TYPE) {
        found = type_of_declaration(c, p->e->d);
        if (!found)
            FAIL(c, ERR_PATTERN, e->pos, "Cannot use this type as a value");
    }
    unify_pattern(c, found, t, e->pos);
    p->pos = e->pos;
    return p;
}

static bool starts_lower_case(const char *s) {
    while (*s == '_')
        s++;
    return !*s || (*s >= 'a' && *s <= 'z') || *s == '`';
}

/* Parameters that the pattern has settled nothing about are themselves again. */
static void close_params(Compiler *c, const OpenedParams *opened, int n) {
    for (int i = 0; i < n; i++) {
        const TParams *params = opened[i].params;
        for (int k = 0; k < params->n; k++) {
            Type *mono = ty_resolve(opened[i].monos[k]);
            if (mono->k == TY_MONO)
                ty_bind(c, mono, params->v[k].t);
        }
    }
}

static bool is_tuple(Type *t) {
    return t->k == TY_FUN && !t->fn.ret;
}

/* A name that almost is one of the values of t. */
static void warn_typo(Compiler *c, const char *s, Type *t, Pos p, bool field) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || !(t->i.d->k == D_ENUM || t->i.d->flags & DF_ENUM_ABSTRACT))
        return;
    const Decl *d = t->i.d;
    VEC(Atom *) names = {0};
    for (int i = 0; i < d->statics.n; i++) {
        const Field *f = d->statics.v[i];
        if (d->k == D_ENUM ? f->kind == F_CTOR : (f->flags & FF_ENUM_VALUE) != 0)
            VPUSH(CA(c), &names, f->name);
    }
    int n;
    const char *prefix = field ? hx_join(c->k, d->path->s, ".", "") : "";
    const char *near = hx_similar(c->k, s, names.v, names.n, prefix, &n);
    if (!n)
        return;
    if (field)
        warn(c, c->sc, WARN_TYPER, p, "Potential typo detected (expected similar values are %s)",
             near);
    else
        warn(c, c->sc, WARN_TYPER, p,
             "Potential typo detected (expected similar values are %s). "
             "Consider using `var %s` instead",
             near, s);
}

/* Takes back what looking up a name at p has said about deprecated fields since the mark. Notes from
 * elsewhere stay: the lookup may have typed the body of another field, which happens only once. */
static void drop_lookup_warnings(Compiler *c, int mark, Pos p) {
    Core *k = c->k;
    int kept = mark;
    for (int i = mark; i < k->notes.n; i++) {
        Note q = k->notes.v[i];
        bool same_place = q.pos.f == p.f && q.pos.lo == p.lo && q.pos.hi == p.hi;
        if (!same_place || !q.warning || strcmp(q.code, WARN_DEPRECATED))
            k->notes.v[kept++] = q;
    }
    k->notes.n = kept;
}

/* A plain name. In this order: `_`, a constant that is in scope or that the expected type makes
 * visible, a static of the expected type, a new variable. */
static Pat *type_ident_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    const char *s = e->name->s;
    Type *tuple = is_tuple(t) ? t : ty_follow(c, t);
    if (is_tuple(tuple)) {
        if (strcmp(s, "_"))
            FAIL(c, ERR_PATTERN, e->pos, "Cannot bind matched tuple to variable, use _ instead");
        Pat *p = new_pattern(c, P_TUPLE, e->pos);
        p->n = tuple->fn.n;
        p->sub = new_subpatterns(c, p->n);
        for (int i = 0; i < p->n; i++)
            p->sub[i] = new_pattern(c, P_ANY, e->pos);
        return p;
    }
    if (!strcmp(s, "_"))
        return new_pattern(c, P_ANY, e->pos);

    bool mutable = false;
    int mark = c->k->notes.n;
    Pat *p = type_constant_pattern(x, e, t, &mutable, true);
    if (p)
        return p;
    TypeTry q = {.e = e, .t = t, .name = e->name};
    if (attempt(c, try_static, &q)) {
        p = read_constant(c, q.typed, &mutable);
        if (p)
            return p;
    }
    drop_lookup_warnings(c, mark, e->pos); /* it names a new variable, not the field found */

    /* typed once more for its error message */
    if (!strcmp(s, "this") || !strcmp(s, "super") || !strcmp(s, "abstract"))
        type_expr(c, e, WTYPE(t));
    if (!strcmp(s, "super"))
        FAIL(c, ERR_INVALID_VALUE, e->pos, MSG_SUPER_AS_VALUE);
    if (*s != '_' && !starts_lower_case(s))
        FAIL(c, ERR_NAME_UNKNOWN, e->pos,
             "Unknown identifier : %s, pattern variables must be lower-case or with `var ` prefix",
             s);
    warn_typo(c, s, t, e->pos, false);
    p = new_pattern(c, P_VAR, e->pos);
    p->v = bind_name(x, e->name, t, e->pos, false);
    return p;
}

/* A field that a structure pattern may name. */
typedef struct KnownField {
    Field *f;
    Type *t;
    Atom *name;
} KnownField;

typedef VEC(KnownField) KnownFields;

/* only: the names that @:forward(...) lets through, NULL for all of them. */
static void add_known_field(Compiler *c, KnownFields *known, Field *f, Type *t, Atom **only,
                            int nonly) {
    if (only) {
        bool listed = false;
        for (int i = 0; i < nonly; i++)
            listed |= only[i] == f->name;
        if (!listed)
            return;
    }
    for (int i = 0; i < known->n; i++) {
        if (known->v[i].name != f->name)
            continue;
        /* a later declaration takes its place at the end */
        memmove(known->v + i, known->v + i + 1, sizeof *known->v * (size_t)(known->n - i - 1));
        known->n--;
        break;
    }
    KnownField field = {f, t, f->name};
    VPUSH(CA(c), known, field);
}

/* The fields of t from the root of its class hierarchy downwards. Their places give Pat.rank, the
 * order in which a decision tree reads them. whole: the type to name in the error message. */
static void collect_known_fields(Compiler *c, KnownFields *known, Type *t, Atom **only, int nonly,
                                 Pos p, Type *whole) {
    t = ty_follow(c, t);
    if (t->k == TY_ANON) {
        Field **fields = named_fields(c, t->an);
        for (int i = 0; i < t->an->f.n; i++)
            add_known_field(c, known, fields[i], field_type(c, fields[i]), only, nonly);
        return;
    }
    if (t->k != TY_INST || t->i.d->k == D_ENUM || t->i.d->k == D_PARAM ||
        (t->i.d->k == D_ABSTRACT && t->i.d->flags & DF_CORE))
        FAIL(c, ERR_PATTERN, p, "Cannot field-match against %s", ty_str(c, whole));

    Decl *d = t->i.d;
    ensure(c, d, PH_FIELDS);
    if (d->k == D_ABSTRACT) {
        const Meta *forward = meta_find(d->meta, ":forward");
        if (forward && d->under) {
            VEC(Atom *) names = {0};
            for (int i = 0; i < forward->params.n; i++) {
                if (forward->params.v[i]->k == E_IDENT)
                    VPUSH(CA(c), &names, forward->params.v[i]->name);
            }
            Type *under = ty_apply(c, &d->params, t->i.p, d->under);
            collect_known_fields(c, known, under, names.n ? names.v : only,
                                 names.n ? names.n : nonly, p, whole);
        }
    } else if (d->super) {
        Type *super = ty_apply(c, &d->params, t->i.p, d->super);
        collect_known_fields(c, known, super, only, nonly, p, whole);
    }
    for (int i = 0; i < d->fields.n; i++) {
        Field *f = d->fields.v[i];
        if (d->k == D_ABSTRACT || can_access(c, d, f, t))
            add_known_field(c, known, f, field_type_in(c, f, t), only, nonly);
    }
}

/* [a, b]: the subjects of `switch [x, y]`, or an array of this length. An abstract with a single
 * `from` is matched as the type that it comes from. */
static Pat *type_array_pattern(PCtx *x, Expr *e, Type *t, int depth) {
    Compiler *c = x->c;
    if (!is_tuple(t))
        t = ty_follow(c, t);
    if (is_tuple(t)) {
        Pat *p = new_pattern(c, P_TUPLE, e->pos);
        p->n = t->fn.n;
        p->sub = new_subpatterns(c, p->n);
        for (int i = 0; i < p->n; i++) {
            if (i >= e->args.n)
                FAIL(c, ERR_PATTERN, e->pos, MSG_NOT_ENOUGH_ARGUMENTS);
            p->sub[i] = type_pattern(x, e->args.v[i], t->fn.a[i].t);
        }
        if (e->args.n > p->n)
            FAIL(c, ERR_PATTERN, e->args.v[p->n]->pos, MSG_TOO_MANY_ARGUMENTS);
        return p;
    }
    if (t->k == TY_DYN || (t->k == TY_INST && t->i.d == c->d_array)) {
        Type *element = t->k == TY_DYN ? t : t->i.p[0];
        Pat *p = new_pattern(c, P_CON, e->pos);
        p->ck = C_ARRAY;
        p->n = e->args.n;
        p->sub = new_subpatterns(c, p->n);
        for (int i = 0; i < p->n; i++)
            p->sub[i] = type_pattern(x, e->args.v[i], element);
        return p;
    }
    if (t->k == TY_INST && t->i.d->k == D_ABSTRACT && depth < 10) {
        Decl *d = t->i.d;
        ensure(c, d, PH_FIELDS);
        if (d->from.n == 1 && d->from.v[0].t) {
            Type *from = ty_apply(c, &d->params, t->i.p, d->from.v[0].t);
            return type_array_pattern(x, e, from, depth + 1);
        }
    }
    reject_pattern(c, e);
}

static bool is_any_type(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    return t->k == TY_INST && t->i.d == c->d_any;
}

static bool is_wild_ident(Expr *e) {
    return e->k == E_IDENT && !strcmp(e->name->s, "_");
}

/* Ctor(a, b): an enum constructor with arguments. Its result has to be the matched type, which may
 * settle type parameters of the enclosing function (generalized algebraic data types). */
static Pat *type_call_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    TExpr *callee = strip_casts(type_expr(c, e->a, WTYPE(t)));
    Type *ft = ty_follow(c, callee->t);
    if (callee->k != X_FIELD || callee->flag != FA_ENUM || ft->k != TY_FUN)
        reject_pattern(c, e);
    Field *ctor = callee->fld;
    if (ctor->params.n) {
        Type **monos;
        Type *own = inst_params(c, &ctor->params, field_type(c, ctor), &monos);
        ft = ty_follow(c, inst_params(c, &ctor->owner->params, own, NULL));
        VPUSH(CA(c), &x->ctors, ((OpenedParams){&ctor->params, monos}));
    }
    unify_pattern(c, ft->fn.ret, t, e->pos);

    Pat *p = new_pattern(c, P_CON, e->a->pos);
    p->ck = C_ENUM;
    p->f = ctor;
    warn_used(c, ctor, callee->pos);
    p->n = ft->fn.n;
    p->sub = new_subpatterns(c, p->n);
    int given = e->args.n, used = 0;
    for (int i = 0; i < p->n; i++) {
        if (used >= given) {
            if (!ft->fn.a[i].opt)
                FAIL(c, ERR_PATTERN, e->pos, MSG_NOT_ENOUGH_ARGUMENTS);
            p->sub[i] = new_pattern(c, P_ANY, e->pos);
            continue;
        }
        Expr *arg = e->args.v[used];
        if (used == given - 1 && is_wild_ident(arg)) {
            /* a final _ stands for all remaining arguments */
            p->sub[i] = new_pattern(c, P_ANY, arg->pos);
            if (i == p->n - 1)
                used++;
            continue;
        }
        p->sub[i] = type_pattern(x, arg, ft->fn.a[i].t);
        used++;
    }
    bool only_wild_left = used == given - 1 && is_wild_ident(e->args.v[used]) && p->n;
    if (used < given && !only_wild_left)
        FAIL(c, ERR_PATTERN, e->pos, MSG_TOO_MANY_ARGUMENTS);
    return p;
}

/* Syntax for a typed constant, NULL for anything else. */
Expr *typed_literal(Compiler *c, TExpr *t) {
    t = strip_casts(t);
    switch (t->k) {
    case X_NULL:
        return mk_ident(c->k, "null", t->pos);
    case X_BOOL:
        return mk_ident(c->k, t->i ? "true" : "false", t->pos);
    case X_STRING: {
        Expr *e = mk_expr(c->k, E_STRING, t->pos);
        e->name = t->s;
        return e;
    }
    case X_INT:
    case X_FLOAT: {
        Expr *e = mk_expr(c->k, t->k == X_INT ? E_INT : E_FLOAT, t->pos);
        char digits[48];
        if (t->k == X_INT)
            snprintf(digits, sizeof digits, "%d", (int)t->i);
        else
            hx_digits(t->f, 17, digits);
        e->name = ATOM(c, digits);
        return e;
    }
    default:
        return NULL;
    }
}

/* 1, -1.5, "text". Interpolated strings are no constants. */
static Pat *type_literal_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    Pos p = e->pos;
    if (e->k == E_STRING && e->flag && format_string(c, e)->k != E_STRING)
        FAIL(c, ERR_PATTERN, ((Pos){p.f, p.lo + 1, p.hi - 1}),
             "String interpolation is not allowed in case patterns");
    TExpr *value = type_expr(c, e, WVAL);
    if (!is_any_type(c, t))
        unify_pattern(c, value->t, t, p);
    return new_const_pattern(c, value, p);
}

static Pat *type_negative_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    if (e->op != OP_NEG || (e->a->k != E_INT && e->a->k != E_FLOAT))
        reject_pattern(c, e);
    TExpr *value = fold_const(c, type_expr(c, e, WVAL));
    if (!value)
        reject_pattern(c, e);
    unify_pattern(c, value->t, t, e->pos);
    return new_const_pattern(c, value, e->pos);
}

static Pat *type_field_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    bool mutable = false;
    Pat *p = type_constant_pattern(x, e, t, &mutable, false);
    if (p)
        return p;
    if (!mutable)
        reject_pattern(c, e);
    warn_typo(c, e->name->s, t, e->pos, true);
    FAIL(c, ERR_INVALID_DECLARATION, e->pos,
         "Only inline or read-only (default, never) fields can be used as a pattern");
}

/* Fields of haxe.macro.Expr that say where something was written. */
static bool is_position_field(const Atom *name) {
    return !strcmp(name->s, "pos") || !strcmp(name->s, "posPath") || !strcmp(name->s, "namePos");
}

/* { a: p, b: q } */
static Pat *type_structure_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    if (is_tuple(t))
        reject_pattern(c, e);
    KnownFields known = {0};
    collect_known_fields(c, &known, t, NULL, 0, e->pos, t);

    int nfields = e->fields.n;
    size_t room = (size_t)(nfields + known.n + 1);
    Pat *p = new_pattern(c, P_CON, e->pos);
    p->ck = C_FIELDS;
    p->names = arena_alloc(CA(c), sizeof *p->names * room);
    p->sub = arena_alloc(CA(c), sizeof *p->sub * room);
    p->rank = arena_alloc(CA(c), sizeof *p->rank * room);
    for (int i = 0; i < nfields; i++) {
        const ObjField *f = &e->fields.v[i];
        const KnownField *hit = NULL;
        for (int j = 0; j < known.n; j++) {
            if (known.v[j].name == f->name)
                hit = &known.v[j];
        }
        if (!hit)
            FAIL(c, ERR_FIELD_NOT_FOUND, f->e->pos, MSG_NO_FIELD, ty_str(c, t), f->name->s);
        if (x->reif && is_position_field(f->name))
            continue;
        p->names[p->n] = f->name;
        p->rank[p->n] = (int)(hit - known.v);
        p->sub[p->n++] = type_pattern(x, f->e, hit->t);
    }
    /* every property of the value is read, asked for or not */
    for (int j = 0; j < known.n; j++) {
        const KnownField *property = &known.v[j];
        if (property->f->kind != F_VAR || property->f->read != ACC_CALL)
            continue;
        bool named = false;
        for (int i = 0; i < p->n; i++)
            named |= p->names[i] == property->name;
        if (named || (x->reif && is_position_field(property->name)))
            continue;
        p->names[p->n] = property->name;
        p->rank[p->n] = j;
        p->sub[p->n++] = new_pattern(c, P_ANY, e->pos);
    }
    return p;
}

/* a | b. Both sides bind the same names: the left side declares the variables, the right side has
 * to find each of them again. */
static Pat *type_or_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    PatternLocals left_bound = {0}, right_bound = {0};
    PCtx left = *x, right = *x;
    left.bound = &left_bound;
    right.bound = &right_bound;

    Pat *p = new_pattern(c, P_OR, e->pos);
    p->n = 2;
    p->sub = new_subpatterns(c, 2);
    p->sub[0] = type_pattern(&left, e->a, t);
    right.first_bound = &left_bound;
    p->sub[1] = type_pattern(&right, e->b, t);

    for (int i = 0; i < left_bound.n; i++) {
        PatternLocal local = left_bound.v[i];
        if (!find_pattern_local(&right_bound, local.name))
            FAIL(c, ERR_PATTERN, local.pos, MSG_PATTERN_NOT_BOUND, local.name->s);
        if (find_pattern_local(x->bound, local.name))
            FAIL(c, ERR_PATTERN, local.pos, MSG_PATTERN_BOUND_TWICE, local.name->s);
        VPUSH(CA(c), x->bound, local);
    }
    return p;
}

/* x = p */
static Pat *type_bind_pattern(PCtx *x, Expr *e, Type *t) {
    Expr *name = e->a;
    while (name->k == E_PAREN)
        name = name->a;
    if (name->k != E_IDENT)
        reject_pattern(x->c, e);
    Pat *p = new_pattern(x->c, P_BIND, e->pos);
    p->v = bind_name(x, name->name, t, name->pos, false);
    p->n = 1;
    p->sub = new_subpatterns(x->c, 1);
    p->sub[0] = type_pattern(x, e->b, t);
    return p;
}

/* f(_) => p. The expression sees the locals around the switch and `_`, but not the variables of the
 * pattern, and it sees the declared type parameters, not what patterns made of them. */
static Pat *type_extractor_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    Local *locals = c->locals;
    c->locals = x->outer;
    Var *v = add_local(c, ATOM(c, "_"), is_tuple(t) ? c->t_dyn : t, e->pos);
    v->declared = true;
    VPUSH(CA(c), x->vars, v);
    Pat *p = new_pattern(c, P_EXTRACT, e->pos);

    VEC(Type *) closed = {0};
    for (int i = 0; i < x->nscopes; i++) {
        const OpenedParams *scope = &x->scopes[i];
        for (int k = 0; k < scope->params->n; k++) {
            Type *mono = ty_resolve(scope->monos[k]);
            if (mono->k != TY_MONO)
                continue;
            ty_bind(c, mono, scope->params->v[k].t);
            VPUSH(CA(c), &closed, mono);
        }
    }
    p->e = type_expr(c, e->a, WVAL);
    for (int i = 0; i < closed.n; i++)
        closed.v[i]->m.link = NULL;
    check_value(c, p->e);
    c->locals = locals;

    p->v = v;
    p->t = p->e->t;
    p->n = 1;
    p->sub = new_subpatterns(c, 1);
    p->sub[0] = type_pattern(x, e->b, p->e->t);
    return p;
}

/* Turns the expression e into a pattern for values of type t. Pattern syntax is expression syntax,
 * so every kind of expression that means nothing here is rejected. */
static Pat *type_pattern(PCtx *x, Expr *e, Type *t) {
    Compiler *c = x->c;
    if (e->k == E_TYPED) { /* a macro has put a typed expression here */
        Expr *literal = typed_literal(c, e->typed);
        if (literal)
            e = literal;
    }
    Pos p = e->pos;
    Pat *r;
    hx_enter(c->k, p);
    switch ((EKind)e->k) {
    case E_PAREN:
        r = type_pattern(x, e->a, t);
        break;
    case E_CAST:
        if (e->t)
            reject_pattern(c, e);
        r = type_pattern(x, e->a, t);
        break;
    case E_CHECKTYPE: { /* (macro e : Expr) */
        if (e->t->k != CT_PATH || strcmp(e->t->path.name->s, "Expr"))
            reject_pattern(c, e);
        bool reif = x->reif;
        x->reif = true;
        r = type_pattern(x, e->a, t);
        x->reif = reif;
        break;
    }
    case E_MACRO:
        r = type_pattern(x, macro_pattern(c, e), t);
        break;
    case E_INT:
    case E_FLOAT:
    case E_STRING:
        r = type_literal_pattern(x, e, t);
        break;
    case E_UNOP:
        r = type_negative_pattern(x, e, t);
        break;
    case E_IDENT:
        r = type_ident_pattern(x, e, t);
        break;
    case E_FIELD:
        r = type_field_pattern(x, e, t);
        break;
    case E_VARS: { /* var x, final x */
        if (e->vars.n != 1 || e->vars.v[0].type || e->vars.v[0].init)
            reject_pattern(c, e);
        const VarDecl *var = &e->vars.v[0];
        r = new_pattern(c, P_VAR, p);
        r->v = bind_name(x, var->name, t, var->pos, var->is_final);
        break;
    }
    case E_CALL:
        r = type_call_pattern(x, e, t);
        break;
    case E_ARRAYDECL:
        if (is_any_type(c, t))
            FAIL(c, ERR_PATTERN, x->subject.f ? x->subject : p, MSG_PATTERN_TYPE);
        r = type_array_pattern(x, e, t, 0);
        break;
    case E_BLOCK:
        if (e->args.n)
            reject_pattern(c, e);
        FAIL(c, ERR_PATTERN, p, "Unrecognized pattern: { }");
    case E_OBJECT:
        r = type_structure_pattern(x, e, t);
        break;
    case E_BINOP:
        if (e->op == OP_OR)
            r = type_or_pattern(x, e, t);
        else if (e->op == OP_ASSIGN)
            r = type_bind_pattern(x, e, t);
        else if (e->op == OP_ARROW)
            r = type_extractor_pattern(x, e, t);
        else
            reject_pattern(c, e);
        break;
    default:
        reject_pattern(c, e);
    }
    hx_leave(c->k);
    if (r->k == P_CON && r->ck == C_ENUM && is_any_type(c, t))
        FAIL(c, ERR_PATTERN, x->subject.f ? x->subject : p, MSG_PATTERN_TYPE);
    return r;
}

/* ---- questions about patterns ---- */

static Pat *strip_names(Pat *p) {
    while (p->k == P_BIND)
        p = p->sub[0];
    return p;
}

/* Takes every value of its subject. */
static bool is_wild(Pat *p) {
    p = strip_names(p);
    return p->k == P_ANY || p->k == P_VAR;
}

static bool is_null_pattern(Pat *p) {
    return p->k == P_CON && p->ck == C_CONST && p->e->k == X_NULL;
}

/* As is_wild(), and for a whole case: `Blue, _` takes everything too, so does [a, _]. */
static bool takes_everything(Pat *p) {
    p = strip_names(p);
    if (p->k == P_OR)
        return takes_everything(p->sub[0]) || takes_everything(p->sub[1]);
    if (p->k != P_TUPLE)
        return is_wild(p);
    for (int i = 0; i < p->n; i++) {
        if (!takes_everything(p->sub[i]))
            return false;
    }
    return true;
}

static bool has_null_pattern(Pat *p) {
    if (is_null_pattern(p))
        return true;
    for (int i = 0; i < p->n; i++) {
        if (has_null_pattern(p->sub[i]))
            return true;
    }
    return false;
}

static bool has_extractor(Pat *p) {
    if (p->k == P_EXTRACT)
        return true;
    for (int i = 0; i < p->n; i++) {
        if (has_extractor(p->sub[i]))
            return true;
    }
    return false;
}

/* Do the two patterns ask the same question? Then one test of the value answers both. */
static bool is_same_constructor(Pat *a, Pat *b) {
    if (a->ck != b->ck)
        return false;
    switch (a->ck) {
    case C_CONST:
        return a->e->k == X_THIS ? b->e->k == X_THIS : same_const(a->e, b->e);
    case C_ENUM:
    case C_STATIC:
        return a->f == b->f;
    case C_TYPE:
        /* A type expression is a fresh pattern, even when the declaration is the same. It has its
         * own guard and its own fallback, see order_type_branches(). */
        return a->e == b->e;
    case C_FIELDS:
        return true;
    case C_ARRAY:
        return a->n == b->n;
    }
    return false;
}

/* ---- subjects ---- */

/* The value a pattern is held against: a switched value or a part of one. */
typedef struct Subject {
    TExpr *e;
    struct Subject *up; /* the value this is a part of, NULL for a switched value */
    Field *ctor;        /* part of an enum value: its constructor */
    Atom *field;        /* part of a structure: the name of the field */
    int index;          /* of the argument, array element or switched value */
    bool tuple;         /* one of several switched values */
} Subject;

/* The argument with this index of a value that was made by ctor. */
static TExpr *read_enum_argument(Compiler *c, Subject *s, Field *ctor, int index, Pos pos) {
    Type *ft = ty_follow(c, inst_params(c, &ctor->params, field_type(c, ctor), NULL));
    Decl *owner = ctor->owner;
    Type *owner_type = ty_inst_monos(c, owner);
    ft = ty_follow(c, ty_apply(c, &owner->params, owner_type->i.p, ft));
    ty_unify_quiet(c, s->e->t, owner_type);
    ty_unify_quiet(c, ft->fn.ret, s->e->t);

    bool declared = ft->k == TY_FUN && index < ft->fn.n;
    TExpr *e = tx(c, X_ENUM_PARAM, declared ? ft->fn.a[index].t : c->t_dyn, pos);
    e->a = s->e;
    e->fld = ctor;
    e->i = index;
    return e;
}

/* The subject for the i-th subpattern of p. */
static Subject *part_subject(Compiler *c, Subject *s, Pat *p, int i) {
    Subject *part = ANEW(CA(c), Subject);
    Pos pos = s->e->pos;
    if (p->sub[i])
        pos = p->sub[i]->at.f ? p->sub[i]->at : p->sub[i]->pos;
    part->up = s;
    if (p->ck == C_ENUM) {
        part->e = read_enum_argument(c, s, p->f, i, pos);
        part->ctor = p->f;
        part->index = i;
    } else if (p->ck == C_FIELDS) {
        part->e = type_field_access(c, s->e, p->names[i], s->e->pos);
        part->field = p->names[i];
    } else {
        Type *t = ty_under(c, s->e->t);
        Type *element = t->k == TY_INST && t->i.d == c->d_array ? t->i.p[0] : c->t_dyn;
        part->e = array_access_raw(c, s->e, tx_int(c, i, pos), element, s->e->pos);
        part->index = i;
    }
    return part;
}

/* Names the part of the switched value a subject stands for. collect_null_places() spells the same
 * names from the side of the patterns. */
static const char *describe_subject_path(Compiler *c, Subject *s) {
    if (!s->up)
        return hx_sprintf(c->k, "%d", s->index);
    const char *up = describe_subject_path(c, s->up);
    if (s->field)
        return hx_sprintf(c->k, "%s.%s", up, s->field->s);
    return hx_sprintf(c->k, "%s:%s:%d", up, s->ctor ? s->ctor->name->s : "", s->index);
}

/* TypingState.null_places: the parts that some pattern compares with null. There a test for
 * anything else has to exclude null first. */
static void collect_null_places(Compiler *c, Pat *p, const char *at) {
    if (is_null_pattern(p)) {
        VPUSH(CA(c), &c->typing.null_places, ATOM(c, at));
        return;
    }
    if (p->k == P_EXTRACT)
        return; /* its pattern looks at another value */
    for (int i = 0; i < p->n; i++) {
        if (!p->sub[i])
            continue;
        const char *part = at;
        if (p->k == P_TUPLE)
            part = hx_sprintf(c->k, "%d", i);
        else if (p->k == P_CON && p->ck == C_FIELDS)
            part = hx_sprintf(c->k, "%s.%s", at, p->names[i]->s);
        else if (p->k == P_CON)
            part = hx_sprintf(c->k, "%s:%s:%d", at, p->ck == C_ENUM ? p->f->name->s : "", i);
        collect_null_places(c, p->sub[i], part);
    }
}

static bool is_null_place(Compiler *c, Subject *s) {
    if (!c->typing.null_places.n)
        return false;
    const Atom *place = ATOM(c, describe_subject_path(c, s));
    for (int i = 0; i < c->typing.null_places.n; i++) {
        if (c->typing.null_places.v[i] == place)
            return true;
    }
    return false;
}

/* ---- patterns as conditions ---- */

/* In this section a condition is an expression of type Bool, and NULL one that is always true. */

static TExpr *make_assign(Compiler *c, Var *v, TExpr *value) {
    TExpr *target = tx(c, X_LOCAL, v->type, value->pos);
    target->v = v;
    return tx_binop(c, OP_ASSIGN, target, value, v->type, value->pos);
}

static TExpr *make_var(Compiler *c, Var *v, TExpr *init, Pos p) {
    TExpr *decl = tx(c, X_VAR, c->t_void, p);
    decl->v = v;
    decl->a = init;
    return decl;
}

static TExpr *and_then(Compiler *c, TExpr *a, TExpr *b) {
    if (!a)
        return b;
    if (!b)
        return a;
    return tx_binop(c, OP_BOOL_AND, a, b, c->t_bool, a->pos);
}

/* { first; second; } with the value of the second. */
static TExpr *do_then(Compiler *c, TExpr *first, TExpr *second, Pos p) {
    TExpr **list = arena_alloc(CA(c), sizeof *list * 2);
    list[0] = first;
    list[1] = second;
    return tx_block(c, list, 2, c->t_bool, p);
}

static TExpr *do_then_true(Compiler *c, TExpr *e) {
    return do_then(c, e, tx_bool(c, true, e->pos), e->pos);
}

/* value.length == p->n */
static TExpr *make_length_test(Compiler *c, Pat *p, Subject *s) {
    Pos pos = s->e->pos;
    TExpr *length = tx(c, X_FIELD, c->t_int, pos);
    Type *t = ty_under(c, s->e->t);
    if (t->k == TY_INST && t->i.d == c->d_array)
        length = type_field_access(c, cast_expr(c, s->e, t, pos), ATOM(c, "length"), pos);
    else {
        length->a = s->e;
        length->s = ATOM(c, "length");
        length->flag = FA_DYN;
    }
    return tx_binop(c, OP_EQ, length, tx_int(c, p->n, p->pos), c->t_bool, p->pos);
}

/* The constant of a pattern. It does not matter whether an inline variable stood there. */
static TExpr *plain_constant(Compiler *c, TExpr *e) {
    if (!is_literal(e) || !e->fld)
        return e;
    TExpr *r = ANEW(CA(c), TExpr);
    *r = *e;
    if (e->k == X_FLOAT && e->fld->constant)
        r->s2 = e->fld->constant->s2;
    r->fld = NULL;
    return r;
}

/* Is the value made by this constructor? The arguments are looked at separately, a record has
 * nothing to test. */
static TExpr *make_constructor_test(Compiler *c, Pat *p, Subject *s) {
    switch (p->ck) {
    case C_CONST:
        if (p->e->k == X_THIS)
            FAIL(c, ERR_PATTERN, p->pos, "Unsupported constant");
        if (!c->typing.has_catch_all && p->e->k == X_BOOL && !p->e->i && ty_is_null(c, s->e->t)) {
            /* The other half of a complete Bool switch takes null as well: !(value == true) */
            TExpr *negation = tx(c, X_UNOP, c->t_bool, p->pos);
            negation->op = OP_NOT;
            negation->a = tx_binop(c, OP_EQ, s->e, tx_bool(c, true, p->pos), c->t_bool, p->pos);
            return negation;
        }
        return tx_binop(c, OP_EQ, s->e, plain_constant(c, p->e), c->t_bool, p->pos);
    case C_STATIC:
    case C_TYPE:
        return tx_binop(c, OP_EQ, s->e, plain_constant(c, p->e), c->t_bool, p->pos);
    case C_ENUM: {
        const Decl *owner = p->f->owner;
        bool only_one = owner->statics.n == 1 && !p->n && !(owner->flags & DF_EXTERN);
        if (only_one && !c->typing.null_pattern_count && !ty_is_null(c, s->e->t))
            return do_then(c, s->e, tx_bool(c, true, p->pos),
                           p->pos); /* it could be nothing else */
        TExpr *test = tx(c, X_ENUM_IS, c->t_bool, s->e->pos);
        test->a = s->e;
        test->fld = p->f;
        test->flag = c->typing.null_pattern_count > 0 && (!s->up || ty_is_null(c, s->e->t));
        return test;
    }
    case C_ARRAY:
        return make_length_test(c, p, s);
    case C_FIELDS:
        break;
    }
    return NULL;
}

/* `Blue | _` needs no test. Both sides of an alternative bind the same names, so there are none
 * here. */
static bool always_matches(Pat *p) {
    return p->k == P_ANY ||
           (p->k == P_OR && (always_matches(p->sub[0]) || always_matches(p->sub[1])));
}

/* Reads a field for its effects only. */
static TExpr *make_field_read(Compiler *c, TExpr *e) {
    Var *v = new_var(c, ATOM(c, "`f"), e->t, e->pos);
    v->declared = true;
    return do_then(c, make_var(c, v, e, e->pos), tx_bool(c, true, e->pos), e->pos);
}

static TExpr *lower_pattern(Compiler *c, Pat *p, Subject *s);

/* The value goes to `_`, the expression runs, and its result is matched if there is anything to
 * ask. */
static TExpr *lower_extractor(Compiler *c, Pat *p, Subject *s) {
    TExpr *assigned = do_then_true(c, make_assign(c, p->v, s->e));
    Pat *result = p->sub[0];
    if (result->k == P_ANY)
        return and_then(c, assigned, do_then_true(c, p->e));

    Var *v = new_var(c, ATOM(c, "`ex"), p->t, p->pos);
    v->declared = true;
    Subject *extracted = ANEW(CA(c), Subject);
    extracted->e = tx_local(c, v, p->pos);
    TExpr *decl = make_var(c, v, p->e, p->pos);
    TExpr *matched = lower_pattern(c, result, extracted);
    if (!matched)
        matched = tx_bool(c, true, p->pos);
    return and_then(c, assigned, do_then(c, decl, matched, p->pos));
}

/* The condition that s fits p. It assigns the variables of the pattern on its way, as soon as their
 * value is reached, so they may be set even if the rest does not match. */
static TExpr *lower_pattern(Compiler *c, Pat *p, Subject *s) {
    if (always_matches(p))
        return NULL;
    switch (p->k) {
    case P_ANY:
    case P_TUPLE: /* see lower_case_pattern() */
        return NULL;
    case P_VAR:
        return do_then_true(c, make_assign(c, p->v, s->e));
    case P_BIND: {
        TExpr *assigned = do_then_true(c, make_assign(c, p->v, s->e));
        return and_then(c, assigned, lower_pattern(c, p->sub[0], s));
    }
    case P_OR: {
        TExpr *left = lower_pattern(c, p->sub[0], s);
        if (!left)
            return NULL;
        TExpr *right = lower_pattern(c, p->sub[1], s);
        if (!right)
            right = tx_bool(c, true, p->pos);
        return tx_binop(c, OP_BOOL_OR, left, right, c->t_bool, p->pos);
    }
    case P_EXTRACT:
        return lower_extractor(c, p, s);
    case P_CON:
        break;
    }

    TExpr *test = make_constructor_test(c, p, s);
    if (p->ck == C_CONST || p->ck == C_STATIC || p->ck == C_TYPE)
        return test;
    for (int i = 0; i < p->n; i++) {
        if (p->sub[i]->k != P_ANY) {
            Subject *part = part_subject(c, s, p, i);
            test = and_then(c, test, lower_pattern(c, p->sub[i], part));
        } else if (p->ck == C_FIELDS && p->names[i]) {
            /* a field that is named is read, whatever it holds */
            test = and_then(c, test, make_field_read(c, part_subject(c, s, p, i)->e));
        }
    }
    /* The parts of null must not be looked at. */
    if (test && ((c->typing.has_catch_all && ty_is_null(c, s->e->t)) || is_null_place(c, s))) {
        TExpr *not_null = tx_binop(c, OP_NEQ, s->e, tx_null(c, p->pos), c->t_bool, p->pos);
        test = and_then(c, not_null, test);
    }
    return test;
}

/* The condition for the pattern of a whole case, which may look at several subjects. */
static TExpr *lower_case_pattern(Compiler *c, Pat *p, Subject **subjects, int n) {
    if (always_matches(p))
        return NULL;
    if (p->k == P_OR) {
        TExpr *left = lower_case_pattern(c, p->sub[0], subjects, n);
        if (!left)
            return NULL;
        TExpr *right = lower_case_pattern(c, p->sub[1], subjects, n);
        if (!right)
            right = tx_bool(c, true, p->pos);
        return tx_binop(c, OP_BOOL_OR, left, right, c->t_bool, p->pos);
    }
    if (p->k != P_TUPLE)
        return lower_pattern(c, p, subjects[0]);
    TExpr *test = NULL;
    for (int i = 0; i < n; i++)
        test = and_then(c, test, lower_pattern(c, p->sub[i], subjects[i]));
    return test;
}

/* A guard must be retried for each alternative that matches: it may depend on what that alternative
 * has bound, and `A | B if (g)` still has B to try after g has failed for A. */
static TExpr *lower_guarded(Compiler *c, Pat *p, Subject **subjects, int n, TExpr *guard) {
    if (p->k == P_OR) {
        TExpr *left = lower_guarded(c, p->sub[0], subjects, n, guard);
        TExpr *right = lower_guarded(c, p->sub[1], subjects, n, guard);
        return tx_binop(c, OP_BOOL_OR, left, right, c->t_bool, p->pos);
    }
    return and_then(c, lower_case_pattern(c, p, subjects, n), guard);
}

/* ---- all constructors of a type ---- */

/* A variable that gets the value of a subject once a case has matched. */
typedef struct Binding {
    Var *v;
    Subject *s;
    struct Binding *next;
} Binding;

/* One way to match a case, with a pattern for each of the subjects still to be looked at. */
typedef struct Row {
    Pat **p;
    bool guarded;
    Pos at;
    int case_index;
    Binding *bound;
} Row;

typedef VEC(Row) Rows;

/* A type parameter that the constructors seen so far have settled. */
typedef struct KnownParam {
    Decl *d;
    Type *t;
} KnownParam;

/* State of one walk over a decision tree, see check_node(). */
typedef struct Cover {
    Compiler *c;
    bool is_statement;   /* open ended subjects may fall through */
    bool partial_null;   /* top-level null test without a non-null branch */
    const char *missing; /* the values without a case, NULL if they have no better name than _ */
    Pos pos;
    int run; /* number of this walk, see Node.seen */
    VEC(KnownParam) known;
} Cover;

/* Can the values of a type be listed? */
typedef enum Listing {
    LIST_OPEN,    /* no: numbers, strings, classes */
    LIST_CLOSED,  /* yes, there are no others: Bool and enums */
    LIST_DECLARED /* the declared ones, but a cast can make others: enum abstracts */
} Listing;

static void list_bools(Compiler *c, Pos p, PatVec *out) {
    VPUSH(CA(c), out, new_const_pattern(c, tx_bool(c, true, p), p));
    VPUSH(CA(c), out, new_const_pattern(c, tx_bool(c, false, p), p));
}

/* Can ctor make a value of the type of s? With `enum E<T> { I:E<Int>; S:E<String>; }` a value of
 * E<Int> is never S. */
static bool can_be_made_by(Cover *v, Subject *s, Field *ctor) {
    Compiler *c = v->c;
    Decl *d = ctor->owner;
    Type *made = ty_follow(c, inst_params(c, &ctor->params, field_type(c, ctor), NULL));
    if (made->k == TY_FUN)
        made = made->fn.ret;
    Type *open = ty_inst_monos(c, d);
    made = ty_apply(c, &d->params, open->i.p, made);

    Type *want = ty_inst_monos(c, d);
    Type *subject = ty_follow(c, s->e->t);
    if (subject->k == TY_INST && subject->i.d == d) {
        for (int i = 0; i < d->params.n; i++) {
            Type *arg = ty_follow(c, subject->i.p[i]);
            for (int k = 0; k < v->known.n && arg->k == TY_INST; k++) {
                if (v->known.v[k].d == arg->i.d)
                    arg = ty_follow(c, v->known.v[k].t);
            }
            bool is_param = arg->k == TY_INST && arg->i.d->k == D_PARAM;
            if (arg->k != TY_MONO && !is_param)
                want->i.p[i] = arg;
        }
    }
    int mark = trail_mark(c);
    bool ok = ty_unify_quiet(c, made, want);
    trail_undo(c, mark);
    return ok;
}

static void list_enum_constructors(Cover *v, Subject *s, Decl *d, PatVec *out) {
    Compiler *c = v->c;
    ensure(c, d, PH_FIELDS);
    for (int i = 0; i < d->statics.n; i++) {
        Field *f = d->statics.v[i];
        if (f->kind != F_CTOR || !can_be_made_by(v, s, f))
            continue;
        Pat *p = new_pattern(c, P_CON, s->e->pos);
        p->ck = C_ENUM;
        p->f = f;
        VPUSH(CA(c), out, p);
    }
}

/* Names for an equal value count once, and null is not one of the values. */
static void list_enum_abstract_values(Compiler *c, Decl *d, Pos pos, PatVec *out) {
    for (int i = 0; i < d->statics.n; i++) {
        Field *f = d->statics.v[i];
        if (!(f->flags & FF_ENUM_VALUE))
            continue;
        TExpr *value = const_of(c, f, pos);
        if (value && value->k == X_NULL)
            continue;
        Pat *p = new_pattern(c, P_CON, pos);
        p->ck = value ? C_CONST : C_STATIC;
        p->e = value;
        p->f = f;
        bool listed = false;
        for (int k = 0; k < out->n; k++)
            listed |= is_same_constructor(out->v[k], p);
        if (!listed)
            VPUSH(CA(c), out, p);
    }
}

/* Lists every constructor of the type of s if it has finitely many. When that type is unknown the
 * sample, a constructor that some pattern asks for, tells it. */
static Listing list_constructors(Cover *v, Subject *s, const Pat *sample, PatVec *out) {
    Compiler *c = v->c;
    Type *t = ty_follow(c, s->e->t);
    if (t->k == TY_DYN || t->k == TY_MONO) {
        if (!sample)
            return LIST_OPEN;
        if (sample->ck == C_ENUM)
            t = sample->f->owner->self;
        else if (sample->ck == C_CONST && sample->e->k == X_BOOL)
            t = c->t_bool;
        else if (sample->ck == C_STATIC && sample->f->owner->k == D_ABSTRACT)
            t = sample->f->owner->self;
        else
            return LIST_OPEN;
    }
    /* an ordinary abstract has the values of the type below it */
    for (int depth = 0; depth < 20 && t->k == TY_INST; depth++) {
        Decl *d = t->i.d;
        if (d == c->d_bool) {
            list_bools(c, s->e->pos, out);
            return LIST_CLOSED;
        }
        if (d->k == D_ENUM) {
            list_enum_constructors(v, s, d, out);
            return LIST_CLOSED;
        }
        if (d->k != D_ABSTRACT)
            return LIST_OPEN;
        ensure(c, d, PH_FIELDS);
        if (d->flags & DF_ENUM_ABSTRACT) {
            list_enum_abstract_values(c, d, s->e->pos, out);
            return LIST_DECLARED;
        }
        if (d->flags & DF_CORE || !d->under)
            return LIST_OPEN;
        t = ty_follow(c, ty_apply(c, &d->params, t->i.p, d->under));
    }
    return LIST_OPEN;
}

/* ---- naming what is missing ---- */

static const char *describe_constructor(Compiler *c, const Pat *p) {
    if (p->ck == C_ENUM)
        return p->f->name->s;
    if (p->ck == C_STATIC)
        return hx_sprintf(c->k, "%s.%s", decl_str(p->f->owner), p->f->name->s);
    if (p->ck != C_CONST)
        return "_";
    const TExpr *e = p->e;
    switch (e->k) {
    case X_INT:
        return hx_sprintf(c->k, "%d", (int)e->i);
    case X_BOOL:
        return e->i ? "true" : "false";
    case X_STRING:
        return hx_sprintf(c->k, "\"%s\"", e->s->s);
    case X_NULL:
        return "null";
    default:
        return "_";
    }
}

/* The name the enum abstract d gives to a value, NULL if it has none. */
static const char *find_value_name(Compiler *c, const Decl *d, const Pat *p) {
    for (int i = 0; i < d->statics.n; i++) {
        const Field *f = d->statics.v[i];
        if (!(f->flags & FF_ENUM_VALUE))
            continue;
        bool same = f == p->f || (p->ck == C_CONST && f->constant && same_const(f->constant, p->e));
        if (!same)
            continue;
        /* a value only the outside knows is named with its type */
        bool outside = d->flags & DF_EXTERN && f->ast && !f->ast->init;
        return outside ? hx_sprintf(c->k, "%s.%s", d->name->s, f->name->s) : f->name->s;
    }
    return NULL;
}

/* Ctor(_, inner, _) */
static const char *describe_argument(Compiler *c, Field *ctor, int index, const char *inner) {
    Type *ft = ty_follow(c, field_type(c, ctor));
    Buf b;
    buf_init(&b, c->k->mem);
    buf_puts(&b, ctor->name->s);
    buf_putc(&b, '(');
    for (int i = 0; i < ft->fn.n; i++) {
        if (i)
            buf_puts(&b, ", ");
        buf_puts(&b, i == index ? inner : "_");
    }
    buf_putc(&b, ')');
    const char *r = arena_strndup(CA(c), b.s, b.n);
    buf_free(&b);
    return r;
}

/* Writes the whole switched value around a missing part. The innermost field of a structure is left
 * out, and array elements show nothing of their array. */
static const char *describe_missing(Compiler *c, const Subject *s, const char *inner) {
    bool innermost = true;
    for (; s->up; s = s->up) {
        if (s->ctor) {
            inner = describe_argument(c, s->ctor, s->index, inner);
            innermost = false;
        } else if (s->field) {
            if (!innermost)
                inner = hx_sprintf(c->k, "{ %s: %s }", s->field->s, inner);
            innermost = false;
        }
    }
    return inner;
}

/* Notes for the error message that s may hold any of these constructors and no case takes them.
 * With n == 0 it is just some value. */
static void note_missing(Cover *v, const Subject *s, Pat *const *cons, int n) {
    Compiler *c = v->c;
    const char *inner = "_";
    if (n) {
        const char **names = arena_alloc(CA(c), sizeof *names * (size_t)n);
        Decl *values = NULL;
        is_enum_abstract(c, s->e->t, &values);
        for (int i = 0; i < n; i++) {
            const char *name = values ? find_value_name(c, values, cons[i]) : NULL;
            names[i] = name ? name : describe_constructor(c, cons[i]);
        }
        for (int i = 1; i < n; i++) {
            for (int k = i; k > 0 && strcmp(names[k], names[k - 1]) < 0; k--) {
                const char *name = names[k];
                names[k] = names[k - 1];
                names[k - 1] = name;
            }
        }
        inner = names[0];
        for (int i = 1; i < n; i++)
            inner = hx_sprintf(c->k, "%s | %s", inner, names[i]);
    }
    v->missing = describe_missing(c, s, inner);
    v->pos = s->e->pos;
}

/* ---- patterns without use ---- */

/* A pattern is of use when some value gets past the rows above it and is taken by it. The method
 * is that of Maranget's "Warnings for pattern matching". is_useful() answers it for a whole row.
 * Behind `A | B` each alternative is asked about on its own, for which find_use() splits every row
 * in three:
 *
 *   p   patterns still to be compared
 *   q   patterns that were passed over because they take everything
 *   r   alternatives that were met
 *
 * The rows above are split in the same way, into three matrices of equal height. Both functions
 * may take exponential time. They share a budget of calls and count everything as useful beyond
 * it. */
typedef struct PatList {
    Pat **v;
    int n;
} PatList;

typedef VEC(PatList) Matrix; /* its rows */

typedef struct Use {
    enum {
        USED,
        UNUSED,
        UNUSED_AT /* only the part at this position is */
    } k;
    Pos at;
} Use;

typedef struct UseCheck {
    Compiler *c;
    Pat *any; /* one _ for all */
    int budget;
} UseCheck;

static Matrix new_matrix(UseCheck *u, int room) {
    Matrix m = {0};
    m.cap = room + 1;
    m.v = arena_alloc(CA(u->c), sizeof *m.v * (size_t)m.cap);
    return m;
}

static Matrix new_empty_rows(UseCheck *u, int n) {
    Matrix m = new_matrix(u, n);
    m.n = n; /* the arena gives zeroed memory */
    return m;
}

static PatList join(UseCheck *u, PatList a, PatList b) {
    PatList r = {arena_alloc(CA(u->c), sizeof *r.v * (size_t)(a.n + b.n + 1)), a.n + b.n};
    for (int i = 0; i < a.n; i++)
        r.v[i] = a.v[i];
    for (int i = 0; i < b.n; i++)
        r.v[a.n + i] = b.v[i];
    return r;
}

static PatList prepend(UseCheck *u, Pat *p, PatList list) {
    return join(u, (PatList){&p, 1}, list);
}

static PatList single(UseCheck *u, Pat *p) {
    return prepend(u, p, (PatList){0});
}

static PatList tail(PatList a) {
    return (PatList){a.v + 1, a.n - 1};
}

static PatList without_index(UseCheck *u, PatList a, int i) {
    return join(u, (PatList){a.v, i}, (PatList){a.v + i + 1, a.n - i - 1});
}

/* The fields that p or any of the patterns in the first column asks for. */
static Atom **collect_field_names(UseCheck *u, Matrix m, Pat *p, int *n) {
    Arena *arena = CA(u->c);
    VEC(Atom *) names = {0};
    PatVec todo = {0};
    VPUSH(arena, &todo, p);
    for (int i = 0; i < m.n; i++)
        VPUSH(arena, &todo, m.v[i].v[0]);
    for (int i = 0; i < todo.n; i++) {
        const Pat *q = strip_names(todo.v[i]);
        if (q->k == P_OR) {
            VPUSH(arena, &todo, q->sub[0]);
            VPUSH(arena, &todo, q->sub[1]);
        }
        if (q->k != P_CON || q->ck != C_FIELDS)
            continue;
        for (int k = 0; k < q->n; k++) {
            bool listed = false;
            for (int j = 0; j < names.n; j++)
                listed |= names.v[j] == q->names[k];
            if (!listed)
                VPUSH(arena, &names, q->names[k]);
        }
    }
    *n = names.n;
    return names.v;
}

/* The n parts of p, or as many _ if it has none. Parts of a structure go in the order of names,
 * which is NULL for everything else. */
static PatList open_pattern(UseCheck *u, const Pat *p, Atom **names, int n) {
    PatList r = {arena_alloc(CA(u->c), sizeof *r.v * (size_t)(n + 1)), n};
    bool has_parts = p->k == P_CON || p->k == P_TUPLE;
    for (int i = 0; i < n; i++) {
        r.v[i] = has_parts && !names ? p->sub[i] : u->any;
        if (!names || p->k != P_CON)
            continue;
        for (int k = 0; k < p->n; k++) {
            if (p->names[k] == names[i])
                r.v[i] = p->sub[k];
        }
    }
    return r;
}

/* Keeps the rows of *p whose first pattern agrees with con and opens that pattern. q and r lose the
 * same rows, both are NULL if there are none. */
static void specialize(UseCheck *u, Pat *con, Atom **names, int n, Matrix *p, Matrix *q,
                       Matrix *r) {
    Arena *arena = CA(u->c);
    Matrix from = *p;
    Matrix kept = new_matrix(u, from.n), kept_q = {0}, kept_r = {0};
    PatVec todo = {0};
    for (int i = 0; i < from.n; i++) {
        todo.n = 0;
        VPUSH(arena, &todo, from.v[i].v[0]);
        while (todo.n) {
            Pat *x = strip_names(todo.v[--todo.n]);
            if (!q && (x->k == P_OR || x->k == P_VAR))
                continue; /* is_useful() leaves these rows out, as Haxe does */
            if (x->k == P_OR) {
                VPUSH(arena, &todo, x->sub[1]);
                VPUSH(arena, &todo, x->sub[0]);
                continue;
            }
            bool agrees = x->k == P_ANY || x->k == P_VAR;
            if (con->k == P_TUPLE)
                agrees |= x->k == P_TUPLE;
            else
                agrees |= x->k == P_CON && is_same_constructor(x, con);
            if (!agrees)
                continue;
            PatList opened = join(u, open_pattern(u, x, names, n), tail(from.v[i]));
            VPUSH(arena, &kept, opened);
            if (q)
                VPUSH(arena, &kept_q, q->v[i]);
            if (r)
                VPUSH(arena, &kept_r, r->v[i]);
        }
    }
    *p = kept;
    if (q)
        *q = kept_q;
    if (r)
        *r = kept_r;
}

/* Does some value get past all rows of m and match q? */
static bool is_useful(UseCheck *u, Matrix m, PatList q) {
    if (--u->budget < 0)
        return true;
    if (!q.n)
        return !m.n;
    Pat *x = strip_names(q.v[0]);
    if (x->k == P_EXTRACT)
        return true;
    if (x->k == P_OR)
        return is_useful(u, m, prepend(u, x->sub[0], tail(q))) ||
               is_useful(u, m, prepend(u, x->sub[1], tail(q)));
    if (x->k == P_ANY || x->k == P_VAR) {
        Matrix rest = new_matrix(u, m.n);
        for (int i = 0; i < m.n; i++) {
            PKind k = m.v[i].v[0]->k;
            if (k == P_ANY || k == P_VAR)
                VPUSH(CA(u->c), &rest, tail(m.v[i]));
        }
        return is_useful(u, rest, tail(q));
    }
    int n = x->n;
    Atom **names = NULL;
    if (x->k == P_CON && x->ck == C_FIELDS)
        names = collect_field_names(u, m, x, &n);
    specialize(u, x, names, n, &m, NULL, NULL);
    return is_useful(u, m, join(u, open_pattern(u, x, names, n), tail(q)));
}

/* Moves the first column of *from in front of the rows of to. */
static Matrix move_first_column(UseCheck *u, Matrix *from, Matrix to) {
    Matrix rest = new_matrix(u, from->n), moved = new_matrix(u, from->n);
    for (int i = 0; i < from->n; i++) {
        VPUSH(CA(u->c), &rest, tail(from->v[i]));
        VPUSH(CA(u->c), &moved, prepend(u, from->v[i].v[0], to.v[i]));
    }
    *from = rest;
    return moved;
}

/* The use of something whose two parts have these uses. */
static Use combine_uses(Use a, Pos a_pos, Use b, Pos b_pos) {
    if (a.k == b.k && a.k != UNUSED_AT)
        return a;
    if (a.k == USED)
        return b.k == UNUSED ? (Use){UNUSED_AT, b_pos} : b;
    if (a.k == UNUSED)
        return (Use){UNUSED_AT, a_pos};
    return a;
}

/* pm, qm and rm are the rows above, split like p, q and r. */
static Use find_use(UseCheck *u, Matrix pm, Matrix qm, Matrix rm, PatList p, PatList q, PatList r) {
    if (--u->budget < 0)
        return (Use){.k = USED};
    if (p.n) {
        Pat *x = strip_names(p.v[0]);
        if (x->k == P_EXTRACT)
            return (Use){.k = USED};
        if (x->k == P_ANY || x->k == P_VAR) {
            qm = move_first_column(u, &pm, qm);
            return find_use(u, pm, qm, rm, tail(p), prepend(u, x, q), r);
        }
        if (x->k == P_OR) {
            rm = move_first_column(u, &pm, rm);
            return find_use(u, pm, qm, rm, tail(p), q, prepend(u, x, r));
        }
        int n = x->n;
        Atom **names = NULL;
        if (x->k == P_CON && x->ck == C_FIELDS)
            names = collect_field_names(u, pm, x, &n);
        specialize(u, x, names, n, &pm, &qm, &rm);
        return find_use(u, pm, qm, rm, join(u, open_pattern(u, x, names, n), tail(p)), q, r);
    }
    if (!r.n)
        return (Use){.k = is_useful(u, qm, q) ? USED : UNUSED};

    /* Each alternative alone, with everything else passed over. The right one also comes after the
     * left one. */
    Use all = {.k = USED};
    for (int i = 0; i < r.n; i++) {
        Pat *left = r.v[i]->sub[0], *right = r.v[i]->sub[1];
        Matrix column = new_matrix(u, rm.n + 1), others = new_matrix(u, rm.n + 1);
        for (int k = 0; k < rm.n; k++) {
            VPUSH(CA(u->c), &column, single(u, rm.v[k].v[i]));
            VPUSH(CA(u->c), &others, join(u, without_index(u, rm.v[k], i), qm.v[k]));
        }
        PatList rest = join(u, without_index(u, r, i), q);
        Matrix none = new_empty_rows(u, others.n);
        Use left_use = find_use(u, column, others, none, single(u, left), rest, (PatList){0});
        VPUSH(CA(u->c), &column, single(u, left));
        VPUSH(CA(u->c), &others, rest);
        none = new_empty_rows(u, others.n);
        Use right_use = find_use(u, column, others, none, single(u, right), rest, (PatList){0});
        Pos at = pos_union(left->pos, right->pos);
        all = combine_uses(all, at, combine_uses(left_use, left->pos, right_use, right->pos), at);
    }
    return all;
}

/* ---- decision tree ---- */

/* A case after typing. */
typedef struct TypedCase {
    Pat *pat;
    TExpr *guard; /* NULL without one */
    TExpr *body;
    VarVec vars; /* what the pattern binds, and the `_` of its extractors */
    Pos pos;
} TypedCase;

/* The cases are rows and the subjects columns of a table. build_node() turns it into a tree that
 * looks at one subject at a time, the first row deciding which: the branch for a constructor goes
 * on with the rows that agree with it, where the parts of the value are new columns in place of
 * the value itself.
 *
 * Guards: a row whose patterns are all settled is a leaf. If it has a guard, the leaf is behind a
 * N_GUARD, and the rows below it continue where the guard fails. The variables of the row are
 * bound in front of both, so the guard can read them. */
typedef enum NodeKind {
    N_FAIL,  /* no row is left */
    N_LEAF,  /* the case row was found */
    N_GUARD, /* asks the guard of the case row: next or other */
    N_NULL,  /* is s null? next or other */
    N_BIND,  /* assigns bound, then next */
    N_FETCH, /* the extractors fetch work on s, then next */
    N_SWITCH /* the constructor of s chooses one of the branches, or other */
} NodeKind;

/* An extractor. arg is its `_` and out what it gives, which is a column of its own. */
typedef struct Fetch {
    Var *arg, *out;
    TExpr *e;
    struct Fetch *next;
} Fetch;

typedef struct Node Node;

typedef struct Branch {
    Pat *con;
    bool unguarded; /* some row without a guard asks for this constructor */
    Node *node;
} Branch;

struct Node {
    NodeKind k;
    int row;      /* number of the case */
    int serial;   /* creation order, part of the order of equal types */
    bool counted; /* a branch without parts has taken its number, see build_branch() */
    Subject *s;
    Binding *bound;
    Fetch *fetch;
    Node *next, *other;
    Branch *branches;
    int n;
    Rows rows; /* what a switch was made from */
    Node *chain;
    bool written; /* by shape_node() */
    int seen;  /* the last walk of check_node() that found this covered */
    int asked; /* the last walk of has_unasked_switch() */
};

enum { NODE_SLOTS = 512, EMIT_BUDGET = 40000, USE_BUDGET = 20000 };

typedef struct Tree {
    Compiler *c;
    const TypedCase *cases;
    Pos pos;
    bool is_statement;
    Node *slot[NODE_SLOTS]; /* all nodes by their contents */
    int serial;
    VarVec reads; /* hold what the fields of structures gave */

    /* Is this tree the code? Set as soon as testing the cases in the order of the source could take
     * another case or run other code. */
    bool ordered;
    bool null_rest; /* null may take a row that only some of its other parts decide */

    /* for emit_node() */
    Var *pick;  /* gets the number of the chosen case */
    int budget; /* nodes that may still be written, shared ones count each time */
    int runs;   /* the last number given to a walk */

    /* for shape_node() */
    Type *result;
    VarVec fetched; /* what extractors gave, the last one first */
    bool shared;    /* a part of the tree has been written more than once */
} Tree;

static bool same_bindings(const Binding *a, const Binding *b) {
    while (a && b && a->v == b->v && a->s == b->s) {
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

/* Returns the node with these contents. Equal parts of the tree are one node, except that a switch
 * and a fetch are always new. */
static Node *make_node(Tree *t, Node want) {
    size_t h = (size_t)want.k * 31 + (size_t)want.row * 7;
    h += ((size_t)want.next >> 4) + ((size_t)want.other >> 4) * 3 + ((size_t)want.s >> 4) * 5;
    h %= NODE_SLOTS;
    if (want.k != N_SWITCH && want.k != N_FETCH) {
        for (Node *x = t->slot[h]; x; x = x->chain) {
            bool same = x->k == want.k && x->row == want.row && x->next == want.next &&
                        x->other == want.other && x->s == want.s;
            if (same && same_bindings(x->bound, want.bound))
                return x;
        }
    }
    Node *r = ANEW(CA(t->c), Node);
    *r = want;
    r->serial = t->serial++;
    r->chain = t->slot[h];
    return t->slot[h] = r;
}

/* ---- decision tree: order of equal types ---- */

/* `case String if (b): 1; case Array: 2; case String: 3; case _: 4`: at run time both String
 * patterns test equal, but each is a constructor of its own (is_same_constructor), with its own
 * branch. So only the first branch for String is ever entered, and when its guard fails, the
 * switch goes on with the rows that branch has kept, `_`, and not with the other String: with b ==
 * false the result is 4.
 *
 * This is what Haxe does, and there which of the branches comes first is not the order of the
 * source. Haxe 4.3.7 keeps branches in a hash table and sorts what it reads out of it by the name
 * of the type. For equal names the bucket of the table decides, and within a bucket the order of
 * insertion. The hash is that of OCaml's Hashtbl over the branch, positions in the source
 * included. It looks at the first ten simple values, breadth first, which is why the functions
 * below only write down the beginning of each kind of branch. Nothing else depends on this
 * representation. */

/* A block of the OCaml heap with so many fields. */
static uint32_t shape(unsigned fields, unsigned tag) {
    return (fields << 10) | tag;
}

/* An integer as OCaml stores it. */
static uint32_t scalar(int i) {
    return 2u * (uint32_t)i + 1u;
}

static uint32_t mix_words(uint32_t h, const uint32_t *v, size_t n) {
    for (size_t i = 0; i < n; i++)
        h = order_mix_word(h, v[i]);
    return h;
}

static Pos find_node_pos(const Tree *t, const Node *x) {
    switch (x->k) {
    case N_LEAF:
        return t->cases[x->row].pos;
    case N_GUARD:
    case N_NULL:
        return pos_union(find_node_pos(t, x->next), find_node_pos(t, x->other));
    case N_BIND:
    case N_FETCH:
        return find_node_pos(t, x->next);
    case N_SWITCH:
        return x->s->e->pos;
    case N_FAIL:
        break;
    }
    return t->pos;
}

/* The outermost block of a guard expression. */
static uint32_t guard_shape(const TExpr *guard) {
    switch (guard->k) {
    case X_LOCAL:
        return shape(1, 1);
    case X_BINOP:
        return shape(3, 3);
    case X_FIELD:
        return shape(2, 4);
    case X_PAREN:
        return shape(1, 6);
    case X_CALL:
        return shape(2, 9);
    case X_UNOP:
        return shape(3, 11);
    default:
        return shape(1, 0);
    }
}

/* The bucket of a table with mask + 1 buckets that a branch falls into. */
static unsigned find_branch_bucket(const Tree *t, const Node *x, unsigned mask) {
    const uint32_t one = shape(1, 0), pair = shape(2, 0), triple = shape(3, 0);
    const uint32_t record = shape(5, 0);
    uint32_t tag;
    switch (x->k) {
    case N_LEAF:
        tag = one;
        break;
    case N_GUARD:
        tag = shape(3, 3);
        break;
    case N_SWITCH:
        tag = shape(3, 1);
        break;
    default:
        return 0;
    }
    /* the branch with its empty argument binding */
    uint32_t head[] = {shape(2, 2), 1, record, tag, scalar(x->serial), triple, 1, 1, triple};
    uint32_t h = mix_words(0, head, sizeof head / sizeof *head);
    if (x->k != N_LEAF) {
        h = order_mix_word(h, x->k == N_GUARD ? record : pair);
        h = order_mix_word(h, record);
    }
    Pos p = find_node_pos(t, x);
    const char *file = p.f ? p.f->path : "";
    h = order_mix_text(h, file, strlen(file));
    h = order_mix_word(h, scalar(p.lo));
    h = order_mix_word(h, scalar(p.hi));
    if (x->k == N_LEAF) {
        /* case guard, optional body and its position */
        uint32_t rest[] = {1, one, triple, triple};
        h = mix_words(h, rest, sizeof rest / sizeof *rest);
        h = order_mix_text(h, file, strlen(file));
        h = order_mix_word(h, scalar(p.lo));
    } else if (x->k == N_GUARD) {
        uint32_t rest[] = {guard_shape(t->cases[x->row].guard),
                           shape(2, 8),
                           triple,
                           one,
                           scalar(x->next->serial),
                           triple,
                           1,
                           1};
        h = mix_words(h, rest, sizeof rest / sizeof *rest);
    } else {
        /* a generated array element is a local with an inferred type */
        uint32_t subject = x->s->up ? one : shape(2, 8);
        uint32_t rest[] = {shape(1, 1), subject, triple, triple, 1, one, scalar(x->other->serial),
                           triple,      1};
        h = mix_words(h, rest, sizeof rest / sizeof *rest);
    }
    return (unsigned)order_finish(h) & mask;
}

/* Branches that share a subtree form one group. Its last constructor supplies the name. */
typedef struct BranchGroup {
    const Decl *last;
    unsigned bucket;
} BranchGroup;

static int compare_groups(BranchGroup a, BranchGroup b) {
    int order = strcmp(a.last->pack->s, b.last->pack->s);
    if (!order)
        order = strcmp(a.last->name->s, b.last->name->s);
    if (!order) /* a higher bucket comes first */
        order = (a.bucket < b.bucket) - (a.bucket > b.bucket);
    return order;
}

static bool is_same_type_branch(const Branch *a, const Branch *b) {
    return a->con->ck == C_TYPE && b->con->ck == C_TYPE && a->con->e->d == b->con->e->d;
}

static bool has_repeated_type(const Branch *branches, int n) {
    for (int i = 1; i < n; i++) {
        for (int j = 0; j < i; j++) {
            if (is_same_type_branch(&branches[i], &branches[j]))
                return true;
        }
    }
    return false;
}

/* Sorts the branches of each type that has several. They trade places among themselves, all other
 * branches stay where they are. */
static void order_type_branches(Tree *t, Branch *branches, int n) {
    if (!has_repeated_type(branches, n))
        return;
    t->ordered = true;

    unsigned distinct = 0, buckets = 16;
    for (int i = 0; i < n; i++) {
        int j = i + 1;
        while (j < n && branches[j].node != branches[i].node)
            j++;
        if (j == n)
            distinct++;
    }
    while (distinct > buckets * 2u)
        buckets *= 2; /* the table has grown */

    BranchGroup *groups = arena_alloc(CA(t->c), sizeof *groups * (size_t)n);
    for (int i = n - 1; i >= 0; i--) {
        const Branch *b = &branches[i];
        if (b->con->ck != C_TYPE)
            continue;
        int j = i + 1;
        while (j < n && (branches[j].con->ck != C_TYPE || branches[j].node != b->node))
            j++;
        if (j < n)
            groups[i] = groups[j];
        else
            groups[i] = (BranchGroup){b->con->e->d, find_branch_bucket(t, b->node, buckets - 1)};
    }
    for (int i = 1; i < n; i++) {
        int at = i;
        for (int j = i - 1; j >= 0; j--) {
            if (!is_same_type_branch(&branches[j], &branches[at]))
                continue;
            if (compare_groups(groups[j], groups[at]) <= 0)
                break;
            BranchGroup group = groups[j];
            groups[j] = groups[at];
            groups[at] = group;
            Branch branch = branches[j];
            branches[j] = branches[at];
            branches[at] = branch;
            at = j;
        }
    }
}

/* ---- decision tree: building it ---- */

/* Returns a new row of columns: sub, then those of p without the one at skip (-1 keeps all). */
static Pat **replace_column(Compiler *c, Pat **sub, int nsub, Pat **p, int skip, int n) {
    Pat **r = arena_alloc(CA(c), sizeof *r * (size_t)(n + nsub + 1));
    int k = 0;
    for (int i = 0; i < nsub; i++)
        r[k++] = sub[i];
    for (int i = 0; i < n; i++) {
        if (i != skip)
            r[k++] = p[i];
    }
    return r;
}

static Row with_columns(Compiler *c, const Row *r, Pat **sub, int nsub, int skip, int n) {
    Row z = *r;
    z.p = replace_column(c, sub, nsub, r->p, skip, n);
    return z;
}

static Row copy_row(Compiler *c, const Row *r, int n) {
    return with_columns(c, r, NULL, 0, -1, n);
}

/* The bindings of a row are collected last first. */
static void add_binding(Compiler *c, Row *r, Var *v, Subject *s) {
    Binding *b = ANEW(CA(c), Binding);
    *b = (Binding){v, s, r->bound};
    r->bound = b;
}

/* Turns `x = p` into a binding and p. The columns of the row must be its own. */
static void take_names(Compiler *c, Row *r, Subject **s, int n) {
    for (int k = 0; k < n; k++) {
        while (r->p[k]->k == P_BIND) {
            add_binding(c, r, r->p[k]->v, s[k]);
            r->p[k] = r->p[k]->sub[0];
        }
    }
}

/* Alternatives in the first column become rows. */
static void split_first_column(Compiler *c, Row r, Subject **s, int n, Rows *out) {
    take_names(c, &r, s, n);
    if (!n || r.p[0]->k != P_OR) {
        VPUSH(CA(c), out, r);
        return;
    }
    for (int i = 0; i < 2; i++) {
        Row z = copy_row(c, &r, n);
        z.p[0] = r.p[0]->sub[i];
        split_first_column(c, z, s, n, out);
    }
}

/* Do two extractors compute the same? va and vb are what they call `_`. */
static bool is_same_value(TExpr *a, const Var *va, TExpr *b, const Var *vb) {
    if (!a || !b || a == b)
        return a == b;
    if (a->k != b->k || a->nargs != b->nargs)
        return false;
    switch (a->k) {
    case X_LOCAL:
        return a->v == b->v || (a->v == va && b->v == vb);
    case X_THIS:
        return true;
    case X_TYPE:
        return a->d == b->d;
    case X_INT:
    case X_BOOL:
    case X_STRING:
    case X_FLOAT:
    case X_NULL:
        return same_const(a, b);
    case X_PAREN:
    case X_CAST:
        return is_same_value(a->a, va, b->a, vb);
    case X_BINOP:
    case X_UNOP:
        return a->op == b->op && a->flag == b->flag && is_same_value(a->a, va, b->a, vb) &&
               is_same_value(a->b, va, b->b, vb);
    case X_FIELD:
        return a->fld == b->fld && a->s == b->s && a->flag == b->flag &&
               is_same_value(a->a, va, b->a, vb);
    case X_ARRAY:
        return is_same_value(a->a, va, b->a, vb) && is_same_value(a->b, va, b->b, vb);
    case X_CALL:
        for (int i = 0; i < a->nargs; i++) {
            if (!is_same_value(a->args[i], va, b->args[i], vb))
                return false;
        }
        return is_same_value(a->a, va, b->a, vb);
    default:
        return false;
    }
}

static bool is_same_extractor(const Pat *a, const Pat *b) {
    return is_same_value(a->e, a->v, b->e, b->v);
}

static Node *build_node(Tree *t, const Rows *rows, Subject **s, int n, bool whole);

/* What the extractors of the first column give becomes a column each, behind the first one. Equal
 * extractors run once. */
static Node *build_fetch(Tree *t, const Rows *rows, Subject **s, int n) {
    Compiler *c = t->c;
    PatVec extractors = {0};
    for (int i = 0; i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        if (p->k != P_EXTRACT)
            continue;
        int k = 0;
        while (k < extractors.n && !is_same_extractor(extractors.v[k], p))
            k++;
        if (k == extractors.n)
            VPUSH(CA(c), &extractors, p);
    }
    t->ordered = true;

    int added = extractors.n;
    Subject **columns = arena_alloc(CA(c), sizeof(Subject *) * (size_t)(n + added + 1));
    Fetch *first = NULL, **last = &first;
    columns[0] = s[0];
    for (int k = 0; k < added; k++) {
        const Pat *p = extractors.v[k];
        Fetch *f = *last = ANEW(CA(c), Fetch);
        last = &f->next;
        f->arg = p->v;
        f->e = p->e;
        f->out = new_var(c, ATOM(c, "`ex"), p->t, p->pos);
        f->out->declared = true;
        columns[k + 1] = ANEW(CA(c), Subject);
        columns[k + 1]->e = tx_local(c, f->out, p->pos);
    }
    memcpy(columns + added + 1, s + 1, sizeof *columns * (size_t)(n - 1));

    Rows out = {0};
    for (int i = 0; i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        Pat **sub = arena_alloc(CA(c), sizeof(Pat *) * (size_t)(added + 1));
        sub[0] = p->k == P_EXTRACT ? new_pattern(c, P_ANY, p->pos) : p;
        bool placed = p->k != P_EXTRACT;
        for (int k = 0; k < added; k++) {
            bool here = !placed && is_same_extractor(extractors.v[k], p);
            sub[k + 1] = here ? p->sub[0] : new_pattern(c, P_ANY, p->pos);
            placed |= here;
        }
        VPUSH(CA(c), &out, with_columns(c, &rows->v[i], sub, added + 1, 0, n));
    }
    Node *next = build_node(t, &out, columns, n + added, false);
    return make_node(t, (Node){.k = N_FETCH, .s = s[0], .fetch = first, .next = next});
}

/* The parts of a value that become columns. */
typedef struct Parts {
    const Pat *con;
    Subject **s; /* with room for the columns that follow */
    int n;
    Atom **names;   /* of the fields of a structure */
    Binding *reads; /* variables that hold the fields */
} Parts;

typedef struct FieldPart {
    Atom *name;
    Subject *s;
    int rank; /* as in Pat.rank */
} FieldPart;

/* One column for every field that some row mentions, in the order in which the type declares them.
 * They are read into variables once, when the structure is looked at. */
static Parts collect_fields(Tree *t, const Rows *rows, const Pat *con, Subject *s, int room) {
    Compiler *c = t->c;
    VEC(FieldPart) fields = {0};
    for (int i = 0; i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        if (p->k != P_CON)
            continue;
        for (int j = 0; j < p->n; j++) {
            int k = 0;
            while (k < fields.n && fields.v[k].name != p->names[j])
                k++;
            if (k < fields.n)
                continue;
            FieldPart field = {p->names[j], part_subject(c, s, p, j), p->rank[j]};
            VPUSH(CA(c), &fields, field);
            for (; k > 0 && fields.v[k].rank < fields.v[k - 1].rank; k--) {
                fields.v[k] = fields.v[k - 1];
                fields.v[k - 1] = field;
            }
        }
    }

    Parts parts = {.con = con, .n = fields.n};
    parts.s = arena_alloc(CA(c), sizeof(Subject *) * (size_t)(parts.n + room + 1));
    parts.names = arena_alloc(CA(c), sizeof(Atom *) * (size_t)(parts.n + 1));
    Binding **last = &parts.reads;
    for (int k = 0; k < parts.n; k++) {
        Subject *field = fields.v[k].s;
        Var *v = new_var(c, ATOM(c, "`f"), field->e->t, field->e->pos);
        v->declared = v->assumed = true;
        if (!c->cross)
            VPUSH(CA(c), &t->reads, v);
        Binding *b = *last = ANEW(CA(c), Binding);
        last = &b->next;
        *b = (Binding){v, field, NULL};
        t->ordered |= field->e->k == X_CALL; /* a getter must not run more or less often */
        parts.names[k] = fields.v[k].name;
        parts.s[k] = ANEW(CA(c), Subject);
        *parts.s[k] = *field;
        parts.s[k]->e = tx_local(c, v, field->e->pos);
    }
    return parts;
}

/* One column for every argument of an enum constructor or element of an array. */
static Parts collect_arguments(Tree *t, const Rows *rows, Pat *con, Subject *s, int room) {
    Compiler *c = t->c;
    int n = 0;
    for (int i = 0; i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        if (p->k == P_CON && is_same_constructor(p, con) && p->n >= n) {
            n = p->n;
            con = p;
        }
    }
    /* in messages an argument is where the last pattern for it stands */
    for (int i = 0; con->ck == C_ENUM && i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        if (p->k != P_CON || !is_same_constructor(p, con))
            continue;
        for (int j = 0; j < p->n && j < n; j++) {
            if (p->sub[j])
                p->sub[j]->at = con->sub[j]->pos;
        }
    }
    Parts parts = {.con = con, .n = n};
    parts.s = arena_alloc(CA(c), sizeof(Subject *) * (size_t)(n + room + 1));
    Binding **last = &parts.reads;
    for (int j = 0; j < n; j++) {
        Subject *part = parts.s[j] = part_subject(c, s, con, j);
        if (!c->cross)
            continue;
        Var *v = new_var(c, ATOM(c, "`"), part->e->t, part->e->pos);
        v->declared = v->assumed = true;
        Binding *b = *last = ANEW(CA(c), Binding);
        last = &b->next;
        *b = (Binding){v, part, NULL};
        parts.s[j] = ANEW(CA(c), Subject);
        *parts.s[j] = *part;
        parts.s[j]->e = tx_local(c, v, part->e->pos);
    }
    return parts;
}

/* What p says about part j, NULL if nothing. */
static Pat *find_part_pattern(const Pat *p, const Parts *parts, int j) {
    if (p->k != P_CON)
        return NULL;
    if (parts->con->ck != C_FIELDS)
        return j < p->n ? p->sub[j] : NULL;
    Pat *found = NULL;
    for (int i = 0; i < p->n; i++) {
        if (p->names[i] == parts->names[j])
            found = p->sub[i];
    }
    return found;
}

/* The tree for the values that con has made: the rows that fit it, with the parts of the value as
 * new columns in front. */
static Node *build_branch(Tree *t, const Rows *rows, Pat *con, Subject **s, int n) {
    Compiler *c = t->c;
    Parts parts = con->ck == C_FIELDS ? collect_fields(t, rows, con, s[0], n)
                                      : collect_arguments(t, rows, con, s[0], n);
    memcpy(parts.s + parts.n, s + 1, sizeof *parts.s * (size_t)(n - 1));

    Rows fitting = {0};
    for (int i = 0; i < rows->n; i++) {
        Pat *p = rows->v[i].p[0];
        if (!is_wild(p) && !is_same_constructor(p, con))
            continue;
        Pat **sub = arena_alloc(CA(c), sizeof(Pat *) * (size_t)(parts.n + 1));
        for (int j = 0; j < parts.n; j++) {
            sub[j] = find_part_pattern(p, &parts, j);
            if (!sub[j])
                sub[j] = new_pattern(c, P_ANY, p->pos);
        }
        Row z = with_columns(c, &rows->v[i], sub, parts.n, 0, n);
        if (p->k == P_VAR)
            add_binding(c, &z, p->v, s[0]);
        VPUSH(CA(c), &fitting, z);
    }
    Node *r = build_node(t, &fitting, parts.s, parts.n + n - 1, false);
    if (parts.n)
        return make_node(t, (Node){.k = N_BIND, .s = parts.s[0], .bound = parts.reads, .next = r});
    if (c->cross && con->ck != C_FIELDS)
        r = make_node(t, (Node){.k = N_BIND, .next = r}); /* a block of its own */
    /* Haxe counts one shared empty binding for each distinct branch. */
    if (!r->counted) {
        r->counted = true;
        t->serial++;
    }
    return r;
}

/* One branch for every constructor of the first column, in the order of their last occurrence. Rows
 * for null come before those that take anything. */
static Node *build_switch(Tree *t, const Rows *rows, Subject **s, int n) {
    Compiler *c = t->c;
    Rows rest = {0}, nulls = {0};
    VEC(Branch) branches = {0};
    for (int i = 0; i < rows->n; i++) {
        const Row *row = &rows->v[i];
        Pat *p = row->p[0];
        if (is_wild(p)) {
            Row z = with_columns(c, row, NULL, 0, 0, n);
            if (p->k == P_VAR)
                add_binding(c, &z, p->v, s[0]);
            VPUSH(CA(c), &rest, z);
            continue;
        }
        if (is_null_pattern(p)) {
            t->ordered |= rest.n > 0; /* this row overtakes the ones in rest */
            VPUSH(CA(c), &nulls, with_columns(c, row, NULL, 0, 0, n));
            continue;
        }
        int k = 0;
        while (k < branches.n && !is_same_constructor(branches.v[k].con, p))
            k++;
        if (k == branches.n)
            VPUSH(CA(c), &branches, ((Branch){.con = p}));
        else if (p->ck != C_FIELDS)
            branches.v[k].con = p; /* the last occurrence provides positions */
        if (!row->guarded)
            branches.v[k].unguarded = true;
    }
    for (int i = 1; i < branches.n; i++) {
        for (int k = i; k > 0; k--) {
            Branch b = branches.v[k];
            if (b.con->pos.lo >= branches.v[k - 1].con->pos.lo)
                break;
            branches.v[k] = branches.v[k - 1];
            branches.v[k - 1] = b;
        }
    }
    for (int k = 0; k < branches.n; k++)
        branches.v[k].node = build_branch(t, rows, branches.v[k].con, s, n);
    order_type_branches(t, branches.v, branches.n);

    Node *other = build_node(t, &rest, s + 1, n - 1, false);
    Node *r = other;
    if (branches.n) {
        r = make_node(t, (Node){.k = N_SWITCH,
                                .s = s[0],
                                .branches = branches.v,
                                .n = branches.n,
                                .other = other,
                                .rows = *rows});
        const Pat *first = branches.v[0].con;
        if (first->ck == C_CONST && first->e->k == X_BOOL && ty_is_null(c, s[0]->e->t))
            t->ordered = true; /* null is neither true nor false */
    }
    if (nulls.n) {
        for (int i = 0; i < rest.n; i++)
            VPUSH(CA(c), &nulls, rest.v[i]);
        other = build_node(t, &nulls, s + 1, n - 1, false);
    } else if (ty_is_null(c, s[0]->e->t))
        t->null_rest |= branches.n && rest.n;
    else
        return r;
    return make_node(t, (Node){.k = N_NULL, .s = s[0], .next = other, .other = r});
}

/* The first row takes everything that gets here. */
static Node *build_leaf(Tree *t, const Rows *rows, Row first, Subject **s, int n) {
    Compiler *c = t->c;
    for (int k = 0; k < n; k++) {
        if (first.p[k]->k == P_VAR)
            add_binding(c, &first, first.p[k]->v, s[k]);
    }
    Node *r = make_node(t, (Node){.k = N_LEAF, .row = first.case_index});
    if (first.guarded) {
        Rows below = {.v = rows->v + 1, .n = rows->n - 1};
        Node *other = build_node(t, &below, s, n, false);
        r = make_node(t, (Node){.k = N_GUARD, .row = first.case_index, .next = r, .other = other});
    }
    Binding *in_order = NULL; /* the first one met is the first one set */
    for (Binding *b = first.bound; b; b = b->next) {
        Binding *q = ANEW(CA(c), Binding);
        *q = (Binding){b->v, b->s, in_order};
        in_order = q;
    }
    if (in_order)
        r = make_node(t, (Node){.k = N_BIND, .bound = in_order, .next = r});
    return r;
}

/* Builds the tree for these rows with n columns, whose subjects are s. whole: the rows are still
 * those of the source, where not even `case [_, _]` is a leaf yet. */
static Node *build_node(Tree *t, const Rows *rows, Subject **s, int n, bool whole) {
    Compiler *c = t->c;
    if (!rows->n)
        return make_node(t, (Node){.k = N_FAIL});
    hx_enter(c->k, rows->v[0].at);
    Row first = copy_row(c, &rows->v[0], n);
    take_names(c, &first, s, n);
    bool all_wild = !whole;
    for (int k = 0; k < n; k++)
        all_wild = all_wild && is_wild(first.p[k]);
    if (all_wild) {
        Node *leaf = build_leaf(t, rows, first, s, n);
        hx_leave(c->k);
        return leaf;
    }

    Rows split = {0};
    for (int i = 0; i < rows->n; i++)
        split_first_column(c, copy_row(c, &rows->v[i], n), s, n, &split);

    /* The first column the first row has something to say about moves to the front. The ones
     * before it follow in reverse. */
    int col = 0;
    while (col < n && (is_wild(split.v[0].p[col]) || split.v[0].p[col]->k == P_EXTRACT))
        col++;
    if (col == n)
        col = 0;
    if (col) {
        Subject **columns = arena_alloc(CA(c), sizeof(Subject *) * (size_t)(n + 1));
        for (int k = 0; k < n; k++)
            columns[k] = s[k <= col ? col - k : k];
        Rows moved = {0};
        for (int i = 0; i < split.n; i++) {
            Row z = copy_row(c, &split.v[i], n);
            for (int k = 0; k <= col; k++)
                z.p[k] = split.v[i].p[col - k];
            split_first_column(c, z, columns, n, &moved);
        }
        s = columns;
        split = moved;
    }

    bool fetches = false;
    for (int i = 0; i < split.n; i++)
        fetches |= split.v[i].p[0]->k == P_EXTRACT;
    Node *r = fetches ? build_fetch(t, &split, s, n) : build_switch(t, &split, s, n);
    hx_leave(c->k);
    return r;
}

/* ---- coverage ---- */

/* What becomes of the values that get to a node. */
typedef enum Coverage {
    GAP_NOTED = -1, /* some have no case, note_missing() has been called: the walk is over */
    FALLS_THROUGH,  /* some have no case and nothing is known about them yet */
    COVERED         /* all find a case */
} Coverage;

/* Where a node is, seen from the root. */
typedef enum Depth {
    AT_TOP,   /* nothing but null tests, guards and bindings above */
    AT_AFTER, /* directly below the first switch */
    AT_DEEP
} Depth;

static Coverage check_node(Cover *v, Node *x, Depth at);

/* With a subject of unknown type the first constructor decides how it is inspected, as an array, an
 * enum value or anything else, and the others have to agree. */
static void check_same_kind(Cover *v, Subject *s, const Node *x) {
    Compiler *c = v->c;
    const Pat *first = x->branches[0].con;
    for (int i = 1; i < x->n; i++) {
        Pat *p = x->branches[i].con;
        if ((p->ck == C_ARRAY) == (first->ck == C_ARRAY) &&
            (p->ck == C_ENUM) == (first->ck == C_ENUM))
            continue;
        /* Reported where the decision after this constructor is taken: at the next value looked
         * at, or at its case. */
        const Row *row = x->rows.v;
        while (is_wild(row->p[0]) || !is_same_constructor(row->p[0], p))
            row++;
        const Pat *q = row->p[0];
        for (int j = 0; j < q->n; j++) {
            if (!is_wild(q->sub[j]))
                FAIL(c, ERR_PATTERN, q->ck == C_ENUM ? q->sub[j]->pos : s->e->pos,
                     MSG_PATTERN_TYPE);
        }
        FAIL(c, ERR_PATTERN, row->at, MSG_PATTERN_TYPE);
    }
}

static bool has_unknown_type(Compiler *c, const Subject *s) {
    Type *t = ty_under(c, s->e->t);
    return t->k == TY_DYN || t->k == TY_MONO;
}

/* With a subject of known type every constructor has to be one for that type. */
static void check_constructor_kind(Cover *v, const Subject *s, Pat *p) {
    Compiler *c = v->c;
    if (has_unknown_type(c, s))
        return;
    Type *t = ty_under(c, s->e->t);
    bool is_enum = t->k == TY_INST && t->i.d->k == D_ENUM;
    bool is_array = t->k == TY_INST && t->i.d == c->d_array;
    bool ok = !is_enum && !is_array;
    if (p->ck == C_ENUM)
        ok = is_enum;
    else if (p->ck == C_ARRAY)
        ok = is_array;
    if (!ok && !is_null_pattern(p))
        FAIL(c, ERR_PATTERN, p->pos, MSG_PATTERN_TYPE);
}

/* The order in which the branches of a switch are walked. Of several gaps the first one is
 * reported. */
static int compare_constructors(const Pat *a, const Pat *b) {
    if (a->ck != b->ck)
        return -1;
    switch (a->ck) {
    case C_ENUM:
        return a->f->index - b->f->index;
    case C_ARRAY:
        return a->n - b->n;
    case C_STATIC:
        return strcmp(a->f->name->s, b->f->name->s);
    case C_CONST: {
        const TExpr *x = a->e, *y = b->e;
        if (x->k != y->k) {
            /* Int, Float, String, Bool */
            bool before = x->k == X_INT || (x->k == X_FLOAT && y->k != X_INT) ||
                          (x->k == X_STRING && y->k == X_BOOL);
            return before ? -1 : 1;
        }
        if (x->k == X_STRING)
            return strcmp(x->s->s, y->s->s);
        if (x->k == X_FLOAT)
            return x->f < y->f ? -1 : x->f > y->f;
        return x->i < y->i ? -1 : x->i > y->i;
    }
    case C_TYPE:
        return a->e->k == X_TYPE && b->e->k == X_TYPE ? strcmp(a->e->d->path->s, b->e->d->path->s)
                                                      : 0;
    default:
        return 0;
    }
}

/* Notes what it means for the type parameters in the type of s that con made the value. */
static void learn_params(Cover *v, const Subject *s, const Pat *con) {
    Compiler *c = v->c;
    Type *subject = ty_follow(c, s->e->t);
    if (con->ck != C_ENUM || subject->k != TY_INST || subject->i.d != con->f->owner)
        return;
    Type *made = ty_follow(c, field_type(c, con->f));
    if (made->k == TY_FUN)
        made = ty_follow(c, made->fn.ret);
    if (made->k != TY_INST || made->i.d != subject->i.d)
        return;
    for (int i = 0; i < subject->i.d->params.n; i++) {
        Type *param = ty_follow(c, subject->i.p[i]);
        Type *arg = ty_follow(c, made->i.p[i]);
        bool arg_known = arg->k != TY_MONO && !(arg->k == TY_INST && arg->i.d->k == D_PARAM);
        if (param->k == TY_INST && param->i.d->k == D_PARAM && arg_known)
            VPUSH(CA(c), &v->known, ((KnownParam){param->i.d, arg}));
    }
}

/* Fills missing with the constructors that no branch takes for sure. */
static void collect_missing(Cover *v, const Node *x, const PatVec *all, PatVec *missing) {
    for (int i = 0; i < all->n; i++) {
        bool taken = false;
        for (int k = 0; k < x->n; k++) {
            const Branch *b = &x->branches[k];
            taken |= b->unguarded && is_same_constructor(b->con, all->v[i]);
        }
        if (!taken)
            VPUSH(CA(v->c), missing, all->v[i]);
    }
}

static Coverage check_switch(Cover *v, Node *x, Depth at) {
    Compiler *c = v->c;
    Subject *s = x->s;
    if (x->branches[0].con->ck == C_FIELDS)
        return check_node(v, x->branches[0].node, at); /* a structure is no decision */
    for (int i = 0; i < x->rows.n; i++) {
        Pat *p = x->rows.v[i].p[0];
        if (!is_wild(p))
            check_constructor_kind(v, s, p);
    }
    if (has_unknown_type(c, s))
        check_same_kind(v, s, x);

    PatVec all = {0}, missing = {0};
    Listing listing = list_constructors(v, s, x->branches[0].con, &all);
    collect_missing(v, x, &all, &missing);
    Depth below = at == AT_TOP ? AT_AFTER : AT_DEEP;
    /* a statement over numbers needs no default, and neither do all values of an enum abstract */
    bool may_fall = (v->is_statement && listing == LIST_OPEN && at == AT_TOP) ||
                    (listing == LIST_DECLARED && !missing.n);

    if (listing != LIST_CLOSED || missing.n) {
        Coverage r = check_node(v, x->other, below);
        if (r == FALLS_THROUGH && !may_fall) {
            note_missing(v, s, missing.v, missing.n);
            r = GAP_NOTED;
        }
        if (r == GAP_NOTED)
            return r;
    }

    /* Branches with one target are one, known by the last of them. */
    const Branch **order = arena_alloc(CA(c), sizeof(Branch *) * (size_t)(x->n + 1));
    int n = 0;
    for (int k = 0; k < x->n; k++) {
        int i = 0;
        while (i < n && order[i]->node != x->branches[k].node)
            i++;
        order[i] = &x->branches[k];
        if (i == n)
            n++;
    }
    for (int i = 1; i < n; i++) {
        for (int k = i; k > 0; k--) {
            const Branch *b = order[k];
            if (compare_constructors(b->con, order[k - 1]->con) >= 0)
                break;
            order[k] = order[k - 1];
            order[k - 1] = b;
        }
    }
    for (int i = 0; i < n; i++) {
        int known = v->known.n;
        learn_params(v, s, order[i]->con);
        Coverage r = check_node(v, order[i]->node, below);
        v->known.n = known;
        if (r == FALLS_THROUGH && !may_fall) {
            note_missing(v, s, missing.v, missing.n);
            r = GAP_NOTED;
        }
        if (r == GAP_NOTED)
            return r;
    }
    return COVERED;
}

static Coverage check_null_test(Cover *v, Node *x, Depth at) {
    Compiler *c = v->c;
    Node *null_side = x->next;
    while ((null_side->k == N_NULL || null_side->k == N_GUARD) && null_side->other == x->other)
        null_side = null_side->next; /* tested together */
    Coverage r = check_node(v, null_side, at);
    if (r == FALLS_THROUGH && at == AT_TOP)
        return check_node(v, x->other, at); /* null goes wherever the other tests lead */
    if (r == FALLS_THROUGH) {
        Pat null_pattern = {.k = P_CON, .ck = C_CONST, .e = tx_null(c, x->s->e->pos)};
        Pat *missing = &null_pattern;
        note_missing(v, x->s, &missing, 1);
        return GAP_NOTED;
    }
    if (r == GAP_NOTED)
        return r;

    r = check_node(v, x->other, at);
    if (r == FALLS_THROUGH && at == AT_TOP) {
        /* A legal null test can still fall through like an if without else. */
        v->partial_null = true;
        return COVERED;
    }
    if (r == FALLS_THROUGH) {
        note_missing(v, x->s, NULL, 0);
        return GAP_NOTED;
    }
    return r;
}

/* Does every value that gets to x find a case? The first gap ends the walk. */
static Coverage check_node(Cover *v, Node *x, Depth at) {
    if (x->seen == v->run)
        return COVERED;
    Compiler *c = v->c;
    Coverage r = COVERED;
    hx_enter(c->k, v->pos);
    switch (x->k) {
    case N_FAIL:
        r = FALLS_THROUGH;
        break;
    case N_LEAF:
        break;
    case N_BIND:
    case N_FETCH:
        r = check_node(v, x->next, at);
        break;
    case N_GUARD: /* counts as failed */
        r = check_node(v, x->other, at);
        if (r == FALLS_THROUGH && v->is_statement && at != AT_DEEP)
            r = COVERED;
        break;
    case N_NULL:
        r = check_null_test(v, x, at);
        break;
    case N_SWITCH:
        r = check_switch(v, x, at);
        break;
    }
    if (r == COVERED)
        x->seen = v->run;
    hx_leave(c->k);
    return r;
}

/* ---- the tree as code ---- */

/* In this section NULL is a statement that does nothing. */

/* One flat block, so that what the first part declares is still there for the second. */
static TExpr *in_order(Compiler *c, TExpr *a, TExpr *b) {
    if (!a)
        return b;
    if (!b)
        return a;
    int na = a->k == X_BLOCK ? a->nargs : 1;
    int nb = b->k == X_BLOCK ? b->nargs : 1;
    TExpr **list = arena_alloc(CA(c), sizeof *list * (size_t)(na + nb + 1));
    memcpy(list, a->k == X_BLOCK ? a->args : &a, sizeof *list * (size_t)na);
    memcpy(list + na, b->k == X_BLOCK ? b->args : &b, sizeof *list * (size_t)nb);
    return tx_block(c, list, na + nb, c->t_void, a->pos);
}

static TExpr **one_part(Compiler *c, TExpr *e) {
    TExpr **parts = arena_alloc(CA(c), sizeof *parts);
    *parts = e;
    return parts;
}

static TExpr *make_if(Compiler *c, TExpr *cond, TExpr *yes, TExpr *no) {
    TExpr *r = tx(c, X_IF, c->t_void, cond->pos);
    r->a = cond;
    r->b = yes ? yes : tx_block(c, NULL, 0, c->t_void, cond->pos);
    r->c = no;
    return r;
}

/* true and false both have a branch for sure. */
static bool has_both_bools(const Node *x) {
    const Pat *first = x->branches[0].con;
    return x->n == 2 && x->branches[0].unguarded && x->branches[1].unguarded &&
           first->ck == C_CONST && first->e->k == X_BOOL;
}

/* Extractors that are due: they run when a test first looks at their result. */
typedef struct PendingFetch {
    Fetch *f;
    Subject *s;
    const struct PendingFetch *next;
} PendingFetch;

/* Other branches still need the old list, so it is copied up to f. */
static const PendingFetch *without_fetch(Compiler *c, const PendingFetch *list, const Fetch *f) {
    if (list->f == f)
        return list->next;
    PendingFetch *copy = ANEW(CA(c), PendingFetch);
    *copy = *list;
    copy->next = without_fetch(c, list->next, f);
    return copy;
}

/* Runs the extractor whose result s is or is a part of, and before it the one it works on. */
static TExpr *run_fetch(Compiler *c, const Subject *s, const PendingFetch **pending) {
    while (s->up)
        s = s->up;
    if (s->e->k != X_LOCAL)
        return NULL;
    for (const PendingFetch *q = *pending; q; q = q->next) {
        Fetch *f = q->f;
        if (f->out != s->e->v)
            continue;
        *pending = without_fetch(c, *pending, f);
        TExpr *earlier = run_fetch(c, q->s, pending);
        TExpr *result = make_var(c, f->out, f->e, f->e->pos);
        TExpr *run = in_order(c, make_assign(c, f->arg, q->s->e), result);
        return in_order(c, earlier, run);
    }
    return NULL;
}

/* Trees that ask the same questions about the same things. */
static bool is_same_tree(const Node *x, const Node *y, int depth) {
    if (x == y)
        return true;
    if (!x || !y || depth > 40)
        return false;
    if (x->k != y->k || x->row != y->row || x->n != y->n || x->s != y->s || x->fetch != y->fetch)
        return false;
    if (!same_bindings(x->bound, y->bound))
        return false;
    for (int i = 0; i < x->n; i++) {
        const Branch *a = &x->branches[i], *b = &y->branches[i];
        if (a->unguarded != b->unguarded || !is_same_constructor(a->con, b->con) ||
            !is_same_tree(a->node, b->node, depth + 1))
            return false;
    }
    return is_same_tree(x->next, y->next, depth + 1) && is_same_tree(x->other, y->other, depth + 1);
}

/* Every value there is leads to the same place, so nobody looks at it, not even for null. */
static bool is_settled(Compiler *c, const Node *x) {
    if (ty_is_null(c, x->s->e->t))
        return false;
    /* A guarded alternative still needs its extractor if the default can run. */
    for (int i = 0; i < x->n; i++) {
        const Branch *b = &x->branches[i];
        if (!b->unguarded || !is_same_tree(b->node, x->branches[0].node, 0))
            return false;
    }
    const Pat *p = x->branches[0].con;
    if (p->ck == C_CONST)
        return p->e->k == X_BOOL && x->n == 2;
    if (p->ck != C_ENUM)
        return false;
    const Decl *d = p->f->owner;
    int all = 0;
    for (int i = 0; i < d->statics.n; i++)
        all += d->statics.v[i]->kind == F_CTOR;
    return x->n == all;
}

/* Does the tree leave out a switch that the ordered tests would ask? */
static bool has_unasked_switch(Compiler *c, Node *x, int run) {
    if (!x || x->asked == run)
        return false;
    x->asked = run;
    hx_enter(c->k, x->s ? x->s->e->pos : (Pos){0});
    bool r = false;
    if (x->k == N_SWITCH) {
        r = x->n > 1 && is_settled(c, x);
        for (int i = 0; i < x->n && !r; i++)
            r = has_unasked_switch(c, x->branches[i].node, run);
    }
    r = r || has_unasked_switch(c, x->next, run) || has_unasked_switch(c, x->other, run);
    hx_leave(c->k);
    return r;
}

static TExpr *emit_node(Tree *t, Node *x, const PendingFetch *pending);

static TExpr *emit_null_test(Tree *t, Node *x, const PendingFetch *pending) {
    Compiler *c = t->c;
    Pos pos = x->s->e->pos;
    Cover v = {.c = c, .is_statement = t->is_statement, .pos = pos, .run = ++t->runs};
    if (check_node(&v, x->next, AT_TOP) == FALLS_THROUGH)
        return emit_node(t, x->other, pending); /* null goes wherever the other tests lead */
    TExpr *fetched = run_fetch(c, x->s, &pending);
    TExpr *is_null = tx_binop(c, OP_EQ, x->s->e, tx_null(c, pos), c->t_bool, pos);
    TExpr *yes = emit_node(t, x->next, pending);
    TExpr *no = emit_node(t, x->other, pending);
    return in_order(c, fetched, make_if(c, is_null, yes, no));
}

static TExpr *emit_switch(Tree *t, Node *x, const PendingFetch *pending) {
    Compiler *c = t->c;
    if (x->branches[0].con->ck == C_FIELDS || is_settled(c, x))
        return emit_node(t, x->branches[0].node, pending);
    TExpr *fetched = run_fetch(c, x->s, &pending);
    /* Of a complete Bool switch the last test is the opposite of the first, see
     * make_constructor_test(). null counts as false, unless both sides are one. */
    bool complete = has_both_bools(x);
    TExpr *r = complete ? NULL : emit_node(t, x->other, pending);
    for (int i = x->n - 1; i >= 0; i--) {
        TExpr *yes = emit_node(t, x->branches[i].node, pending);
        c->typing.has_catch_all = !complete || x->branches[0].node == x->branches[1].node;
        TExpr *test = make_constructor_test(c, x->branches[i].con, x->s);
        r = make_if(c, test, yes, r);
        c->typing.has_catch_all = false;
    }
    return in_order(c, fetched, r);
}

/* The statement that leaves the number of the chosen case in t->pick. When the budget is used up,
 * t->budget is negative and the result is of no use. */
static TExpr *emit_node(Tree *t, Node *x, const PendingFetch *pending) {
    Compiler *c = t->c;
    if (--t->budget < 0)
        return NULL;
    TExpr *r = NULL;
    hx_enter(c->k, x->s ? x->s->e->pos : (Pos){0});
    switch (x->k) {
    case N_FAIL:
        break;
    case N_LEAF:
        r = make_assign(c, t->pick, tx_int(c, x->row, t->cases[x->row].pos));
        break;
    case N_GUARD: {
        TExpr *yes = emit_node(t, x->next, pending);
        TExpr *no = emit_node(t, x->other, pending);
        r = make_if(c, t->cases[x->row].guard, yes, no);
        break;
    }
    case N_NULL:
        r = emit_null_test(t, x, pending);
        break;
    case N_BIND: {
        TExpr *assigned = NULL;
        for (Binding *b = x->bound; b; b = b->next) {
            assigned = in_order(c, assigned, run_fetch(c, b->s, &pending));
            assigned = in_order(c, assigned, make_assign(c, b->v, b->s->e));
        }
        r = in_order(c, assigned, emit_node(t, x->next, pending));
        break;
    }
    case N_FETCH:
        for (Fetch *f = x->fetch; f; f = f->next) {
            PendingFetch *q = ANEW(CA(c), PendingFetch);
            *q = (PendingFetch){f, x->s, pending};
            pending = q;
        }
        r = emit_node(t, x->next, pending);
        break;
    case N_SWITCH:
        r = emit_switch(t, x, pending);
        break;
    }
    hx_leave(c->k);
    return r;
}

/* ---- the tree for generators ---- */

/* Those that write the code of another language from the typed program expect the tree itself: a
 * switch over the constructors with the body of the case in each place that leads to it. Parts of
 * the value are read into variables where they are known to exist, so nothing has to be evaluated
 * under a condition within a condition. */

static TExpr *in_parens(Compiler *c, TExpr *e) {
    if (e->k != X_BINOP)
        return e;
    TExpr *r = tx(c, X_PAREN, e->t, e->pos);
    r->a = e;
    return r;
}

/* e, which reads a subject or a part of one. An extractor whose result it reads first runs there:
 * result = extractor. */
static TExpr *read_subject(Tree *t, TExpr *e, const PendingFetch **pending) {
    Compiler *c = t->c;
    if (e->k != X_LOCAL) {
        TExpr *from = e->a && *pending ? read_subject(t, e->a, pending) : e->a;
        if (from == e->a)
            return e;
        TExpr *copy = ANEW(CA(c), TExpr);
        *copy = *e;
        copy->a = in_parens(c, from);
        return copy;
    }
    for (const PendingFetch *q = *pending; q; q = q->next) {
        Fetch *f = q->f;
        if (f->out != e->v)
            continue;
        *pending = without_fetch(c, *pending, f);
        TExpr *arg = read_subject(t, q->s->e, pending);
        TExpr *run = make_assign(c, f->out, copy_for_place(c, f->e, f->arg, in_parens(c, arg)));
        VPUSH(CA(c), &t->fetched, f->out);
        for (int i = t->fetched.n - 1; i > 0; i--)
            t->fetched.v[i] = t->fetched.v[i - 1];
        t->fetched.v[0] = f->out;
        return run;
    }
    return e;
}

static TExpr *shape_node(Tree *t, Node *x, const PendingFetch *pending);

static TExpr *shape_if(Tree *t, TExpr *cond, TExpr *yes, TExpr *no) {
    TExpr *r = make_if(t->c, cond, yes, no);
    r->t = t->result;
    return r;
}

/* What a branch for this constructor compares with. */
static TExpr *constructor_value(Compiler *c, const Pat *p) {
    if (p->ck == C_ENUM)
        return tx_int(c, p->f->index, p->pos);
    return p->ck == C_ARRAY ? tx_int(c, p->n, p->pos) : plain_constant(c, p->e);
}

static TExpr *shape_switch(Tree *t, Node *x, const PendingFetch *pending) {
    Compiler *c = t->c;
    const Pat *first = x->branches[0].con;
    if (first->ck == C_FIELDS)
        return shape_node(t, x->branches[0].node, pending);
    Subject subject = *x->s;
    subject.e = read_subject(t, subject.e, &pending);

    /* the order does not depend on that of the source */
    Branch *sorted = arena_alloc(CA(c), sizeof *sorted * (size_t)x->n);
    memcpy(sorted, x->branches, sizeof *sorted * (size_t)x->n);
    for (int i = 1; i < x->n; i++) {
        for (int k = i; k > 0; k--) {
            const Branch b = sorted[k];
            if (compare_constructors(b.con, sorted[k - 1].con) >= 0)
                break;
            sorted[k] = sorted[k - 1];
            sorted[k - 1] = b;
        }
    }

    Cover v = {.c = c, .is_statement = t->is_statement, .pos = t->pos, .run = ++t->runs};
    PatVec all = {0}, missing = {0};
    const bool finite = list_constructors(&v, x->s, first, &all) != LIST_OPEN;
    collect_missing(&v, x, &all, &missing);
    const bool complete = finite && !missing.n;

    const bool is_bool = first->ck == C_CONST && first->e->k == X_BOOL;
    if (is_bool && complete) {
        TExpr *no = shape_node(t, sorted[0].node, pending);
        TExpr *yes = shape_node(t, sorted[1].node, pending);
        return shape_if(t, subject.e, yes, no);
    }

    /* branches that lead to the same place are one */
    TExpr *r = tx(c, X_SWITCH, t->result, t->pos);
    r->flag = complete;
    r->flag2 = 1;
    r->cases = arena_alloc(CA(c), sizeof *r->cases * (size_t)(x->n + 1));
    Node **places = arena_alloc(CA(c), sizeof *places * (size_t)x->n);
    for (int i = 0; i < x->n; i++) {
        int k = 0;
        while (k < r->ncases && !is_same_tree(places[k], sorted[i].node, 0))
            k++;
        TCase *in = &r->cases[k];
        if (k == r->ncases) {
            places[r->ncases++] = sorted[i].node;
            *in = (TCase){.vals = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)x->n)};
        }
        in->vals[in->n++] = constructor_value(c, sorted[i].con);
    }
    if (r->ncases == 1 && complete)
        return shape_node(t, places[0], pending);
    for (int k = 0; k < r->ncases; k++) {
        TExpr *body = shape_node(t, places[k], pending);
        r->cases[k].body = body ? body : tx_block(c, NULL, 0, c->t_void, t->pos);
    }
    if (!complete)
        r->c = shape_node(t, x->other, pending);

    if (first->ck == C_ENUM) {
        r->a = tx(c, X_ENUM_INDEX, c->t_int, subject.e->pos);
        r->a->a = subject.e;
    } else if (first->ck == C_ARRAY)
        r->a = type_field_access(c, subject.e, ATOM(c, "length"), subject.e->pos);
    else
        r->a = subject.e;
    if (r->ncases > 1 || r->cases[0].n > 1)
        return r;
    TExpr *test = tx_binop(c, OP_EQ, in_parens(c, r->a), r->cases[0].vals[0], c->t_bool, r->a->pos);
    return shape_if(t, test, r->cases[0].body, r->c);
}

/* The tree as an expression with the value of the switch, NULL where no case is left. Bodies that
 * are needed more than once still are the same here, see shape_tree(). When the budget is used up,
 * t->budget is negative and the result is of no use. */
static TExpr *shape_node(Tree *t, Node *x, const PendingFetch *pending) {
    Compiler *c = t->c;
    if (--t->budget < 0)
        return NULL;
    t->shared |= x->written;
    x->written = true;
    TExpr *r = NULL;
    hx_enter(c->k, x->s ? x->s->e->pos : (Pos){0});
    switch (x->k) {
    case N_FAIL:
        break;
    case N_LEAF:
        r = t->cases[x->row].body;
        if (!r)
            r = tx_block(c, NULL, 0, c->t_void, t->cases[x->row].pos);
        else if (r->k != X_BLOCK)
            r = tx_block(c, one_part(c, r), 1, r->t, r->pos);
        break;
    case N_GUARD: {
        TExpr *yes = shape_node(t, x->next, pending);
        r = shape_if(t, t->cases[x->row].guard, yes, shape_node(t, x->other, pending));
        break;
    }
    case N_NULL: {
        Cover v = {.c = c, .is_statement = t->is_statement, .pos = t->pos, .run = ++t->runs};
        if (check_node(&v, x->next, AT_TOP) == FALLS_THROUGH) {
            r = shape_node(t, x->other, pending);
            break;
        }
        TExpr *tested = read_subject(t, x->s->e, &pending);
        TExpr *null = tx_null(c, tested->pos);
        null->t = tested->t;
        TExpr *is_null = tx_binop(c, OP_EQ, in_parens(c, tested), null, c->t_bool, tested->pos);
        TExpr *yes = shape_node(t, x->next, pending);
        r = shape_if(t, is_null, yes, shape_node(t, x->other, pending));
        break;
    }
    case N_BIND: {
        VEC(TExpr *) all = {0};
        for (Binding *b = x->bound; b; b = b->next)
            VPUSH(CA(c), &all, make_var(c, b->v, read_subject(t, b->s->e, &pending), b->s->e->pos));
        r = shape_node(t, x->next, pending);
        if (r)
            VPUSH(CA(c), &all, r);
        r = tx_block(c, all.v, all.n, t->result, t->pos);
        break;
    }
    case N_FETCH:
        for (Fetch *f = x->fetch; f; f = f->next) {
            PendingFetch *q = ANEW(CA(c), PendingFetch);
            *q = (PendingFetch){f, x->s, pending};
            pending = q;
        }
        r = shape_node(t, x->next, pending);
        break;
    case N_SWITCH:
        r = shape_switch(t, x, pending);
        break;
    }
    hx_leave(c->k);
    return r;
}

/* { temporaries; results of extractors; tree }, or the tree alone. NULL if it has become too
 * large. */
static TExpr *shape_tree(Tree *t, Node *root, Type *result, TExpr **pre, int npre) {
    Compiler *c = t->c;
    t->result = result;
    TExpr *tree = shape_node(t, root, NULL);
    if (t->budget < 0)
        return NULL;
    if (!tree)
        tree = tx_block(c, NULL, 0, c->t_void, t->pos);
    if (t->shared) /* every place has its own variables */
        tree = copy_for_place(c, tree, NULL, NULL);
    VEC(TExpr *) all = {0};
    for (int i = 0; i < npre; i++)
        VPUSH(CA(c), &all, pre[i]);
    for (int i = 0; i < t->fetched.n; i++) {
        t->fetched.v[i]->name = ATOM(c, "_hx_tmp");
        t->fetched.v[i]->assumed = true;
        VPUSH(CA(c), &all, make_var(c, t->fetched.v[i], NULL, t->pos));
    }
    if (!all.n)
        return tree;
    VPUSH(CA(c), &all, tree);
    return tx_block(c, all.v, all.n, result, t->pos);
}

/* ---- typing a case ---- */

/* While a case is typed, the type parameters of the functions and classes around it are unknown
 * types: matching a constructor of a generalized enum may settle them, for this case only. That is
 * why the locals and the return type are looked at through the same replacement and put back
 * afterwards. */

static int open_scopes(Compiler *c, OpenedParams *scopes) {
    int n = 0;
    for (TPChain *scope = c->sc->tps; scope && n < MAX_OPENED_SCOPES; scope = scope->up) {
        TParams *params = scope->p;
        if (!params->n)
            continue;
        Type **monos = arena_alloc(CA(c), sizeof(Type *) * (size_t)params->n);
        for (int i = 0; i < params->n; i++)
            monos[i] = ty_mono(c);
        scopes[n++] = (OpenedParams){params, monos};
    }
    return n;
}

static Type *open_type(const PCtx *x, Type *t) {
    if (!t)
        return t;
    for (int i = 0; i < x->nscopes; i++)
        t = ty_apply(x->c, x->scopes[i].params, x->scopes[i].monos, t);
    return t;
}

static Type *open_subject_type(const PCtx *x, Type *t) {
    Compiler *c = x->c;
    if (!is_tuple(t))
        return open_type(x, t);
    Type *r = ty_new(c, TY_FUN);
    *r = *t;
    r->fn.a = arena_alloc(CA(c), sizeof *r->fn.a * (size_t)(t->fn.n + 1));
    for (int i = 0; i < t->fn.n; i++) {
        r->fn.a[i] = t->fn.a[i];
        r->fn.a[i].t = open_type(x, t->fn.a[i].t);
    }
    return r;
}

/* case a, b, c is a | b | c. */
static Expr *join_alternatives(Compiler *c, const ExprVec *pats) {
    Expr *all = pats->v[pats->n - 1];
    for (int i = pats->n - 2; i >= 0; i--) {
        Expr *either = mk_expr(c->k, E_BINOP, pos_union(pats->v[i]->pos, all->pos));
        either->op = OP_OR;
        either->a = pats->v[i];
        either->b = all;
        all = either;
    }
    return all;
}

/* One case for a subject of type t. */
typedef struct CaseWork {
    PCtx *x;
    Type *t;
    Expr *pattern, *guard, *body;
    WithType w;
    TypedCase *out;
} CaseWork;

static void type_case_parts(Compiler *c, void *ud) {
    const CaseWork *k = ud;
    TypedCase *out = k->out;
    out->pat = type_pattern(k->x, k->pattern, k->t);
    if (has_null_pattern(out->pat))
        c->typing.null_pattern_count++;
    close_params(c, k->x->scopes, k->x->nscopes);
    close_params(c, k->x->ctors.v, k->x->ctors.n);
    if (k->guard)
        out->guard = coerce(c, type_expr(c, k->guard, WVAL), c->t_bool, k->guard->pos);

    if (!k->body) {
        if (k->w.k == W_TYPE)
            unify_or_fail(c, c->t_void, k->w.t, k->pattern->pos);
        out->body = tx_block(c, NULL, 0, c->t_void, out->pos);
    } else if (k->w.k == W_TYPE) {
        Type *want = open_type(k->x, k->w.t);
        out->body = coerce(c, type_apart(c, k->body, WTYPE(want)), want, k->body->pos);
    } else {
        out->body = type_apart(c, k->body, k->w);
    }
}

/* Types pattern, guard and body of one case for a subject of type t. The guard and the body see the
 * variables of the pattern. False after an error, when the other cases can still be looked at. */
static bool type_case(Compiler *c, Type *t, ExprVec *pats, Expr *guard, Expr *body, WithType w,
                      bool postfix, Pos p, TypedCase *out) {
    PatternLocals bound = {0};
    OpenedParams scopes[MAX_OPENED_SCOPES];
    PCtx x = {.c = c,
              .bound = &bound,
              .outer = c->locals,
              .vars = &out->vars,
              .postfix = postfix,
              .subject = p,
              .scopes = scopes};
    x.nscopes = open_scopes(c, scopes);

    Local *locals = c->locals;
    VEC(Type *) local_types = {0};
    Type *ret = c->fn ? c->fn->ret : NULL;
    if (x.nscopes) {
        for (Local *l = locals; l; l = l->up) {
            VPUSH(CA(c), &local_types, l->v->type);
            l->v->type = open_type(&x, l->v->type);
        }
        if (c->fn)
            c->fn->ret = open_type(&x, ret);
        t = open_subject_type(&x, t);
    }

    out->pos = p;
    CaseWork work = {&x, t, join_alternatives(c, pats), guard, body, w, out};
    bool ok = true;
    if (postfix)
        type_case_parts(c, &work);
    else
        ok = recover(c, type_case_parts, &work);

    if (c->fn)
        c->fn->ret = ret;
    int i = 0;
    for (Local *l = locals; l && x.nscopes; l = l->up)
        l->v->type = local_types.v[i++];
    c->locals = locals;
    return ok;
}

/* ---- subjects and rows ---- */

/* The switched values. */
typedef struct Values {
    TExpr **v;
    int n;
    Type *t; /* is_tuple() for `switch [a, b]`, even with a single element */
} Values;

static bool is_comprehension(const Expr *e) {
    return e->args.n == 1 && (e->args.v[0]->k == E_FOR || e->args.v[0]->k == E_WHILE);
}

static TExpr *type_value(Compiler *c, Expr *e, bool has_cases) {
    TExpr *value = type_expr(c, e, WVAL);
    if (has_cases)
        check_value(c, value);
    return value;
}

static Values type_values(Compiler *c, Expr *e, bool has_cases) {
    while (e->k == E_PAREN)
        e = e->a;
    Values r = {.n = 1};
    if (e->k != E_ARRAYDECL || is_comprehension(e)) {
        r.v = arena_alloc(CA(c), sizeof(TExpr *));
        r.v[0] = type_value(c, e, has_cases);
        r.t = r.v[0]->t;
        return r;
    }
    r.n = e->args.n;
    r.v = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)(r.n + 1));
    r.t = ty_new(c, TY_FUN);
    r.t->fn.n = r.n;
    r.t->fn.a = arena_alloc(CA(c), sizeof *r.t->fn.a * (size_t)(r.n + 1));
    for (int i = 0; i < r.n; i++) {
        r.v[i] = type_value(c, e->args.v[i], has_cases);
        r.t->fn.a[i].t = r.v[i]->t;
        r.t->fn.a[i].name = ATOM(c, "");
    }
    return r;
}

/* The values as subjects. What is not a plain name goes to a temporary, declared in pre. */
static Subject **make_subjects(Compiler *c, const Values *values, TExpr **pre, int *npre) {
    Subject **s = arena_alloc(CA(c), sizeof(Subject *) * (size_t)(values->n + 1));
    for (int i = 0; i < values->n; i++) {
        TExpr *decl;
        s[i] = ANEW(CA(c), Subject);
        s[i]->tuple = values->n > 1;
        s[i]->index = i;
        s[i]->e = temp_var(c, values->v[i], &decl);
        if (decl)
            pre[(*npre)++] = decl;
    }
    return s;
}

/* Adds the rows of one case. With several subjects (tuple) every alternative is a row of its own
 * right away, because each has its own columns. row holds everything but the patterns. */
static void add_rows(Compiler *c, Pat *p, int n, bool tuple, Row row, Rows *out) {
    if (tuple) {
        p = strip_names(p);
        if (p->k == P_OR) {
            add_rows(c, p->sub[0], n, tuple, row, out);
            add_rows(c, p->sub[1], n, tuple, row, out);
            return;
        }
    }
    if (p->k == P_TUPLE)
        row.p = replace_column(c, NULL, 0, p->sub, -1, n);
    else {
        row.p = arena_alloc(CA(c), sizeof(Pat *) * (size_t)(n + 1));
        row.p[0] = p;
    }
    VPUSH(CA(c), out, row);
}

/* TCase.vals: the condition, then the declarations of the variables. */
static void set_case_values(Compiler *c, TCase *out, TExpr *cond, const TypedCase *k) {
    out->n = k->vars.n + 1;
    out->vals = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)out->n);
    out->vals[0] = cond;
    for (int i = 0; i < k->vars.n; i++)
        out->vals[i + 1] = make_var(c, k->vars.v[i], NULL, k->pos);
}

/* ---- switch ---- */

typedef struct Switch {
    Compiler *c;
    Expr *e;
    bool is_statement; /* nobody wants a value */
    Values values;
    Subject **subjects;
    TExpr **pre; /* declarations of the temporaries */
    int npre;
    TypedCase *cases; /* the default is the last one, as `case _` */
    int ncases;
    TExpr *out; /* the X_SWITCH */
} Switch;

/* What the bodies of the cases are typed with. */
typedef struct CaseType {
    WithType w;
    Type *result;  /* still unknown: gets the common type of the bodies */
    bool min_void; /* one body without a value makes the whole switch Void */
} CaseType;

static CaseType choose_case_type(Compiler *c, WithType w) {
    CaseType r = {.w = w};
    if (w.k != W_TYPE)
        return r;
    Type *t = ty_follow(c, w.t);
    if (w.implicit && (t->k == TY_MONO || is_void(c, t))) {
        r.result = w.t;
        r.w = WVAL;
        r.w.implicit = true;
        r.min_void = true;
    } else if (t->k == TY_MONO) {
        r.result = w.t;
        r.w = WVAL;
    }
    return r;
}

/* `case var x` cannot stand for several subjects. Where a case above takes everything, nothing
 * gets to it, and it is only made to look like [_, _]. */
static void check_tuple_variables(Switch *s) {
    Compiler *c = s->c;
    int n = s->values.n;
    if (!n || !is_tuple(s->values.t))
        return;
    int i = 0;
    for (; i < s->ncases; i++) {
        const TypedCase *k = &s->cases[i];
        if (k->pat->k == P_VAR)
            FAIL(c, ERR_PATTERN, s->values.v[n - 1]->pos, "Invalid match: Not enough patterns");
        if (!k->guard && takes_everything(k->pat))
            break;
    }
    for (i++; i < s->ncases; i++) {
        Pat *p = s->cases[i].pat;
        if (p->k != P_VAR)
            continue;
        p->k = P_TUPLE;
        p->n = n;
        p->sub = new_subpatterns(c, n);
        for (int k = 0; k < n; k++)
            p->sub[k] = new_pattern(c, P_ANY, p->pos);
    }
}

/* False when a case has an error. The switch cannot be judged as a whole then. */
static bool type_cases(Switch *s, WithType w) {
    Compiler *c = s->c;
    Expr *e = s->e;
    int written = e->cases.n;
    s->ncases = written + (e->has_default ? 1 : 0);
    s->cases = arena_alloc(CA(c), sizeof *s->cases * (size_t)(s->ncases + 1));
    ExprVec wild = {0};
    VPUSH(CA(c), &wild, mk_ident(c->k, "_", e->pos));
    bool ok = true;
    for (int i = 0; i < written; i++) {
        Case *k = &e->cases.v[i];
        ok &= type_case(c, s->values.t, &k->pats, k->guard, k->body, w, false, k->pos,
                        &s->cases[i]);
    }
    if (e->has_default) {
        Pos pos = e->b ? e->b->pos : e->npos;
        ok &= type_case(c, s->values.t, &wild, NULL, e->b, w, false, pos, &s->cases[written]);
    }
    if (ok)
        check_tuple_variables(s);
    return ok;
}

/* Takes the place of a switch with an error: no type and no missing return is worth a complaint. */
static TExpr *broken_switch(Switch *s, WithType w) {
    Compiler *c = s->c;
    TExpr *r = tx(c, X_THROW, w.k == W_TYPE ? w.t : c->t_dyn, s->e->pos);
    r->a = tx_null(c, s->e->pos);
    return r;
}

/* The common type of the bodies, which are converted to it. */
static Type *unify_bodies(Switch *s, bool min_void) {
    Compiler *c = s->c;
    int n = s->ncases;
    if (!n)
        return c->t_void;
    TExpr **values = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)n);
    bool some_void = false;
    for (int i = 0; i < n; i++) {
        TExpr *body = s->cases[i].body;
        some_void |= is_void(c, body->t);
        values[i] = body->k == X_BLOCK && body->nargs ? body->args[body->nargs - 1] : body;
    }
    if (min_void && some_void)
        return c->t_void;
    Type *t = min_type(c, values, n, s->e->pos, false);
    for (int i = 0; i < n; i++) {
        TExpr *body = s->cases[i].body;
        if (!dead_end(c, body))
            s->cases[i].body = coerce_min(c, body, t, body->pos);
    }
    return t;
}

static void set_switch_type(Switch *s, const CaseType *want, WithType w) {
    Compiler *c = s->c;
    if (want->w.k == W_TYPE)
        s->out->t = w.t;
    if (want->w.k != W_VALUE)
        return;
    s->out->t = unify_bodies(s, want->min_void);
    if (want->result && !(want->min_void && is_void(c, want->result)))
        unify_or_fail(c, s->out->t, want->result, s->e->pos);
}

/* Warns about cases, or parts of them, that no value reaches. */
static void warn_unused_patterns(Switch *s) {
    Compiler *c = s->c;
    UseCheck u = {.c = c, .any = new_pattern(c, P_ANY, (Pos){0})};
    Matrix above = new_matrix(&u, s->ncases);
    for (int i = 0; i < s->ncases; i++) {
        PatList row = single(&u, s->cases[i].pat);
        Matrix none = new_empty_rows(&u, above.n);
        u.budget = USE_BUDGET;
        Use use = find_use(&u, above, none, none, row, (PatList){0}, (PatList){0});
        Pos pos = i < s->e->cases.n ? s->e->cases.v[i].pos : s->e->npos;
        if (use.k == UNUSED)
            warn(c, c->sc, WARN_UNUSED_PATTERN, pos, "This case is unused");
        else if (use.k == UNUSED_AT)
            warn(c, c->sc, WARN_UNUSED_PATTERN, use.at, "This pattern is unused");
        if (!s->cases[i].guard)
            VPUSH(CA(c), &above, row); /* a guard may let everything past */
    }
}

static Node *build_tree(Tree *t, const Switch *s) {
    const Expr *e = s->e;
    bool tuple = is_tuple(s->values.t);
    Rows rows = {0};
    for (int i = 0; i < s->ncases; i++) {
        Row row = {.guarded = s->cases[i].guard != NULL,
                   .at = i < e->cases.n ? e->cases.v[i].pos : e->pos,
                   .case_index = i};
        add_rows(s->c, s->cases[i].pat, s->values.n, tuple, row, &rows);
    }
    return build_node(t, &rows, s->subjects, s->values.n, tuple);
}

/* Reports values without a case. X_SWITCH.flag tells the code generator that there are none. */
static void check_coverage(Switch *s, Node *root) {
    Compiler *c = s->c;
    Pos p = s->e->pos;
    Cover v = {.c = c, .is_statement = s->is_statement, .pos = p, .run = 1};
    Coverage r = check_node(&v, root, AT_TOP);
    if (r == GAP_NOTED || (r == FALLS_THROUGH && !s->is_statement))
        FAIL(c, ERR_MATCH_INCOMPLETE, v.missing ? v.pos : s->values.v[0]->pos,
             MSG_PATTERNS_UNMATCHED, v.missing ? v.missing : "_");
    if (!s->is_statement) {
        s->out->flag = 1;
        return;
    }
    /* a statement may leave values out, so it is asked again as if it had a value */
    Cover strict = {.c = c, .pos = p, .run = 2};
    s->out->flag = check_node(&strict, root, AT_TOP) == COVERED && !strict.partial_null;
}

/* As a value, a switch without cases fails on the first subject unless its type has no
 * constructors. As a statement it never gets here. */
static void check_empty_switch(Switch *s) {
    Compiler *c = s->c;
    Pos p = s->e->pos;
    if (!s->values.n)
        FAIL(c, ERR_MATCH_INCOMPLETE, p, "Unmatched patterns: _");
    Cover v = {.c = c, .is_statement = s->is_statement, .pos = p, .run = 1};
    PatVec all = {0};
    if (list_constructors(&v, s->subjects[0], NULL, &all) != LIST_OPEN && !all.n)
        return;
    note_missing(&v, s->subjects[0], all.v, all.n);
    FAIL(c, ERR_MATCH_INCOMPLETE, v.pos, MSG_PATTERNS_UNMATCHED, v.missing);
}

/* Can the ordered tests do something else than the tree? build_node() has found some reasons
 * already, the others need the whole switch. */
static bool needs_tree_order(const Switch *s, const Tree *t, Node *root) {
    if (t->ordered)
        return true;
    if (t->null_rest) {
        bool has_default = false;
        for (int i = 0; i < s->ncases; i++)
            has_default |= !s->cases[i].guard && takes_everything(s->cases[i].pat);
        if (!has_default)
            return true;
    }
    /* the tree decides which extractors run, even when it needs none of them */
    for (int i = 0; i < s->ncases; i++) {
        if (has_extractor(s->cases[i].pat))
            return true;
    }
    return root && has_unasked_switch(s->c, root, 1);
}

/* The tree as a statement. NULL if it has become too large: then the cases are tested in the order
 * of the source after all. */
static TExpr *emit_tree(Tree *t, Node *root) {
    Compiler *c = t->c;
    t->pick = new_var(c, ATOM(c, "`case"), c->t_int, t->pos);
    t->pick->declared = true;
    bool open = c->typing.has_catch_all;
    c->typing.has_catch_all = false;
    TExpr *r = emit_node(t, root, NULL);
    c->typing.has_catch_all = open;
    return t->budget < 0 ? NULL : r;
}

/* The condition of a case, NULL if it is always true. */
static TExpr *lower_case(const Switch *s, const TypedCase *k) {
    if (k->guard)
        return lower_guarded(s->c, k->pat, s->subjects, s->values.n, k->guard);
    return lower_case_pattern(s->c, k->pat, s->subjects, s->values.n);
}

/* Cases that are tested one after the other. */
static void lower_cases_in_order(Switch *s) {
    Compiler *c = s->c;
    TExpr *sw = s->out;
    for (int i = 0; i < s->ncases; i++) {
        const TypedCase *k = &s->cases[i];
        TExpr *cond = lower_case(s, k);
        if (!cond && !k->vars.n) {
            sw->c = k->body; /* the default, nothing gets past it */
            return;
        }
        TCase *out = &sw->cases[sw->ncases++];
        set_case_values(c, out, cond ? cond : tx_bool(c, true, k->pos), k);
        out->body = k->body;
    }
}

/* Cases that compare the number the tree has left. Their variables are set by the tree already, so
 * they are declared in front of it: returns decls with these added. */
static TExpr *lower_cases_by_number(Switch *s, Var *pick, TExpr *decls) {
    Compiler *c = s->c;
    TExpr *sw = s->out;
    Pos p = s->e->pos;
    for (int i = 0; i < s->ncases; i++) {
        const TypedCase *k = &s->cases[i];
        for (int j = 0; j < k->vars.n; j++) {
            k->vars.v[j]->assumed = true;
            decls = in_order(c, decls, make_var(c, k->vars.v[j], NULL, k->pos));
        }
        TExpr *number = tx_local(c, pick, p);
        TExpr *chosen = tx_binop(c, OP_EQ, number, tx_int(c, i, p), c->t_bool, p);
        TExpr *test = lower_case(s, k);
        if (!k->guard && !sw->c && takes_everything(k->pat)) {
            sw->c = k->body;
            continue;
        }
        TCase *out = &sw->cases[sw->ncases++];
        out->n = 1;
        out->vals = arena_alloc(CA(c), sizeof(TExpr *));
        out->vals[0] = chosen;
        out->test = test ? test : tx_bool(c, true, k->pos);
        out->body = k->body;
    }
    return decls;
}

/* { temporaries; `case = -1; fields; variables; { tree } switch } */
static TExpr *assemble_tree_switch(Switch *s, TExpr *decls, TExpr *tree) {
    Compiler *c = s->c;
    Pos p = s->e->pos;
    for (int i = s->npre - 1; i >= 0; i--)
        decls = in_order(c, s->pre[i], decls);

    /* a block of its own: the cases describe it */
    TExpr *decision = tx(c, X_BLOCK, c->t_void, p);
    decision->flag2 = 1;
    decision->args = arena_alloc(CA(c), sizeof(TExpr *));
    decision->args[decision->nargs++] = tree;

    VEC(TExpr *) all = {0};
    if (decls->k != X_BLOCK)
        VPUSH(CA(c), &all, decls);
    for (int i = 0; decls->k == X_BLOCK && i < decls->nargs; i++)
        VPUSH(CA(c), &all, decls->args[i]);
    VPUSH(CA(c), &all, decision);
    VPUSH(CA(c), &all, s->out);
    return tx_block(c, all.v, all.n, s->out->t, p);
}

/* Fills in the cases and returns the finished expression. tree: the decision as code, or NULL. */
static TExpr *lower_switch(Switch *s, const Tree *t, TExpr *tree) {
    Compiler *c = s->c;
    TExpr *decls = NULL;
    if (tree) {
        decls = make_var(c, t->pick, tx_int(c, -1, s->e->pos), s->e->pos);
        for (int i = 0; i < t->reads.n; i++)
            decls = in_order(c, decls, make_var(c, t->reads.v[i], NULL, s->e->pos));
    }

    /* make_constructor_test() and lower_pattern() read these. Lowering can type other
     * functions with switches of their own, so the state of an outer switch has to come back. */
    bool has_catch_all = c->typing.has_catch_all;
    NullPlaces null_places = c->typing.null_places;
    c->typing.null_places = (NullPlaces){0};
    c->typing.has_catch_all = false;
    for (int i = 0; i < s->ncases; i++) {
        collect_null_places(c, s->cases[i].pat, "0");
        c->typing.has_catch_all |= !s->cases[i].guard && takes_everything(s->cases[i].pat);
    }

    s->out->cases = arena_alloc(CA(c), sizeof(TCase) * (size_t)(s->ncases + 1));
    if (tree)
        decls = lower_cases_by_number(s, t->pick, decls);
    else
        lower_cases_in_order(s);

    c->typing.null_places = null_places;
    c->typing.has_catch_all = has_catch_all;

    if (tree)
        return assemble_tree_switch(s, decls, tree);
    if (!s->npre)
        return s->out;
    s->pre[s->npre++] = s->out;
    return tx_block(c, s->pre, s->npre, s->out->t, s->e->pos);
}

/* The phases are described at the top of the file. Their order shows in error messages: all bodies
 * are typed before anything is said about coverage. */
TExpr *type_switch(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    bool has_cases = e->cases.n || e->has_default;
    if (!has_cases && w.k == W_NOVALUE)
        return type_expr(c, e->a, WVAL);
    Switch s = {.c = c, .e = e, .is_statement = w.k == W_NOVALUE};

    /* 1. subjects */
    s.values = type_values(c, e->a, has_cases);

    /* 2. patterns, guards and bodies */
    CaseType want = choose_case_type(c, w);
    int null_pattern_count = c->typing.null_pattern_count; /* of the switch around this one */
    c->typing.null_pattern_count = 0;
    if (!type_cases(&s, want.w)) {
        c->typing.null_pattern_count = null_pattern_count;
        return broken_switch(&s, w);
    }
    s.pre = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)(s.values.n + 2));
    s.subjects = make_subjects(c, &s.values, s.pre, &s.npre);
    s.out = tx(c, X_SWITCH, c->t_void, p);
    set_switch_type(&s, &want, w);

    /* 3. use */
    warn_unused_patterns(&s);

    /* 4. coverage */
    Tree tree = {.c = c,
                 .cases = s.cases,
                 .pos = p,
                 .is_statement = s.is_statement,
                 .budget = EMIT_BUDGET,
                 .runs = 2}; /* check_coverage() has used 1 and 2 */
    Node *root = NULL;
    if (s.ncases) {
        root = build_tree(&tree, &s);
        check_coverage(&s, root);
    } else
        check_empty_switch(&s);

    /* 5. lowering */
    if (c->cross && root) {
        TExpr *shape = shape_tree(&tree, root, s.out->t, s.pre, s.npre);
        if (shape) {
            c->typing.null_pattern_count = null_pattern_count;
            return shape;
        }
    }
    TExpr *decision = needs_tree_order(&s, &tree, root) ? emit_tree(&tree, root) : NULL;
    TExpr *r = lower_switch(&s, &tree, decision);
    c->typing.null_pattern_count = null_pattern_count;
    return r;
}

/* ---- e.match(pattern) ---- */

/* Is e.match(p) a pattern match for values of type t, and not a call of a method? */
bool has_enum_match(Compiler *c, Type *t) {
    for (int i = 0; i < 20; i++) {
        t = ty_follow(c, t);
        if (t->k != TY_INST)
            return false;
        Decl *d = t->i.d;
        if (d->k == D_ENUM)
            return true;
        if (d->k != D_ABSTRACT || d->flags & DF_CORE || !meta_has(d->meta, ":forward"))
            return false;
        if (decl_member(c, d, ATOM(c, "match")))
            return false;
        t = ty_apply(c, &d->params, t->i.p, d->under);
    }
    return false;
}

/* switch e { case p: true; default: false; }, where p must not bind anything. */
TExpr *type_match(Compiler *c, Expr *subject, Expr *pat, Pos p) {
    Values values = type_values(c, subject, true);
    ExprVec pats = {0};
    VPUSH(CA(c), &pats, pat);
    int null_pattern_count = c->typing.null_pattern_count;
    c->typing.null_pattern_count = 0;
    TypedCase only = {0};
    type_case(c, values.t, &pats, NULL, NULL, WNONE, true, p, &only);
    int npre = 0;
    TExpr **pre = arena_alloc(CA(c), sizeof(TExpr *) * (size_t)(values.n + 2));
    Subject **s = make_subjects(c, &values, pre, &npre);

    /* The walk is only for the incompatible patterns it reports, a gap is no error here. */
    bool tuple = is_tuple(values.t);
    Rows rows = {0};
    add_rows(c, only.pat, values.n, tuple, (Row){.at = p}, &rows);
    Tree tree = {.c = c, .cases = &only};
    Cover v = {.c = c, .is_statement = true, .pos = p, .run = 1};
    check_node(&v, build_node(&tree, &rows, s, values.n, tuple), AT_TOP);

    if (c->cross) {
        TypedCase both[2] = {only, {.pat = new_pattern(c, P_ANY, p), .pos = p}};
        both[0].body = tx_bool(c, true, p);
        both[1].body = tx_bool(c, false, p);
        add_rows(c, both[1].pat, values.n, tuple, (Row){.at = p, .case_index = 1}, &rows);
        Tree answer = {.c = c, .cases = both, .pos = p, .budget = EMIT_BUDGET, .runs = 1};
        Node *root = build_node(&answer, &rows, s, values.n, tuple);
        TExpr *shape = shape_tree(&answer, root, c->t_bool, pre, npre);
        if (shape) {
            c->typing.null_pattern_count = null_pattern_count;
            return shape;
        }
    }

    bool has_catch_all = c->typing.has_catch_all;
    c->typing.has_catch_all = true;
    TExpr *cond = lower_case_pattern(c, only.pat, s, values.n);
    c->typing.has_catch_all = has_catch_all;
    c->typing.null_pattern_count = null_pattern_count;

    TExpr *sw = tx(c, X_SWITCH, c->t_bool, p);
    sw->cases = ANEW(CA(c), TCase);
    sw->ncases = 1;
    set_case_values(c, &sw->cases[0], cond ? cond : tx_bool(c, true, p), &only);
    sw->cases[0].body = tx_bool(c, true, p);
    sw->c = tx_bool(c, false, p);
    if (!npre)
        return sw;
    pre[npre++] = sw;
    return tx_block(c, pre, npre, c->t_bool, p);
}
