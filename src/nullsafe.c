/* @:nullSafety: values that may be null must be tested before they are used.
 *
 * The pass runs once every body is typed. It only reads the tree, except for the ns_* fields of
 * Var.
 * A value is suspect when its static type is Null<T>; it is safe again where a test or an
 * assignment proves that it is not null.
 *
 * State. A Place names something whose nullness can be remembered. Frame.known is the set of places
 * that are proven on the path walked so far:
 *   branches   each starts from a copy; where they join only what all of them have proven stays
 *   tests      add places for the guarded part and take them back behind it
 *   loops      a body may run again after itself, so it is walked twice, see visit_twice()
 *   calls      in the strict modes a call may change any field, see forget_fields()
 *   closures   a function that may run later starts with a Frame of its own that knows nothing
 *
 * Reporting. REPORT() is silent while Ns.quiet is set (first walk over a loop body) and only raises
 * a flag while Ns.probe is set (trying out an inlined body). Otherwise the first problem ends the
 * compilation through FAIL (longjmp), unless a macro has asked for the whole list. */
#include "typer.h"

#include <stdarg.h>
#include <string.h>

/* In the order of strictness, compared with <. */
typedef enum Mode {
    OFF,
    LOOSE,                /* fields stay proven across calls, closures share their surroundings */
    STRICT,
    THREADED              /* another thread may write too: only final fields can be proven */
} Mode;

/* A variable, this or a class, and the fields below it: a.b.c is the variable a with f = {b, c}. */
enum { MAX_PLACE_FIELDS = 12 };
typedef struct Place {
    enum { P_NONE, P_LOCAL, P_THIS, P_CLASS } root;
    const void *id;       /* the Var or Decl of the root, NULL for this */
    Atom *f[MAX_PLACE_FIELDS];
    int n;
} Place;

typedef struct Places {
    VEC(Place) l;
} Places;

/* One per function whose execution may be delayed. Code that runs in place shares its frame with
 * the code around it. */
typedef struct Frame {
    Places known;         /* proven not to be null on this path */
    Places never;         /* locals a delayed function sets to null: proofs do not count for them */
    struct Frame *up;
    int level;            /* how many delayed functions surround the code, see Var.ns_level */
} Frame;

/* The declared result of the innermost function. */
typedef struct Rets {
    Type *t;
    struct Rets *up;
} Rets;

/* A remembered answer of runs_during_call(). */
typedef struct Passed {
    Field *f;
    int arg;
    bool now;
    struct Passed *next;
} Passed;

/* Types being compared, to end the comparison of recursive ones. */
typedef struct Pair {
    Type *a, *b;
    struct Pair *up;
} Pair;

typedef VEC(TExpr *) TExprs;

/* What a condition says about the places it mentions. */
typedef struct Tests {
    TExprs null, some;    /* these are null; these are not */
} Tests;

typedef struct Ns {
    Compiler *c;
    Mode mode;
    bool quiet;           /* first pass over code that may run again */
    Frame *fr;
    Rets *ret;            /* NULL where a return is not checked */
    bool *gives_null;     /* only find out whether an inlined body returns null */
    Passed *passed;
    bool *probe;          /* only find out whether something is wrong */
    int inl;              /* inlined bodies being looked into */
} Ns;

static void visit(Ns *s, TExpr *e);
static bool nullable(Ns *s, TExpr *e);

/* Stops at the first problem, or collects them all for a macro that asked to see them. */
static void report(Compiler *c, Pos p, const char *fmt, ...) {
    Buf b;
    va_list ap;
    buf_init(&b, c->k->mem);
    va_start(ap, fmt);
    buf_vprintf(&b, fmt, ap);
    va_end(ap);
    const char *msg = arena_strndup(CA(c), buf_cstr(&b), b.n);
    buf_free(&b);

    if (!macro_listens(c, MACRO_NULL_SAFETY))
        FAIL(c, "NULL_SAFETY", p, "%s", msg);
    for (int i = 0; i < c->ns_errors.n; i++) {
        NsError *q = &c->ns_errors.v[i];
        if (q->p.f == p.f && q->p.lo == p.lo && !strcmp(q->msg, msg))
            return;
    }
    NsError e = {p, msg};
    VPUSH(CA(c), &c->ns_errors, e);
}

/* Reports a problem of the code being walked, as Ns.probe and Ns.quiet demand.
 * The arguments after p are only evaluated when the problem is really shown. */
#define REPORT(s, p, ...)                                       \
    do {                                                        \
        if ((s)->probe)                                         \
            *(s)->probe = true;                                 \
        else if (!(s)->quiet)                                   \
            report((s)->c, (p), "Null safety: " __VA_ARGS__);   \
    } while (0)

/* ---- metadata ---- */

/* The mode inside a declaration with this metadata, given the mode around it. `Loose` does not
 * weaken a stricter mode. *off is only ever set. */
static Mode mode_from_meta(Mode mode, Meta *meta, bool *off) {
    for (; meta; meta = meta->next) {
        if (strcmp(meta->name->s, ":nullSafety"))
            continue;
        const char *arg = "";
        if (!meta->params.n)
            arg = "Loose";
        else if (meta->params.v[0]->k == E_IDENT)
            arg = meta->params.v[0]->name->s;

        if (!strcmp(arg, "Off")) {
            *off = true;
        } else if (!strcmp(arg, "Loose")) {
            if (mode == OFF)
                mode = LOOSE;
        } else if (!strcmp(arg, "Strict")) {
            mode = STRICT;
        } else if (!strcmp(arg, "StrictThreaded")) {
            mode = THREADED;
        }
    }
    return mode;
}

static bool is_switched_off(Meta *meta) {
    bool off = false;
    mode_from_meta(OFF, meta, &off);
    return off;
}

static void check_meta(Compiler *c, Meta *meta) {
    static const char *const modes[] = {"Off", "Loose", "Strict", "StrictThreaded"};
    for (; meta; meta = meta->next) {
        if (strcmp(meta->name->s, ":nullSafety") || !meta->params.n)
            continue;
        bool valid = false;
        if (meta->params.n == 1 && meta->params.v[0]->k == E_IDENT) {
            for (int i = 0; i < 4; i++)
                valid |= !strcmp(meta->params.v[0]->name->s, modes[i]);
        }
        if (!valid)
            report(c, meta->pos, "Null safety: Invalid argument for @:nullSafety meta");
    }
}

/* ---- types ---- */

/* One step towards what a type stands for, NULL when it stands for itself. */
static Type *expand_once(Compiler *c, Type *t) {
    if (t->k != TY_INST)
        return NULL;
    Decl *d = t->i.d;
    if (d->k == D_TYPEDEF)
        return ty_resolve(ty_expand_typedef(c, t));
    if (d->k != D_ABSTRACT || d == c->d_null || d->flags & DF_CORE || !d->under)
        return NULL;
    return ty_resolve(ty_apply(c, &d->params, t->i.p, d->under));
}

/* Whether a type is Null<T> or stands for one. Dynamic counts only when with_dynamic is set. */
static bool is_null_type(Compiler *c, Type *t, bool with_dynamic) {
    t = ty_resolve(t);
    for (int i = 0; i < 50; i++) {
        if (t->k == TY_DYN)
            return with_dynamic && ty_is_dyn(c, t);
        if (t->k != TY_INST)
            return false;
        if (t->i.d == c->d_null)
            return true;
        if (same_type_path(t->i.d, "Any"))
            return false;
        Type *next = expand_once(c, t);
        if (!next)
            return false;
        t = next;
    }
    return false;
}

/* The type below every Null<T>, typedef and abstract around it. */
static Type *strip_null_deep(Compiler *c, Type *t) {
    t = ty_resolve(t);
    for (int i = 0; i < 50 && t->k == TY_INST; i++) {
        Type *next = t->i.d == c->d_null ? ty_resolve(t->i.p[0]) : expand_once(c, t);
        if (!next)
            break;
        t = next;
    }
    return t;
}

static bool is_string_type(Compiler *c, Type *t) {
    t = ty_resolve(t);
    if (t->k == TY_INST && t->i.d == c->d_null)
        t = ty_resolve(t->i.p[0]);
    return t->k == TY_INST && t->i.d == c->d_string;
}

/* A field of a structure or a member that the class itself declares, or NULL. */
static Field *find_member(Type *t, Atom *name) {
    if (t->k == TY_ANON) {
        for (int i = 0; i < t->an->f.n; i++) {
            if (t->an->f.v[i]->name == name)
                return t->an->f.v[i];
        }
    } else if (t->k == TY_INST) {
        for (int i = 0; i < t->i.d->fields.n; i++) {
            if (t->i.d->fields.v[i]->name == name)
                return t->i.d->fields.v[i];
        }
    }
    return NULL;
}

