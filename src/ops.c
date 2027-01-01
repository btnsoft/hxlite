/* Implicit conversions, operators and common types.
 *
 * coerce() is the usual way to use a value where a type is expected: it unifies, and when that is
 * not enough it applies an implicit conversion declared by an abstract. min_type() finds the type
 * that several branches or array elements have in common. type_binop() and type_unop() type
 * operators; an operator declared by an abstract is preferred to the built-in one.
 *
 * Type variables bound while something is tried stay bound unless trail_undo() takes them back, and
 * every such place has a trail_mark(). Compiler.ue holds the reasons of the last failed
 * unification.
 *
 * Sections: unification diagnostics, implicit conversions, common type of several branches, operand
 * classes, strings, built-in operators, overloaded operators, compound assignment, null coalescing,
 * binary operators in the source, unary. */
#include "typer.h"

#include <stdio.h>

/* A shallow copy of e under another type. The children are shared. */
static TExpr *copy_with_type(Compiler *c, const TExpr *e, Type *t) {
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    copy->t = t;
    return copy;
}

/* ---- unification diagnostics ---- */

/* The text of a buffer in memory that lives as long as the compilation. The buffer is freed. */
static char *finish_text(Compiler *c, Buf *b) {
    char *s = hx_sprintf(c->k, "%s", buf_cstr(b));
    buf_free(b);
    return s;
}

/* "{ a, ?b }" with the names in descending order. */
static void print_field_names(Compiler *c, Buf *b, const Anon *an) {
    VEC(Field *) sorted = {0};
    for (int i = 0; i < an->f.n; i++) {
        VPUSH(CA(c), &sorted, an->f.v[i]);
        for (int k = sorted.n - 1; k > 0; k--) {
            Field *before = sorted.v[k - 1];
            if (strcmp(sorted.v[k]->name->s, before->name->s) <= 0)
                break;
            sorted.v[k - 1] = sorted.v[k];
            sorted.v[k] = before;
        }
    }
    buf_putc(b, '{');
    for (int i = 0; i < sorted.n; i++) {
        const Field *f = sorted.v[i];
        buf_printf(b, "%s%s%s", i ? ", " : " ", f->flags & FF_OPTIONAL ? "?" : "", f->name->s);
    }
    buf_puts(b, " }");
}

/* The outside of a type; whatever is nested shows as dots. */
static const char *type_outline(Compiler *c, Type *t) {
    t = ty_resolve(t);
    Buf b;
    buf_init(&b, c->k->arena.mem);
    if (t->k == TY_FUN && t->fn.n == 1 && (!t->fn.a[0].name || !*t->fn.a[0].name->s)) {
        buf_puts(&b, "... -> ...");
    } else if (t->k == TY_FUN) {
        buf_putc(&b, '(');
        for (int i = 0; i < t->fn.n; i++)
            buf_printf(&b, "%s%s...", i ? ", " : "", t->fn.a[i].opt ? "?" : "");
        buf_puts(&b, ") -> ...");
    } else if (t->k == TY_INST && t->i.d->params.n) {
        buf_printf(&b, "%s<", decl_str(t->i.d));
        for (int i = 0; i < t->i.d->params.n; i++)
            buf_puts(&b, i ? ", ..." : "...");
        buf_putc(&b, '>');
    } else if (t->k == TY_ANON && t->an->status <= AS_CONST) {
        print_field_names(c, &b, t->an);
    } else {
        buf_puts(&b, ty_str(c, t));
    }
    return finish_text(c, &b);
}

/* The message for one reason, and in *code its error code. */
static const char *unify_error_text(Compiler *c, UErr *e, const char **code) {
    *code = ERR_TYPE_MISMATCH;
    switch (e->k) {
    case UE_CANNOT:
        return hx_sprintf(c->k, MSG_TYPE_SHOULD_BE, ty_str(c, e->a), ty_str(c, e->b));
    case UE_NOFIELD:
        *code = ERR_FIELD_NOT_FOUND;
        return hx_sprintf(c->k, "%s has no field %s%s", ty_str(c, e->a), e->name->s,
                          suggest_field(c, e->a, e->name->s)->s);
    case UE_EXTRAFIELD:
        *code = ERR_EXTRA_FIELD;
        return hx_sprintf(c->k, "%s has extra field %s", ty_str(c, e->a), e->name->s);
    case UE_KIND:
        return e->s;
    case UE_VISIBILITY:
        *code = ERR_PRIVATE_ACCESS;
        return hx_sprintf(c->k, "The field %s is not public", e->name->s);
    case UE_CONSTRAINT:
        *code = ERR_CONSTRAINT;
        return hx_sprintf(c->k, "Constraint check failure for %s", e->s);
    case UE_NOTOPT:
        return hx_sprintf(c->k, "Optional attribute of parameter %s differs", e->name->s);
    case UE_OPTIONAL_ARG:
        return "Optional parameters can't be forced";
    case UE_FINAL:
        return "Cannot unify final and non-final fields";
    case UE_CUSTOM:
        return e->s;
    default:
        return "";
    }
}

/* Such an entry only says where in the type the next reason belongs. */
static bool is_nested_error(UErrKind k) {
    return k == UE_FIELDTYPE || k == UE_ARG || k == UE_RET || k == UE_INVARIANT;
}

/* One level of the way from the compared types down to the mismatch. */
typedef struct Step {
    UErr *way; /* how this level is reached from the one above, NULL for the first */
    Type *a, *b;
    UErr *msg;
} Step;

/* "..., s, ..." with s as number at (from 1) of n. */
static const char *place_among(Compiler *c, const char *s, int at, int n) {
    Buf b;
    buf_init(&b, c->k->arena.mem);
    for (int i = 1; i <= n; i++) {
        if (i > 1)
            buf_puts(&b, ", ");
        buf_puts(&b, i == at ? s : "...");
    }
    return finish_text(c, &b);
}

/* Puts the texts *have and *want inside what surrounds them one level up. a and b are the types of
 * that level, NULL when they are not known. */
static void wrap_outlines(Compiler *c, const UErr *way, Type *a, Type *b, const char **have,
                          const char **want) {
    const char *x = *have, *y = *want;
    switch (way->k) {
    case UE_FIELDTYPE:
        *have = hx_sprintf(c->k, "{ %s: %s }", way->name->s, x);
        *want = hx_sprintf(c->k, "{ %s: %s }", way->name->s, y);
        break;
    case UE_ARG:
        /* parameters are compared the other way round, so the two sides change places */
        *have = hx_sprintf(c->k, "(%s) -> ...", place_among(c, y, way->i, way->n));
        *want = hx_sprintf(c->k, "(%s) -> ...", place_among(c, x, way->i, way->n));
        break;
    case UE_RET:
        *have = hx_sprintf(c->k, "(...) -> %s", x);
        *want = hx_sprintf(c->k, "(...) -> %s", y);
        break;
    default:
        a = a ? ty_resolve(a) : NULL;
        b = b ? ty_resolve(b) : NULL;
        if (a && a->k == TY_INST)
            *have = hx_sprintf(c->k, "%s<%s>", decl_str(a->i.d),
                               place_among(c, x, way->i, a->i.d->params.n));
        if (b && b->k == TY_INST)
            *want = hx_sprintf(c->k, "%s<%s>", decl_str(b->i.d),
                               place_among(c, y, way->i, b->i.d->params.n));
        break;
    }
}

/* The text and code for the reasons in Compiler.ue, which were recorded innermost first. Without
 * nesting every reason is a line of its own, otherwise the deepest reason leads and both types show
 * the way to it. */
char *unify_message(Compiler *c, const char **code) {
    c->pr_monos.n = 0;
    *code = ERR_TYPE_MISMATCH;
    if (!c->ue.n)
        return hx_sprintf(c->k, "Types cannot be unified");

    VEC(Step) levels = {0};
    VEC(UErr *) top = {0}; /* the reasons of the outermost level */
    VPUSH(CA(c), &levels, ((Step){0}));
    bool after_cannot = false;
    for (int i = c->ue.n - 1; i >= 0; i--) {
        UErr *e = &c->ue.v[i];
        if (e->k == UE_CANNOT && after_cannot)
            continue; /* the outer pair of types says enough */
        after_cannot = e->k == UE_CANNOT;
        if (is_nested_error(e->k)) {
            VPUSH(CA(c), &levels, ((Step){.way = e}));
            continue;
        }
        Step *level = &levels.v[levels.n - 1];
        if (after_cannot) {
            level->a = e->a;
            level->b = e->b;
        }
        level->msg = e;
        if (levels.n == 1)
            VPUSH(CA(c), &top, e);
    }

    if (levels.n == 1) {
        Buf b;
        const char *ignored = NULL;
        buf_init(&b, c->k->arena.mem);
        for (int i = 0; i < top.n; i++) /* the first reason gives the code */
            buf_printf(&b, "%s%s", i ? "\n" : "",
                       unify_error_text(c, top.v[i], i ? &ignored : code));
        return finish_text(c, &b);
    }

    Step *deepest = &levels.v[levels.n - 1];
    const char *msg = deepest->msg ? unify_error_text(c, deepest->msg, code) : "";
    const char *have = deepest->a ? type_outline(c, deepest->a) : "Dynamic";
    const char *want = deepest->b ? type_outline(c, deepest->b) : "Dynamic";
    for (int i = levels.n - 1; i > 0; i--) {
        const Step *outer = &levels.v[i - 1];
        wrap_outlines(c, levels.v[i].way, outer->a, outer->b, &have, &want);
    }
    return hx_sprintf(c->k, "error: %s\nhave: %s\nwant: %s", msg, have, want);
}

/* The line about the argument being typed, "" outside of calls. */
const char *arg_note(Compiler *c) {
    if (!c->typing.arg_name)
        return "";
    return hx_sprintf(c->k, "\nFor %sfunction argument '%s'", c->typing.arg_opt ? "optional " : "",
                      c->typing.arg_name->s);
}

/* Puts the reason why a does not unify with b into c->k->diag. */
static void describe_mismatch(Compiler *c, Type *a, Type *b, Pos p) {
    if (!c->ue.n) {
        UErr e = {.k = UE_CANNOT, .a = a, .b = b};
        VPUSH(CA(c), &c->ue, e);
    }
    const char *code;
    char *m = unify_message(c, &code);
    bool nested = !strncmp(m, "error: ", 7); /* this form stands alone */
    NAME_ARGUMENT(c);
    hx_describe(c->k, code, p, "%s%s", m, nested ? "" : arg_note(c));
}

_Noreturn void unify_fail(Compiler *c, Type *a, Type *b, Pos p) {
    describe_mismatch(c, a, b, p);
    hx_rethrow(c->k);
}

/* The mismatch of an argument ends the call, any other leaves the types as they are written. */
static void report_mismatch(Compiler *c, Type *a, Type *b, Pos p) {
    describe_mismatch(c, a, b, p);
    if (c->typing.arg_name)
        hx_rethrow(c->k);
    go_on_or_leave(c);
}

void unify_or_raise(Compiler *c, Type *a, Type *b, Pos p) {
    if (!ty_unify(c, a, b))
        unify_fail(c, a, b, p);
}

/* Untyped code may put anything anywhere, except into the arguments of a call. */
void unify_or_fail(Compiler *c, Type *a, Type *b, Pos p) {
    if (!ty_unify(c, a, b) && !c->typing.untyped)
        report_mismatch(c, a, b, p);
}

