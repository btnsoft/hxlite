/* Specialization of @:generic classes and functions. Bodies are typed once with their parameters;
 * every concrete use receives a copy of the typed tree with the parameters replaced.
 *
 * The declaration that is written is the template. It does not run itself, only its instances do,
 * unless some use leaves a parameter open: then it also runs as it is (DF_AS_IS, FF_AS_IS). The
 * name of an instance is made from its arguments and identifies it.
 *
 * Extern inline functions that create a Map by a type of their caller are copied for each call. */
#include "typer.h"

#include <string.h>

/* ---- copying a typed tree ---- */

/* A variable of the template and the one that stands for it in the copy. */
typedef struct VarPair {
    Var *from, *to;
} VarPair;

/* One copy in the making: args[i] takes the place of the parameter ps->v[i]. */
typedef struct Subst {
    Compiler *c;
    const TParams *ps;
    Type **args;
    VEC(VarPair) vars; /* met so far */
} Subst;

enum { MAX_NESTED_INSTANCES = 60 };

static Type *subst_type(Subst *s, Type *t) {
    return t ? ty_apply(s->c, s->ps, s->args, t) : NULL;
}

/* The copy of a variable, made where the variable is met first. */
static Var *subst_var(Subst *s, Var *v) {
    if (!v)
        return NULL;
    for (int i = s->vars.n - 1; i >= 0; i--) {
        if (s->vars.v[i].from == v)
            return s->vars.v[i].to;
    }
    Var *copy = ANEW(CA(s->c), Var);
    *copy = *v;
    copy->type = subst_type(s, v->type);
    copy->id = s->c->next_var++;
    VPUSH(CA(s->c), &s->vars, ((VarPair){v, copy}));
    return copy;
}

/* The declaration that a parameter stands for where it is used as a value, as in `x is T` and
 * `cast(x, T)`. */
static Decl *subst_decl(Subst *s, Decl *d) {
    if (!d || d->k != D_PARAM)
        return d;
    for (int i = 0; i < s->ps->n; i++) {
        if (s->ps->v[i].d != d)
            continue;
        Type *t = ty_follow(s->c, s->args[i]);
        if (t->k == TY_INST)
            return t->i.d;
        if (t->k == TY_DYN || t->k == TY_FUN || t->k == TY_ANON)
            return s->c->d_dynamic;
        return d;
    }
    return d;
}

static TExpr *subst_expr(Subst *s, TExpr *e);

static TExpr **subst_exprs(Subst *s, TExpr **v, int n) {
    if (!v)
        return NULL;
    TExpr **copies = arena_alloc(CA(s->c), sizeof *copies * (size_t)(n + 1));
    for (int i = 0; i < n; i++)
        copies[i] = subst_expr(s, v[i]);
    return copies;
}

/* `new T(...)`: the constructor is only known now that T is. `e` is the copy, its
 * type already replaced. */
static TExpr *bind_constructor(Compiler *c, TExpr *e) {
    Type *t = ty_follow(c, e->t);
    if (t->k == TY_INST && t->i.d->k == D_PARAM)
        return e;
    if (t->k != TY_INST)
        FAIL(c, "CONSTRUCTOR", e->pos, "Cannot construct %s", ty_str(c, t));
    Decl *d = t->i.d;
    ensure(c, d, d->flags & DF_CORE ? PH_HEADER : PH_FIELDS);
    Type *owner = t;
    Field *ctor = NULL;
    if (d->k == D_CLASS)
        ctor = find_ctor(c, t, &owner);
    else if (d->k == D_ABSTRACT)
        ctor = d->ctor;
    if (!ctor) {
        check_bounds(c); /* a broken constraint is the better explanation */
        FAIL(c, "CONSTRUCTOR", e->pos, "Cannot construct %s", ty_str(c, t));
    }
    type_field_body(c, ctor);
    if (d->k == D_ABSTRACT)
        return tx_call(c, tx_static(c, ctor, e->pos), e->args, e->nargs, t, e->pos);
    e->owner = d;
    e->fld = ctor;
    return e;
}

static TFunc *subst_func(Subst *s, const TFunc *fn) {
    Compiler *c = s->c;
    TFunc *copy = ANEW(CA(c), TFunc);
    *copy = *fn;
    copy->args = arena_alloc(CA(c), sizeof *copy->args * (size_t)(fn->nargs + 1));
    for (int i = 0; i < fn->nargs; i++) {
        copy->args[i].v = subst_var(s, fn->args[i].v);
        copy->args[i].def = subst_expr(s, fn->args[i].def);
        copy->args[i].opt = fn->args[i].opt;
    }
    copy->ret = subst_type(s, fn->ret);
    copy->body = subst_expr(s, fn->body);
    memset(&copy->caps, 0, sizeof copy->caps);
    for (int i = 0; i < fn->caps.n; i++)
        VPUSH(CA(c), &copy->caps, subst_var(s, fn->caps.v[i]));
    return copy;
}