static bool is_class_type(const Type *t) {
    if (t->k != TY_INST)
        return false;
    DeclKind k = t->i.d->k;
    return k != D_ABSTRACT && k != D_TYPEDEF && k != D_ENUM;
}

/* Whether a value of type a may stand where b is expected as far as nulls go: Null<T> may hide in
 * type parameters, fields and signatures. Types have unified already, so anything else fits.
 * `up` lists the pairs being compared further out; meeting one again proves nothing new. */
static bool nulls_fit(Compiler *c, Type *a, Type *b, Pair *up) {
    a = ty_resolve(a);
    b = ty_resolve(b);
    if (a == b)
        return true;
    if (b->k == TY_INST && b->i.d == c->d_null)
        return true;
    if (a->k == TY_INST && a->i.d == c->d_null && !is_null_type(c, b, false))
        return false;
    if (a->k == TY_MONO || b->k == TY_MONO)
        return true;
    int depth = 0;
    for (Pair *q = up; q; q = q->up, depth++) {
        if ((q->a == a && q->b == b) || depth > 40)
            return true;
    }

    Pair here = {a, b, up};
    bool a_is_class = is_class_type(a);
    if (a_is_class && is_class_type(b)) {
        if (a->i.d->params.n != b->i.d->params.n)
            return true;
        for (int i = 0; i < a->i.d->params.n; i++) {
            if (!nulls_fit(c, a->i.p[i], b->i.p[i], &here))
                return false;
        }
        return true;
    }
    if ((a_is_class || a->k == TY_ANON) && b->k == TY_ANON) {
        for (int i = 0; i < b->an->f.n; i++) {
            Field *wanted = b->an->f.v[i];
            Field *given = find_member(a, wanted->name);
            if (!given)
                continue;
            Type *t = a_is_class ? field_type_in(c, given, a) : field_type(c, given);
            if (!nulls_fit(c, t, field_type(c, wanted), &here))
                return false;
        }
        return true;
    }
    if (a->k == TY_FUN && b->k == TY_FUN) {
        Type *ret = ty_resolve(b->fn.ret);
        bool ignores_result = ret->k == TY_INST && ret->i.d == c->t_void->i.d;
        if (!ignores_result && !nulls_fit(c, a->fn.ret, ret, &here))
            return false;
        /* arguments travel the other way */
        for (int i = 0; i < a->fn.n && i < b->fn.n; i++) {
            if (!nulls_fit(c, b->fn.a[i].t, a->fn.a[i].t, &here))
                return false;
        }
        return true;
    }

    Type *expanded = expand_once(c, a);
    if (expanded)
        return nulls_fit(c, expanded, b, &here);
    expanded = expand_once(c, b);
    if (expanded)
        return nulls_fit(c, a, expanded, &here);
    return true;
}

/* ---- places ---- */

/* The variable that a parameter of an inlined body stands for, see bind_aliases(). */
static Var *resolve_alias(Var *v) {
    for (int i = 0; v->ns_alias && i < 30; i++)
        v = v->ns_alias;
    return v;
}

static bool has_null_type(Compiler *c, TExpr *e) {
    Type *t = e->k == X_LOCAL && e->v->ns_alias ? resolve_alias(e->v)->type : e->t;
    return is_null_type(c, t, false);
}

/* What is below casts to Null<T> and below @:nullSafety(Off), an X_PAREN with its flag set. */
static TExpr *strip_casts(Compiler *c, TExpr *e) {
    for (;;) {
        if (e->k == X_CAST && is_null_type(c, e->t, false))
            e = e->a;
        else if (e->k == X_PAREN && e->flag)
            e = e->a;
        else
            return e;
    }
}

/* Fills *p and returns true when the nullness of e can be remembered in this mode.
 * Otherwise *p holds nothing useful. */
static bool find_place(Ns *s, TExpr *e, Place *p) {
    e = strip_casts(s->c, e);
    if (e->k == X_LOCAL) {
        *p = (Place){.root = P_LOCAL, .id = resolve_alias(e->v)};
        return true;
    }
    if (e->k != X_FIELD || !e->fld || e->flag == FA_DYN || e->flag == FA_ENUM)
        return false;
    if (s->mode == THREADED && !(e->fld->flags & FF_FINAL))
        return false;

    if (e->flag == FA_STATIC)
        *p = (Place){.root = P_CLASS, .id = e->owner ? e->owner : e->fld->owner};
    else if (!e->a)
        return false;
    else if (e->a->k == X_THIS)
        *p = (Place){.root = P_THIS};
    else if (s->mode == THREADED && e->a->k != X_LOCAL)
        return false;
    else if (!find_place(s, e->a, p))
        return false;
    if (p->n == MAX_PLACE_FIELDS)
        return false;
    p->f[p->n++] = e->fld->name;
    return true;
}

/* q is p itself or something reached through it. */
static bool is_within(const Place *q, const Place *p) {
    if (q->root != p->root || q->id != p->id || q->n < p->n)
        return false;
    for (int i = 0; i < p->n; i++) {
        if (q->f[i] != p->f[i])
            return false;
    }
    return true;
}

static bool is_same_place(const Place *q, const Place *p) {
    return q->n == p->n && is_within(q, p);
}

static bool has_place(const Places *set, const Place *p) {
    for (int i = 0; i < set->l.n; i++) {
        if (is_same_place(&set->l.v[i], p))
            return true;
    }
    return false;
}

static void add_place(Ns *s, Places *set, const Place *p) {
    if (!has_place(set, p))
        VPUSH(CA(s->c), &set->l, *p);
}

static void remove_place(Places *set, const Place *p) {
    int n = 0;
    for (int i = 0; i < set->l.n; i++) {
        if (!is_same_place(&set->l.v[i], p))
            set->l.v[n++] = set->l.v[i];
    }
    set->l.n = n;
}

/* Removes from set what other does not have: the join of two paths. */
static void keep_common(Places *set, const Places *other) {
    int n = 0;
    for (int i = 0; i < set->l.n; i++) {
        if (has_place(other, &set->l.v[i]))
            set->l.v[n++] = set->l.v[i];
    }
    set->l.n = n;
}

static Places copy_known(Ns *s) {
    Places copy = {0};
    for (int i = 0; i < s->fr->known.l.n; i++)
        VPUSH(CA(s->c), &copy.l, s->fr->known.l.v[i]);
    return copy;
}

static void restore_known(Ns *s, const Places *saved) {
    s->fr->known.l.n = 0;
    for (int i = 0; i < saved->l.n; i++)
        VPUSH(CA(s->c), &s->fr->known.l, saved->l.v[i]);
}

static void learn(Ns *s, TExpr *e) {
    Place p;
    if (find_place(s, e, &p))
        add_place(s, &s->fr->known, &p);
}

static void learn_all(Ns *s, const TExprs *list) {
    for (int i = 0; i < list->n; i++)
        learn(s, list->v[i]);
}

static void forget_all(Ns *s, const TExprs *list) {
    for (int i = 0; i < list->n; i++) {
        Place p;
        if (find_place(s, list->v[i], &p))
            remove_place(&s->fr->known, &p);
    }
}

/* Any code may have changed any field. Variables stay, only this function and its closures
 * can write to them. LOOSE takes the risk and keeps everything. */
static void forget_fields(Ns *s) {
    if (s->mode < STRICT)
        return;
    Places *known = &s->fr->known;
    int n = 0;
    for (int i = 0; i < known->l.n; i++) {
        if (!known->l.v[i].n)
            known->l.v[n++] = known->l.v[i];
    }
    known->l.n = n;
}

static bool is_proven(Ns *s, TExpr *e) {
    if (!has_null_type(s->c, e))
        return true;
    /* a variable from outside of a delayed function may have changed by the time this runs */
    if (e->k == X_LOCAL && s->fr->level > resolve_alias(e->v)->ns_level)
        return false;
    Place p;
    return find_place(s, e, &p) && !has_place(&s->fr->never, &p) && has_place(&s->fr->known, &p);
}

/* Drops what is proven already. A test takes back what it has taught when its part of the code
 * ends, and must not take back more than that. */
static void keep_unproven(Ns *s, TExprs *list) {
    int n = 0;
    for (int i = 0; i < list->n; i++) {
        if (!is_proven(s, list->v[i]))
            list->v[n++] = list->v[i];
    }
    list->n = n;
}

/* Updates the state for `to = from`. The value is judged after the fields that `to` leads to are
 * forgotten, but while a variable itself still has its old state: x = x keeps the proof. */