/* What does not fit into a pattern makes the case useless, so nothing goes on with it. */
void unify_pattern(Compiler *c, Type *a, Type *b, Pos p) {
    if (!ty_unify(c, a, b) && !c->typing.untyped)
        unify_fail(c, a, b, p);
}

/* ---- implicit conversions ----
 *
 * An abstract declares conversions with "from" and "to" types, which need no code, and with @:from
 * and @:to functions, which are called. find_cast() looks for the function; whether the types alone
 * are enough is left to unification. */

typedef struct CastHit {
    Decl *d;  /* the abstract that declares the conversion */
    Type *at; /* its instance */
    Field *f;
    bool to;  /* @:to, otherwise @:from */
} CastHit;

/* Is the conversion f being applied or its body being typed? Using it again would never end. */
static bool is_cast_active(Compiler *c, Field *f) {
    if (c->sc && c->sc->field == f)
        return true;
    for (int i = 0; i < c->cast_fields.n; i++) {
        if (c->cast_fields.v[i] == f)
            return true;
    }
    return false;
}

/* The parameters of multi type abstract t as @:multiType wants them, or NULL while one that it
 * selects by is unknown. @:multiType(@:followWithAbstracts K) looks through abstract keys. */
static Type **multi_type_params(Compiler *c, Type *t) {
    Decl *d = t->i.d;
    Type **ps = arena_alloc(CA(c), sizeof *ps * (size_t)(d->params.n + 1));
    if (d->params.n)
        memcpy(ps, t->i.p, sizeof *ps * (size_t)d->params.n);
    Meta *meta = meta_find(d->meta, ":multiType");
    for (int i = 0; meta && i < meta->params.n; i++) {
        Expr *e = meta->params.v[i];
        bool follow = e->k == E_META && e->a && meta_has(e->meta, ":followWithAbstracts");
        if (follow)
            e = e->a;
        if (e->k != E_IDENT)
            continue;
        for (int k = 0; k < d->params.n; k++) {
            if (d->params.v[k].t->i.d->name != e->name)
                continue;
            if (ty_follow(c, ps[k])->k == TY_MONO)
                return NULL;
            if (follow)
                ps[k] = ty_under(c, ps[k]);
        }
    }
    return ps;
}

/* What a multi type abstract becomes for these type parameters: the result of the first @:to
 * function that takes them, NULL when none does. *via receives the function when via is given. */
Type *multi_type(Compiler *c, Type *t, Field **via) {
    t = ty_follow(c, t);
    Decl *d = t->i.d;
    ensure(c, d, PH_FIELDS);
    Type **ps = multi_type_params(c, t);
    if (!ps)
        return NULL;
    Type *under = ty_apply(c, &d->params, ps, d->under);
    for (int i = 0; i < d->to.n; i++) {
        Field *f = d->to.v[i].f;
        if (!f)
            continue;
        int mark = trail_mark(c);
        Type *ft = ty_follow(c, inst_params(c, &f->params, field_type_in(c, f, t), NULL));
        bool takes = ft->k == TY_FUN &&
                     (f->flags & FF_IMPL ||
                      (ft->fn.n >= 1 && ty_unify_quiet(c, under, ft->fn.a[0].t)));
        if (takes) {
            Type *ret = ty_follow(c, ft->fn.ret);
            if (ret->k == TY_INST || via) {
                if (via)
                    *via = f;
                return ret;
            }
        }
        trail_undo(c, mark);
    }
    return NULL;
}

/* Does a fit b on one side of a conversion? Strictly equal types at first. In the loose round one
 * more conversion may follow, but only when the abstract says so. */
static bool cast_types_match(Compiler *c, Decl *d, Type *a, Type *b, bool loose) {
    if (!loose)
        return ty_eq(c, a, b, EQ_STRICT);
    return ty_unify_step(c, a, b, d->flags & DF_CORE || meta_has(d->meta, ":transitive"));
}

/* Expressions stand for values of any type here, ExprOf<T> for a T. */
static Type *macro_value_type(Compiler *c, Type *t) {
    t = ty_resolve(t);
    if (t->k == TY_INST && !strcmp(t->i.d->path->s, "haxe.macro.ExprOf"))
        return t->i.p[0];
    bool any = t->k == TY_MONO ||
               (t->k == TY_INST && same_type_path(t->i.d, "haxe.macro.Expr"));
    return any ? c->t_dyn : t;
}

/* A @:from function of the abstract `own` that turns value into left. */
static bool find_from_cast(Compiler *c, Type *value, Type *left, Type *own, CastHit *h,
                           bool loose) {
    Decl *d = own->i.d;
    ensure(c, d, PH_FIELDS);
    bool dyn = ty_is_dyn(c, value);
    if (d->flags & DF_MULTITYPE && ty_is(c, value, d))
        return false; /* what it stands for is no way to other parameters */
    for (int i = 0; i < d->from.n; i++) {
        Field *f = d->from.v[i].f;
        if (!f)
            continue;
        if (dyn) {
            /* a Dynamic value is only converted by functions that ask for exactly Dynamic */
            Type *ft = ty_follow(c, field_type(c, f));
            if (ft->k != TY_FUN || !ft->fn.n)
                continue;
            Type *arg = ft->fn.a[0].t;
            if (!ty_is_dyn(c, f->meth == M_MACRO ? macro_value_type(c, arg) : arg))
                continue;
            *h = (CastHit){d, own, f, false};
            return true;
        }
        int mark = trail_mark(c);
        Type *ft = ty_follow(c, inst_params(c, &f->params, field_type(c, f), NULL));
        if (ft->k == TY_FUN && ft->fn.n >= 1) {
            Type *arg = ft->fn.a[0].t, *ret = ft->fn.ret;
            if (f->meth == M_MACRO) {
                arg = macro_value_type(c, arg);
                ret = macro_value_type(c, ret);
            }
            /* the function's own parameters stand for the abstract's */
            arg = ty_apply(c, &d->params, own->i.p, arg);
            ret = ty_apply(c, &d->params, own->i.p, ret);
            if (cast_types_match(c, d, value, arg, loose) &&
                cast_types_match(c, d, ret, left, loose)) {
                *h = (CastHit){d, own, f, false};
                return true;
            }
        }
        trail_undo(c, mark);
    }
    return false;
}

/* The result of @:to function f, seen as ret, without the Null it is declared with. */
static Type *strip_declared_null(Compiler *c, Field *f, Type *ret) {
    Type *declared = ty_follow(c, field_type(c, f));
    declared = declared->k == TY_FUN ? declared->fn.ret : ret;
    while (ty_is_null(c, declared) && ty_is_null(c, ret)) {
        ret = ty_follow_null(c, ret)->i.p[0];
        declared = ty_follow_null(c, declared)->i.p[0];
    }
    return ret;
}

/* A @:to function of the abstract `own` whose result is left. */
static bool find_to_cast(Compiler *c, Type *left, Type *own, CastHit *h, bool loose) {
    Decl *d = own->i.d;
    ensure(c, d, PH_FIELDS);
    bool dyn = ty_is_dyn(c, left);
    for (int i = 0; i < d->to.n; i++) {
        Field *f = d->to.v[i].f;
        if (!f || (d->flags & DF_MULTITYPE && !(f->flags & FF_IMPL)))
            continue;
        int mark = trail_mark(c);
        Type *ft = ty_follow(c, inst_method(c, f, own));
        if (ft->k != TY_FUN)
            continue;
        if (dyn) {
            if (!ty_is_dyn(c, ft->fn.ret))
                continue;
            *h = (CastHit){d, own, f, true};
            return true;
        }
        bool takes = true;
        if (!(f->flags & FF_IMPL)) {
            /* a static function takes the value as what it stands for, exactly */
            takes = ft->fn.n >= 1 && ty_eq(c, ty_apply(c, &d->params, own->i.p, d->under),
                                           ft->fn.a[0].t, EQ_STRICT);
        }
        Type *ret = strip_declared_null(c, f, ft->fn.ret);
        if (takes && cast_types_match(c, d, ret, left, loose)) {
            *h = (CastHit){d, own, f, true};
            return true;
        }
        trail_undo(c, mark);
    }
    return false;
}

static Type *as_abstract(Type *t) {
    return t->k == TY_INST && t->i.d->k == D_ABSTRACT ? t : NULL;
}

/* The function that turns a value into left, seen as right. Exact matches are looked at first, and
 * within each round declared types before functions; those need no call, so the search ends without
 * a hit. Then plain types are looked at through what the abstract declares: only the first type
 * that differs counts. value keeps its typedefs and its Null, a type parameter may be bound to it. */
static bool find_cast(Compiler *c, Type *value, Type *left, Type *right, CastHit *h, int depth) {
    if (depth > 12)
        return false;
    left = ty_follow(c, left);
    right = ty_follow(c, right);
    Type *target = as_abstract(left), *source = as_abstract(right);
    if (!target && !source)
        return false;

    Type *declared_to = source, *declared_from = target;
    if (!target || !source) {
        /* Dynamic is taken by functions only */
        if (target && ty_is_dyn(c, value))
            declared_from = NULL;
        if (source && ty_is_dyn(c, left))
            declared_to = NULL;
    }
    for (int loose = 0; loose < 2; loose++) {
        if (ty_declared(c, value, left, declared_to, declared_from, loose))
            break;
        if (source && find_to_cast(c, left, source, h, loose))
            return true;
        if (target && find_from_cast(c, value, left, target, h, loose))
            return true;
    }
    if (target && source)
        return false;

    Type *own = target ? target : source;
    Decl *d = own->i.d;
    int n = target ? d->from.n : d->to.n;
    for (int i = 0; i < n; i++) {
        Type *t = target ? d->from.v[i].t : d->to.v[i].t;
        if (!t)
            continue;
        int mark = trail_mark(c);
        bool same = ty_eq(c, t, own, EQ_STRICT);
        trail_undo(c, mark);
        if (same)
            continue;
        t = ty_apply(c, &d->params, own->i.p, t);
        if (target)
            return find_cast(c, value, t, right, h, depth + 1);
        return find_cast(c, value, left, t, h, depth + 1);
    }
    return false;
}

typedef struct MacroCast {
    Field *f;
    ExprVec *args;
    Type *t;
    Pos p;
    TExpr *out;
} MacroCast;

static void try_macro_cast(Compiler *c, void *ud) {
    MacroCast *m = ud;
    m->out = macro_call(c, m->f, m->args, NULL, WTYPE(m->t), m->p);
    unify_or_raise(c, m->out->t, m->t, m->p);
}

/* A conversion written as a macro. When its result does not fit, the error is that of the types as
 * if there were no conversion; every other error of the macro stays. */
static TExpr *apply_macro_cast(Compiler *c, TExpr *e, Type *t, Field *f, Pos p) {
    ExprVec args = {0};
    VPUSH(CA(c), &args, typed_code(c, e));
    MacroCast mc = {f, &args, t, p, NULL};
    if (!attempt(c, try_macro_cast, &mc)) {
        const char *code = c->k->diag.code;
        if (strcmp(code, ERR_TYPE_MISMATCH) && strcmp(code, ERR_EXTRA_FIELD) &&
            strcmp(code, ERR_MISSING_FIELD))
            hx_rethrow(c->k);
        c->cast_fields.n = 0;
        c->ue.n = 0;
        ty_unify(c, e->t, t);
        unify_fail(c, e->t, t, p);
    }
    return mc.out;
}