static TCase *subst_cases(Subst *s, const TCase *cases, int n) {
    TCase *copies = arena_alloc(CA(s->c), sizeof *copies * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        copies[i].vals = subst_exprs(s, cases[i].vals, cases[i].n);
        copies[i].n = cases[i].n;
        copies[i].body = subst_expr(s, cases[i].body);
        copies[i].test = subst_expr(s, cases[i].test);
    }
    return copies;
}

static TCatch *subst_catches(Subst *s, const TCatch *catches, int n) {
    TCatch *copies = arena_alloc(CA(s->c), sizeof *copies * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        copies[i].v = subst_var(s, catches[i].v);
        copies[i].t = ty_follow(s->c, subst_type(s, catches[i].t));
        copies[i].body = subst_expr(s, catches[i].body);
    }
    return copies;
}

/* A deep copy of a typed tree. */
static TExpr *subst_expr(Subst *s, TExpr *e) {
    if (!e)
        return NULL;
    Compiler *c = s->c;
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    copy->t = subst_type(s, e->t);
    copy->a = subst_expr(s, e->a);
    copy->b = subst_expr(s, e->b);
    copy->c = subst_expr(s, e->c);
    copy->args = subst_exprs(s, e->args, e->nargs);
    switch (e->k) {
    case X_LOCAL:
    case X_VAR:
        copy->v = subst_var(s, e->v);
        break;
    case X_TYPE:
    case X_ISTYPE:
    case X_CAST: {
        Decl *d = subst_decl(s, e->d);
        if (d && d != e->d && d->flags & DF_CONST_PARAM)
            return type_expr(c, d->scope, WVAL); /* the constant itself */
        copy->d = d;
        break;
    }
    case X_NEW:
        if (!e->fld)
            return bind_constructor(c, copy);
        break;
    case X_FUNC:
        copy->fn = subst_func(s, e->fn);
        break;
    case X_SWITCH:
        copy->cases = subst_cases(s, e->cases, e->ncases);
        break;
    case X_TRY:
        copy->catches = subst_catches(s, e->catches, e->ncases);
        break;
    default:
        break;
    }
    return copy;
}

/* ---- names ---- */

/* Appends text with everything but letters, digits and _ written as _code_. */
static void put_safe_text(Buf *b, const char *s) {
    for (; *s; s++) {
        char ch = *s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '_')
            buf_putc(b, ch);
        else
            buf_printf(b, "_%d_", (unsigned char)ch);
    }
}

/* A constant as type argument. The declaration made for it keeps the expression in its scope. */
static void put_constant_name(Buf *b, const Decl *d) {
    const Expr *e = d->scope;
    if (e->k == E_STRING) {
        put_safe_text(b, "\"");
        put_safe_text(b, e->name->s);
        put_safe_text(b, "\"");
    } else if (e->name)
        put_safe_text(b, e->name->s);
    else
        buf_printf(b, "%d", d->pos.lo);
}

/* Appends the name of a type argument. Returns false while it depends on an unknown type or, unless
 * `params` allows them, on a type parameter. */
static bool put_type_name(Compiler *c, Buf *b, Type *t, int depth, bool params) {
    t = ty_resolve(t);
    if (depth > 20)
        return false;
    switch (t->k) {
    case TY_INST: {
        Decl *d = t->i.d;
        if (d->flags & DF_CONST_PARAM) {
            put_constant_name(b, d);
            return true;
        }
        if (d->k == D_PARAM) {
            if (params) {
                put_safe_text(b, d->owner_name ? d->owner_name : "");
                buf_printf(b, "_%s", d->name->s);
            }
            return params;
        }
        for (const char *q = d->path->s; *q; q++)
            buf_putc(b, *q == '.' ? '_' : *q);
        for (int i = 0; i < d->params.n; i++) {
            buf_putc(b, '_');
            if (!put_type_name(c, b, t->i.p[i], depth + 1, params))
                return false;
        }
        return true;
    }
    case TY_FUN:
        buf_puts(b, "func");
        for (int i = 0; i < t->fn.n; i++) {
            buf_putc(b, '_');
            if (!put_type_name(c, b, t->fn.a[i].t, depth + 1, params))
                return false;
        }
        buf_putc(b, '_');
        return put_type_name(c, b, t->fn.ret, depth + 1, params);
    case TY_ANON:
        buf_puts(b, "anon");
        if (t->an->of) {
            buf_printf(b, "_%s", t->an->of->name->s);
            return true;
        }
        for (int i = 0; i < t->an->f.n; i++) {
            Field *f = t->an->f.v[i];
            buf_printf(b, "_%s_", f->name->s);
            if (!put_type_name(c, b, field_type(c, f), depth + 1, params))
                return false;
        }
        return true;
    case TY_DYN:
        buf_puts(b, "Dynamic");
        return true;
    default:
        return false;
    }
}