static void note_assignment(Ns *s, TExpr *to, TExpr *from) {
    Place p;
    if (!find_place(s, to, &p))
        return;
    if (p.n)
        forget_fields(s);
    Places *known = &s->fr->known;
    int n = 0;
    for (int i = 0; i < known->l.n; i++) {
        if (!is_within(&known->l.v[i], &p) || !known->l.v[i].n)
            known->l.v[n++] = known->l.v[i];
    }
    known->l.n = n;

    if (!nullable(s, from)) {
        if (is_null_type(s->c, to->t, false))
            add_place(s, known, &p);
        return;
    }
    if (to->k != X_LOCAL)
        return;
    /* A delayed function can store the null at any time, so every frame down to the one that
     * declares the variable gives up on it for good. */
    bool delayed = s->fr->level > to->v->ns_level;
    for (Frame *f = s->fr; f && f->level >= to->v->ns_level; f = f->up) {
        remove_place(&f->known, &p);
        if (delayed)
            add_place(s, &f->never, &p);
    }
}

/* ---- inlined bodies ---- */

/* The function that takes the place of a call, or NULL. The library is not looked into. */
static TFunc *find_inline_func(TExpr *call) {
    TExpr *callee = call->a;
    if (callee->k != X_FIELD || !callee->fld)
        return NULL;
    Field *f = callee->fld;
    const bool is_inline = f->meth == M_INLINE || callee->flag2 == CALL_INLINE;
    if (f->kind != F_METHOD || !is_inline || (f->owner && f->owner->flags & DF_STD))
        return NULL;
    if (!f->expr || f->expr->k != X_FUNC)
        return NULL;
    TFunc *fn = f->expr->fn;
    return fn->nargs == call->nargs && fn->body ? fn : NULL;
}

/* Parameters of an inline function that are only read are the caller's variables. Returns whether
 * there are any; then clear_aliases() has to follow. False for a call inside its own body, whose
 * parameters are bound already. */
static bool bind_aliases(Ns *s, TExpr *call, TFunc *fn) {
    bool any = false;
    for (int i = 0; i < fn->nargs; i++) {
        if (fn->args[i].v->ns_alias)
            return false;
    }
    for (int i = 0; i < fn->nargs; i++) {
        TExpr *arg = strip_casts(s->c, call->args[i]);
        if (arg->k != X_LOCAL || fn->args[i].v->mutated || !has_null_type(s->c, arg))
            continue;
        fn->args[i].v->ns_alias = resolve_alias(arg->v);
        any = true;
    }
    return any;
}

static void clear_aliases(TFunc *fn) {
    for (int i = 0; i < fn->nargs; i++)
        fn->args[i].v->ns_alias = NULL;
}

/* The value of a function whose body is just that, or NULL. */
static TExpr *returned_value(const TFunc *fn) {
    TExpr *body = fn->body;
    while (body->k == X_BLOCK && body->nargs == 1)
        body = body->args[0];
    return body->k == X_RETURN ? body->a : NULL;
}

static TExpr *strip_parens(TExpr *e) {
    while (e->k == X_PAREN)
        e = e->a;
    return e;
}

/* What an inlined body does with its object. */
typedef struct SelfUse {
    int n;            /* how often it is mentioned */
    bool compared;    /* the body asks itself whether it is null */
    bool written;     /* a field of it is assigned */
    const Atom *name; /* a field that is taken from it, NULL for none */
} SelfUse;

static void find_self_uses(TExpr *e, SelfUse *use, int depth) {
    if (e->k == X_THIS)
        use->n++;
    if (e->k == X_BINOP && (e->op == OP_EQ || e->op == OP_NEQ) &&
        (e->a->k == X_THIS || e->b->k == X_THIS))
        use->compared = true;
    if (e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP) && e->a->k == X_FIELD &&
        e->a->a && e->a->a->k == X_THIS)
        use->written = true;
    if (e->k == X_CALL && e->a->k == X_FIELD && e->a->a && e->a->a->k == X_THIS && depth < 8) {
        TFunc *fn = find_inline_func(e);
        if (fn) {
            find_self_uses(fn->body, use, depth + 1);
            for (int i = 0; i < e->nargs; i++)
                find_self_uses(e->args[i], use, depth);
            return;
        }
    }
    if (e->k == X_FIELD && e->a && e->a->k == X_THIS && !use->name)
        use->name = e->fld ? e->fld->name : e->s;
    if (e->k == X_FUNC)
        find_self_uses(e->fn->body, use, depth);
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (iter_children(e, i))
            find_self_uses(iter_children(e, i), use, depth);
    }
}

/* The object of an inlined call of a method, NULL for a static function. */
static TExpr *inlined_object(TExpr *call) {
    TExpr *object = call->a->a;
    return object && object->k != X_TYPE ? object : NULL;
}

static bool returns_self(const TFunc *fn) {
    const TExpr *value = returned_value(fn);
    return value && value->k == X_THIS;
}

/* Whether the object itself takes the place of `this` in the body. Otherwise a variable does, and
 * nothing is known about that one. */
static bool replaces_self(TExpr *object, const TFunc *fn) {
    object = strip_parens(object);
    if (object->k == X_LOCAL || object->k == X_THIS)
        return true;
    if (object->k == X_CALL) {
        const TFunc *inner = find_inline_func(object);
        TExpr *source = inner ? inlined_object(object) : NULL;
        return source && returns_self(inner) && replaces_self(source, fn);
    }
    if (object->k != X_FIELD && object->k != X_ARRAY)
        return false;
    SelfUse use = {0};
    find_self_uses(fn->body, &use, 0);
    return use.n == 1 && !use.written;
}

/* ---- conditions ---- */

static void collect_inlined_tests(Ns *s, TExpr *call, bool holds, Tests *t);

/* The side of an == that is not null because the other side, which surely is not, equals it. */
static TExpr *find_equal_to_value(Ns *s, TExpr *e) {
    Place p;
    if (find_place(s, e->b, &p) && !nullable(s, e->a))
        return e->b;
    if (find_place(s, e->a, &p) && !nullable(s, e->b))
        return e->a;
    return NULL;
}

/* Appends to t what a condition says about nulls when it comes out as `holds`. With `look`, the
 * parts that are no test of a null are visited on the way. */
static void collect_tests(Ns *s, TExpr *e, bool holds, bool look, Tests *t) {
    Compiler *c = s->c;
    if (e->k == X_PAREN && !e->flag) {
        collect_tests(s, e->a, holds, look, t);
        return;
    }
    if (e->k == X_UNOP && e->op == OP_NOT) {
        collect_tests(s, e->a, !holds, look, t);
        return;
    }
    if (e->k == X_BINOP && (e->op == OP_EQ || e->op == OP_NEQ)) {
        bool same = (e->op == OP_EQ) == holds;
        TExpr *tested = NULL;       /* what is compared with a literal null */
        if (e->a->k == X_NULL)
            tested = e->b;
        else if (e->b->k == X_NULL)
            tested = e->a;
        Place p;
        if (tested && find_place(s, tested, &p)) {
            if (same)
                VPUSH(CA(c), &t->null, strip_casts(c, tested));
            else
                VPUSH(CA(c), &t->some, strip_casts(c, tested));
            return;
        }
        if (e->op == OP_EQ) {
            TExpr *equal = find_equal_to_value(s, e);
            if (equal) {
                if (holds)
                    VPUSH(CA(c), &t->some, equal);
                return;
            }
        }
    }
    if (e->k == X_BINOP && (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR)) {
        if ((e->op == OP_BOOL_AND) == holds) {
            /* a && b holds, or a || b fails: both sides have that result */
            collect_tests(s, e->a, holds, look, t);
            collect_tests(s, e->b, holds, look, t);
            return;
        }
        /* either side may have decided: only what the left side is about can be null */
        Tests left = {0};
        collect_tests(s, e->a, true, look, &left);
        const TExprs *from = e->op == OP_BOOL_AND ? &left.some : &left.null;
        for (int i = 0; i < from->n; i++)
            VPUSH(CA(c), &t->null, from->v[i]);
        return;
    }
    if (e->k == X_CALL)
        collect_inlined_tests(s, e, holds, t);
    if (look)
        visit(s, e);
}

/* Counts how often v is read in e. False when e may change something in between. */
static bool count_reads(TExpr *e, const Var *v, int *n) {
    if (e->k == X_CALL || e->k == X_NEW || e->k == X_FUNC ||
        (e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP)) ||
        (e->k == X_UNOP && (e->op == OP_INCR || e->op == OP_DECR)))
        return false;
    *n += e->k == X_LOCAL && e->v == v;
    for (int i = 0, count = child_count(e); i < count; i++) {
        if (iter_children(e, i) && !count_reads(iter_children(e, i), v, n))
            return false;
    }
    return true;
}