/* The type of the function f where it makes a `to` of a `from`. */
static Type *conversion_type(Compiler *c, Field *f, Type *from, Type *to) {
    Type *host = ty_inst_monos(c, f->owner);
    Type *t = ty_apply(c, &f->owner->params, host->i.p, f->type);
    if (f->params.n)
        t = inst_params(c, &f->params, t, NULL);
    ty_unify_quiet(c, from, f->flags & FF_IMPL || !t->fn.n ? host : t->fn.a[0].t);
    ty_unify_quiet(c, t->fn.ret, to);
    return t;
}

static TExpr *apply_cast(Compiler *c, TExpr *e, Type *t, CastHit *h, Pos p) {
    Field *f = h->f;
    if (is_cast_active(c, f))
        FAIL(c, ERR_RECURSIVE_CAST, p, "Recursive implicit cast");
    int depth = c->cast_fields.n;
    VPUSH(CA(c), &c->cast_fields, f);
    TExpr *r;
    if (f->meth == M_MACRO) {
        r = apply_macro_cast(c, e, t, f, p); /* keeps the type the macro gave it */
        r->implicit = true;
        c->cast_fields.n = depth;
        return r;
    }

    field_type(c, f);
    if (h->to && f->flags & FF_IMPL && !f->ast->fn->body && !c->cross) {
        r = cast_expr(c, e, t, p); /* only declared: the value stays as it is */
    } else {
        TExpr **args = arena_alloc(CA(c), sizeof *args);
        args[0] = e;
        TExpr *callee = tx_static(c, f, p);
        if (c->cross)
            callee->t = conversion_type(c, f, e->t, t);
        int nargs = 1;
        args = add_pos(c, f, args, &nargs, p);
        r = tx_call(c, callee, args, nargs, t, p);
        if (f->flags & FF_IMPL)
            r->flag = 1; /* first argument is an abstract receiver */
    }
    r->implicit = true;
    c->cast_fields.n--;
    if (!c->cross)
        return r;
    TExpr *marked = tx(c, X_PAREN, t, p);
    marked->a = r;
    marked->implicit = true;
    marked->annotation = ANEW(CA(c), Meta);
    marked->annotation->name = ATOM(c, ":implicitCast");
    marked->annotation->pos = p;
    return marked;
}

TExpr *cast_expr(Compiler *c, TExpr *e, Type *t, Pos p) {
    TExpr *r = tx(c, X_CAST, t, p);
    r->a = e;
    return r;
}

/* Does the abstract declare a conversion function in this direction? */
static bool has_cast_function(Compiler *c, Type *t, bool to) {
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return false;
    Decl *d = t->i.d;
    if (d->flags & (DF_CORE | DF_MULTITYPE) || d->phase < PH_HEADER)
        return false;
    ensure(c, d, PH_FIELDS);
    int n = to ? d->to.n : d->from.n;
    for (int i = 0; i < n; i++) {
        if (to ? d->to.v[i].f : d->from.v[i].f)
            return true;
    }
    return false;
}

/* Does a function have a say before the types are compared? */
static bool prefers_cast(Compiler *c, TExpr *e, Type *t, CastHit *h) {
    Type *have = ty_follow(c, e->t), *want = ty_follow(c, t);
    bool from_value = has_cast_function(c, have, true);
    if (!has_cast_function(c, want, false) && !from_value)
        return false;
    int mark = trail_mark(c), nerrors = c->ue.n;
    bool found = find_cast(c, e->t, want, have, h, 0);
    if (!found && have->k != TY_MONO && want->k != TY_MONO)
        trail_undo(c, mark);
    c->ue.n = nerrors;
    return found;
}

/* Like coerce(), but reports by its result. *out receives the converted value. On failure the type
 * bindings are taken back and *out is e. */
bool can_coerce(Compiler *c, TExpr *e, Type *t, TExpr **out) {
    int mark = trail_mark(c), nerrors = c->ue.n;
    *out = e;
    if (ty_eq(c, t, e->t, EQ_STRICT))
        return true;
    CastHit h;
    if (prefers_cast(c, e, t, &h)) {
        *out = apply_cast(c, e, t, &h, e->pos);
        return true;
    }
    if (ty_unify_quiet(c, e->t, t))
        return true;
    if (find_cast(c, e->t, t, e->t, &h, 0)) {
        c->ue.n = nerrors;
        *out = apply_cast(c, e, t, &h, e->pos);
        return true;
    }
    c->ue.n = nerrors;
    if (ty_unify_quiet(c, e->t, t))
        return true; /* an unknown type may have been settled on the way */
    trail_undo(c, mark);
    return false;
}

/* The order matters: equal types need nothing, a conversion function that applies is called even
 * where the types would unify, and only then do plain unification and the remaining conversions
 * follow. strict: a mismatch is an error in untyped code too. */
static TExpr *coerce_or_fail(Compiler *c, TExpr *e, Type *t, Pos p, bool strict) {
    CastHit h;
    if (strict || !c->typing.untyped)
        check_specialization(c, e->t, t, p);
    if (ty_eq(c, t, e->t, EQ_STRICT))
        return e;
    if (prefers_cast(c, e, t, &h))
        return apply_cast(c, e, t, &h, p);
    if (ty_unify(c, e->t, t))
        return e;
    if (find_cast(c, e->t, t, e->t, &h, 0))
        return apply_cast(c, e, t, &h, p);
    if (ty_unify(c, e->t, t))
        return e; /* an unknown type may have been settled on the way */
    if (strict)
        unify_fail(c, e->t, t, p);
    if (!c->typing.untyped)
        report_mismatch(c, e->t, t, p);
    return e;
}

TExpr *coerce(Compiler *c, TExpr *e, Type *t, Pos p) {
    return coerce_or_fail(c, e, t, p, false);
}

TExpr *coerce_raise(Compiler *c, TExpr *e, Type *t, Pos p) {
    return coerce_or_fail(c, e, t, p, true);
}

/* ---- common type of several branches ---- */

/* Does the value include null: by its type, or because it is or ends with a null literal? */
static bool is_null_value(Compiler *c, TExpr *e) {
    if (ty_is_null(c, e->t) || e->k == X_NULL)
        return true;
    if (e->k == X_BLOCK)
        return e->nargs && is_null_value(c, e->args[e->nargs - 1]);
    return e->k == X_PAREN && is_null_value(c, e->a);
}

/* Appends t and everything it extends, implements or is constrained to. Each declaration is listed
 * once, nearer ones first. out has room for a few more than the 60 where the search ends. */
static void collect_base_types(Compiler *c, Type *t, Type **out, int *n, int depth) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || depth > 30 || *n > 60)
        return;
    for (int i = 0; i < *n; i++) {
        if (out[i]->i.d == t->i.d)
            return;
    }
    Decl *d = t->i.d;
    if (d->k == D_PARAM) {
        ensure(c, d, PH_HEADER);
        out[(*n)++] = t;
        for (int i = 0; i < d->cons.n; i++)
            collect_base_types(c, d->cons.v[i], out, n, depth + 1);
        return;
    }
    out[(*n)++] = t;
    if (d->k != D_CLASS && d->k != D_INTERFACE)
        return;
    ensure(c, d, PH_HEADER);
    if (d->super)
        collect_base_types(c, ty_apply(c, &d->params, t->i.p, d->super), out, n, depth + 1);
    for (int i = 0; i < d->impl.n; i++)
        collect_base_types(c, ty_apply(c, &d->params, t->i.p, d->impl.v[i]), out, n, depth + 1);
}

/* Null<T> only differs from T when T itself cannot be null. */
static bool is_narrow_null(Compiler *c, Type *t) {
    if (!ty_is_null(c, t))
        return false;
    Type *inner = ty_follow(c, t);
    return inner->k == TY_MONO || inner->k == TY_FUN ||
           (inner->k == TY_INST && inner->i.d->k == D_ABSTRACT && inner->i.d->flags & DF_CORE);
}

/* The running type of the elements, widened whenever the next one asks for it; `ok` tells whether
 * all of them fit. */
static Type *unify_in_order(Compiler *c, TExpr **el, int n, bool *ok) {
    Type *t = ty_mono(c);
    VPUSH(CA(c), &c->open_monos, ((OpenMono){t, {0}}));
    *ok = true;
    for (int i = 0; i < n; i++) {
        if (is_null_value(c, el[i]))
            t = ty_null(c, t);
        if (ty_unify_quiet(c, el[i]->t, t))
            continue;
        if (!ty_unify_quiet(c, t, el[i]->t)) {
            *ok = false;
            break;
        }
        t = is_narrow_null(c, t) ? ty_null(c, el[i]->t) : el[i]->t;
    }
    return t;
}

enum { MAX_BASES = 80 };

/* The first base type of `start` that every element fits, or NULL. In that case `bad` is the first
 * element that did not fit all of them and `want` the first type it missed; otherwise bad is -1. */
static Type *find_common_base(Compiler *c, Type *start, TExpr **el, int n, int *bad, Type **want) {
    Type *cand[MAX_BASES];
    int ncand = 0;
    if (ty_is_null(c, start))
        cand[ncand++] = start; /* a nullable type has no bases */
    else
        collect_base_types(c, start, cand, &ncand, 0);
    if (!ncand && ty_resolve(start)->k != TY_MONO)
        cand[ncand++] = start;

    /* @:unifyMinDynamic adds the same type with Dynamic parameters, after all exact ones */
    for (int i = 0, exact = ncand; i < exact; i++) {
        Type *t = ty_follow(c, cand[i]);
        if (ncand >= MAX_BASES || t->k != TY_INST || !t->i.d->params.n ||
            !meta_has(t->i.d->meta, ":unifyMinDynamic"))
            continue;
        Type **ps = arena_alloc(CA(c), sizeof *ps * (size_t)t->i.d->params.n);
        for (int k = 0; k < t->i.d->params.n; k++)
            ps[k] = c->t_dyn;
        cand[ncand++] = ty_inst(c, t->i.d, ps);
    }

    *bad = -1;
    for (int i = 0; i < n; i++) {
        int left = 0;
        for (int k = 0; k < ncand; k++) {
            if (ty_unify_quiet(c, el[i]->t, cand[k])) {
                cand[left++] = cand[k];
            } else if (*bad < 0) {
                *bad = i;
                *want = cand[k];
            }
        }
        ncand = left;
        if (!ncand)
            return NULL;
    }
    *bad = -1;
    return cand[0];
}

static Type *find_min_type(Compiler *c, TExpr **el, int n, TExpr **bad, Type **want);

/* Object literals with the same number of fields. */
static bool are_similar_literals(Compiler *c, TExpr **el, int n) {
    const Anon *first = NULL;
    for (int i = 0; i < n; i++) {
        Type *t = ty_follow(c, el[i]->t);
        if (t->k != TY_ANON || t->an->status != AS_CONST)
            return false;
        if (!first)
            first = t->an;
        else if (t->an->f.n != first->f.n)
            return false;
    }
    return true;
}

/* The structure that such literals all describe, or NULL. The types of a field are compared by
 * find_min_type() in turn. When they have nothing in common, *bad and *want are set as it does. */