/* The name of an instance: that of the template and of each argument. It also identifies the
 * instance: equal names mean the same copy. Returns false and leaves *out alone when an argument
 * has no name. */
static bool instance_name(Compiler *c, const char *base, const TParams *ps, Type **args,
                          bool params, Atom **out) {
    Buf b;
    buf_init(&b, c->k->arena.mem);
    buf_puts(&b, base);
    bool ok = true;
    for (int i = 0; i < ps->n && ok; i++) {
        buf_putc(&b, '_');
        ok = put_type_name(c, &b, args[i], 0, params);
    }
    if (ok)
        *out = ATOM(c, buf_cstr(&b));
    buf_free(&b);
    return ok;
}

/* ---- arguments ---- */

/* A static field cannot be copied. Macros of another module are no fields of the program. */
static void check_no_statics(Compiler *c, const Decl *d, Pos p) {
    for (int i = 0; i < d->statics.n; i++) {
        const Field *f = d->statics.v[i];
        if (f->ast && f->ast->flags & AC_MACRO && !c->is_macro && p.f != f->pos.f)
            continue;
        FAIL(c, "GENERIC", f->pos, "A generic class can't have static fields");
    }
}

/* A parameter nothing was inferred for falls back to its constraint. */
static void settle_args(Compiler *c, const TParams *ps, Type **args, Pos p) {
    for (int i = 0; i < ps->n; i++) {
        const Decl *param = ps->v[i].d;
        Type *arg = ty_resolve(args[i]);
        if (arg->k != TY_MONO)
            continue;
        if (!param->cons.n)
            FAIL(c, "GENERIC", p, "Could not determine type for parameter %s", param->name->s);
        ty_bind(c, arg, ty_apply(c, ps, args, param->cons.v[0]));
    }
}

/* Unknowns under nominal type arguments also prevent specialization.
 * Function and structural arguments permit incomplete members. */
static bool has_unknown_argument(Type *t, int depth) {
    t = ty_resolve(t);
    if (t->k == TY_MONO)
        return true;
    if (t->k == TY_INST && depth < 20) {
        for (int i = 0; i < t->i.d->params.n; i++) {
            if (has_unknown_argument(t->i.p[i], depth + 1))
                return true;
        }
    }
    return false;
}

/* `new C(...)` of a @:generic class whose arguments leave a parameter open: the expected type has
 * to tell. e->flag2 notes that, see specialize_new(). */
void generic_constructor(Compiler *c, TExpr *e, Type *expected) {
    Type *t = e->t;
    Decl *d = t->i.d;
    for (int i = 0; i < d->params.n; i++) {
        const Decl *param = d->params.v[i].d;
        if (!has_unknown_argument(t->i.p[i], 0) || param->cons.n)
            continue;
        /* Only consult the expected type after inferring from the arguments.
         * A generic parameter in that context may itself still be open. */
        Type *wanted = expected ? ty_follow(c, expected) : NULL;
        if (!wanted || wanted->k != TY_INST || wanted->i.d != d)
            FAIL(c, "GENERIC", e->pos, "Could not determine type for parameter %s", param->name->s);
        unify_or_fail(c, t, wanted, e->pos);
        e->t = wanted;
        e->flag2 = 1;
        return;
    }
}

/* Whether t stands for a copy of a @:generic class made for its arguments: not when one of them is
 * a type parameter itself. */
bool makes_generic_copy(Compiler *c, Type *t) {
    const Decl *d = t->i.d;
    Atom *name = NULL;
    return (d->flags & DF_GENERIC || meta_has(d->meta, ":generic")) && d->params.n &&
           instance_name(c, d->name->s, &d->params, t->i.p, false, &name) && name;
}

/* Once specialized, two classes with different generated names no longer
 * have interchangeable parameters, even for Dynamic or an open template. */