/* The place e of the inlined body of a call as the caller names it. NULL when a new variable holds
 * the argument: nothing is known about the place it came from. */
static TExpr *seen_by_caller(Compiler *c, TExpr *e, TExpr *call, const TFunc *fn,
                             TExpr *body) {
    if (e->k == X_LOCAL) {
        for (int i = 0; i < fn->nargs; i++) {
            if (fn->args[i].v != e->v)
                continue;
            TExpr *arg = strip_casts(c, call->args[i]);
            int reads = 0;
            const bool stays = !e->v->mutated && (arg->k == X_LOCAL ||
                                                  (count_reads(body, e->v, &reads) && reads == 1));
            return stays ? arg : NULL;
        }
        return e;
    }
    if (e->k == X_THIS) {
        TExpr *object = inlined_object(call);
        return object && replaces_self(object, fn) ? strip_parens(object) : NULL;
    }
    if (e->k != X_FIELD || !e->a)
        return e;
    TExpr *host = seen_by_caller(c, e->a, call, fn, body);
    if (!host)
        return NULL;
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    copy->a = host;
    return copy;
}

/* The same for a call of an inline function that is nothing but a condition. */
static void collect_inlined_tests(Ns *s, TExpr *call, bool holds, Tests *t) {
    Compiler *c = s->c;
    TFunc *fn = find_inline_func(call);
    TExpr *body = fn ? returned_value(fn) : NULL;
    if (!body || s->inl > 8)
        return;
    const bool bound = bind_aliases(s, call, fn);
    Tests inner = {0};
    s->inl++;
    collect_tests(s, body, holds, false, &inner);
    s->inl--;
    if (bound)
        clear_aliases(fn);
    for (int i = 0; i < inner.null.n + inner.some.n; i++) {
        const bool is_null = i < inner.null.n;
        TExpr *place = is_null ? inner.null.v[i] : inner.some.v[i - inner.null.n];
        place = seen_by_caller(c, place, call, fn, body);
        if (place)
            VPUSH(CA(c), is_null ? &t->null : &t->some, place);
    }
}

/* Visit the branches of an if, or ask whether one of them may give null. */
typedef struct Branch {
    bool look;
    bool null;            /* the answer, when look is not set */
} Branch;

static void take_branch(Ns *s, TExpr *e, Branch *b) {
    if (b->look)
        visit(s, e);
    else
        b->null = nullable(s, e) || b->null;
}

/* Walks both branches, `no` may be NULL. Behind them stays what is proven either way, and more when
 * one branch never gets there: then the condition has come out the other way. */
static void take_fork(Ns *s, TExpr *cond, TExpr *yes, TExpr *no, Branch *b) {
    Tests holds = {0}, fails = {0};
    collect_tests(s, cond, true, false, &holds);
    collect_tests(s, cond, false, false, &fails);
    keep_unproven(s, &holds.some);
    keep_unproven(s, &fails.some);

    Places before = copy_known(s);
    learn_all(s, &holds.some);
    take_branch(s, yes, b);
    Places after_yes = copy_known(s);
    restore_known(s, &before);
    if (no) {
        learn_all(s, &fails.some);
        take_branch(s, no, b);
        keep_common(&s->fr->known, &after_yes);
    } else {
        /* skipping the branch means none of these were null: "if (x == null) x = 1;" proves x */
        for (int i = 0; i < holds.null.n; i++) {
            Place p;
            if (find_place(s, holds.null.v[i], &p) && has_place(&after_yes, &p))
                add_place(s, &before, &p);
        }
        restore_known(s, &before);
        keep_common(&s->fr->known, &after_yes);
    }
    if (dead_end(s->c, yes))
        learn_all(s, &fails.some);
    if (no && dead_end(s->c, no))
        learn_all(s, &holds.some);
}

/* ---- expressions ---- */

/* Whether a call may give null although its type does not say so: an inline body gives whatever
 * its variables hold here. */
static bool inlined_call_nullable(Ns *s, TExpr *call) {
    TFunc *fn = find_inline_func(call);
    TExpr *object = fn ? inlined_object(call) : NULL;
    if (object && returns_self(fn))
        return replaces_self(object, fn) && nullable(s, object);
    if (!fn || s->inl > 8 || !bind_aliases(s, call, fn))
        return false;
    TExpr *value = returned_value(fn);
    s->inl++;
    bool result = value && nullable(s, value);
    s->inl--;
    clear_aliases(fn);
    return result;
}

/* Whether a call whose type allows null gives one here. An inlined call is as good as the values
 * its body returns, whatever the declaration says. */
static bool nullable_call(Ns *s, TExpr *call) {
    TFunc *fn = find_inline_func(call);
    if (!fn || s->inl > 8)
        return true;
    for (int i = 0; i < fn->nargs; i++) {
        if (fn->args[i].v->ns_alias)
            return true; /* inside its own body */
    }
    Tests given = {0}; /* parameters that get a value here */
    for (int i = 0; i < fn->nargs; i++) {
        Var *v = fn->args[i].v;
        v->ns_level = s->fr->level;
        if (!v->mutated && !nullable(s, call->args[i]))
            VPUSH(CA(s->c), &given.some, tx_local(s->c, v, call->pos));
    }
    bind_aliases(s, call, fn);

    Ns outer = *s;
    Places before = copy_known(s);
    bool gives_null = false;
    s->quiet = true;
    s->probe = NULL;
    s->ret = NULL;
    s->gives_null = &gives_null;
    s->inl++;
    learn_all(s, &given.some);
    visit(s, fn->body);
    *s = outer;
    restore_known(s, &before);
    clear_aliases(fn);
    return gives_null;
}

/* Whether e may be null here. Reports nothing by itself. */
static bool nullable(Ns *s, TExpr *e) {
    e = strip_casts(s->c, e);
    switch (e->k) {
    case X_NULL:
        return true;
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
    case X_THIS:
    case X_SUPER:
    case X_REGEX:
    case X_THROW:
    case X_RETURN:
    case X_BREAK:
    case X_CONTINUE:
        return false;
    case X_PAREN:
        return nullable(s, e->a);
    case X_BINOP:
        if (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP || e->op == OP_NULL_COAL)
            return nullable(s, e->b);
        break;
    case X_BLOCK:
        /* asked before the block is visited, so its variables have no level yet */
        for (int i = 0; i < e->nargs; i++) {
            if (e->args[i]->k == X_VAR)
                e->args[i]->v->ns_level = s->fr->level;
        }
        return e->nargs && nullable(s, e->args[e->nargs - 1]);
    case X_IF: {
        Branch b = {0};
        take_fork(s, e->a, e->b, e->c, &b);
        return b.null;
    }
    default:
        break;
    }
    if (e->k == X_CALL && !is_null_type(s->c, e->t, false))
        return inlined_call_nullable(s, e);
    if (!has_null_type(s->c, e) || is_proven(s, e))
        return false;
    return e->k != X_CALL || nullable_call(s, e);
}

/* Whether a value may go where type t is expected; the caller reports a refusal in its own words.
 * Nulls hidden inside the types are reported right away. */
static bool accepts_value(Ns *s, TExpr *e, Type *t, Pos p) {
    Compiler *c = s->c;
    if (e->k == X_LOCAL && is_switched_off(e->v->meta))
        return true;
    if (e->k == X_OBJECT && t->k == TY_ANON) {
        /* only a structure written in place is compared value by value */
        for (int i = 0; i < e->nargs; i++) {
            Field *f = find_member(t, e->names[i]);
            if (!f || !accepts_value(s, e->args[i], field_type(c, f), p))
                return false;
        }
        return true;
    }
    if (nullable(s, e) && !is_null_type(c, t, true))
        return false;
    Type *from = strip_null_deep(c, e->t);
    if (!nulls_fit(c, from, t, NULL))
        REPORT(s, p, "Cannot unify %s with %s", ty_str(c, from), ty_str(c, t));
    return true;
}

/* ---- functions given as arguments ---- */

static bool mentions_var(TExpr *e, Var *v) {
    if (!e)
        return false;
    if (e->k == X_LOCAL)
        return e->v == v;
    if (e->k == X_FUNC)
        return mentions_var(e->fn->body, v);
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (mentions_var(iter_children(e, i), v))
            return true;
    }
    return false;
}