static Type *find_common_shape(Compiler *c, TExpr **el, int n, TExpr **bad, Type **want) {
    Anon *first = ty_follow(c, el[0]->t)->an;
    Type *shape = ty_anon(c, AS_CLOSED);
    Field **by_name = named_fields(c, first);
    for (int k = 0; k < first->f.n; k++) {
        /* one placeholder expression per element carries the type of the field */
        TExpr **values = arena_alloc(CA(c), sizeof *values * (size_t)n);
        for (int i = 0; i < n; i++) {
            Field *f = anon_field(ty_follow(c, el[i]->t)->an, by_name[k]->name);
            if (!f)
                return NULL;
            bool nullable = f->type && ty_is_null(c, f->type);
            /* the last one leads */
            values[n - 1 - i] = tx(c, nullable ? X_NULL : X_BLOCK, f->type, f->pos);
        }
        Type *ft = find_min_type(c, values, n, bad, want);
        if (*bad || !ft)
            return NULL;
        Field *merged = new_field(c, by_name[k]->name, ft, by_name[k]->pos, F_VAR);
        VPUSH(CA(c), &shape->an->f, merged);
    }
    return shape;
}

/* Functions with the same number of parameters. */
static bool are_similar_functions(Compiler *c, TExpr **el, int n) {
    const Type *first = ty_follow(c, el[0]->t);
    for (int i = 0; i < n; i++) {
        const Type *t = ty_follow(c, el[i]->t);
        if (t->k != TY_FUN || first->k != TY_FUN || t->fn.n != first->fn.n)
            return false;
    }
    return true;
}

/* The function type that such functions all fit, or NULL: the narrower type for each parameter, and
 * a common base for the results. */
static Type *find_common_function(Compiler *c, TExpr **el, int n) {
    const Type *first = ty_follow(c, el[0]->t);
    int nargs = first->fn.n;
    TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(nargs + 1));
    memcpy(args, first->fn.a, sizeof *args * (size_t)nargs);
    TExpr **results = arena_alloc(CA(c), sizeof *results * (size_t)n);
    for (int i = 0; i < n; i++) {
        Type *t = ty_follow(c, el[i]->t);
        for (int k = 0; k < t->fn.n; k++) {
            if (ty_unify_quiet(c, t->fn.a[k].t, args[k].t))
                args[k] = t->fn.a[k];
            else if (!ty_unify_quiet(c, args[k].t, t->fn.a[k].t))
                return NULL;
        }
        results[i] = tx(c, X_BLOCK, t->fn.ret, el[i]->pos);
    }
    int ignored;
    Type *none;
    Type *ret = find_common_base(c, first->fn.ret, results, n, &ignored, &none);
    return ret ? ty_fun(c, args, nargs, ret) : NULL;
}

/* The type all elements have in common, or NULL. Tried in turn: one of their own types, a common
 * shape of object literals, a common function type, a common base type. On failure *bad is the
 * element that does not fit *want, or NULL when no pair can be named. */
static Type *find_min_type(Compiler *c, TExpr **el, int n, TExpr **bad, Type **want) {
    *bad = NULL;
    if (n == 0)
        return ty_mono(c);
    if (n == 1)
        return el[0]->t;
    bool fits;
    Type *t = unify_in_order(c, el, n, &fits);
    if (fits)
        return t;

    int mark = trail_mark(c);
    c->ue.n = 0;
    if (are_similar_literals(c, el, n)) {
        Type *shape = find_common_shape(c, el, n, bad, want);
        if (shape || *bad)
            return shape;
        trail_undo(c, mark);
    }
    if (are_similar_functions(c, el, n)) {
        Type *function = find_common_function(c, el, n);
        if (function)
            return function;
        trail_undo(c, mark);
    }

    int at;
    t = find_common_base(c, t, el + 1, n - 1, &at, want);
    if (at >= 0)
        *bad = el[at + 1];
    return t;
}

/* NULL when there is no common type. */
Type *min_type_opt(Compiler *c, TExpr **el, int n) {
    TExpr *bad;
    Type *want;
    return find_min_type(c, el, n, &bad, &want);
}

/* A value among those t was made of. Literals agree on a shape without giving up their own. */
TExpr *coerce_min(Compiler *c, TExpr *e, Type *t, Pos p) {
    const Type *have = ty_follow(c, e->t), *want = ty_follow(c, t);
    if (have->k == TY_ANON && have->an->status == AS_CONST && want->k == TY_ANON &&
        !ty_unify_quiet(c, e->t, t))
        return e;
    return coerce(c, e, t, p);
}

/* The common type, or an error at the first element that has none with the others. array: the
 * elements are those of an array declaration. */
Type *min_type(Compiler *c, TExpr **el, int n, Pos p, bool array) {
    TExpr *bad;
    Type *want = NULL;
    Type *t = find_min_type(c, el, n, &bad, &want);
    if (t)
        return t;
    if (c->typing.untyped)
        return c->t_dyn;
    if (!bad)
        FAIL(c, ERR_INFERENCE, n > 1 ? el[1]->pos : p,
             "Could not determine common type, please add a type-hint");
    if (array)
        FAIL(c, ERR_INFERENCE, bad->pos,
             "Arrays of mixed types are only allowed if the type is forced to Array<Dynamic>");
    ty_unify(c, bad->t, want); /* records the reason for the message */
    unify_fail(c, bad->t, want, bad->pos);
}

/* ---- operand classes ---- */

/* What the built-in operators distinguish. The first three are the types themselves. */
typedef enum OperandClass {
    C_INT,
    C_FLOAT,
    C_STRING,
    C_UNK, /* not known yet */
    C_DYN,
    C_OTHER,
    C_NUM, /* a core abstract or type parameter that is an Int or Float */
    C_STR, /* the same for String */
    C_ABS  /* any other abstract */
} OperandClass;

static bool is_number_class(OperandClass k) {
    return k == C_INT || k == C_FLOAT;
}

static OperandClass classify_operand(Compiler *c, Type *t, int depth) {
    t = ty_follow(c, t);
    if (t->k == TY_MONO)
        return C_UNK;
    if (t->k == TY_DYN)
        return C_DYN;
    if (t->k != TY_INST)
        return C_OTHER;
    Decl *d = t->i.d;
    if (d == c->d_string)
        return C_STRING;
    if (d == c->d_int)
        return C_INT;
    if (d == c->d_float)
        return C_FLOAT;
    if (depth > 4)
        return C_OTHER;

    if (d->k == D_ABSTRACT) {
        if (!(d->flags & DF_CORE))
            return C_ABS;
        for (int i = 0; i < d->to.n; i++) {
            if (!d->to.v[i].t)
                continue;
            OperandClass k = classify_operand(c, d->to.v[i].t, depth + 1);
            if (is_number_class(k))
                return C_NUM;
            if (k == C_STRING)
                return C_STR;
        }
        return C_OTHER;
    }
    if (d->k == D_PARAM) {
        ensure(c, d, PH_HEADER);
        for (int i = 0; i < d->cons.n; i++) {
            OperandClass k = classify_operand(c, d->cons.v[i], depth + 1);
            if (is_number_class(k) || k == C_NUM)
                return C_NUM;
            if (k == C_STRING)
                return C_STR;
        }
    }
    return C_OTHER;
}

/* Does the value come out of dynamic data, whatever type it has been given since? */
static bool is_dynamic_source(Compiler *c, TExpr *e) {
    switch (e->k) {
    case X_LOCAL:
        return ty_follow(c, e->t)->k == TY_DYN;
    case X_ARRAY: {
        Type *t = ty_follow(c, e->a->t);
        if (t->k == TY_INST)
            return t->i.d->params.n == 1 && ty_follow(c, t->i.p[0])->k == TY_DYN;
        return true;
    }
    case X_FIELD: {
        if (!e->a)
            return ty_follow(c, e->t)->k == TY_DYN;
        Type *t = ty_follow(c, e->a->t);
        if (t->k == TY_DYN)
            return true;
        if (t->k == TY_MONO)
            return is_dynamic_source(c, e->a);
        return e->fld && e->fld->type && ty_follow(c, e->fld->type)->k == TY_DYN;
    }
    case X_CALL: {
        Type *t = ty_follow(c, e->a->t);
        return t->k != TY_FUN || ty_follow(c, t->fn.ret)->k == TY_DYN;
    }
    case X_PAREN:
        return is_dynamic_source(c, e->a);
    default:
        return false;
    }
}

/* Makes operand e, of class k, a number. Unknown operands become Int unless they come from dynamic
 * data, which gives Float. The result tells whether it is an Int. */
static bool unify_number(Compiler *c, TExpr *e, OperandClass k) {
    if ((k == C_UNK || k == C_DYN) && is_dynamic_source(c, e)) {
        unify_or_fail(c, e->t, c->t_float, e->pos);
        return false;
    }
    unify_or_fail(c, e->t, c->t_int, e->pos);
    return true;
}

/* Both operands, the left one first. Int only when both are. */
static Type *unify_numbers(Compiler *c, TExpr *a, OperandClass x, TExpr *b, OperandClass y) {
    bool a_int = unify_number(c, a, x);
    bool b_int = unify_number(c, b, y);
    return a_int && b_int ? c->t_int : c->t_float;
}

/* ---- strings ---- */

/* A variable of this object or of a class, without a function in between. */
static bool is_plain_place(const TExpr *e) {
    return e->k == X_FIELD && e->fld && e->fld->kind != F_METHOD && e->fld->read == ACC_NORMAL &&
           (e->fld->flags & FF_STATIC || (e->a && e->a->k == X_THIS));
}

/* An abstract prints through its own toString; null stays "null". Any other value comes back as it
 * is. */
TExpr *own_string(Compiler *c, TExpr *e) {
    Type *t = ty_follow(c, e->t);
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return e;
    Decl *d = t->i.d;
    if (d->flags & DF_CORE)
        return e;
    Atom *name = ATOM(c, "toString");
    if (!decl_member(c, d, name) && !decl_static(c, d, name))
        return e;

    TExpr *decl = NULL;
    TExpr *value = c->cross && is_plain_place(e) ? e : temp_var(c, e, &decl);
    /* like a call written there, which the visibility does not stop */
    bool priv = c->typing.priv_access;
    ExprVec none = {0};
    c->typing.priv_access = true;
    Acc a = field_access(c, value, name, e->pos, e->pos, MODE_CALL);
    TExpr *r = acc_call(c, &a, &none, WTYPE(c->t_string), e->pos);
    c->typing.priv_access = priv;
    if (r->k == X_CALL)
        r->flag = 1; /* first argument is an abstract receiver */

    if (e->k != X_INT && e->k != X_STRING && !(c->cross && is_never_null(c, value->t))) {
        TExpr *test = tx(c, X_IF, c->t_string, e->pos);
        TExpr *null_text = tx(c, X_STRING, c->t_string, e->pos);
        null_text->s = ATOM(c, "null");
        TExpr *null = tx_null(c, e->pos);
        if (c->cross)
            null->t = value->t;
        test->a = tx_binop(c, OP_EQ, value, null, c->t_bool, e->pos);
        test->b = null_text;
        test->c = r;
        r = test;
    }
    if (!decl)
        return r;
    TExpr **block = arena_alloc(CA(c), sizeof *block * 2);
    block[0] = decl;
    block[1] = r;
    return tx_block(c, block, 2, r->t, e->pos);
}

/* The argument of Std.string. A type that is still unknown may turn out to be an abstract once
 * every body is typed, so its place is noted for run_late_strings(). */