void check_specialization(Compiler *c, Type *source, Type *target, Pos p) {
    Type *a = ty_resolve(source);
    if (a->k != TY_INST || !(a->i.d->flags & DF_GENERIC) || !a->i.d->params.n)
        return;
    Type *b = ty_follow(c, target);
    Decl *d = a->i.d;
    if (a == b || b->k != TY_INST || b->i.d != d)
        return;
    Atom *left = NULL, *right = NULL;
    if (!a->i.open_generic)
        instance_name(c, d->name->s, &d->params, a->i.p, false, &left);
    if (!b->i.open_generic)
        instance_name(c, d->name->s, &d->params, b->i.p, false, &right);
    if (left != right)
        FAIL(c, "TYPE_MISMATCH", p, "%s should be %s", left ? left->s : ty_str(c, a),
             right ? right->s : ty_str(c, b));
}

/* ---- instances ---- */

static void use_super_as_is(Compiler *c, Decl *d);

static void enter_instance(Compiler *c, Pos p, const Atom *name) {
    if (++c->generic_depth > MAX_NESTED_INSTANCES)
        FAIL(c, "GENERIC", p, "Too many nested specializations of %s", name->s);
}

/* A field for an instance, with its type but still the body of the template. */
static Field *new_instance(Subst *s, const Field *f, Decl *owner) {
    Field *g = ANEW(CA(s->c), Field);
    *g = *f;
    g->owner = owner;
    g->type = subst_type(s, f->type);
    g->slot = g->fnid = -1;
    g->walked = false;
    memset(&g->overloads, 0, sizeof g->overloads);
    return g;
}

/* A member of a class for the instance `owner` of the class. */
static Field *copy_field(Subst *s, Field *f, Decl *owner) {
    Compiler *c = s->c;
    field_type(c, f);
    type_field_body(c, f);
    Field *g = new_instance(s, f, owner);
    g->expr = subst_expr(s, f->expr);
    for (int i = 0; i < f->overloads.n; i++) {
        Field *overload = copy_field(s, f->overloads.v[i], owner);
        VPUSH(CA(c), &g->overloads, overload);
    }
    return g;
}

static void add_member(Compiler *c, Decl *d, Field *f) {
    if (f->flags & FF_STATIC)
        VPUSH(CA(c), &d->statics, f);
    else
        VPUSH(CA(c), &d->fields, f);
}

static Atom *instance_path(Compiler *c, const Decl *d, Atom *name) {
    if (d->flags & DF_PRIVATE) {
        /* keep the hidden module segment of the original */
        size_t n = strlen(d->path->s) - strlen(d->name->s);
        return ATOM(c, hx_sprintf(c->k, "%.*s%s", (int)n, d->path->s, name->s));
    }
    return *d->pack->s ? atom_join(c, d->pack, ".", name) : name;
}

/* The instance of d that has this path, NULL when it has to be made. */
static Decl *find_instance(Compiler *c, const Decl *d, const Atom *path, Pos p) {
    for (int i = 0; i < c->decls.n; i++) {
        Decl *q = c->decls.v[i];
        if (q->path != path || q->k == D_PARAM)
            continue;
        if (q->generic_of == d)
            return q;
        FAIL(c, "GENERIC", p,
             "Cannot specialize @:generic because the generated type name is already used: %s",
             path->s);
    }
    return NULL;
}

/* The class for an instance, still without parents and members. */
static Decl *new_instance_class(Compiler *c, Decl *d, Atom *name, Atom *path) {
    Decl *g = ANEW(CA(c), Decl);
    *g = *d;
    g->generic_of = d;
    g->flags &= ~(DF_GENERIC | DF_FLAT_CHECKED);
    g->name = name;
    g->path = path;
    g->rt = NULL;
    g->phase = PH_TYPED;
    memset(&g->params, 0, sizeof g->params);
    memset(&g->impl, 0, sizeof g->impl);
    memset(&g->fields, 0, sizeof g->fields);
    memset(&g->subs, 0, sizeof g->subs);
    g->self = ty_inst(c, g, NULL);
    return g;
}

/* The class that runs for the type t: an instance for its arguments, found or made, or the
 * declaration itself when it is not @:generic or an argument has no name yet. */