static bool is_var(TExpr *e, Var *v) {
    return e && e->k == X_LOCAL && e->v == v;
}

static bool runs_during_call(Ns *s, TExpr *callee, int arg);

/* Whether a function received as v may outlive the call. */
static bool may_escape(Ns *s, TExpr *e, Var *v) {
    if (!e)
        return false;
    switch (e->k) {
    case X_THROW:
    case X_RETURN:
    case X_CAST:
        if (is_var(e->a, v))
            return true;
        break;
    case X_BINOP:
        if (e->op == OP_ASSIGN && is_var(e->b, v))
            return true;
        break;
    case X_VAR:
        return e->a && !is_var(e->a, v) && may_escape(s, e->a, v);
    case X_FUNC:
        return mentions_var(e->fn->body, v);
    case X_CALL:
        if (may_escape(s, e->a, v))
            return true;
        for (int i = 0; i < e->nargs; i++) {
            bool escapes = is_var(e->args[i], v) ? !runs_during_call(s, e->a, i)
                                                 : may_escape(s, e->args[i], v);
            if (escapes)
                return true;
        }
        return false;
    default:
        break;
    }
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (may_escape(s, iter_children(e, i), v))
            return true;
    }
    return false;
}

/* Whether a class below the owner declares the method again. */
static bool is_overridden(Compiler *c, Field *f) {
    if (f->flags & (FF_STATIC | FF_FINAL))
        return false;
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        if (d->k != D_CLASS || d == f->owner)
            continue;
        bool is_subclass = false;
        for (Type *q = d->super; q && !is_subclass; q = q->i.d->super)
            is_subclass = q->i.d == f->owner;
        if (!is_subclass)
            continue;
        for (int k = 0; k < d->fields.n; k++) {
            if (d->fields.v[k]->name == f->name)
                return true;
        }
    }
    return false;
}

/* A function given as this argument is done by the time the call returns. */
static bool runs_during_call(Ns *s, TExpr *callee, int arg) {
    callee = strip_casts(s->c, callee);
    Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || f->kind != F_METHOD || (f->meth != M_NORMAL && f->meth != M_INLINE) || !f->owner)
        return false;
    if (meta_has(f->meta, ":pure") || meta_has(f->owner->meta, ":pure") ||
        f->owner == s->c->d_array)
        return true;
    if (!f->expr || f->expr->k != X_FUNC || arg >= f->expr->fn->nargs || is_overridden(s->c, f))
        return false;
    for (Passed *q = s->passed; q; q = q->next) {
        if (q->f == f && q->arg == arg)
            return q->now;
    }
    /* Remembered as true before the body is searched: a recursive call that hands the function on
     * does not make it escape. */
    Passed *q = ANEW(CA(s->c), Passed);
    *q = (Passed){f, arg, true, s->passed};
    s->passed = q;
    q->now = !may_escape(s, f->expr->fn->body, f->expr->fn->args[arg].v);
    return q->now;
}

/* ---- walking the code ---- */

/* Code that may run more than once. The first, quiet walk finds what the code makes unsafe for its
 * next round; the second one reports. In between, what the condition `t` proves is known again,
 * restricted to the places in `within` unless that is NULL. */
static void visit_twice(Ns *s, TExpr *e, const Tests *t, const Places *within) {
    Places before = copy_known(s);
    bool was_quiet = s->quiet;
    s->quiet = true;
    visit(s, e);
    s->quiet = was_quiet;
    keep_common(&s->fr->known, &before);
    for (int i = 0; t && i < t->some.n; i++) {
        Place p;
        if (!within || (find_place(s, t->some.v[i], &p) && has_place(within, &p)))
            learn(s, t->some.v[i]);
    }
    visit(s, e);
}

/* `now`: the function runs in place, so it shares the state around it. LOOSE treats every function
 * like that. Any other one gets a frame of its own. */
static void visit_func(Ns *s, TFunc *f, bool now) {
    Frame delayed = {.up = s->fr, .level = s->fr->level + 1};
    bool shared = now || s->mode == LOOSE;
    Frame *outer = s->fr;
    if (!shared)
        s->fr = &delayed;
    for (int i = 0; i < f->nargs; i++)
        f->args[i].v->ns_level = s->fr->level;
    Rets ret = {f->ret, s->ret};
    bool *gives_null = s->gives_null;
    s->gives_null = NULL;
    s->ret = &ret;
    if (f->body) {
        if (shared)
            visit_twice(s, f->body, NULL, NULL);
        else
            visit(s, f->body);
    }
    s->ret = ret.up;
    s->gives_null = gives_null;
    s->fr = outer;
}

/* The body of an inline function may use a parameter in a way that the variable given for it does
 * not allow. Walks the body with those variables in place and reports at the call; the state
 * and what a return means are those of the caller again afterwards. */
static void probe_inlined_body(Ns *s, TExpr *call, TFunc *fn, const Field *method) {
    if (s->inl > 8 || !bind_aliases(s, call, fn))
        return;
    bool hit = false;
    bool *outer_probe = s->probe;
    Rets *outer_ret = s->ret;
    bool *outer_gives = s->gives_null;
    Places before = copy_known(s);
    s->probe = &hit;
    s->ret = NULL;
    s->gives_null = NULL;
    s->inl++;
    visit(s, fn->body);
    s->inl--;
    s->gives_null = outer_gives;
    s->ret = outer_ret;
    s->probe = outer_probe;
    restore_known(s, &before);
    clear_aliases(fn);
    if (hit)
        REPORT(s, call->pos, "Cannot pass nullable value to inline function \"%s\".",
               method->name->s);
}

/* Checks and visits the arguments of a call or "new"; callee is NULL for the latter. */
static void visit_args(Ns *s, TExpr *e, Type *ft, TExpr *callee) {
    Compiler *c = s->c;
    Field *method = callee && callee->k == X_FIELD ? callee->fld : NULL;
    /* the receiver of an abstract method is not part of its type */
    int skip = e->k == X_CALL && e->flag && ft->fn.n < e->nargs ? 1 : 0;
    const FunArg *declared = NULL;
    TFunc *inlined = e->k == X_CALL ? find_inline_func(e) : NULL;
    if (method && method->ast && method->ast->fn && method->ast->fn->args.n == ft->fn.n)
        declared = method->ast->fn->args.v;

    for (int i = 0; i < e->nargs; i++) {
        TExpr *arg = e->args[i];
        int k = i - skip;
        bool has_param = k >= 0 && k < ft->fn.n;
        bool off = declared && has_param && is_switched_off(declared[k].meta);
        if (callee && callee->k == X_FUNC && i < callee->fn->nargs)
            off = is_switched_off(callee->fn->args[i].v->meta);
        if (inlined && !inlined->args[i].v->mutated) {
            /* the use inside of the body decides, see probe_inlined_body() */
            TExpr *bare = strip_casts(c, arg);
            if (arg->k == X_NULL || (bare->k == X_LOCAL && has_null_type(c, bare)))
                continue;
        }
        if (has_param && !ft->fn.a[k].opt && !off &&
            !accepts_value(s, arg, ft->fn.a[k].t, arg->pos)) {
            Atom *name = ft->fn.a[k].name;
            REPORT(s, arg->pos, "Cannot pass nullable value to not-nullable argument \"%s\"%s",
                   name ? name->s : "",
                   method && method->name
                       ? hx_sprintf(c->k, " of function \"%s\".", method->name->s)
                       : "");
        }
        if (arg->k == X_FUNC)
            visit_func(s, arg->fn, callee && runs_during_call(s, callee, i));
        else
            visit(s, arg);
    }
    if (inlined)
        probe_inlined_body(s, e, inlined, method);
}

static void visit_children(Ns *s, TExpr *e) {
    for (int i = 0, n = child_count(e); i < n; i++) {
        TExpr *child = iter_children(e, i);
        if (child)
            visit(s, child);
    }
}

static void check_store(Ns *s, TExpr *to, TExpr *from, Pos p) {
    if (accepts_value(s, from, to->t, p))
        note_assignment(s, to, from);
    else if (!(to->k == X_LOCAL && is_switched_off(to->v->meta)))
        REPORT(s, p, "Cannot assign nullable value here.");
}

/* `subject == constant` as match.c builds it for a pattern: the test has the position of the
 * constant, which a comparison written in the source never has. */
static bool is_constant_pattern(const TExpr *e) {
    if (e->k != X_BINOP || e->op != OP_EQ)
        return false;
    const TExpr *value = e->b;
    if (value->k != X_INT && value->k != X_STRING && value->k != X_BOOL && value->k != X_FLOAT)
        return false;
    return value->pos.lo != e->a->pos.lo && e->pos.lo == value->pos.lo;
}