void string_arg(Compiler *c, TExpr **at) {
    if (ty_follow(c, (*at)->t)->k != TY_MONO) {
        *at = own_string(c, *at);
        return;
    }
    LateString s = {
        .at = at,
        .sc = c->sc,
        .this_type = c->typing.this_type,
        .this_var = c->typing.this_var,
        .depth = c->fn ? c->fn->depth : 0,
        .is_static = c->fn && c->fn->is_static,
    };
    VPUSH(CA(c), &c->late_strings, s);
}

/* Looks at those arguments again, each as if in the function it was written in. What is still
 * unknown stays listed. */
void run_late_strings(Compiler *c) {
    if (!c->late_strings.n)
        return;
    Scope *sc = c->sc;
    FnCtx *fn = c->fn;
    Type *this_type = c->typing.this_type;
    Var *this_var = c->typing.this_var;
    Atom *arg = c->typing.arg_name;
    bool untyped = c->typing.untyped;
    bool under = c->typing.eq_under;
    int bypass = c->typing.bypass;
    c->typing.arg_name = NULL;
    c->typing.untyped = false;
    c->typing.eq_under = false;
    c->typing.bypass = 0;

    int keep = 0;
    /* a conversion may type further bodies, which add to the list */
    for (int i = 0; i < c->late_strings.n; i++) {
        LateString s = c->late_strings.v[i];
        if (ty_follow(c, (*s.at)->t)->k == TY_MONO) {
            c->late_strings.v[keep++] = s;
            continue;
        }
        TFunc holder = {0};
        FnCtx fc = {.is_static = s.is_static, .ret = c->t_dyn, .depth = s.depth, .fn = &holder};
        c->sc = s.sc;
        c->fn = s.depth ? &fc : NULL;
        c->typing.this_type = s.this_type;
        c->typing.this_var = s.this_var;
        *s.at = own_string(c, *s.at);
    }
    c->late_strings.n = keep;

    c->sc = sc;
    c->fn = fn;
    c->typing.this_type = this_type;
    c->typing.this_var = this_var;
    c->typing.arg_name = arg;
    c->typing.untyped = untyped;
    c->typing.eq_under = under;
    c->typing.bypass = bypass;
}

/* Operand of a concatenation: conversions to String count as well. */
TExpr *to_string(Compiler *c, TExpr *e) {
    TExpr *r = own_string(c, e);
    if (r != e)
        return r;
    Type *t = ty_follow(c, e->t);
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT || t->i.d->flags & DF_CORE)
        return e;
    CastHit h;
    int mark = trail_mark(c);
    if (find_to_cast(c, c->t_string, t, &h, true) && !is_cast_active(c, h.f))
        return apply_cast(c, e, c->t_string, &h, e->pos);
    trail_undo(c, mark);
    return e;
}

/* ---- built-in operators ---- */

/* what is "add" or "compare". */
static _Noreturn void fail_operands(Compiler *c, const char *what, TExpr *a, TExpr *b, Pos p) {
    c->pr_monos.n = 0;
    const char *code = what[0] == 'c' ? ERR_TYPE_MISMATCH : ERR_OPERATOR_TYPE;
    const char *left = ty_str(c, a->t); /* before the right one: unknown types are numbered */
    FAIL(c, code, p, "Cannot %s %s and %s", what, left, ty_str(c, b->t));
}

/* The type of a + b. An unknown operand takes the type of a known Float or String and becomes a
 * number next to an Int. Otherwise a String on either side gives String, and Dynamic stays Dynamic.
 * The order of the rules matters. */
static Type *type_add(Compiler *c, TExpr *a, TExpr *b, Pos p) {
    OperandClass x = classify_operand(c, a->t, 0);
    OperandClass y = classify_operand(c, b->t, 0);
    if (x == C_INT && y == C_INT)
        return c->t_int;
    if (is_number_class(x) && is_number_class(y))
        return c->t_float;

    if (x == C_UNK && y == C_INT)
        return unify_number(c, a, x) ? c->t_int : c->t_float;
    if (x == C_INT && y == C_UNK)
        return unify_number(c, b, y) ? c->t_int : c->t_float;
    if (x == C_UNK && (y == C_FLOAT || y == C_STRING)) {
        unify_or_fail(c, a->t, b->t, a->pos);
        return a->t;
    }
    if (y == C_UNK && (x == C_FLOAT || x == C_STRING)) {
        unify_or_fail(c, b->t, a->t, b->pos);
        return b->t;
    }
    if (x == C_STRING || y == C_STRING)
        return c->t_string;
    if (y == C_DYN)
        return b->t;
    if (x == C_DYN)
        return a->t;
    if (x == C_UNK && y == C_UNK)
        return unify_numbers(c, a, x, b, y);

    /* a number under another name keeps it, unless a Float or another name joins in */
    if (x == C_NUM && y == C_NUM)
        return ty_eq(c, a->t, b->t, EQ_STRICT) ? a->t : c->t_float;
    if (x == C_NUM && y == C_INT)
        return a->t;
    if (x == C_INT && y == C_NUM)
        return b->t;
    if ((x == C_NUM && y == C_FLOAT) || (x == C_FLOAT && y == C_NUM))
        return c->t_float;
    if (x == C_NUM && y == C_UNK) {
        unify_or_fail(c, b->t, c->t_float, b->pos);
        return c->t_float;
    }
    if (x == C_UNK && y == C_NUM) {
        unify_or_fail(c, a->t, c->t_float, a->pos);
        return c->t_float;
    }
    if (x == C_STR || y == C_STR)
        return c->t_string;

    /* an abstract next to a number has to be one by itself */
    if (x == C_ABS && is_number_class(y)) {
        Type *t = y == C_INT ? c->t_int : c->t_float;
        unify_or_fail(c, a->t, t, a->pos);
        return t;
    }
    if (y == C_ABS && is_number_class(x)) {
        Type *t = x == C_INT ? c->t_int : c->t_float;
        unify_or_fail(c, b->t, t, b->pos);
        return t;
    }
    fail_operands(c, "add", a, b, p);
}

/* The type of a - b, a * b, a % b and a / b. Division always gives Float, the others give Int when
 * both sides are Int. */
static Type *type_arithmetic(Compiler *c, int op, TExpr *a, TExpr *b) {
    OperandClass x = classify_operand(c, a->t, 0);
    OperandClass y = classify_operand(c, b->t, 0);
    bool divide = op == OP_DIV;
    if (x == C_FLOAT && y == C_FLOAT)
        return c->t_float;
    if (x == C_NUM && y == C_NUM)
        return !ty_eq(c, a->t, b->t, EQ_STRICT) || divide ? c->t_float : a->t;
    if (x == C_NUM && y == C_INT)
        return divide ? c->t_float : a->t;
    if (x == C_INT && y == C_NUM)
        return divide ? c->t_float : b->t;
    if ((x == C_NUM && y == C_FLOAT) || (x == C_FLOAT && y == C_NUM))
        return c->t_float;
    if (x == C_FLOAT) {
        unify_number(c, b, y);
        return c->t_float;
    }
    if (y == C_FLOAT) {
        unify_number(c, a, x);
        return c->t_float;
    }
    Type *t = unify_numbers(c, a, x, b, y);
    return divide ? c->t_float : t;
}

/* Can a < b be asked? Unknown operands take the type of the other side. */
static void check_ordered(Compiler *c, TExpr *a, TExpr *b, Pos p) {
    OperandClass x = classify_operand(c, a->t, 0);
    OperandClass y = classify_operand(c, b->t, 0);
    bool x_number = is_number_class(x);
    bool y_number = is_number_class(y);
    if (x == C_UNK && y == C_UNK) {
        unify_numbers(c, a, x, b, y);
        return;
    }
    if (x == C_INT && y == C_UNK) {
        unify_number(c, b, y);
        return;
    }
    if (x == C_UNK && y == C_INT) {
        unify_number(c, a, x);
        return;
    }
    if ((x == C_FLOAT || x == C_STRING) && y == C_UNK) {
        unify_or_fail(c, b->t, a->t, b->pos);
        return;
    }
    if (x == C_UNK && (y == C_FLOAT || y == C_STRING)) {
        unify_or_fail(c, a->t, b->t, a->pos);
        return;
    }

    bool ok = (x_number && y_number) || (x == C_STRING && y == C_STRING);
    ok |= x == C_DYN && (y_number || y == C_STRING || y == C_DYN);
    ok |= y == C_DYN && (x_number || x == C_STRING);
    ok |= x == C_NUM && (y_number || y == C_NUM || y == C_DYN || y == C_UNK);
    ok |= y == C_NUM && (x_number || x == C_DYN || x == C_UNK);
    ok |= x == C_STR && (y == C_STRING || y == C_STR || y == C_UNK || y == C_DYN);
    ok |= y == C_STR && (x == C_STRING || x == C_UNK || x == C_DYN);
    if (!ok)
        fail_operands(c, "compare", a, b, p);
}

/* Is it an enum with a constructor that takes arguments? Comparing its values is warned about. */
static bool has_ctor_args(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || t->i.d->k != D_ENUM)
        return false;
    for (int i = 0; i < t->i.d->statics.n; i++) {
        if (ty_resolve(field_type(c, t->i.d->statics.v[i]))->k == TY_FUN)
            return true;
    }
    return false;
}

typedef struct CmpTry {
    TExpr *e;
    Type *t;
} CmpTry;

static void try_compare_types(Compiler *c, void *ud) {
    CmpTry *x = ud;
    x->e = coerce_raise(c, x->e, x->t, x->e->pos);
}

/* a == b and a != b: one side has to convert to the type of the other, the left one is tried
 * first. */
static TExpr *make_equality(Compiler *c, int op, TExpr *a, TExpr *b, Pos p) {
    if (is_void(c, a->t) || is_void(c, b->t))
        FAIL(c, ERR_OPERATOR_TYPE, p, "Cannot compare Void");
    CmpTry x = {a, b->t};
    if (attempt(c, try_compare_types, &x))
        a = x.e;
    else
        b = coerce(c, b, a->t, p);
    if (a->k != X_NULL && b->k != X_NULL && (has_ctor_args(c, a->t) || has_ctor_args(c, b->t)))
        warn(c, c->sc, WARN_UNSAFE_ENUM_EQUALITY, p,
             "Equality operations on this enum might lead to unexpected results because some constructors have arguments");
    return tx_binop(c, op, a, b, c->t_bool, p);
}

/* a...b is a new IntIterator(a, b). Its bounds are checked in untyped code too. */
static TExpr *make_interval(Compiler *c, TExpr *a, TExpr *b, Pos p) {
    bool untyped = c->typing.untyped;
    c->typing.untyped = false;
    a = coerce(c, a, c->t_int, a->pos);
    b = coerce(c, b, c->t_int, b->pos);
    c->typing.untyped = untyped;
    Decl *d = std_type(c, "IntIterator");
    ensure(c, d, PH_FIELDS);
    TExpr *e = tx(c, X_NEW, d->self, p);
    e->owner = d;
    e->fld = d->ctor;
    e->args = arena_alloc(CA(c), sizeof *e->args * 2);
    e->args[0] = a;
    e->args[1] = b;
    e->nargs = 2;
    return e;
}

/* a op b without looking for operators of abstracts. op is never an assignment. Constants are not
 * folded here. */