Decl *generic_class(Compiler *c, Type *t, Pos p) {
    Decl *d = t->i.d;
    if (!(d->flags & DF_GENERIC) || d->generic_of || !d->params.n)
        return d;
    settle_args(c, &d->params, t->i.p, p);
    Atom *name;
    if (!instance_name(c, d->name->s, &d->params, t->i.p, false, &name))
        return d;
    Atom *path = instance_path(c, d, name);
    Decl *g = find_instance(c, d, path, p);
    if (g)
        return g;

    ensure(c, d, PH_FIELDS);
    if (meta_has(d->meta, ":generic"))
        check_no_statics(c, d, p);
    enter_instance(c, p, d->name);
    ensure(c, d, PH_CHECKED);
    g = new_instance_class(c, d, name, path);
    /* known before its members are copied: they may use the same instance */
    VPUSH(CA(c), &c->decls, g);
    Subst s = {.c = c, .ps = &d->params, .args = t->i.p};
    g->super = subst_type(&s, d->super);
    for (int i = 0; i < d->impl.n; i++)
        VPUSH(CA(c), &g->impl, subst_type(&s, d->impl.v[i]));

    Scope *scope = c->sc;
    c->sc = d->scope;
    for (int i = 0; i < d->fields.n; i++) {
        Field *f = copy_field(&s, d->fields.v[i], g);
        VPUSH(CA(c), &g->fields, f);
    }
    if (d->ctor)
        g->ctor = copy_field(&s, d->ctor, g);
    if (g->super)
        use_super_as_is(c, g);
    for (int i = 0; i < g->fields.n; i++)
        generic_walk_field(c, g->fields.v[i]);
    if (g->ctor)
        generic_walk_field(c, g->ctor);
    c->sc = scope;
    c->generic_depth--;
    return g;
}

/* @:genericClassPerMethod: every instance of a static method is the only member of a class
 * of its own. */
static Decl *class_for_method(Compiler *c, const Decl *d, const Atom *method) {
    Atom *name = ATOM(c, hx_sprintf(c->k, "%s_%s", d->name->s, method->s));
    Atom *path = *d->pack->s ? atom_join(c, d->pack, ".", name) : name;
    for (int i = 0; i < c->decls.n; i++) {
        if (c->decls.v[i]->path == path && c->decls.v[i]->k == D_CLASS)
            return c->decls.v[i];
    }
    Decl *holder = ANEW(CA(c), Decl);
    *holder = *d;
    holder->name = name;
    holder->path = path;
    holder->rt = NULL;
    holder->meta = NULL;
    holder->super = NULL;
    holder->ctor = holder->init = NULL;
    holder->phase = PH_TYPED;
    memset(&holder->impl, 0, sizeof holder->impl);
    memset(&holder->fields, 0, sizeof holder->fields);
    memset(&holder->statics, 0, sizeof holder->statics);
    memset(&holder->subs, 0, sizeof holder->subs);
    holder->self = ty_inst(c, holder, NULL);
    VPUSH(CA(c), &c->decls, holder);
    return holder;
}

/* The instance of a @:generic method for these arguments, found or made, or f itself when an
 * argument has no name yet. `host` is the type of the receiver seen as the class of f, or NULL. */
static Field *generic_field(Compiler *c, Field *f, Type **args, Type *host, Pos p) {
    Decl *d = f->owner;
    settle_args(c, &f->params, args, p);
    if (host && host->i.d->params.n) { /* a constraint may name the parameters of the class */
        Type **applied = arena_alloc(CA(c), sizeof *applied * (size_t)(f->params.n + 1));
        for (int i = 0; i < f->params.n; i++)
            applied[i] = ty_apply(c, &host->i.d->params, host->i.p, args[i]);
        args = applied;
    }
    Atom *name;
    if (!instance_name(c, f->name->s, &f->params, args, true, &name))
        return f;
    bool is_static = f->flags & FF_STATIC;
    if (is_static && meta_has(d->meta, ":genericClassPerMethod")) {
        d = class_for_method(c, d, name);
        name = f->name;
    }
    Field *known = is_static ? decl_static(c, d, name) : decl_member(c, d, name);
    if (known) {
        type_field_body(c, known);
        return known;
    }

    ensure(c, d, PH_FIELDS);
    if (d->flags & DF_GENERIC)
        check_no_statics(c, d, p);
    enter_instance(c, p, f->name);
    Subst s = {.c = c, .ps = &f->params, .args = args};
    Scope *scope = c->sc;
    c->sc = f->scope;
    field_type(c, f);
    type_field_body(c, f);
    Field *g = new_instance(&s, f, d);
    g->name = name;
    g->flags &= ~(FF_GENERIC | FF_OVERLOAD);
    memset(&g->params, 0, sizeof g->params);
    /* known before its body is copied: a recursive method uses the same instance */
    add_member(c, d, g);
    g->expr = subst_expr(&s, f->expr);
    if (g->expr && g->expr->k == X_FUNC)
        g->expr->fn->name = name;
    generic_walk_field(c, g);
    c->sc = scope;
    c->generic_depth--;
    return g;
}

/* ---- extern inline functions ---- */

/* Whether a type depends on a type parameter. */
static bool has_param(Type *t, int depth) {
    t = ty_resolve(t);
    if (depth > 20 || t->k != TY_INST)
        return false;
    if (t->i.d->k == D_PARAM)
        return true;
    for (int i = 0; i < t->i.d->params.n; i++) {
        if (has_param(t->i.p[i], depth + 1))
            return true;
    }
    return false;
}