/* Tests of a pattern read the value itself, not merely compare it. */
static void visit_pattern(Ns *s, TExpr *e) {
    if (e->k == X_BINOP && e->op == OP_BOOL_AND) {
        Tests t = {0};
        visit_pattern(s, e->a);
        collect_tests(s, e->a, true, false, &t);
        keep_unproven(s, &t.some);
        learn_all(s, &t.some);
        visit_pattern(s, e->b);
        forget_all(s, &t.some);
        return;
    }
    if (is_constant_pattern(e)) {
        visit(s, e->a);
        return;
    }
    if (e->k == X_ENUM_IS) {
        if (!e->flag && nullable(s, e->a))
            REPORT(s, e->a->pos, "Cannot access nullable enum value.");
        visit(s, e->a);
        return;
    }
    visit(s, e);
}

/* Whether a pattern only takes constants at `place`. Adds them to *all, each one once. */
static bool takes_constants(Ns *s, const TExpr *e, const Place *place, Tests *all) {
    if (e->k == X_BINOP && (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR)) {
        bool a = takes_constants(s, e->a, place, all), b = takes_constants(s, e->b, place, all);
        return e->op == OP_BOOL_AND ? a || b : a && b;
    }
    /* the last of two Bool cases is written as "not true" */
    const bool negated = e->k == X_UNOP && e->op == OP_NOT;
    const TExpr *test = negated ? e->a : e;
    Place p;
    if (!is_constant_pattern(test) || !find_place(s, test->a, &p) || !is_same_place(&p, place))
        return false;
    TExpr *value = negated ? tx_bool(s->c, !test->b->i, test->pos) : test->b;
    for (int i = 0; i < all->some.n; i++) {
        const TExpr *seen = all->some.v[i];
        if (seen->k != value->k)
            continue;
        if (value->k == X_STRING ? seen->s == value->s
            : value->k == X_FLOAT ? seen->f == value->f
                                  : seen->i == value->i)
            return true;
    }
    VPUSH(CA(s->c), &all->some, value);
    return true;
}

/* A switch that names every value a place may have, and nothing for the rest, does not say what
 * happens to null. A single constant is a mere comparison. */
static void check_switched_places(Ns *s, const TExpr *e, const TExpr *test) {
    if (test->k == X_BINOP && test->op == OP_BOOL_AND) {
        check_switched_places(s, e, test->a);
        check_switched_places(s, e, test->b);
        return;
    }
    while (test->k == X_BINOP && test->op == OP_BOOL_OR)
        test = test->a;
    Place place;
    if (!is_constant_pattern(test) || !nullable(s, test->a) || !find_place(s, test->a, &place))
        return;
    Tests all = {0};
    for (int i = 0; i < e->ncases; i++) {
        const TCase *branch = &e->cases[i];
        if (!takes_constants(s, branch->test ? branch->test : branch->vals[0], &place, &all))
            return;
    }
    if (all.some.n < 2)
        return;
    if (all.some.v[0]->k == X_BOOL)
        REPORT(s, test->a->pos, "Cannot use nullable value as condition in \"if\".");
    else
        REPORT(s, test->a->pos, "Cannot switch on nullable value.");
}

/* What a pattern proves when it matches. Unlike in a condition, every alternative of "a | b" is
 * taken into account: what all of them prove holds. */
static void collect_match_tests(Ns *s, TExpr *e, Tests *t) {
    if (e->k != X_BINOP || e->op != OP_BOOL_OR) {
        collect_tests(s, e, true, false, t);
        return;
    }
    Tests a = {0}, b = {0};
    collect_match_tests(s, e->a, &a);
    collect_match_tests(s, e->b, &b);
    for (int i = 0; i < a.some.n; i++) {
        Place p, q;
        bool both = false;
        if (!find_place(s, a.some.v[i], &p))
            continue;
        for (int k = 0; k < b.some.n; k++)
            both |= find_place(s, b.some.v[k], &q) && is_same_place(&p, &q);
        if (both)
            VPUSH(CA(s->c), &t->some, a.some.v[i]);
    }
}

/* Walks the cases of a switch from the i-th one on. The later cases run only when this one has not
 * matched, so they are walked while what that proves is known. It stays known behind the switch if
 * the body of this case never gets there. */
static void visit_cases(Ns *s, TExpr *e, int i) {
    if (i == e->ncases) {
        if (e->c)
            visit(s, e->c);
        return;
    }
    TCase *branch = &e->cases[i];
    for (int k = 1; k < branch->n; k++) {
        if (branch->vals[k]->k == X_VAR)
            branch->vals[k]->v->ns_level = s->fr->level;
    }
    TExpr *test = branch->test ? branch->test : branch->vals[0];
    if (!i && !e->c)
        check_switched_places(s, e, test);
    visit_pattern(s, test);

    Tests matches = {0};
    collect_match_tests(s, test, &matches);
    keep_unproven(s, &matches.some);
    learn_all(s, &matches.some);
    visit(s, branch->body);
    forget_all(s, &matches.some);

    Tests fails = {0};
    collect_tests(s, test, false, false, &fails);
    keep_unproven(s, &fails.some);
    learn_all(s, &fails.some);
    visit_cases(s, e, i + 1);
    /* dead_end() may have to type an inline body, so it is not asked without need */
    if (fails.some.n && !dead_end(s->c, branch->body))
        forget_all(s, &fails.some);
}

/* a && b, a || b: the right side runs with what the left side has proven by letting it. */
static void visit_logic(Ns *s, TExpr *e) {
    bool is_and = e->op == OP_BOOL_AND;
    Tests t = {0};
    if (is_and)
        visit(s, e->a);
    /* b of "x == null || b" runs when the test fails: what would be null is not */
    collect_tests(s, e->a, true, !is_and, &t);
    const TExprs *proven = is_and ? &t.some : &t.null;
    learn_all(s, proven);
    visit(s, e->b);
    forget_all(s, proven);
}

/* The right side may not run, so nothing it proves stays. Only "a ?? (a = value)" proves a. */
static void visit_coalesce(Ns *s, TExpr *e) {
    TExpr *a = e->a, *b = e->b;
    visit(s, a);
    Places before = copy_known(s);
    visit(s, b);
    Place p, q;
    bool sets_left = b->k == X_BINOP && b->op == OP_ASSIGN && find_place(s, a, &p) &&
                     find_place(s, b->a, &q) && is_same_place(&p, &q) &&
                     has_place(&s->fr->known, &p);
    restore_known(s, &before);
    if (sets_left)
        add_place(s, &s->fr->known, &p);
}

static void visit_binop(Ns *s, TExpr *e) {
    Compiler *c = s->c;
    TExpr *a = e->a, *b = e->b;
    int op = e->op;
    if (op == OP_EQ || op == OP_NEQ) {
        visit_children(s, e);
        return;
    }
    if (op == OP_BOOL_AND || op == OP_BOOL_OR) {
        visit_logic(s, e);
        return;
    }
    if (op == OP_NULL_COAL) {
        visit_coalesce(s, e);
        return;
    }
    if (op == OP_ASSIGN) {
        visit(s, a);
        visit(s, b);
        check_store(s, a, b, e->pos);
        return;
    }
    if ((op & ~OP_ASSIGN_OP) == OP_ADD && (is_string_type(c, a->t) || is_string_type(c, b->t))) {
        visit(s, a);
        visit(s, b);
        if (is_null_type(c, a->t, false) && is_null_type(c, b->t, false))
            REPORT(s, e->pos, "Cannot concatenate two nullable values.");
        return;
    }
    if (nullable(s, a) || nullable(s, b))
        REPORT(s, e->pos, "Cannot perform binary operation on nullable value.");
    visit_children(s, e);
}

static bool is_trace(const TExpr *callee) {
    const Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    return f && f->owner && !strcmp(f->name->s, "trace") && same_type_path(f->owner, "haxe.Log");
}

static void visit_call(Ns *s, TExpr *e) {
    TExpr *callee = e->a;
    if (nullable(s, callee))
        REPORT(s, callee->pos, "Cannot call a nullable value.");
    TExpr *bare = callee;
    while (bare->k == X_PAREN && !bare->flag)
        bare = bare->a;
    const TFunc *inlined = bare->k == X_FIELD ? find_inline_func(e) : NULL;
    TExpr *object = inlined ? inlined_object(e) : NULL;
    if (bare->k == X_FUNC)
        visit_func(s, bare->fn, true);
    else if (object) {
        visit(s, object);
        if (nullable(s, object) && replaces_self(object, inlined)) {
            SelfUse use = {0};
            find_self_uses(inlined->body, &use, 0);
            if (use.name && !use.compared)
                REPORT(s, e->pos, "Cannot access \"%s\" of a nullable value.", use.name->s);
        }
    } else
        visit(s, callee);

    Type *ft = ty_follow(s->c, callee->t);
    if (ft->k == TY_FUN && !is_trace(callee)) {
        visit_args(s, e, ft, callee);
    } else {
        for (int i = 0; i < e->nargs; i++)
            visit(s, e->args[i]);
    }
    forget_fields(s);
}