static TExpr *make_builtin_binop(Compiler *c, int op, TExpr *a, TExpr *b, Pos p) {
    Type *t;
    switch (op) {
    case OP_ADD:
        t = type_add(c, a, b, p);
        check_value(c, a);
        check_value(c, b);
        if (classify_operand(c, t, 0) == C_STRING) {
            a = to_string(c, a);
            b = to_string(c, b);
        }
        break;
    case OP_AND:
    case OP_OR:
    case OP_XOR:
    case OP_SHL:
    case OP_SHR:
    case OP_USHR:
        a = coerce_plain(c, a, c->t_int, a->pos);
        b = coerce_plain(c, b, c->t_int, b->pos);
        t = c->t_int;
        break;
    case OP_MOD:
    case OP_MULT:
    case OP_DIV:
    case OP_SUB:
        t = type_arithmetic(c, op, a, b);
        break;
    case OP_EQ:
    case OP_NEQ:
        return make_equality(c, op, a, b, p);
    case OP_GT:
    case OP_GTE:
    case OP_LT:
    case OP_LTE:
        check_ordered(c, a, b, p);
        t = c->t_bool;
        break;
    case OP_BOOL_AND:
    case OP_BOOL_OR:
        a = coerce_plain(c, a, c->t_bool, p);
        b = coerce_plain(c, b, c->t_bool, p);
        t = c->t_bool;
        break;
    case OP_INTERVAL:
        return make_interval(c, a, b, p);
    case OP_ARROW:
        FAIL(c, ERR_PARSE_UNEXPECTED, p, "Unexpected =>");
    case OP_IN:
        FAIL(c, ERR_PARSE_UNEXPECTED, p, "Unexpected in");
    default:
        FAIL(c, ERR_UNSUPPORTED, p, "Unsupported operator %s", op_str(op));
    }
    return tx_binop(c, op, a, b, t, p);
}

/* Only unification: conversions of abstracts are not looked for. */
TExpr *coerce_plain(Compiler *c, TExpr *e, Type *t, Pos p) {
    unify_or_fail(c, e->t, t, p);
    return e;
}

/* ---- overloaded operators ----
 *
 * Abstracts declare operators with @:op. A static function lists both operands, a method of the
 * abstract has its own value on the left. The abstract of the left operand is asked first, then
 * that of the right one, and within each "a op= b" before "a op b" when the source says op=. */

typedef struct OpTry {
    TExpr *a, *b;     /* in the order of the parameters; converted by try_operands() */
    Type *t1, *t2;    /* the parameters */
    bool first_exact; /* a has to be exactly t1 and b may convert, otherwise the other way round */
    bool impl;        /* a method: its value is compared as what the abstract stands for */
    bool is_eq;
} OpTry;

/* A null literal that was not given a type, for a parameter that is not Null<T>. */
static bool is_unwanted_null(Compiler *c, const TExpr *e, Type *want) {
    return e->k == X_NULL && !e->flag && !ty_is_null(c, want);
}

/* For attempt(): do the operands fit the parameters? */
static void try_operands(Compiler *c, void *ud) {
    OpTry *o = ud;
    Type *t1 = o->impl ? ty_under(c, o->t1) : o->t1;
    if (o->first_exact) {
        Type *have = o->impl ? ty_under(c, o->a->t) : o->a->t;
        if (!ty_eq(c, have, t1, EQ_STRICT))
            unify_fail(c, have, t1, o->a->pos);
        o->b = coerce_raise(c, o->b, o->t2, o->b->pos);
    } else {
        if (!ty_eq(c, o->b->t, o->t2, EQ_STRICT))
            unify_fail(c, o->b->t, o->t2, o->b->pos);
        o->a = coerce_raise(c, o->a, t1, o->a->pos);
    }
    /* "x == null" only calls an operator that asks for a nullable value */
    if (o->is_eq && (is_unwanted_null(c, o->b, o->t2) || is_unwanted_null(c, o->a, o->t1)))
        FAIL(c, ERR_TYPE_MISMATCH, o->a->pos, "null");
}

/* An operator without a body stands for the built-in one on what the abstract stands for. */
static TExpr *apply_native_operator(Compiler *c, const Decl *d, int op, const OpTry *t, bool swap,
                                    Type *ret, Pos p) {
    TExpr *first = copy_with_type(c, t->a, NULL);
    TExpr *second = copy_with_type(c, t->b, NULL);
    first->t = ty_under(c, t->a->t);
    second->t = ty_under(c, t->b->t);
    TExpr *a = swap ? second : first;
    TExpr *b = swap ? first : second;
    if (d->flags & DF_CORE)
        return tx_binop(c, op, a, b, ret, p);
    TExpr *r = make_builtin_binop(c, op, a, b, p);
    if (!ty_unify_quiet(c, ret, r->t) && !ty_eq(c, ty_under(c, ret), r->t, EQ_STRICT))
        FAIL(c, ERR_TYPE_MISMATCH, p,
             "The result of this operation (%s) is not compatible with declared return type %s",
             ty_str(c, r->t), ty_str(c, ret));
    r->t = ret;
    return r;
}

/* Calls operator function f of the abstract type at. swap: the operands were written the other way
 * round. They go into temporaries then, so that the left one is still evaluated first. */
static TExpr *call_operator(Compiler *c, Type *at, Field *f, const OpTry *t, bool swap, Type *ret,
                            Pos p) {
    bool impl = f->flags & FF_IMPL;
    TExpr **args = arena_alloc(CA(c), sizeof *args * 3);
    TExpr *left_decl = NULL, *right_decl = NULL;
    args[0] = t->a;
    args[1] = t->b;
    if (swap) {
        /* the left operand gets a variable even when it is one: the right one may change it */
        args[1] = fixed_var(c, t->b, &left_decl);
        args[0] = temp_var(c, t->a, &right_decl);
    }
    int nargs = 2;
    args = add_pos(c, f, args, &nargs, p);
    TExpr *callee = tx_static(c, f, p);
    /* Resolve the method parameters first. The operator's receiver also supplies any abstract
     * parameters left in that result. */
    ret = ty_apply(c, &at->i.d->params, at->i.p, ret);
    TExpr *call = tx_call(c, callee, args, nargs, ret, p);
    if (impl) {
        call->flag = 1; /* first argument is an abstract receiver */
        note_receiver(c, f, args[0], p);
    }
    if (!left_decl && !right_decl)
        return call;
    TExpr **block = arena_alloc(CA(c), sizeof *block * 3);
    int n = 0;
    if (left_decl)
        block[n++] = left_decl;
    if (right_decl)
        block[n++] = right_decl;
    block[n++] = call;
    return tx_block(c, block, n, call->t, p);
}

/* Fills in the parameter types of operator function f. False when it is not a function of two
 * operands. */
static bool find_operator_params(Field *f, Type *at, Type *ft, OpTry *t) {
    if (ft->k != TY_FUN)
        return false;
    t->impl = f->flags & FF_IMPL;
    if (ft->fn.n < (t->impl ? 1 : 2))
        return false;
    t->t1 = t->impl ? at : ft->fn.a[0].t;
    t->t2 = t->impl ? ft->fn.a[0].t : ft->fn.a[1].t;
    return true;
}

/* Looks for "a op b", or "a op= b" with assign_form, among the operators of abstract type at. left:
 * at is the type of a, otherwise that of b. The first that fits is applied: *out is the result and
 * *assigns tells whether it still has to be stored for "op=". */
static bool try_overload_in(Compiler *c, int op, bool assign_form, TExpr *a, TExpr *b, Type *at,
                            bool left, Pos p, TExpr **out, bool *assigns) {
    Decl *d = at->i.d;
    ensure(c, d, PH_FIELDS);
    int find = assign_form ? op | OP_ASSIGN_OP : op;
    for (int i = 0; i < d->ops.n; i++) {
        const AbsOp *o = &d->ops.v[i];
        if (o->unary || o->op != find)
            continue;
        Field *f = o->f;
        /* a method has its own value on the left, unless it is @:commutative */
        if (!left && f->flags & FF_IMPL && !o->commutative)
            continue;
        int orders = o->commutative ? 2 : 1;
        for (int swap = 0; swap < orders; swap++) {
            Type *ft = ty_follow(c, inst_params(c, &f->params, field_type_in(c, f, at), NULL));
            OpTry t = {
                .a = swap ? b : a,
                .b = swap ? a : b,
                .first_exact = left || swap,
                .is_eq = op == OP_EQ || op == OP_NEQ,
            };
            if (!find_operator_params(f, at, ft, &t))
                continue;
            if (!attempt(c, try_operands, &t))
                continue;

            bool external = field_declared_extern(f);
            bool native = f->ast && f->ast->kind == FD_FUN && !f->ast->fn->body && !external;
            if (native) {
                *out = apply_native_operator(c, d, op, &t, swap, ft->fn.ret, p);
                *assigns = true;
                return true;
            }
            if (!(d->flags & DF_STD)) {
                type_field_body(c, f);
                if (f->body == BODY_TYPING || (!external && d->flags & DF_EXTERN && !f->expr))
                    FAIL(c, ERR_ABSTRACT_OPERATOR, p, "Recursive operator method");
            }
            *out = call_operator(c, at, f, &t, swap, ft->fn.ret, p);
            *assigns = !assign_form;
            return true;
        }
    }
    return false;
}

/* t when it is an abstract that may declare operators, or NULL. */
Type *user_abstract(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return NULL;
    if (t->i.d->flags & DF_CORE && t->i.d->flags & DF_STD)
        return NULL;
    return t;
}

/* assign: the source says op=, so operators declared as such are looked at first. */
static bool try_overloads(Compiler *c, int op, bool assign, TExpr *a, TExpr *b, Pos p, TExpr **out,
                          bool *assigns) {
    Type *x = user_abstract(c, a->t);
    Type *y = user_abstract(c, b->t);
    if (!x && !y)
        return false;
    if (op == OP_EQ || op == OP_NEQ) {
        if (ty_follow(c, a->t)->k == TY_MONO || ty_follow(c, b->t)->k == TY_MONO)
            ty_unify_quiet(c, a->t, b->t);
    }
    for (int form = assign ? 1 : 0; form >= 0; form--) {
        if (x && try_overload_in(c, op, form, a, b, x, true, p, out, assigns))
            return true;
    }
    for (int form = assign ? 1 : 0; form >= 0; form--) {
        if (y && try_overload_in(c, op, form, a, b, y, false, p, out, assigns))
            return true;
    }
    return false;
}

TExpr *binop_typed(Compiler *c, int op, TExpr *a, TExpr *b, WithType w, Pos p) {
    (void)w;
    TExpr *r;
    bool assigns;
    if (try_overloads(c, op, false, a, b, p, &r, &assigns))
        return r;
    return make_builtin_binop(c, op, a, b, p);
}

/* ---- compound assignment ----
 *
 * "a op= b", "a ??= b", "a++" and "a--" read and write one location. What the location consists of,
 * an object and an index, is evaluated once: Temps collects the variables that hold it. The order
 * is: parts of the location, reading it, the right side, the operator, writing. */

typedef struct Temps {
    TExpr *v[8]; /* declarations, and the write of a++; six at most are needed */
    int n;
} Temps;

/* Evaluates e once, now. The result reads the value and can be used any number of times. */
static TExpr *hold(Compiler *c, Temps *temps, TExpr *e) {
    TExpr *decl;
    TExpr *value = temp_var(c, e, &decl);
    if (decl)
        temps->v[temps->n++] = decl;
    return value;
}

/* e with the temporaries it needs declared in front of it. */
static TExpr *wrap_temps(Compiler *c, const Temps *temps, TExpr *e, Pos p) {
    if (!temps->n)
        return e;
    TExpr **v = arena_alloc(CA(c), sizeof *v * (size_t)(temps->n + 1));
    memcpy(v, temps->v, sizeof *v * (size_t)temps->n);
    v[temps->n] = e;
    return tx_block(c, v, temps->n + 1, e->t, p);
}