static bool is_extern_inline(const Field *f) {
    return f && f->kind == F_METHOD && f->meth == M_INLINE && f->flags & FF_EXTERN && f->owner &&
           !(f->owner->flags & DF_STD) && !f->overloads.n &&
           !(f->flags & (FF_OVERLOAD | FF_GENERIC | FF_AS_IS));
}

/* `new Map<K, V>()` and the like: the class behind a @:multiType abstract is chosen by a type that
 * only the caller of this code knows. */
static bool is_open_choice(const TExpr *e) {
    return e->k == X_NEW && e->owner && e->owner->flags & DF_MULTITYPE && has_param(e->t, 0);
}

/* Whether code has an open choice, by itself or through the functions of this kind
 * that it calls. */
static bool has_open_choice(Compiler *c, TExpr *e, int depth) {
    if (!e || depth > 10)
        return false;
    if (is_open_choice(e))
        return true;
    if (e->k == X_CALL && e->a && e->a->k == X_FIELD && is_extern_inline(e->a->fld)) {
        type_field_body(c, e->a->fld);
        if (has_open_choice(c, e->a->fld->expr, depth + 1))
            return true;
    }
    if (e->k == X_FUNC)
        return has_open_choice(c, e->fn->body, depth);
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (has_open_choice(c, iter_children(e, i), depth))
            return true;
    }
    return false;
}

/* Decides an unknown argument. Dynamic is a type like any other here, which unifying
 * would leave open. */
static void learn_arg(Compiler *c, Type *arg, Type *from) {
    Type *unknown = ty_resolve(arg);
    if (unknown->k == TY_MONO && ty_resolve(from)->k != TY_MONO)
        ty_bind(c, unknown, from);
}

/* The same for all parameters of the class d, when `seen` is an instance of it. */
static void learn_class_args(Compiler *c, const Decl *d, Type **args, const Type *seen) {
    if (!seen || seen->k != TY_INST || seen->i.d != d)
        return;
    for (int i = 0; i < d->params.n; i++)
        learn_arg(c, args[i], seen->i.p[i]);
}

static TExpr *find_open_choice(TExpr *e) {
    if (!e)
        return NULL;
    if (is_open_choice(e))
        return e;
    TExpr *found = e->k == X_FUNC ? find_open_choice(e->fn->body) : NULL;
    for (int i = 0, n = child_count(e); i < n && !found; i++)
        found = find_open_choice(iter_children(e, i));
    return found;
}

/* What went wrong inside went wrong at the call. */
static void move_choices(TExpr *e, Pos p) {
    if (!e)
        return;
    if (e->k == X_NEW && e->owner && e->owner->flags & DF_MULTITYPE)
        e->pos = p;
    if (e->k == X_FUNC)
        move_choices(e->fn->body, p);
    for (int i = 0, n = child_count(e); i < n; i++)
        move_choices(iter_children(e, i), p);
}

/* Finds out the parameters of f from a call: those of the method are args[0..], those of its
 * class follow. What nothing tells becomes Dynamic. `ft` is the type of f with args in place
 * of the parameters. */
static void infer_call_args(Compiler *c, TExpr *call, Field *f, Type *ft, Type **args) {
    Decl *d = f->owner;
    Type **class_args = args + f->params.n;
    TExpr *receiver = call->a->a;
    if (receiver && !(f->flags & (FF_STATIC | FF_IMPL))) {
        Type *t = ty_follow(c, receiver->t);
        if (t->k == TY_INST && t->i.d->k != D_PARAM)
            t = ty_super(c, t, d);
        learn_class_args(c, d, class_args, t);
    }
    /* members of an abstract get their receiver as an argument in front of the others */
    int skip = f->flags & FF_IMPL && call->nargs > ft->fn.n;
    if (skip)
        learn_class_args(c, d, class_args, ty_follow(c, call->args[0]->t));
    for (int i = 0; i + skip < call->nargs && i < ft->fn.n; i++)
        ty_unify_quiet(c, call->args[i + skip]->t, ft->fn.a[i].t);
    if (d->k == D_ABSTRACT && f == d->ctor)
        learn_class_args(c, d, class_args, ty_follow(c, call->t));
    else
        ty_unify_quiet(c, ft->fn.ret, call->t);
    for (int i = 0; i < f->params.n + d->params.n; i++) {
        if (ty_resolve(args[i])->k == TY_MONO)
            ty_bind(c, ty_resolve(args[i]), c->t_dyn);
    }
}

/* The copy of f for these arguments. The mark at the end of its name is nothing a
 * program could write. */