static void visit_loop(Ns *s, TExpr *e) {
    Places before = copy_known(s);
    if (nullable(s, e->a))
        REPORT(s, e->a->pos, "Cannot use nullable value as a condition in \"while\".");
    visit(s, e->a);
    Tests t = {0};
    collect_tests(s, e->a, true, false, &t);
    if (!e->flag) {
        /* do ... while: the first round runs before the test, so it proves nothing new */
        visit_twice(s, e->b, &t, &before);
        return;
    }
    learn_all(s, &t.some);
    visit_twice(s, e->b, &t, NULL);
    forget_all(s, &t.some);
}

/* The body may stop anywhere. A catch, and what follows, can only rely on what was known before
 * the body and is known after it. */
static void visit_try(Ns *s, TExpr *e) {
    Places before = copy_known(s);
    visit(s, e->a);
    keep_common(&s->fr->known, &before);
    Places after_body = copy_known(s);
    Places joined = copy_known(s);
    for (int i = 0; i < e->ncases; i++) {
        restore_known(s, &after_body);
        e->catches[i].v->ns_level = s->fr->level;
        visit(s, e->catches[i].body);
        keep_common(&joined, &s->fr->known);
    }
    restore_known(s, &joined);
}

/* Reports unsafe uses in e and leaves the state as it is behind e. Operands are judged before they
 * are visited where they are read by the operation itself. */
static void visit(Ns *s, TExpr *e) {
    Compiler *c = s->c;
    switch (e->k) {
    case X_PAREN:
        if (!e->flag)       /* set by @:nullSafety(Off) */
            visit(s, e->a);
        return;
    case X_BLOCK:
        if (e->flag2)       /* a decision the cases describe */
            return;
        break;
    case X_ARRAY:
        if (nullable(s, e->a))
            REPORT(s, e->pos, "Cannot perform array access on nullable value.");
        if (nullable(s, e->b))
            REPORT(s, e->pos, "Cannot use nullable value as an index for array access.");
        break;
    case X_BINOP:
        visit_binop(s, e);
        return;
    case X_FIELD:
        if (!e->a || e->a->k == X_TYPE)
            return;
        visit(s, e->a);
        if (nullable(s, e->a)) {
            Atom *name = e->fld ? e->fld->name : e->s;
            REPORT(s, e->pos, "Cannot access \"%s\" of a nullable value.", name ? name->s : "");
        }
        return;
    case X_ARRAYDECL: {
        Type *t = ty_under(c, e->t);
        if (t->k != TY_INST || t->i.d != c->d_array)
            break;
        Type *item = t->i.p[0];
        for (int i = 0; i < e->nargs; i++) {
            TExpr *value = e->args[i];
            if (!accepts_value(s, value, item, value->pos))
                REPORT(s, value->pos, "Cannot use nullable value of %s as an item in Array<%s>",
                       ty_str(c, value->t), ty_str(c, item));
        }
        break;
    }
    case X_CALL:
        visit_call(s, e);
        return;
    case X_NEW: {
        Type *ft = e->fld ? ty_follow(c, field_type_in(c, e->fld, e->t)) : NULL;
        if (ft && ft->k == TY_FUN) {
            visit_args(s, e, ft, NULL);
        } else {
            for (int i = 0; i < e->nargs; i++)
                visit(s, e->args[i]);
        }
        return;
    }
    case X_UNOP:
        if (nullable(s, e->a))
            REPORT(s, e->pos, "Cannot perform unary operation on nullable value.");
        break;
    case X_FUNC:
        visit_func(s, e->fn, false);
        return;
    case X_VAR:
        e->v->ns_level = s->fr->level;
        if (e->a) {
            TExpr *local = tx_local(c, e->v, e->v->pos);
            visit(s, e->a);
            check_store(s, local, e->a, e->pos);
        }
        return;
    case X_IF: {
        if (nullable(s, e->a))
            REPORT(s, e->a->pos, "Cannot use nullable value as condition in \"if\".");
        visit(s, e->a);
        Branch b = {.look = true};
        take_fork(s, e->a, e->b, e->c, &b);
        return;
    }
    case X_WHILE:
        visit_loop(s, e);
        return;
    case X_SWITCH:
        if (e->flag2) /* only constants to compare with */
            break;
        visit_cases(s, e, 0);
        return;
    case X_TRY:
        visit_try(s, e);
        return;
    case X_RETURN:
        if (!e->a)
            return;
        visit(s, e->a);
        if (s->gives_null && nullable(s, e->a))
            *s->gives_null = true;
        if (s->ret && !accepts_value(s, e->a, s->ret->t, e->pos))
            REPORT(s, e->pos, "Cannot return nullable value of %s as %s", ty_str(c, e->a->t),
                   ty_str(c, s->ret->t));
        return;
    case X_THROW:
        if (nullable(s, e->a))
            REPORT(s, e->pos, "Cannot throw nullable value.");
        break;
    case X_CAST:
        visit(s, e->a);
        if (e->t->k != TY_MONO && !accepts_value(s, e->a, e->t, e->pos))
            REPORT(s, e->pos, "Cannot cast nullable value to not nullable type.");
        return;
    default:
        break;
    }
    visit_children(s, e);
}

/* Walks the code of one field from an empty state. ret, if given, replaces the declared result:
 * a getter has to fit the type of its property. */
static void check_field_code(Compiler *c, Mode mode, TExpr *e, Type *ret) {
    Frame outermost = {0};
    Ns s = {.c = c, .mode = mode, .fr = &outermost};
    if (ret && e->k == X_FUNC) {
        TFunc *fn = ANEW(CA(c), TFunc);
        *fn = *e->fn;
        fn->ret = ret;
        visit_func(&s, fn, false);
    } else {
        visit(&s, e);
    }
}

/* ---- fields a constructor has to fill ---- */

/* Follows a constructor from top to bottom. A branch works on a copy; a field counts as filled
 * behind an if only when both branches have filled it. */
typedef struct Fill {
    Compiler *c;
    Field **left;         /* fields without a value so far, owned by this copy */
    int n;
    VEC(Var *) self;      /* variables that hold this */
    const TExpr *call;    /* the inlined call whose body is being followed, the outermost one */
    int depth;            /* of such calls inside each other */
} Fill;

/* Whether a field has storage of its own; a property may only have accessors. */
static bool has_storage(Field *f) {
    if (f->kind != F_VAR || f->flags & FF_EXTERN)
        return false;
    if (f->read == ACC_NORMAL || f->read == ACC_INLINE || f->read == ACC_NO)
        return true;
    if (f->write == ACC_NORMAL || f->write == ACC_NO)
        return true;
    return (f->flags & FF_ISVAR) != 0;
}

static bool is_unfilled(Fill *w, Field *f) {
    for (int i = 0; i < w->n; i++) {
        if (w->left[i] == f)
            return true;
    }
    return false;
}

static bool is_this_field(TExpr *e) {
    return e->k == X_FIELD && e->a && e->a->k == X_THIS && e->flag == FA_INST && e->fld;
}

/* What an inlined body does counts as done where the call stands. */
static Pos early_pos(const Fill *w, const TExpr *e) {
    return w->call ? w->call->pos : e->pos;
}

/* The function that takes the place of a call of a method of this, or NULL. */
static TFunc *inlined_method(const Fill *w, const TExpr *e) {
    return e->k == X_CALL && is_this_field(e->a) && w->depth < 20 ? inlined_function(e->a) : NULL;
}

static void check_early_use(Fill *w, TExpr *e, bool strict);

/* Goes into an inlined call: its arguments first, where a bare `this` only gives the object another
 * name. Returns the call to go back to with leave_inlined(). */
static const TExpr *enter_inlined(Fill *w, const TExpr *e, const TFunc *fn, bool strict) {
    for (int i = 0; i < e->nargs; i++) {
        if (e->args[i] && e->args[i]->k == X_THIS && i < fn->nargs)
            VPUSH(CA(w->c), &w->self, fn->args[i].v);
        else
            check_early_use(w, e->args[i], strict);
    }
    const TExpr *outer = w->call;
    if (!outer)
        w->call = e;
    w->depth++;
    return outer;
}