/* Split a storage location so that it can be read and written while its parts run once. */
static TExpr *place_once(Compiler *c, TExpr *place, Temps *temps) {
    TExpr *once = copy_with_type(c, place, place->t);
    if (place->k == X_FIELD && place->a) {
        once->a = hold(c, temps, place->a);
    } else if (place->k == X_ARRAY) {
        once->a = hold(c, temps, place->a);
        once->b = hold(c, temps, place->b);
    }
    return once;
}

/* The same for a location that is written with a call: the object and the index of a are replaced.
 * An abstract in a field or array element stays where it is, since the setter may replace the value
 * in place. keep_type: the object keeps its type even where the variable read has another one. */
static void hold_object_and_index(Compiler *c, Acc *a, Temps *temps, bool keep_type) {
    if (a->e && a->impl && (a->e->k == X_FIELD || a->e->k == X_ARRAY)) {
        a->e = place_once(c, a->e, temps);
    } else if (a->e) {
        Type *t = a->e->t;
        a->e = hold(c, temps, a->e);
        if (keep_type && a->e->t != t)
            a->e = copy_with_type(c, a->e, t);
    }
    if (a->idx)
        a->idx = hold(c, temps, a->idx);
}

/* The key converted for reading is also the one that is written. */
static void share_converted_key(Compiler *c, Acc *a, TExpr *cur, Temps *temps) {
    if (a->k != A_ABSARR || cur->k != X_CALL || cur->nargs < 2 || !cur->a || !cur->a->fld ||
        cur->args[1] == a->idx)
        return;
    a->idx = hold(c, temps, cur->args[1]);
    cur->args[1] = a->idx;
}

/* A field that is read with a getter although writing it may go straight to storage. */
static bool has_getter(const Acc *a) {
    return a->k == A_FIELD && a->f->kind == F_VAR && a->f->read == ACC_CALL;
}

/* Reads the storage location `once` that place_once() made for a. */
static TExpr *read_place(Compiler *c, const Acc *a, TExpr *once) {
    if (!has_getter(a))
        return copy_with_type(c, once, once->t);
    Acc get = *a;
    get.e = once->a;
    return acc_get(c, &get, WVAL);
}

/* What stands in parentheses on the left of a statement is typed like the statement. */
static WithType target_expected_type(Expr *e, WithType w) {
    return e->a->k == E_PAREN && w.k == W_NOVALUE ? w : WVAL;
}

/* The left side of e, an assignment. */
static Acc type_target(Compiler *c, Expr *e, WithType w) {
    c->typing.op_target = e->a->k == E_IDENT || e->a->k == E_FIELD;
    Acc a = type_access(c, e->a, MODE_SET, target_expected_type(e, w));
    c->typing.op_target = false;
    return a;
}

/* cur op b for "cur op= b". False when the operator did the assignment itself. */
static bool apply_assign_operator(Compiler *c, int op, TExpr *cur, TExpr *b, Pos p, TExpr **out) {
    bool assigns;
    if (try_overloads(c, op, true, cur, b, p, out, &assigns))
        return assigns;
    *out = make_builtin_binop(c, op, cur, b, p);
    return true;
}

/* A target that cannot be written is fine when an operator of its abstract does the assignment
 * itself. True with *out set in that case. */
static bool try_self_assigning(Compiler *c, int op, const Acc *a, Expr *right, Pos p, TExpr **out) {
    bool assigns = true;
    if (a->k == A_FIELD && a->f->kind == F_VAR && a->f->write == ACC_NEVER &&
        user_abstract(c, a->ft)) {
        Acc get = *a;
        TExpr *cur = acc_get(c, &get, WVAL);
        TExpr *b = type_expr(c, right, WVAL);
        return try_overloads(c, op, true, cur, b, p, out, &assigns) && !assigns;
    }
    if (a->k == A_EXPR && a->e->k != X_LOCAL && a->e->k != X_ARRAY && a->e->k != X_FIELD &&
        user_abstract(c, a->e->t)) {
        TExpr *b = type_expr(c, right, WVAL);
        if (try_overloads(c, op, true, a->e, b, p, out, &assigns) && !assigns)
            return true;
        FAIL(c, ERR_READ_ONLY, p, MSG_NOT_WRITABLE);
    }
    return false;
}

/* "(x + 1) += 2" works on a copy that nobody else sees. Parentheses around a location mean the
 * location; what can never be written is left for acc_place() to refuse. */
static TExpr *hold_computed_target(Compiler *c, TExpr *e, Temps *temps) {
    TExpr *inner = e;
    while (inner->k == X_PAREN)
        inner = inner->a;
    switch (inner->k) {
    case X_ARRAY:
    case X_FIELD:
        return inner;
    case X_LOCAL:
    case X_THIS:
    case X_TYPE:
    case X_IDENT:
    case X_NULL:
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
        return e;
    default:
        return hold(c, temps, e);
    }
}

/* Is r the plain "cur op ..." that make_builtin_binop() builds, so that op= can do the work? */
static bool is_operation_on(const TExpr *r, int op, const TExpr *cur) {
    return r->k == X_BINOP && r->op == op && r->a == cur;
}

/* Turns "x op y" into "x op= y" with type t. */
static void make_op_assign(TExpr *r, int op, Type *t) {
    r->op = (uint8_t)(op | OP_ASSIGN_OP);
    r->t = t;
}

/* v op= right */
static TExpr *assign_local(Compiler *c, int op, TExpr *place, Expr *right, Temps *temps, Pos p) {
    TExpr *b = type_expr(c, right, WVAL);
    TExpr *cur = tx_local(c, place->v, place->pos);
    cur->t = place->t;
    TExpr *r;
    if (!apply_assign_operator(c, op, cur, b, p, &r))
        return wrap_temps(c, temps, r, p);
    check_assignable(c, place);
    TExpr *value = coerce(c, r, place->t, p);
    if (value == r && is_operation_on(r, op, cur))
        make_op_assign(r, op, place->t);
    else
        r = tx_binop(c, OP_ASSIGN, place, value, place->t, p);
    return wrap_temps(c, temps, r, p);
}

/* The location can be stored to, though it may be read with a getter. */
static TExpr *assign_place(Compiler *c, int op, Acc *a, TExpr *place, Expr *right, Temps *temps,
                           Pos p) {
    if (a->k == A_FIELD)
        check_readable(c, a);
    check_final(c, place);
    TExpr *once = place_once(c, place, temps);
    TExpr *cur = read_place(c, a, once);
    TExpr *b = type_expr(c, right, WVAL);
    TExpr *r;
    if (!apply_assign_operator(c, op, cur, b, p, &r))
        return wrap_temps(c, temps, r, p);
    TExpr *value = coerce(c, r, place->t, p);
    if (value == r && cur->k == place->k && is_operation_on(r, op, cur)) {
        /* the generator evaluates the parts of op= once, so no temporaries are needed */
        make_op_assign(r, op, place->t);
        r->a = place;
        return r;
    }
    return wrap_temps(c, temps, tx_binop(c, OP_ASSIGN, once, value, place->t, p), p);
}

/* Written with a call: a setter, @:arrayAccess or @:op(a.b). */
static TExpr *assign_with_call(Compiler *c, int op, Acc *a, Expr *right, Temps *temps, Pos p) {
    hold_object_and_index(c, a, temps, true);
    Acc get = *a;
    if (get.k == A_RESOLVE) {
        if (!get.od->res_read)
            FAIL(c, ERR_READ_ONLY, p, MSG_NOT_READABLE);
        get = field_access(c, a->e, a->name, a->p, a->npos, MODE_GET);
    }
    TExpr *cur = acc_get(c, &get, WVAL);
    share_converted_key(c, a, cur, temps);
    TExpr *b = type_expr(c, right, WVAL);
    TExpr *r;
    if (apply_assign_operator(c, op, cur, b, p, &r))
        r = acc_set(c, a, r, p);
    return wrap_temps(c, temps, r, p);
}

static TExpr *type_compound_assign(Compiler *c, Expr *e, WithType w) {
    int op = e->op & ~OP_ASSIGN_OP;
    Pos p = e->pos;
    if (op == OP_BOOL_AND || op == OP_BOOL_OR)
        FAIL(c, ERR_UNSUPPORTED, p, "The operators ||= and &&= are not supported");
    Acc a = type_target(c, e, w);
    if (a.k == A_EXPR && a.e->k == X_TYPE) { /* the operation is looked at first */
        TExpr *b = type_expr(c, e->b, WVAL);
        make_builtin_binop(c, op, a.e, b, p);
        FAIL(c, ERR_ASSIGN_TARGET, a.e->pos, MSG_INVALID_ASSIGN);
    }
    TExpr *r;
    if (try_self_assigning(c, op, &a, e->b, p, &r))
        return r;

    Temps temps = {.n = 0};
    if (a.k == A_EXPR)
        a.e = hold_computed_target(c, a.e, &temps);
    if (a.k == A_EXPR && a.e->k == X_LOCAL)
        return assign_local(c, op, a.e, e->b, &temps, p);
    TExpr *place = acc_place(c, &a);
    if (place)
        return assign_place(c, op, &a, place, e->b, &temps, p);
    return assign_with_call(c, op, &a, e->b, &temps, p);
}

/* ---- null coalescing ---- */

/* a ?? b, both typed already; b was typed with the type of a expected. The type of the result:
 *
 *   - When b never yields a value, as with "a ?? return", it is the type of a without Null.
 *   - Otherwise it is the common type of both, see min_type(). It is Null<T> when b may be null
 *     and T when it may not: a null in a never gets through.
 *
 * b is converted to that type. When a needs a conversion too, the operator cannot do the work,
 * since only a value that is not null may be converted. The result is then
 * "a != null ? convert(a) : b" with a in a temporary. */
TExpr *null_coal(Compiler *c, TExpr *a, TExpr *b, WithType w, Pos p) {
    (void)w;
    if (dead_end(c, b))
        return tx_binop(c, OP_NULL_COAL, a, b, ty_strip_null(c, a->t), p);

    TExpr *both[2] = {a, b};
    Type *common = min_type(c, both, 2, p, false);
    Type *t = ty_is_null(c, b->t) ? ty_null(c, common) : ty_strip_null(c, common);
    b = coerce(c, b, t, b->pos);

    /* a placeholder with the type of a finds out whether there is something to convert */
    TExpr *probe = tx(c, X_NOP, ty_strip_null(c, a->t), a->pos);
    if (coerce(c, probe, t, a->pos) == probe)
        return tx_binop(c, OP_NULL_COAL, a, b, t, p);

    Temps temps = {.n = 0};
    TExpr *value = hold(c, &temps, a);
    TExpr *not_null = copy_with_type(c, value, NULL);
    not_null->t = ty_strip_null(c, a->t);
    TExpr *test = tx(c, X_IF, t, p);
    TExpr *null = tx_null(c, p);
    test->a = tx_binop(c, OP_NEQ, value, null, c->t_bool, p);
    test->b = coerce(c, not_null, t, a->pos);
    test->c = b;
    return wrap_temps(c, &temps, test, p);
}