static Field *instance_for_call(Compiler *c, Field *f, const TParams *ps, Type **args, Atom *name,
                                Pos p) {
    Decl *d = f->owner;
    name = ATOM(c, hx_sprintf(c->k, "%s`", name->s));
    bool is_static = f->flags & FF_STATIC;
    int n = is_static ? d->statics.n : d->fields.n;
    for (int i = 0; i < n; i++) {
        Field *known = is_static ? d->statics.v[i] : d->fields.v[i];
        if (known->name == name)
            return known;
    }

    enter_instance(c, p, f->name);
    Subst s = {.c = c, .ps = ps, .args = args};
    Scope *scope = c->sc;
    c->sc = f->scope;
    Field *g = new_instance(&s, f, d);
    g->name = name;
    memset(&g->params, 0, sizeof g->params);
    g->flags |= FF_AS_IS;
    add_member(c, d, g);
    g->expr = subst_expr(&s, f->expr);
    move_choices(g->expr, p);
    if (g->expr && g->expr->k == X_FUNC)
        g->expr->fn->name = f->name;
    generic_walk_field(c, g);
    c->sc = scope;
    c->generic_depth--;
    return g;
}

/* An extern inline function with an open choice exists only where it is called: a copy with the
 * types of the call takes its place. */
static void copy_for_call(Compiler *c, TExpr *call) {
    TExpr *callee = call->a;
    Field *f = callee->fld;
    if (!is_extern_inline(f))
        return;
    const Decl *d = f->owner;
    if (!(f->params.n + d->params.n))
        return;
    type_field_body(c, f);
    if (!has_open_choice(c, f->expr, 0))
        return;
    TParams ps = {0};
    for (int i = 0; i < f->params.n; i++)
        VPUSH(CA(c), &ps, f->params.v[i]);
    for (int i = 0; i < d->params.n; i++)
        VPUSH(CA(c), &ps, d->params.v[i]);
    Type **args;
    Type *ft = ty_follow(c, inst_params(c, &ps, field_type(c, f), &args));
    if (ft->k != TY_FUN)
        return;
    infer_call_args(c, call, f, ft, args);

    Atom *name;
    if (!instance_name(c, f->name->s, &ps, args, false, &name)) {
        const TExpr *choice = find_open_choice(f->expr);
        if (!choice)
            return;
        Type *t = ty_follow(c, ty_apply(c, &ps, args, choice->t));
        c->pr_monos.n = 0;
        FAIL(c, "ABSTRACT_TYPE", call->pos, "Abstract %s has no @:to function that accepts %s",
             decl_str(t->i.d), ty_str(c, ty_apply(c, &t->i.d->params, t->i.p, t->i.d->under)));
    }
    Field *g = instance_for_call(c, f, &ps, args, name, call->pos);
    TExpr *target = ANEW(CA(c), TExpr);
    *target = *callee;
    target->fld = g;
    target->s = g->name;
    call->a = target;
}

/* ---- uses ---- */

/* With parameters that stay unknown the class is used the way it was written. */
static void use_as_is(Compiler *c, Decl *d) {
    if (!TEMPLATE(d))
        return;
    d->flags |= DF_AS_IS; /* first, the members may use the class as well */
    d->rt = NULL;         /* a macro may have met the template, which has no members */
    if (d->super)
        use_super_as_is(c, d);
    if (d->ctor)
        generic_walk_field(c, d->ctor);
    for (int i = 0; i < d->fields.n; i++)
        generic_walk_field(c, d->fields.v[i]);
}

/* Makes the parent of d usable: as an instance or, while its arguments stay open, as it is. */
static void use_super_as_is(Compiler *c, Decl *d) {
    Decl *parent = generic_class(c, ty_follow(c, d->super), d->pos);
    use_as_is(c, parent);
}

/* `new C<...>(...)` of a @:generic class constructs the instance. */
static void specialize_new(Compiler *c, TExpr *e) {
    Type *t = ty_follow(c, e->t);
    if (t->k != TY_INST)
        return;
    /* the expected type gave the arguments and may itself be open, see generic_constructor() */
    bool is_open = e->flag2 && (t->i.open_generic || ty_has_mono(c, t));
    Decl *g = is_open ? t->i.d : generic_class(c, t, e->pos);
    if (g == t->i.d) {
        use_as_is(c, g);
        return;
    }
    Type *owner;
    e->owner = g;
    e->t = g->self;
    e->fld = find_ctor(c, g->self, &owner);
}

/* The member of an instance that stands for the member f of the template, NULL when
 * there is none. */
static Field *find_instance_member(Compiler *c, Decl *instance, const Field *f) {
    Field *member = decl_member(c, instance, f->name);
    const Field *base = decl_member(c, f->owner, f->name);
    if (!member || base == f)
        return member;
    for (int i = 0; i < base->overloads.n && i < member->overloads.n; i++) {
        if (base->overloads.v[i] == f)
            return member->overloads.v[i];
    }
    return member;
}