static void leave_inlined(Fill *w, const TExpr *outer) {
    w->call = outer;
    w->depth--;
}

/* Reports what uses the object while fields are still missing. `strict` is false below
 * @:nullSafety(Off), where a bare `this` is let through. */
static void check_early_use(Fill *w, TExpr *e, bool strict) {
    if (!w->n || !e)
        return;
    Compiler *c = w->c;
    const TFunc *fn = inlined_method(w, e);
    if (fn) {
        const TExpr *outer = enter_inlined(w, e, fn, strict);
        check_early_use(w, fn->body, strict);
        leave_inlined(w, outer);
        return;
    }
    if (e->k == X_CALL && is_this_field(e->a)) {
        report(c, early_pos(w, e),
               "Null safety: Cannot call method %s until all instance fields are initialized.",
               e->a->fld->name->s);
        for (int i = 0; i < e->nargs; i++)
            check_early_use(w, e->args[i], strict);
        return;
    }
    if (is_this_field(e)) {
        if (e->fld->kind == F_METHOD)
            report(c, early_pos(w, e),
                   "Null safety: Cannot use method %s until all instance fields are initialized.",
                   e->fld->name->s);
        if (is_unfilled(w, e->fld))
            report(c, early_pos(w, e), "Null safety: Cannot use field %s until initialization.",
                   e->fld->name->s);
        return;
    }
    bool is_self = e->k == X_THIS;
    for (int i = 0; e->k == X_LOCAL && i < w->self.n; i++)
        is_self |= w->self.v[i] == e->v;
    if (is_self && strict)
        report(c, early_pos(w, e),
               "Null safety: Cannot use \"this\" until all instance fields are initialized.");

    if (e->k == X_PAREN && e->flag) {
        /* what is switched off is looked at from its parts on */
        e = e->a;
        strict = false;
        if (e->k == X_CALL && is_this_field(e->a)) {
            for (int i = 0; i < e->nargs; i++)
                check_early_use(w, e->args[i], strict);
            return;
        }
    }
    if (e->k == X_FUNC)
        check_early_use(w, e->fn->body, strict);
    for (int i = 0, n = child_count(e); i < n; i++)
        check_early_use(w, iter_children(e, i), strict);
}

static Fill copy_fill(const Fill *w) {
    Fill copy = *w;
    copy.left = arena_alloc(CA(w->c), sizeof *copy.left * (size_t)(w->n + 1));
    for (int i = 0; i < w->n; i++)
        copy.left[i] = w->left[i];
    return copy;
}

static void follow_constructor(Fill *w, TExpr *e) {
    if (!e)
        return;
    const TFunc *fn = inlined_method(w, e);
    if (fn) {
        const TExpr *outer = enter_inlined(w, e, fn, true);
        follow_constructor(w, fn->body);
        leave_inlined(w, outer);
    } else if (e->k == X_BINOP && e->op == OP_ASSIGN && is_this_field(e->a)) {
        int n = 0;
        for (int i = 0; i < w->n; i++) {
            if (w->left[i] != e->a->fld)
                w->left[n++] = w->left[i];
        }
        w->n = n;
        follow_constructor(w, e->b);
    } else if (e->k == X_WHILE && !e->flag) {
        check_early_use(w, e->a, true);
        follow_constructor(w, e->b);        /* do ... while: the body surely runs */
    } else if (e->k == X_BLOCK) {
        for (int i = 0; i < e->nargs; i++)
            follow_constructor(w, e->args[i]);
    } else if (e->k == X_IF && e->c) {
        Fill yes = copy_fill(w), no = copy_fill(w);
        follow_constructor(&yes, e->b);
        follow_constructor(&no, e->c);
        int n = 0;
        for (int i = 0; i < w->n; i++) {
            if (is_unfilled(&yes, w->left[i]) || is_unfilled(&no, w->left[i]))
                w->left[n++] = w->left[i];
        }
        w->n = n;
        w->self = no.self;
    } else if (e->k == X_VAR && e->a && e->a->k == X_THIS) {
        VPUSH(CA(w->c), &w->self, e->v);
    } else {
        check_early_use(w, e, true);
    }
}

/* Every field with storage and a type without null needs a value: a static one where it is
 * declared, a member there or in the constructor. */
static void check_storage(Compiler *c, Decl *d) {
    Fill w = {.c = c};
    Frame fr = {0};
    Ns s = {.c = c, .mode = LOOSE, .fr = &fr};
    w.left = arena_alloc(CA(c), sizeof *w.left * (size_t)(d->fields.n + 1));
    for (int is_static = 0; is_static < 2; is_static++) {
        int n = is_static ? d->statics.n : d->fields.n;
        for (int i = 0; i < n; i++) {
            Field *f = is_static ? d->statics.v[i] : d->fields.v[i];
            check_meta(c, f->meta);
            if (!has_storage(f) || is_null_type(c, field_type(c, f), false) ||
                is_switched_off(f->meta))
                continue;
            TExpr *value = f->expr ? f->expr : f->constant;
            if (value) {
                if (!accepts_value(&s, value, f->type, value->pos))
                    report(c, f->pos,
                           "Null safety: Cannot set nullable initial value for not-nullable field "
                           "\"%s\".",
                           f->name->s);
            } else if (is_static) {
                report(c, f->pos,
                       "Null safety: Field \"%s\" is not nullable thus should have an initial value.",
                       f->name->s);
            } else {
                w.left[w.n++] = f;
            }
        }
    }
    if (d->ctor && d->ctor->expr && d->ctor->expr->k == X_FUNC)
        follow_constructor(&w, d->ctor->expr->fn->body);
    for (int i = 0; i < w.n; i++)
        report(c, w.left[i]->pos,
               "Null safety: Field \"%s\" is not nullable thus should have an initial value or "
               "should be initialized in constructor.",
               w.left[i]->name->s);
}

/* ---- declarations ---- */

/* A get_ or set_ method again, with the type of its property as the declared result. */
static void check_accessor(Compiler *c, Decl *d, Field *f, const char *prefix, Mode mode) {
    Atom *name = ATOM(c, hx_sprintf(c->k, "%s%s", prefix, f->name->s));
    bool is_static = f->flags & FF_STATIC;
    int n = is_static ? d->statics.n : d->fields.n;
    for (int i = 0; i < n; i++) {
        Field *accessor = is_static ? d->statics.v[i] : d->fields.v[i];
        if (accessor->name != name || !accessor->expr || accessor->expr->k != X_FUNC)
            continue;
        bool off = false;
        Mode own = mode_from_meta(OFF, accessor->meta, &off);
        if (!off && (mode != OFF || own != OFF))
            check_field_code(c, mode, accessor->expr, f->type);
    }
}

static void check_field(Compiler *c, Decl *d, Field *f, Mode class_mode, bool off) {
    check_meta(c, f->meta);
    Mode mode = mode_from_meta(class_mode, f->meta, &off);
    if (off || mode == OFF)
        return;
    if (f->expr)
        check_field_code(c, mode, f->expr, NULL);
    if (f->kind != F_VAR || is_null_type(c, field_type(c, f), false))
        return;
    Mode accessor_mode = class_mode == OFF ? mode : class_mode;
    if (f->read == ACC_CALL)
        check_accessor(c, d, f, "get_", accessor_mode);
    if (f->write == ACC_CALL)
        check_accessor(c, d, f, "set_", accessor_mode);
}

/* Checks every declaration of the program in order, then hands the collected problems to the macros
 * that listen for them. */
void check_null_safety(Compiler *c) {
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        if (d->k != D_CLASS && d->k != D_ABSTRACT && d->k != D_INTERFACE)
            continue;
        if (d->phase < PH_TYPED || d->flags & DF_STD)
            continue;
        check_meta(c, d->meta);
        bool off = false;
        Mode mode = mode_from_meta(OFF, d->meta, &off);
        if (off)
            mode = OFF;
        if (mode != OFF && d->k == D_CLASS && !(d->flags & DF_EXTERN))
            check_storage(c, d);
        if (mode != OFF && d->init && d->init->expr)
            check_field_code(c, mode, d->init->expr, NULL);

        if (d->ctor)
            check_field(c, d, d->ctor, mode, off);
        for (int k = 0; k < d->fields.n; k++)
            check_field(c, d, d->fields.v[k], mode, off);
        for (int k = 0; k < d->statics.n; k++)
            check_field(c, d, d->statics.v[k], mode, off);
    }
    macro_hook(c, MACRO_NULL_SAFETY, NULL);
}