static TExpr *type_null_coal(Compiler *c, Expr *e, WithType w) {
    TExpr *a = type_expr(c, e->a, w);
    if (a->k == X_NULL && w.k == W_TYPE && !ty_is_null(c, a->t)) {
        /* the literal took the expected type: it is null all the same */
        TExpr *literal = tx_null(c, a->pos);
        literal->t = ty_null(c, a->t);
        a = literal;
    }
    TExpr *b = type_expr(c, e->b, WTYPE(a->t));
    return null_coal(c, a, b, w, e->pos);
}

/* a ??= b is "a ?? (a = b)" with the parts of a evaluated once. b is only evaluated, and a only
 * written, when a is null. b converts to the type of a, which is also the type of the result. */
static TExpr *type_null_coal_assign(Compiler *c, Expr *e) {
    Pos p = e->pos;
    Acc a = type_access(c, e->a, MODE_SET, WVAL);
    Temps temps = {.n = 0};
    TExpr *place = acc_place(c, &a);
    TExpr *cur;
    if (place) {
        if (a.k == A_FIELD)
            check_readable(c, &a);
        place = place_once(c, place, &temps);
        cur = read_place(c, &a, place);
    } else {
        hold_object_and_index(c, &a, &temps, false);
        Acc get = a;
        cur = acc_get(c, &get, WVAL);
    }
    TExpr *b = coerce(c, type_expr(c, e->b, WTYPE(cur->t)), cur->t, e->b->pos);
    TExpr *set;
    if (place) {
        check_final(c, place);
        set = tx_binop(c, OP_ASSIGN, place, b, cur->t, p);
    } else {
        set = acc_set(c, &a, b, p);
    }
    return wrap_temps(c, &temps, tx_binop(c, OP_NULL_COAL, cur, set, cur->t, p), p);
}

/* ---- binary operators in the source ---- */

/* The right side of a comparison is expected to be like the left one. */
static WithType rhs_expected_type(int op, TExpr *a, WithType w) {
    switch (op) {
    case OP_EQ:
    case OP_NEQ:
    case OP_LT:
    case OP_LTE:
    case OP_GT:
    case OP_GTE:
        return WTYPE(a->t);
    default:
        return w;
    }
}

/* An abstract with exactly one matching operator also guides its operands. */
static WithType lhs_expected_type(Compiler *c, int op, WithType w) {
    if (w.k != W_TYPE)
        return WVAL;
    Type *t = ty_follow(c, w.t);
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return WVAL;
    const Decl *d = t->i.d;
    int n = 0;
    for (int i = 0; i < d->ops.n; i++)
        n += !d->ops.v[i].unary && (d->ops.v[i].op & ~OP_ASSIGN_OP) == op;
    return n == 1 ? w : WVAL;
}

static bool is_string(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    return t->k == TY_INST && t->i.d == c->t_string->i.d;
}

TExpr *type_binop(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    if (e->op == OP_ASSIGN) {
        Acc a = type_target(c, e, w);
        return acc_set_expr(c, &a, e->b, p);
    }
    if (e->op == OP_NULL_COAL)
        return type_null_coal(c, e, w);
    if (e->op == (OP_NULL_COAL | OP_ASSIGN_OP))
        return type_null_coal_assign(c, e);
    if (e->op & OP_ASSIGN_OP)
        return type_compound_assign(c, e, w);

    WithType expected = lhs_expected_type(c, e->op, w);
    TExpr *a = type_expr(c, e->a, expected);
    TExpr *b = type_expr(c, e->b, rhs_expected_type(e->op, a, expected));
    if (a->k == X_SUPER || b->k == X_SUPER)
        FAIL(c, ERR_INVALID_VALUE, p, MSG_SUPER_AS_VALUE);
    if (a->k == X_VAR || b->k == X_VAR)
        FAIL(c, ERR_INVALID_VALUE, a->k == X_VAR ? a->pos : b->pos, MSG_EXPRESSION_AS_VALUE);
    if (e->op == OP_ADD && (is_string(c, a->t) || is_string(c, b->t))) {
        check_value(c, a);
        check_value(c, b);
    }
    return binop_typed(c, e->op, a, b, w, p);
}

/* ---- unary ---- */

/* Applies the first operator of the operand's abstract that fits. */
static bool try_unary_overload(Compiler *c, int op, bool post, TExpr *e, Pos p, TExpr **out) {
    Type *t = user_abstract(c, e->t);
    if (!t)
        return false;
    Decl *d = t->i.d;
    ensure(c, d, PH_FIELDS);
    for (int i = 0; i < d->ops.n; i++) {
        const AbsOp *o = &d->ops.v[i];
        if (!o->unary || o->op != op || o->postfix != post)
            continue;
        Field *f = o->f;
        Type *ft = ty_follow(c, inst_params(c, &f->params, field_type_in(c, f, t), NULL));
        bool impl = f->flags & FF_IMPL;
        /* unlike a binary operator this one never converts its operand with a @:from function */
        if (!impl && (ft->fn.n < 1 || !ty_unify_quiet(c, e->t, ft->fn.a[0].t)))
            continue;
        if (f->ast->fn->body && !(d->flags & DF_STD))
            type_field_body(c, f);
        /* A unary operator uses the underlying operation whenever its body is unavailable. */
        if (!f->ast->fn->body || f->body == BODY_TYPING ||
            (f->flags & FF_EXTERN && !f->expr && !(d->flags & DF_STD))) {
            TExpr *r = tx(c, X_UNOP, ft->fn.ret, p);
            r->op = (uint8_t)op;
            r->flag = post;
            r->a = e;
            if (op == OP_INCR || op == OP_DECR)
                check_assignable(c, e);
            *out = r;
            return true;
        }
        TExpr **args = arena_alloc(CA(c), sizeof *args * 2);
        args[0] = e;
        int nargs = 1;
        args = add_pos(c, f, args, &nargs, p);
        TExpr *r = tx_call(c, tx_static(c, f, p), args, nargs, ft->fn.ret, p);
        if (impl) {
            r->flag = 1; /* first argument is an abstract receiver */
            note_receiver(c, f, e, p);
        }
        *out = r;
        return true;
    }
    return false;
}

/* The type of -e, e++ and the like. */
static Type *numeric_type(Compiler *c, TExpr *e) {
    OperandClass k = classify_operand(c, e->t, 0);
    if (k == C_FLOAT)
        return c->t_float;
    if (k == C_NUM) {
        unify_or_fail(c, e->t, c->t_float, e->pos);
        return e->t;
    }
    return unify_number(c, e, k) ? c->t_int : c->t_float;
}

/* !a, -a and ~a */
static TExpr *type_plain_unop(Compiler *c, Expr *e) {
    Pos p = e->pos;
    int op = e->op;
    TExpr *a = type_expr(c, e->a, WVAL);
    TExpr *r;
    if (try_unary_overload(c, op, e->flag, a, p, &r))
        return r;
    if (op == OP_NOT && e->flag)
        FAIL(c, ERR_PARSE_UNEXPECTED, p, "Postfix ! is not supported");
    Type *t;
    if (op == OP_NOT) {
        unify_or_fail(c, a->t, c->t_bool, a->pos);
        t = c->t_bool;
    } else if (op == OP_NEGBITS) {
        unify_or_fail(c, a->t, c->t_int, a->pos);
        t = c->t_int;
    } else {
        t = numeric_type(c, a);
    }
    r = tx(c, X_UNOP, t, p);
    r->op = (uint8_t)op;
    r->a = a;
    return r;
}

/* Does the ++ or -- of an abstract apply to the target before it is looked at as a location? A
 * value that goes through an accessor only counts one up. */
static bool try_step_overload(Compiler *c, const Expr *e, const Acc *a, TExpr **out) {
    if (a->k == A_EXPR)
        return user_abstract(c, a->e->t) &&
               try_unary_overload(c, e->op, e->flag, a->e, e->pos, out);
    if (a->k != A_FIELD || !user_abstract(c, a->ft))
        return false;
    const Field *f = a->f;
    if (f->kind != F_VAR || f->read == ACC_NEVER)
        return false;
    bool accessor = f->read == ACC_CALL || f->write == ACC_CALL;
    if (accessor && f->write != ACC_NEVER && f->write != ACC_NO)
        return false;
    Acc get = *a;
    TExpr *value = acc_get(c, &get, WVAL);
    return try_unary_overload(c, e->op, e->flag, value, e->pos, out);
}

/* Can the elements of an abstract with @:arrayAccess be written as well? */
static bool has_array_setter(Compiler *c, const Acc *a) {
    const Decl *d = ty_follow(c, a->e->t)->i.d;
    for (int i = 0; i < d->arr.n; i++) {
        const Field *f = d->arr.v[i];
        if (f->ast->fn->args.n == (f->flags & FF_IMPL ? 2 : 3))
            return true;
    }
    return false;
}

/* ++ and -- on a location that is read or written with a call: read, add, write. The value of a++
 * is kept in a variable, unless nobody asks for it. */
static TExpr *step_with_calls(Compiler *c, Expr *e, Acc *a, WithType w) {
    Pos p = e->pos;
    Temps temps = {.n = 0};
    hold_object_and_index(c, a, &temps, true);
    Acc get = *a;
    if (get.k == A_RESOLVE)
        get = field_access(c, a->e, a->name, a->p, a->npos, MODE_GET);
    TExpr *old = acc_get(c, &get, WVAL);
    share_converted_key(c, a, old, &temps);
    bool read_only = a->k == A_ABSARR && !has_array_setter(c, a);
    TExpr *r;
    if (read_only && user_abstract(c, old->t) &&
        try_unary_overload(c, e->op, e->flag, old, p, &r))
        return wrap_temps(c, &temps, r, p);

    bool post = e->flag && w.k != W_NOVALUE;
    if (post) {
        Var *v = new_var(c, ATOM(c, "`post"), old->t, p);
        TExpr *decl = tx(c, X_VAR, c->t_void, p);
        decl->v = v;
        decl->a = old;
        temps.v[temps.n++] = decl;
        old = tx_local(c, v, p);
    }
    int op = e->op == OP_INCR ? OP_ADD : OP_SUB;
    TExpr *sum = make_builtin_binop(c, op, old, tx_int(c, 1, p), p);
    TExpr *set = acc_set(c, a, sum, p);
    if (!post)
        return wrap_temps(c, &temps, set, p);
    temps.v[temps.n++] = set;
    return wrap_temps(c, &temps, old, p);
}

TExpr *type_unop(Compiler *c, Expr *e, WithType w) {
    Pos p = e->pos;
    int op = e->op;
    if (op == OP_SPREAD)
        FAIL(c, ERR_PARSE_UNEXPECTED, p,
             "Spread unary operator is only allowed for unpacking the last argument in a call with rest arguments");
    if (op == OP_NOT || op == OP_NEG || op == OP_NEGBITS)
        return type_plain_unop(c, e);

    Acc a = type_access(c, e->a, MODE_SET, WVAL);
    TExpr *r;
    if (try_step_overload(c, e, &a, &r))
        return r;
    TExpr *place = acc_place(c, &a);
    if (place && a.k == A_FIELD)
        check_readable(c, &a);
    if (place)
        check_final(c, place);
    if (!place || has_getter(&a))
        return step_with_calls(c, e, &a, w);

    if (user_abstract(c, place->t) && try_unary_overload(c, op, e->flag, place, p, &r))
        return r;
    r = tx(c, X_UNOP, numeric_type(c, place), p);
    r->op = (uint8_t)op;
    r->flag = e->flag;
    r->a = place;
    return r;
}