/* An access to a member of a @:generic class goes to the instance; one to a @:generic method to the
 * copy for its arguments. A method of a class can be both. */
static void specialize_access(Compiler *c, TExpr *e) {
    Field *f = e->fld;
    if (e->a && f->owner && f->owner->flags & DF_GENERIC && !(f->flags & FF_STATIC)) {
        Type *t = ty_follow(c, e->a->t);
        if (t->k == TY_INST && t->i.d->k != D_PARAM)
            t = ty_super(c, t, f->owner);
        if (t && t->k == TY_INST && t->i.d == f->owner) {
            Decl *g = generic_class(c, t, e->pos);
            Field *member = g != f->owner ? find_instance_member(c, g, f) : NULL;
            if (member)
                e->fld = f = member;
        }
    }

    if (!(f->flags & FF_GENERIC) || !f->params.n)
        return;
    const Type *t = ty_resolve(e->t);
    if (t->k != TY_FUN || !t->fn.gp)
        return;
    Type *host = e->a ? ty_follow(c, e->a->t) : NULL;
    if (host && host->k == TY_INST && host->i.d->k != D_PARAM && f->owner && f->owner->params.n)
        host = ty_super(c, host, f->owner);
    if (host && (host->k != TY_INST || host->i.d != f->owner))
        host = NULL;
    Field *g = generic_field(c, f, t->fn.gp, host, e->pos);
    if (g == f && !(f->flags & FF_AS_IS)) {
        f->flags |= FF_AS_IS;
        generic_walk_field(c, f);
    }
    e->fld = g;
    e->s = g->name;
}

/* Replaces the uses of templates in a typed tree by their instances. */
static void walk(Compiler *c, TExpr *e) {
    if (!e)
        return;
    if (e->k == X_NEW && e->owner && e->owner->flags & DF_GENERIC)
        specialize_new(c, e);
    else if (e->k == X_CALL && e->a && e->a->k == X_FIELD && e->a->fld)
        copy_for_call(c, e);
    else if (e->k == X_FIELD && e->fld)
        specialize_access(c, e);
    if (e->k == X_FUNC) {
        for (int i = 0; i < e->fn->nargs; i++)
            walk(c, e->fn->args[i].def);
        walk(c, e->fn->body);
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++)
        walk(c, iter_children(e, i));
}

/* Replaces the uses of templates in the body of a field, once. Templates themselves are left alone:
 * their instances come here when they are made. */
void generic_walk_field(Compiler *c, Field *f) {
    if (f->walked || TEMPLATE_F(f) || !f->expr)
        return;
    if (is_extern_inline(f) && has_open_choice(c, f->expr, 0))
        return; /* only copies of it run, see copy_for_call() */
    f->walked = true;
    /* Copies retain the scope of the original method. Check definite
     * assignment on the code that actually runs, including FF_AS_IS. */
    Scope *scope = f->scope;
    if (!c->is_macro && f->expr->k == X_FUNC && scope && scope->field &&
        scope->field->flags & FF_GENERIC)
        VPUSH(CA(c), &c->flows, ((FlowCheck){f->expr->fn->body, NULL, scope}));
    walk(c, f->expr);
    for (int i = 0; i < f->overloads.n; i++)
        generic_walk_field(c, f->overloads.v[i]);
}

/* The same for all fields of a class whose bodies are typed. */
void generic_walk_class(Compiler *c, Decl *d) {
    if (d->k == D_PARAM || d->k == D_ENUM || d->k == D_TYPEDEF || TEMPLATE(d) ||
        d->phase < PH_TYPED)
        return;
    if (d->super)
        use_super_as_is(c, d);
    if (d->ctor)
        generic_walk_field(c, d->ctor);
    if (d->init)
        generic_walk_field(c, d->init);
    for (int i = 0; i < d->fields.n; i++)
        generic_walk_field(c, d->fields.v[i]);
    for (int i = 0; i < d->statics.n; i++)
        generic_walk_field(c, d->statics.v[i]);
}

/* Specializes everything the program uses: first the types that are written, then every
 * use in ordinary code. The list of declarations grows meanwhile; new instances are walked
 * as they appear. */
void generic_finish(Compiler *c) {
    for (int i = 0; i < c->generic_types.n; i++)
        generic_class(c, c->generic_types.v[i].t, c->generic_types.v[i].p);
    c->generic_types.n = 0;
    for (int i = 0; i < c->decls.n; i++)
        generic_walk_class(c, c->decls.v[i]);
}
