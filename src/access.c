/* Names, fields, accessors and calls.
 *
 * What stands on the left of an assignment, before an argument list or anywhere a value is read
 * is resolved in two steps:
 *
 *   type_access()   finds what the syntax refers to and describes it in an Acc. The mode says
 *                   what will happen to it (MODE_GET, MODE_SET, MODE_CALL), because visibility,
 *                   accessors and static extensions depend on that.
 *   acc_get(), acc_set(), acc_set_expr(), acc_call()
 *                   turn the Acc into typed code.
 *
 * The object (Acc.e) and the index (Acc.idx) are typed once, in the first step. An Acc only points
 * at these trees, so code that reads and writes through the same Acc has to move them into
 * temporaries first. ops.c does so for compound assignments, see type_compound_assign() there.
 *
 * Nearly every function here may report an error with FAIL, which leaves by longjmp. attempt() is
 * the way to try something and take it back.
 *
 * Sections: typed tree constructors, visibility, field access, identifiers, dotted paths, reading,
 * arguments, inlined calls, overloads, calls, writing, expression to access, array access. */
#include "macro.h"
#include "typer.h"

#include <stdio.h>

/* A shallow copy of e under another type. The children are shared. */
static TExpr *copy_with_type(Compiler *c, const TExpr *e, Type *t) {
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    copy->t = t;
    return copy;
}

/* The same value under the type an abstract stands for. */
static TExpr *view_as(Compiler *c, TExpr *e, Type *under) {
    if (e->k == X_NEW)
        return cast_expr(c, e, under, e->pos); /* what to build depends on the written type */
    return copy_with_type(c, e, under);
}

/* ---- typed tree constructors ---- */

TExpr *tx(Compiler *c, XKind k, Type *t, Pos p) {
    TExpr *e = ANEW(CA(c), TExpr);
    e->k = (uint8_t)k;
    e->t = t;
    e->pos = p;
    return e;
}

TExpr *tx_int(Compiler *c, int32_t v, Pos p) {
    TExpr *e = tx(c, X_INT, c->t_int, p);
    e->i = v;
    return e;
}

TExpr *tx_bool(Compiler *c, bool v, Pos p) {
    TExpr *e = tx(c, X_BOOL, c->t_bool, p);
    e->i = v;
    return e;
}

TExpr *tx_str(Compiler *c, Atom *s, Pos p) {
    TExpr *e = tx(c, X_STRING, c->t_string, p);
    e->s = s;
    return e;
}

TExpr *tx_null(Compiler *c, Pos p) {
    return tx(c, X_NULL, ty_null(c, ty_mono(c)), p);
}

/* Reading a variable of an outer function makes it a captured one. */
TExpr *tx_local(Compiler *c, Var *v, Pos p) {
    TExpr *e = tx(c, X_LOCAL, v->type, p);
    e->v = v;
    if (c->fn && v->fdepth < c->fn->depth)
        v->captured = true;
    return e;
}

TExpr *tx_binop(Compiler *c, int op, TExpr *a, TExpr *b, Type *t, Pos p) {
    TExpr *e = tx(c, X_BINOP, t, p);
    e->op = (uint8_t)op;
    e->a = a;
    e->b = b;
    return e;
}

TExpr *tx_block(Compiler *c, TExpr **v, int n, Type *t, Pos p) {
    TExpr *e = tx(c, X_BLOCK, t, p);
    e->args = v;
    e->nargs = n;
    return e;
}

TExpr *tx_call(Compiler *c, TExpr *f, TExpr **args, int n, Type *ret, Pos p) {
    TExpr *e = tx(c, X_CALL, ret, p);
    e->a = f;
    e->args = args;
    e->nargs = n;
    return e;
}

/* A type used as a value. */
TExpr *type_type(Compiler *c, Decl *d, Pos p) {
    /* The eval library can implement a runtime class (Vector) as a non-core abstract. Its class
     * object is still a Class<T>. */
    bool runtime_class = d->k == D_ABSTRACT && (d->flags & DF_STD) && !(d->flags & DF_CORE) &&
                         meta_has(d->meta, ":runtimeValue");
    if (runtime_class)
        ensure(c, d, PH_HEADER); /* Class<T> needs all type parameters */

    AnonStatus status = AS_CLASS;
    if (d->k == D_ENUM)
        status = AS_ENUM;
    else if (d->k == D_ABSTRACT && !runtime_class)
        status = AS_ABSTRACT;
    Type *t = ty_anon(c, status);
    t->an->of = d;
    TExpr *e = tx(c, X_TYPE, t, p);
    e->d = d;
    if (!c->sc || c->sc->cls != d)
        d->as_value = true;
    return e;
}

TExpr *tx_static(Compiler *c, Field *f, Pos p) {
    TExpr *e = tx(c, X_FIELD, field_type(c, f), p);
    e->fld = f;
    e->s = f->name;
    e->flag = f->kind == F_CTOR ? FA_ENUM : FA_STATIC;
    e->owner = f->owner;
    return e;
}

/* ---- local variables ---- */

Var *new_var(Compiler *c, Atom *name, Type *t, Pos p) {
    Var *v = ANEW(CA(c), Var);
    v->name = name;
    v->type = t;
    v->pos = p;
    v->id = c->next_var++;
    v->fdepth = c->fn ? c->fn->depth : 0;
    v->reg = -1;
    return v;
}

Var *add_arg(Compiler *c, Atom *name, Type *t, Pos p) {
    Var *v = new_var(c, name, t, p);
    Local *l = ANEW(CA(c), Local);
    l->name = name;
    l->v = v;
    l->up = c->locals;
    c->locals = l;
    return v;
}

Var *add_local(Compiler *c, Atom *name, Type *t, Pos p) {
    /* names made by the compiler start with ` */
    bool may_shadow = name->s[0] == '`' || !strcmp(name->s, "_");
    const Var *old = may_shadow ? NULL : lookup_local(c, name);
    if (old) {
        warn(c, c->sc, "WVarShadow", p, "This variable shadows a previously declared variable");
        warn(c, c->sc, "WVarShadow", old->pos, "... Previous variable was here");
    }
    return add_arg(c, name, t, p);
}

Var *lookup_local(Compiler *c, Atom *name) {
    for (Local *l = c->locals; l; l = l->up) {
        if (l->name == name)
            return l->v;
    }
    return NULL;
}

/* Evaluate once: returns a local reading the value, *decl receives its declaration. A value that is
 * free to repeat is returned as it is, with *decl = NULL. */
TExpr *temp_var(Compiler *c, TExpr *init, TExpr **decl) {
    if (init->k == X_LOCAL || init->k == X_THIS || init->k == X_INT || init->k == X_STRING ||
        init->k == X_TYPE || init->k == X_SUPER) {
        *decl = NULL;
        return init;
    }
    Var *v = new_var(c, ATOM(c, "`tmp"), init->t, init->pos);
    TExpr *d = tx(c, X_VAR, c->t_void, init->pos);
    d->v = v;
    d->a = init;
    *decl = d;
    return tx_local(c, v, init->pos);
}

/* Like temp_var, but also protects a local that may change before it is read. */
TExpr *fixed_var(Compiler *c, TExpr *init, TExpr **decl) {
    if (init->k != X_LOCAL)
        return temp_var(c, init, decl);
    TExpr *q = tx(c, X_PAREN, init->t, init->pos);
    q->a = init;
    return temp_var(c, q, decl);
}

/* Calls a static function of the library by name with arguments that are typed already.
 * args is changed in place where an argument needs a conversion. */
TExpr *call_static(Compiler *c, Decl *d, const char *name, TExpr **args, int n, Pos p) {
    Field *f = decl_static(c, d, ATOM(c, name));
    if (!f)
        FAIL(c, "FIELD_NOT_FOUND", p, "Class<%s> has no field %s", decl_str(d), name);
    Type *ft = ty_follow(c, inst_method(c, f, NULL));
    for (int i = 0; i < n && i < ft->fn.n; i++)
        args[i] = coerce_raise(c, args[i], ft->fn.a[i].t, args[i]->pos);
    TExpr *e = tx_static(c, f, p);
    e->t = ft;
    return tx_call(c, e, args, n, ft->fn.ret, p);
}

bool is_void(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    return t->k == TY_INST && t->i.d == c->d_void;
}

void check_value(Compiler *c, TExpr *e) {
    if (c->k->caught)
        return; /* looked at after the macro */
    bool leaves = e->k == X_THROW || e->k == X_RETURN || e->k == X_BREAK || e->k == X_CONTINUE;
    if (is_void(c, e->t) && !leaves)
        FAIL(c, "INVALID_VALUE", e->pos, "Cannot use Void as value");
}

/* ---- type parameters ---- */

/* t with a fresh variable for each parameter in ps. The variables carry the constraints of the
 * parameters, and those of a method may mention parameters of the class it belongs to: they are
 * read through owner, which may be NULL. *out receives the variables, NULL when there are none. */
static Type *instantiate_params(Compiler *c, TParams *ps, Type *t, Type *owner, Type ***out) {
    if (!ps->n) {
        if (out)
            *out = NULL;
        return t;
    }
    /* all variables exist before the first constraint, which may mention any of them */
    Type **monos = arena_alloc(CA(c), sizeof *monos * (size_t)ps->n);
    for (int i = 0; i < ps->n; i++)
        monos[i] = ty_mono(c);

    for (int i = 0; i < ps->n; i++) {
        Decl *param = ps->v[i].d;
        ensure(c, param, PH_HEADER);
        for (int k = 0; k < param->cons.n && !c->any_params; k++) {
            Type *want = param->cons.v[k];
            if (owner && owner->k == TY_INST && owner->i.d->params.n)
                want = ty_apply(c, &owner->i.d->params, owner->i.p, want);
            TConstraint con = {ty_apply(c, ps, monos, want), param->path->s};
            Type *target = ty_follow(c, con.t);
            if (target->k == TY_MONO)
                con.t = target;
            VPUSH(CA(c), &monos[i]->m.cons, con);
            if (target->k == TY_MONO && target != monos[i])
                VPUSH(CA(c), &target->m.ups, ((TConstraint){monos[i], con.owner}));
        }
    }
    if (out)
        *out = monos;
    return ty_apply(c, ps, monos, t);
}

Type *inst_params(Compiler *c, TParams *ps, Type *t, Type ***out) {
    return instantiate_params(c, ps, t, NULL, out);
}

/* Type of a method seen through owner with fresh variables for its own parameters. The type of a
 * @:generic method remembers them, acc_call() asks later what they became. */
Type *inst_method(Compiler *c, Field *f, Type *owner) {
    Type **monos = NULL;
    Type *t = instantiate_params(c, &f->params, field_type_in(c, f, owner), owner, &monos);
    if (f->flags & FF_GENERIC && monos && ty_resolve(t)->k == TY_FUN) {
        Type *generic = ty_new(c, TY_FUN);
        *generic = *ty_resolve(t);
        generic->fn.gp = monos;
        generic->fn.ngp = f->params.n;
        return generic;
    }
    return t;
}

/* ---- visibility ----
 *
 * A private field is open to its class and subclasses, and to code named by @:allow on the field or
 * its class. The other way round, @:access on the code names what it may look into. Both compare
 * dotted paths of the form pack.Type.field. */

typedef VEC(const char *) Path;

/* The package may have any number of components before the class and field. */
static void append_dotted(Compiler *c, Path *p, const char *dotted) {
    const char *s = dotted;
    while (*s) {
        const char *dot = strchr(s, '.');
        size_t n = dot ? (size_t)(dot - s) : strlen(s);
        if (n)
            VPUSH(CA(c), p, atom_n(c->at, s, n)->s);
        if (!dot)
            break;
        s = dot + 1;
    }
}

/* field may be NULL. */
static Path make_field_path(Compiler *c, Decl *d, Atom *field) {
    Path p = {.n = 0};
    append_dotted(c, &p, d->mod ? d->mod->pack->s : "");
    VPUSH(CA(c), &p, d->name->s);
    if (field)
        VPUSH(CA(c), &p, field->s);
    return p;
}

/* Zero unless the entire expression consists of plain names joined by dots. */
static int dotted_length(Expr *base) {
    int n = 1;
    while (base->k == E_FIELD && !base->flag) {
        base = base->a;
        n++;
    }
    return base->k == E_IDENT ? n : 0;
}

/* The expression must name a prefix of full. For a base class it must end in a type. */
static bool path_matches(Expr *entry, const Path *full, bool current) {
    int n = dotted_length(entry);
    if (!n || n > full->n || (!current && lower_ident(entry->name->s)))
        return false;
    for (int i = n - 1; i >= 0; i--) {
        if (strcmp(entry->name->s, full->v[i]))
            return false;
        entry = entry->a;
    }
    return true;
}

/* Does one of the @:allow or @:access entries, whichever name says, cover the path? */
static bool meta_allows(Meta *m, const char *name, Path *full, bool current) {
    for (; m; m = m->next) {
        if (strcmp(m->name->s, name))
            continue;
        for (int i = 0; i < m->params.n; i++) {
            Expr *e = m->params.v[i];
            if (e->k == E_IDENT && !strcmp(e->name->s, "std")) {
                /* the root package: only a type and its field, no package before them */
                if (full->n == 2)
                    return true;
                continue;
            }
            if (path_matches(e, full, current))
                return true;
        }
    }
    return false;
}

static bool is_subclass_of(Compiler *c, Decl *d, Decl *base) {
    for (int i = 0; d && i < 100; i++) {
        if (d == base)
            return true;
        ensure(c, d, PH_HEADER);
        d = d->super ? d->super->i.d : NULL;
    }
    return false;
}

/* The same, with the interfaces on the way. */
static bool is_subtype_of(Compiler *c, Decl *d, Decl *base, int depth) {
    for (; d && depth < 100; depth++) {
        if (d == base)
            return true;
        ensure(c, d, PH_HEADER);
        for (int i = 0; i < d->impl.n; i++) {
            if (is_subtype_of(c, d->impl.v[i]->i.d, base, depth + 1))
                return true;
        }
        d = d->super ? d->super->i.d : NULL;
    }
    return false;
}

/* Does @:allow on field f or on its class d name the code being typed? cur starts as the class of
 * that code; what its base types may do it may do as well. f may be NULL. */
static bool is_allowed_from(Compiler *c, Decl *cur, bool first, Decl *d, Field *f, int depth) {
    if (!cur || depth > 40)
        return false;
    Path p = make_field_path(c, cur, c->sc && c->sc->field ? c->sc->field->name : NULL);
    if (meta_allows(d->meta, ":allow", &p, first))
        return true;
    if (f && meta_allows(f->meta, ":allow", &p, first))
        return true;
    ensure(c, cur, PH_HEADER);
    if (cur->super && is_allowed_from(c, cur->super->i.d, false, d, f, depth + 1))
        return true;
    for (int i = 0; i < cur->impl.n; i++) {
        if (is_allowed_from(c, cur->impl.v[i]->i.d, false, d, f, depth + 1))
            return true;
    }
    return false;
}

/* The declaration in d itself that has the name and side of f, or NULL. The last one counts. */
static Field *find_own_field(Decl *d, const Field *f, bool ctor) {
    if (ctor)
        return d->ctor;
    Field *own = NULL;
    VEC(Field *) *list = f->flags & FF_STATIC ? (void *)&d->statics : (void *)&d->fields;
    for (int i = 0; i < list->n; i++) {
        if (list->v[i]->name == f->name)
            own = list->v[i];
    }
    return own;
}

/* May the code at c->sc use field f of d? */
bool can_access(Compiler *c, Decl *d, Field *f, Type *host) {
    (void)host;
    if (f->flags & FF_PUBLIC || !c->sc)
        return true;
    if (c->untyped || c->priv_access)
        return true;
    Decl *cur = c->sc->cls;
    if (!d || cur == d)
        return true;
    if (d->flags & DF_MODULE_FIELDS && d->mod == c->sc->mod)
        return true;

    /* every class on the way up that declares the field may grant the access */
    Field *cur_field = c->sc->field;
    bool ctor = !strcmp(f->name->s, "new");
    Decl *next;
    for (Decl *q = d; q; q = next) {
        Path full = make_field_path(c, q, f->name);
        if (cur && meta_allows(cur->meta, ":access", &full, true))
            return true;
        if (cur_field && meta_allows(cur_field->meta, ":access", &full, true))
            return true;
        Field *own = find_own_field(q, f, ctor);
        if (own) {
            if (cur && is_subtype_of(c, cur, q, 0))
                return true;
            if (is_allowed_from(c, cur, true, q, own, 0))
                return true;
            Path module = {.n = 0};
            append_dotted(c, &module, c->sc->mod->path->s);
            if (meta_allows(q->meta, ":allow", &module, false) ||
                meta_allows(own->meta, ":allow", &module, false))
                return true;
        }
        ensure(c, q, PH_HEADER);
        /* a constructor hides the ones it inherits */
        next = q->super && !(ctor && q->ctor) ? q->super->i.d : NULL;
    }
    return false;
}

static void check_access(Compiler *c, Decl *d, Field *f, Type *host, Pos p) {
    if (can_access(c, d, f, host))
        return;
    FAIL(c, "PRIVATE_ACCESS", p, "Cannot access private field %s", f->name->s);
}

const char *cur_method(Compiler *c) {
    return c->sc && c->sc->field ? c->sc->field->name->s : "";
}

/* ---- field access ---- */

static bool is_this(Compiler *c, TExpr *e) {
    return e->k == X_THIS || (e->k == X_LOCAL && c->this_var && e->v == c->this_var);
}

static void mark_this_used(Compiler *c) {
    for (FnCtx *f = c->fn; f; f = f->up) {
        if (f->fn)
            f->fn->uses_this = true;
    }
}

/* np is the place of the name alone, p that of the whole expression. */
static Acc make_access(AccessKind k, TExpr *e, Field *f, Type *ft, Pos p, Pos np) {
    Acc a = {.k = k, .e = e, .f = f, .ft = ft, .p = p, .npos = np};
    if (f)
        a.name = f->name;
    return a;
}

/* An expression that is no field: a local, a literal, the result of a call. */
static Acc make_value_access(TExpr *e, Pos p) {
    return make_access(A_EXPR, e, NULL, e->t, p, p);
}

/* A macro seen from the macro context cannot start another one; the use only fails when it is
 * reached, see make_macro_stub(). */
static bool is_nested_macro(Compiler *c, const Field *f) {
    return c->is_macro && f->ast && f->ast->fn && f->ast->fn->was_macro;
}

static TExpr *make_macro_stub(Compiler *c, Pos p) {
    TExpr *t = tx(c, X_THROW, ty_mono(c), p);
    t->a = tx_str(c, ATOM(c, "macro-in-macro"), p);
    return t;
}

/* The rules for a method, which is called, bound to its object or replaced when it is dynamic. */
static void check_method_use(Compiler *c, const Acc *a, int mode) {
    Field *f = a->f;
    if (mode != MODE_CALL && (meta_has(f->meta, ":noClosure") ||
                              (f->owner && meta_has(f->owner->meta, ":noClosure"))))
        FAIL(c, "INVALID_VALUE", a->npos, "Method %s cannot be used as a value", f->name->s);
    if (mode == MODE_SET && f->meth != M_DYNAMIC && !c->untyped)
        FAIL(c, "READ_ONLY", a->npos,
             "Cannot rebind this method : please use 'dynamic' before method declaration");
    if ((f->meth == M_MACRO || is_nested_macro(c, f)) && mode == MODE_GET)
        FAIL(c, "MACRO_CONTEXT", a->npos, "Macro functions must be called immediately");
    if (a->super && f->meth == M_DYNAMIC)
        FAIL(c, "INVALID_ACCESS", a->p, "Cannot call super.%s since it's a dynamic method",
             f->name->s);
    if (a->super && mode != MODE_CALL)
        FAIL(c, "INVALID_ACCESS", a->npos, "Cannot create closure on super method");

    /* no function is left behind that a closure could hold */
    bool only_inlined = f->meth == M_INLINE && f->flags & FF_EXTERN && f->owner &&
                        f->owner->k != D_ABSTRACT &&
                        !(f->flags & FF_STATIC && f->owner->flags & DF_EXTERN) &&
                        !meta_has(f->meta, ":runtime");
    if (mode == MODE_GET && only_inlined)
        FAIL(c, "INLINE", a->p,
             f->flags & FF_STATIC ? "Cannot create closure on @:extern inline method"
                                  : "Can't create closure on an extern inline member method");
    if (f->flags & FF_GENERIC && mode == MODE_GET)
        FAIL(c, "GENERIC", a->npos, "Cannot create closure on generic function");
}

/* Validate the use of a member and record how it must be reached. visible_in is the class whose
 * visibility rules apply, NULL for none. Overloads that are called are checked once one is
 * chosen. */
static void finish_field_access(Compiler *c, Acc *a, int mode, Decl *visible_in) {
    Field *f = a->f;
    bool set = mode == MODE_SET;
    if (c->bypass) {
        c->bypass--;
        a->bypass = set ? 2 : 1;
    }
    if (visible_in && !(f->flags & FF_OVERLOAD && mode == MODE_CALL))
        check_access(c, visible_in, f, a->e ? a->e->t : NULL, a->npos);
    if (f->kind == F_METHOD) {
        check_method_use(c, a, mode);
        return;
    }
    bool calls_accessor = (set ? f->write : f->read) == ACC_CALL;
    if (a->super && !calls_accessor)
        FAIL(c, "INVALID_ACCESS", a->npos,
             "Normal variables cannot be accessed with 'super', use 'this' instead");
}

/* May the code at hand do with field f of d what a private field would allow? */
static bool has_private_rights(Compiler *c, Decl *d, Field *f) {
    if (!c->sc || !c->sc->cls || !d)
        return false;
    if (is_subclass_of(c, c->sc->cls, d))
        return true;
    int flags = f->flags;
    f->flags &= ~FF_PUBLIC;
    bool allowed = can_access(c, d, f, NULL);
    f->flags = flags;
    return allowed;
}

/* The first field met below the metadata takes the mark; before is Compiler.bypass from ahead of
 * it. */
void check_bypass_used(Compiler *c, Expr *e, int before) {
    if (c->bypass > before) {
        c->bypass = before;
        FAIL(c, "METADATA", e->meta->pos,
             "Field access expression expected after @:bypassAccessor metadata");
    }
}

static void check_physical(Compiler *c, const Acc *a) {
    if (!field_is_physical(a->f))
        FAIL(c, "INVALID_ACCESS", a->npos,
             "This field cannot be accessed because it is not a real variable");
}

/* Is the accessor of this property called instead of the variable? Not under @:bypassAccessor, and
 * not inside the accessor itself. Then there has to be a variable. */
static bool uses_accessor(Compiler *c, Acc *a, bool set) {
    Field *f = a->f;
    if (f->kind != F_VAR || (set ? f->write : f->read) != ACC_CALL)
        return false;
    warn_used(c, f, a->p);
    if (a->bypass == (set ? 2 : 1)) {
        check_physical(c, a);
        return false;
    }
    const char *method = cur_method(c);
    if (strncmp(method, set ? "set_" : "get_", 4) || strcmp(method + 4, f->name->s))
        return true;

    const Decl *cls = c->sc->cls;
    bool own;
    if (a->e)
        own = is_this(c, a->e) && cls && (cls->k != D_ABSTRACT || a->od == cls);
    else
        own = cls == a->od;
    if (!own)
        return true;
    check_physical(c, a);
    return false;
}

/* The class whose rights count: that of the object, which may only inherit the field. */
static Decl *accessing_class(Compiler *c, Acc *a) {
    Decl *d = a->od ? a->od : a->f->owner;
    Type *t = a->e ? ty_follow(c, a->e->t) : NULL;
    if (t && t->k == TY_INST && t->i.d->k == D_CLASS && d && d->k == D_CLASS &&
        is_subclass_of(c, t->i.d, d))
        return t->i.d;
    return d;
}

/* Final fields may be assigned by the constructor that owns them. */
static bool is_init_in_ctor(Compiler *c, Acc *a) {
    Field *f = a->f;
    Decl *cls = c->sc->cls;
    if (!(f->flags & FF_FINAL) || !f->owner || !cls)
        return false;
    if (!c->fn || !c->fn->is_ctor || c->fn->up || !a->e || !is_this(c, a->e))
        return false;
    return f->owner == cls || (f->owner->flags & DF_ABSTRACT && is_subclass_of(c, cls, f->owner));
}

static void check_writable(Compiler *c, Acc *a) {
    Field *f = a->f;
    if (f->kind != F_VAR || c->untyped || a->granted || (f->flags & FF_LOCAL_STATIC))
        return;
    if (f->write == ACC_NEVER || f->write == ACC_INLINE) {
        if (is_init_in_ctor(c, a))
            return;
        FAIL(c, "READ_ONLY", a->npos, "This expression cannot be accessed for writing");
    }
    if (f->write == ACC_NO && !c->priv_access &&
        !has_private_rights(c, accessing_class(c, a), f))
        FAIL(c, "READ_ONLY", a->npos, "This expression cannot be accessed for writing");
}

void check_readable(Compiler *c, Acc *a) {
    Field *f = a->f;
    if (f->kind != F_VAR || c->untyped)
        return;
    if (f->read == ACC_NEVER || (f->read == ACC_NO && !c->priv_access &&
                                 !has_private_rights(c, accessing_class(c, a), f)))
        FAIL(c, "INVALID_ACCESS", a->npos, "This expression cannot be accessed for reading");
}

/* The end of a "has no field" message: a similar name that exists, or nothing. */
Atom *suggest_field(Compiler *c, Type *t, const char *want) {
    VEC(Atom *) names = {0};
    t = ty_follow(c, t);
    if (t->k == TY_ANON && t->an->status > AS_CONST) {
        for (int i = 0; i < t->an->of->statics.n; i++)
            VPUSH(CA(c), &names, t->an->of->statics.v[i]->name);
    } else if (t->k == TY_ANON) {
        for (int i = 0; i < t->an->f.n; i++)
            VPUSH(CA(c), &names, t->an->f.v[i]->name);
    } else if (t->k == TY_INST) {
        for (Decl *d = t->i.d; d; d = d->super ? d->super->i.d : NULL) {
            if (d->k == D_PARAM || d->k == D_TYPEDEF)
                break;
            for (int i = 0; i < d->fields.n; i++)
                VPUSH(CA(c), &names, d->fields.v[i]->name);
        }
    }
    return ATOM(c, suggest_name(c, want, names.v, names.n));
}

/* Does @:forward or @:forwardStatics, whichever meta says, let the name through? Without arguments
 * it lets everything through. */
static bool is_forwarded(Decl *d, const char *meta, Atom *name) {
    Meta *m = meta_find(d->meta, meta);
    if (!m)
        return false;
    if (!m->params.n)
        return true;
    for (int i = 0; i < m->params.n; i++) {
        const Expr *e = m->params.v[i];
        if ((e->k == E_IDENT || e->k == E_STRING) && e->name == name)
            return true;
    }
    return false;
}

/* The parameters of a function that is not called at once may be anything. */
static Type *field_type_for_mode(Compiler *c, Field *f, Type *owner, int mode) {
    c->any_params = mode == MODE_GET && f->kind == F_METHOD;
    Type *t = inst_method(c, f, owner);
    c->any_params = false;
    return t;
}

/* ---- lookup of "host.name" ----
 *
 * try_field() asks these in turn, the first that knows the name wins:
 *   1. try_member()            what the type itself declares, through @:forward and constraints
 *   2. try_type_extension()    static extensions attached to the type with @:using
 *   3. try_module_extension()  "using" of this module, the last one first, then haxe.EnumTools
 *   4. try_fallback_field()    Dynamic and the @:op(a.b) methods of an abstract
 * Writing skips 2 and 3. A lookup returns true with *out filled in, or false with *out unspecified.
 * Most of them can also FAIL: a field that is found but may not be used that way ends the
 * search. */

/* What is looked for: p covers the whole expression, np the name alone. */
typedef struct FieldQuery {
    Atom *name;
    Pos p, np;
    int mode; /* MODE_* */
} FieldQuery;

/* What the abstract d stands for when its own type is t. The caller has made sure of d->under. */
static Type *underlying_type(Compiler *c, Decl *d, Type *t) {
    return ty_apply(c, &d->params, t->i.p, d->under);
}

/* A static function an abstract casts itself with is reached through its values only, like a
 * member. */
static Field *find_cast_member(Compiler *c, Decl *d, Atom *name) {
    if (d->k != D_ABSTRACT || (d->flags & DF_CORE && d->phase < PH_HEADER))
        return NULL;
    Field *f = decl_static(c, d, name);
    if (!f || f->owner != d || f->kind != F_METHOD || f->meth == M_MACRO)
        return NULL;
    return meta_has(f->meta, ":to") ? f : NULL;
}

static bool try_member(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                       int depth);

/* host has the abstract type t. Its own members come first, then functions it casts itself with,
 * then with @:forward the members of the type it stands for. */
static bool try_abstract_member(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                                int depth) {
    Decl *d = t->i.d;
    Field *f = d->flags & DF_CORE && d->phase < PH_HEADER ? NULL : decl_member(c, d, q->name);
    if (f) {
        *out = make_access(A_FIELD, host, f, NULL, q->p, q->np);
        out->owner = t;
        out->od = d;
        out->impl = true;
        finish_field_access(c, out, q->mode, d);
        out->ft = field_type_for_mode(c, f, t, q->mode);
        return true;
    }

    f = find_cast_member(c, d, q->name);
    if (f) {
        ensure(c, d, PH_HEADER);
        TExpr *self = d->under ? view_as(c, host, underlying_type(c, d, t)) : host;
        *out = make_access(A_EXT, self, f, ty_follow(c, inst_method(c, f, NULL)), q->p, q->np);
        out->od = d;
        finish_field_access(c, out, q->mode, d);
        return true;
    }

    if (!is_forwarded(d, ":forward", q->name))
        return false;
    ensure(c, d, PH_HEADER);
    if (!d->under)
        return false;
    Type *under = underlying_type(c, d, t);
    TExpr *self = c->cross ? cast_expr(c, host, under, host->pos) : view_as(c, host, under);
    return try_member(c, q, self, under, out, depth + 1);
}

/* host has a class, interface or type parameter as its type. A parameter knows the members of its
 * constraints; class_field() finds those of classes, abstracts are left to the loop here. */
static bool try_class_member(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                             int depth) {
    Decl *d = t->i.d;
    Type *owner = NULL;
    Field *f = class_field(c, t, q->name, &owner);
    if (!f) {
        if (d->k != D_PARAM)
            return false;
        for (int i = 0; i < d->cons.n; i++) {
            Type *con = ty_follow(c, d->cons.v[i]);
            if (con->k == TY_INST && con->i.d->k == D_ABSTRACT &&
                try_member(c, q, host, con, out, depth + 1))
                return true;
        }
        return false;
    }
    *out = make_access(A_FIELD, host, f, NULL, q->p, q->np);
    out->owner = owner;
    out->od = owner ? owner->i.d : NULL;
    out->super = host->k == X_SUPER;
    finish_field_access(c, out, q->mode, d->k == D_PARAM ? NULL : d);
    out->ft = field_type_for_mode(c, f, owner, q->mode);
    return true;
}

/* An enum constructor becomes a value at once, with fresh parameters for it and its enum. */
static Acc make_enum_ctor_access(Compiler *c, const FieldQuery *q, Decl *d, Field *f) {
    Type *ft = inst_params(c, &f->params, field_type(c, f), NULL);
    ft = inst_params(c, &d->params, ft, NULL);
    TExpr *e = tx_static(c, f, q->p);
    e->t = ft;
    if (q->mode == MODE_SET)
        FAIL(c, "READ_ONLY", q->p, "This expression cannot be accessed for writing");
    return make_access(A_EXPR, e, NULL, ft, q->p, q->np);
}

/* The functions of an abstract live in a class of their own, and messages name that class. */
const char *impl_class_path(Compiler *c, Decl *d) {
    const char *path = d->path->s;
    if (d->flags & DF_PRIVATE)
        return hx_sprintf(c->k, "%s_Impl_", path);
    const char *dot = strrchr(path, '.');
    const char *module = d->mod->path->s;
    const char *module_dot = strrchr(module, '.');
    int pack_len = dot ? (int)(dot - path) + 1 : 0;
    return hx_sprintf(c->k, "%.*s_%s.%s_Impl_", pack_len, path,
                      module_dot ? module_dot + 1 : module, d->name->s);
}

/* "Type.new" is a function that builds the object. */
static Acc make_ctor_access(Compiler *c, const FieldQuery *q, Decl *d) {
    if (q->mode == MODE_SET)
        FAIL(c, "INVALID_ACCESS", q->p, "Cannot set constructor");
    if (q->mode == MODE_CALL) {
        const char *path = d->k == D_ABSTRACT ? impl_class_path(c, d) : d->path->s;
        FAIL(c, "CONSTRUCTOR", q->p, "Cannot call constructor like this, use 'new %s()' instead",
             path);
    }
    TExpr *e = ctor_closure(c, d, q->p);
    return make_access(A_EXPR, e, NULL, e->t, q->p, q->np);
}

/* The host is a type used as a value: static fields and enum constructors, then "new", then for an
 * abstract what @:forwardStatics lets through. */
static bool try_static_member(Compiler *c, const FieldQuery *q, Anon *statics, Acc *out,
                              int depth) {
    Decl *d = statics->of;
    Field *f = decl_static(c, d, q->name);
    if (f && f == find_cast_member(c, d, q->name))
        FAIL(c, "INVALID_ACCESS", q->np, "Cannot access non-static abstract field statically");
    if (f && f->kind == F_CTOR) {
        *out = make_enum_ctor_access(c, q, d, f);
        return true;
    }
    if (f) {
        *out = make_access(A_FIELD, NULL, f, NULL, q->p, q->np);
        out->od = d;
        finish_field_access(c, out, q->mode, d);
        out->ft = field_type_for_mode(c, f, NULL, q->mode);
        return true;
    }
    if (!strcmp(q->name->s, "new") && statics->status != AS_ENUM && d->k != D_PARAM) {
        *out = make_ctor_access(c, q, d);
        return true;
    }
    if (statics->status != AS_ABSTRACT)
        return false;
    if (decl_member(c, d, q->name))
        FAIL(c, "INVALID_ACCESS", q->np, "Cannot access non-static abstract field statically");
    if (!is_forwarded(d, ":forwardStatics", q->name))
        return false;
    Type *under = ty_follow(c, d->under);
    if (under->k != TY_INST)
        return false;
    TExpr *self = type_type(c, under->i.d, q->p);
    return try_member(c, q, self, self->t, out, depth + 1);
}

/* The type of the host is still unknown. Its constraints are asked first. When they leave room for
 * more, the field is noted in m.open with a type to be inferred: whatever the variable is bound to
 * later has to provide it. */
static bool try_open_member(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                            int depth) {
    for (int i = 0; i < t->m.cons.n; i++) {
        TExpr *self = copy_with_type(c, host, t->m.cons.v[i].t);
        if (try_member(c, q, self, self->t, out, depth + 1))
            return true;
    }
    for (int i = 0; i < t->m.cons.n; i++) {
        /* {} promises nothing, the rest is still open */
        Type *con = ty_follow(c, t->m.cons.v[i].t);
        if (con->k != TY_ANON || con->an->f.n)
            return false;
    }

    if (!t->m.open) {
        VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_OPEN, .mono = t}));
        t->m.open = ANEW(CA(c), Anon);
        int i = c->open_monos.n;
        while (i && c->open_monos.v[i - 1].m != t)
            i--;
        if (!i)
            VPUSH(CA(c), &c->open_monos, ((OpenMono){t, q->p}));
    }
    Field *f = anon_field(t->m.open, q->name);
    if (!f) {
        f = new_field(c, q->name, ty_mono(c), q->p, F_VAR);
        f->read = ACC_NORMAL;
        f->write = q->mode == MODE_SET ? ACC_NORMAL : ACC_NO;
        infer_field(c, t->m.open, f);
    } else if (q->mode == MODE_SET && f->write == ACC_NO) {
        VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_WRITABLE, .member = f}));
        f->write = ACC_NORMAL;
    }
    *out = make_access(A_FIELD, host, f, f->type, q->p, q->np);
    return true;
}

/* Lookup driven by the type itself, before extensions are considered. host is the value that
 * becomes the receiver and t the type it is looked at with. */
static bool try_member(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                       int depth) {
    t = ty_follow(c, t);
    if (depth > 30)
        return false;
    switch (t->k) {
    case TY_INST:
        if (t->i.d->k == D_ABSTRACT)
            return try_abstract_member(c, q, host, t, out, depth);
        if (t->i.d->k == D_ENUM)
            return false;
        return try_class_member(c, q, host, t, out, depth);
    case TY_ANON: {
        if (t->an->status > AS_CONST)
            return try_static_member(c, q, t->an, out, depth);
        Field *f = anon_field(t->an, q->name);
        if (!f)
            return false;
        *out = make_access(A_FIELD, host, f, NULL, q->p, q->np);
        finish_field_access(c, out, q->mode, NULL);
        out->ft = field_type_for_mode(c, f, NULL, q->mode);
        return true;
    }
    case TY_MONO:
        return try_open_member(c, q, host, t, out, depth);
    default:
        return false;
    }
}

/* Does the host fit the first parameter of extension f, declared in u? May bind type variables, the
 * caller undoes that on failure. *receiver is replaced when a conversion takes part. */
static bool fits_extension(Compiler *c, Decl *u, Field *f, TExpr *host, Type *param, Type *raw,
                           TExpr **receiver) {
    if (f->meth == M_MACRO) {
        /* a macro takes the expression itself, whatever its type */
        Decl *written = raw->k == TY_INST ? raw->i.d : u;
        return ty_is_dyn(c, param) || same_type_path(written, "haxe.macro.Expr") ||
               ty_unify_quiet(c, host->t, param);
    }
    Type *have = ty_follow(c, host->t);
    Type *want = ty_follow(c, param);
    bool multi = (have->k == TY_INST && have->i.d->flags & DF_MULTITYPE) ||
                 (want->k == TY_INST && want->i.d->flags & DF_MULTITYPE);
    if (multi)
        return can_coerce(c, host, param, receiver);
    /* function casts do not take part, and Dynamic only fits Dynamic */
    c->no_dyn_cast = !ty_is_dyn(c, host->t);
    bool ok = ty_unify_quiet(c, host->t, param);
    c->no_dyn_cast = false;
    return ok;
}

/* Static extension candidates of one class: the first overload whose first parameter takes the
 * host. */
static bool try_extension_in(Compiler *c, const FieldQuery *q, TExpr *host, Decl *u, Acc *out) {
    if (u->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, u));
        if (t->k != TY_INST)
            return false;
        u = t->i.d;
    }
    if (u->k == D_ENUM || u->k == D_PARAM)
        return false;
    Field *first = decl_static(c, u, q->name);
    if (!first)
        return false;
    if (first->kind != F_METHOD &&
        (first->kind != F_VAR || ty_follow(c, field_type(c, first))->k != TY_FUN))
        return false;

    for (int i = -1; i < first->overloads.n; i++) {
        Field *f = i < 0 ? first : first->overloads.v[i];
        if (meta_has(f->meta, ":noUsing") || !can_access(c, u, f, NULL))
            continue;
        Type *ft = ty_follow(c, inst_method(c, f, NULL));
        if (ft->k != TY_FUN || ft->fn.n == 0)
            continue;
        Type *param = ft->fn.a[0].t;
        Type *raw = ty_resolve(param);
        if (raw->k == TY_INST && !strcmp(raw->i.d->path->s, "haxe.macro.ExprOf"))
            param = raw->i.p[0];
        if (ty_is_dyn(c, host->t) && !ty_is_dyn(c, param))
            continue;

        int mark = trail_mark(c);
        Type *host_type = ty_follow(c, host->t);
        int nfields = host_type->k == TY_ANON ? host_type->an->f.n : 0;
        TExpr *receiver = host;
        bool ok = fits_extension(c, u, f, host, param, raw, &receiver);
        if (host_type->k == TY_ANON)
            host_type->an->f.n = nfields; /* optional fields it was given on the way */
        if (!ok) {
            trail_undo(c, mark);
            continue;
        }
        *out = make_access(A_EXT, receiver, f, ft, q->p, q->np);
        out->od = u;
        return true;
    }
    return false;
}

/* The classes attached to d itself with @:using, the last one first. */
static bool try_own_usings(Compiler *c, const FieldQuery *q, TExpr *host, Decl *d, Acc *out) {
    for (int i = d->usings.n - 1; i >= 0; i--) {
        if (try_extension_in(c, q, host, d->usings.v[i], out))
            return true;
    }
    return false;
}

/* Extensions the type t brings along. Interfaces come before the type itself, superclasses after
 * it, and definitions and Null<T> are looked through last. */
static bool try_type_extension(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                               int depth) {
    t = ty_resolve(t);
    if (t->k == TY_ANON && t->an->status > AS_CONST) { /* a type used as a value */
        Decl *d = t->an->of;
        ensure(c, d, PH_HEADER);
        return try_own_usings(c, q, host, d, out);
    }
    if (depth > 20 || t->k != TY_INST)
        return false;

    Decl *d = t->i.d;
    if (d->k == D_CLASS || d->k == D_INTERFACE) {
        ensure(c, d, PH_HEADER);
        for (int i = 0; i < d->impl.n; i++) {
            if (try_type_extension(c, q, host, d->impl.v[i], out, depth + 1))
                return true;
        }
    }
    if (d->k != D_PARAM) {
        ensure(c, d, PH_HEADER);
        if (try_own_usings(c, q, host, d, out))
            return true;
        if (d->k == D_ENUM)
            return false;
        for (Decl *sub = d; sub->super; sub = sub->super->i.d) {
            if (try_own_usings(c, q, host, sub->super->i.d, out))
                return true;
        }
    }
    if (d->k == D_TYPEDEF)
        return try_type_extension(c, q, host, ty_expand_typedef(c, t), out, depth + 1);
    if (d == c->d_null)
        return try_type_extension(c, q, host, t->i.p[0], out, depth + 1);
    if (d->k == D_ABSTRACT && is_forwarded(d, ":forward", q->name) && d->under) {
        Type *under = underlying_type(c, d, t);
        TExpr *self = view_as(c, host, under);
        return try_type_extension(c, q, self, under, out, depth + 1);
    }
    return false;
}

/* Extensions the module at hand asks for with "using". Nothing is known about a type variable
 * without constraints, so it has none. */
static bool try_module_extension(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                                 int depth) {
    t = ty_follow(c, t);
    if (depth > 20 || (t->k == TY_MONO && !t->m.cons.n))
        return false;
    Module *m = scope_imports(c->sc);
    for (int i = m->usings.n - 1; i >= 0; i--) {
        if (try_extension_in(c, q, host, m->usings.v[i], out))
            return true;
    }
    /* what every module has without asking for it, after its own */
    Module *all = load_module(c, ATOM(c, "haxe.EnumTools"), q->p, false);
    for (int i = 0; all && i < all->types.n; i++) {
        if (try_extension_in(c, q, host, all->types.v[i], out))
            return true;
    }
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return false;
    if (!is_forwarded(t->i.d, ":forward", q->name) || !t->i.d->under)
        return false;
    Type *under = underlying_type(c, t->i.d, t);
    TExpr *self = view_as(c, host, under);
    return try_module_extension(c, q, self, under, out, depth + 1);
}

static bool try_abstract_fallback(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                                  int depth);

/* The last resort: Dynamic has any field, an abstract may resolve names with @:op(a.b). A static
 * field reached through a value is reported here, since nothing else has claimed the name. */
static bool try_fallback_field(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                               int depth) {
    t = ty_follow(c, t);
    if (t->k == TY_DYN) {
        *out = make_access(A_DYNFIELD, host, NULL, t->dyn ? t->dyn : c->t_dyn, q->p, q->np);
        out->name = q->name;
        return true;
    }
    if (t->k != TY_INST || depth > 20)
        return false;
    Decl *d = t->i.d;
    if (d->k == D_ABSTRACT)
        return try_abstract_fallback(c, q, host, t, out, depth);
    if ((d->k == D_CLASS || d->k == D_INTERFACE) && decl_static(c, d, q->name))
        FAIL(c, "INVALID_ACCESS", q->np, "Cannot access static field %s from a class instance",
             q->name->s);
    return false;
}

/* What is left for an abstract: its @:op(a.b) method, then with @:forward what the type it stands
 * for can offer. */
static bool try_abstract_fallback(Compiler *c, const FieldQuery *q, TExpr *host, Type *t, Acc *out,
                                  int depth) {
    Decl *d = t->i.d;
    ensure(c, d, d->flags & DF_CORE ? PH_HEADER : PH_FIELDS);
    Field *resolve = q->mode == MODE_SET ? d->res_write : d->res_read;
    if (resolve) {
        *out = make_access(A_RESOLVE, host, resolve, NULL, q->p, q->np);
        out->owner = t;
        out->od = d;
        out->name = q->name;
        out->ft = inst_method(c, resolve, t);
        return true;
    }
    if (is_forwarded(d, ":forward", q->name) && d->under) {
        Type *under = underlying_type(c, d, t);
        TExpr *self = view_as(c, host, under);
        return try_fallback_field(c, q, self, under, out, depth + 1);
    }
    if (d->flags & DF_CORE)
        return false;
    Field *f = decl_static(c, d, q->name);
    if (!f)
        return false;
    if (is_nested_macro(c, f) && q->mode == MODE_CALL) {
        *out = make_access(A_FIELD, host, f, field_type(c, f), q->p, q->np);
        out->impl = true;
        return true;
    }
    if (!(f->flags & FF_ENUM_VALUE))
        FAIL(c, "INVALID_ACCESS", q->np,
             "Invalid call to static function %s through abstract instance", q->name->s);
    if (q->mode == MODE_SET)
        return false;
    /* A sibling is a fresh read of the enum value. The receiver contributes neither
     * its type arguments nor a runtime evaluation. */
    Type *ft = inst_params(c, &d->params, field_type(c, f), NULL);
    *out = make_access(A_FIELD, NULL, f, ft, q->p, q->np);
    return true;
}

bool try_field(Compiler *c, TExpr *host, Atom *name, Pos p, Pos np, int mode, Acc *out) {
    const FieldQuery q = {name, p, np, mode};
    if (try_member(c, &q, host, host->t, out, 0))
        return true;
    if (mode != MODE_SET) {
        if (try_type_extension(c, &q, host, host->t, out, 0))
            return true;
        if (try_module_extension(c, &q, host, host->t, out, 0))
            return true;
    }
    return try_fallback_field(c, &q, host, host->t, out, 0);
}

/* The type of an enum used as a value also lists its open parameters. */
static const char *enum_params_text(Compiler *c, Type *t) {
    if (t->k != TY_ANON || t->an->status != AS_ENUM || !t->an->of->params.n)
        return "";
    const char *s = "<";
    for (int i = 0; i < t->an->of->params.n; i++)
        s = hx_sprintf(c->k, "%s%sUnknown<%d>", s, i ? ", " : "", i);
    return hx_sprintf(c->k, "%s>", s);
}

static Acc dynamic_field(TExpr *host, Atom *name, Type *t, Pos p, Pos np) {
    Acc a = make_access(A_DYNFIELD, host, NULL, t, p, np);
    a.name = name;
    return a;
}

/* Like try_field(), but a name that nothing knows is an error, after which its type counts as
 * not known yet. Untyped code reads it at run time. */
Acc field_access(Compiler *c, TExpr *host, Atom *name, Pos p, Pos np, int mode) {
    if (!strcmp(name->s, "new")) {
        bool of_enum = host->t->k == TY_ANON && host->t->an->status == AS_ENUM;
        if (host->k != X_TYPE || of_enum)
            FAIL(c, "CONSTRUCTOR", p, "Binding new is only allowed on class types");
    }
    Acc a;
    if (try_field(c, host, name, p, np, mode, &a))
        return a;
    if (c->untyped)
        return dynamic_field(host, name, ty_mono(c), p, np);

    Type *t = ty_follow(c, host->t);
    if (t->k == TY_ANON && t->an->status == AS_CLASS && decl_member(c, t->an->of, name))
        FAIL(c, "INVALID_ACCESS", np, "Static access to instance field %s is not allowed", name->s);
    if (t->k == TY_INST && t->i.d->k == D_ABSTRACT && is_forwarded(t->i.d, ":forward", name))
        ty_under(c, t); /* an abstract defined through itself is the mistake to report */
    if (t->k == TY_INST && is_void(c, t))
        FAIL(c, "FIELD_NOT_FOUND", np, "Void has no field %s", name->s);
    FAIL_LATER(c, "FIELD_NOT_FOUND", np, "%s%s has no field %s%s", ty_str(c, host->t),
               enum_params_text(c, t), name->s, suggest_field(c, host->t, name->s)->s);
    return dynamic_field(host, name, ty_mono(c), p, np);
}

/* ---- identifiers ---- */

/* "this" as an expression. Code that must not use it in an initializer is refused later, once its
 * type is known to fit; until then the first place is kept in FnCtx.this_at. */
static TExpr *this_expr(Compiler *c, Pos p) {
    if (c->in_default && c->sc->cls && c->sc->cls->k == D_ABSTRACT)
        FAIL(c, "ABSTRACT_TYPE", p, "Cannot reference this abstract here");
    if (c->fn && c->fn->is_static)
        FAIL(c, "INVALID_ACCESS", p, "Cannot access this from a static function");
    for (FnCtx *f = c->fn; f; f = f->up) {
        if (f->in_init && !f->this_at.f)
            f->this_at = p;
    }
    if (c->this_var)
        return tx_local(c, c->this_var, p);
    mark_this_used(c);
    return tx(c, X_THIS, c->this_type, p);
}

static bool is_in_initializer(Compiler *c) {
    for (FnCtx *f = c->fn; f; f = f->up) {
        if (f->in_init)
            return true;
    }
    return false;
}

/* An inline method leaves nothing of the object behind when its body never mentions it. */
static bool needs_no_this(Compiler *c, Field *f) {
    if (f->kind != F_METHOD || f->meth != M_INLINE)
        return false;
    type_field_body(c, f);
    return f->expr && f->expr->k == X_FUNC && !f->expr->fn->uses_this;
}

/* A constructor of enum d or a value of enum abstract d. Its other static fields do not count. */
static bool try_enum_value(Compiler *c, Decl *d, Atom *name, Pos p, int mode, Acc *out) {
    if (d->k == D_TYPEDEF) {
        if (d->busy)
            return false;
        ensure(c, d, PH_HEADER);
        Type *t = ty_follow(c, d->under);
        if (t->k != TY_INST)
            return false;
        d = t->i.d;
    }
    if (d->k != D_ENUM && !(d->k == D_ABSTRACT && d->flags & DF_ENUM_ABSTRACT))
        return false;
    Field *f = decl_static(c, d, name);
    if (!f || (f->kind != F_CTOR && !(f->flags & FF_ENUM_VALUE)))
        return false;
    TExpr *host = type_type(c, d, p);
    const FieldQuery q = {name, p, p, mode};
    if (!try_member(c, &q, host, host->t, out, 0))
        return false;
    if (d->k == D_ABSTRACT && d->params.n && out->k == A_FIELD && out->ft)
        out->ft = inst_params(c, &d->params, out->ft, NULL);
    return true;
}

/* A static field of d. */
static bool try_static(Compiler *c, Decl *d, Atom *field, Pos p, int mode, Acc *out) {
    if (d->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        if (t->k != TY_INST)
            return false;
        d = t->i.d;
    }
    if (d->k == D_PARAM || !decl_static(c, d, field))
        return false;
    TExpr *host = type_type(c, d, p);
    const FieldQuery q = {field, p, p, mode};
    return try_member(c, &q, host, host->t, out, 0);
}

/* Which enumeration does the expected type bring into scope? An abstract is looked through when
 * exactly one type converts to it. */
static Decl *expected_enum(Compiler *c, Type *t) {
    for (int i = 0; i < 20; i++) {
        t = ty_follow(c, t);
        if (t->k != TY_INST)
            return NULL;
        Decl *d = t->i.d;
        if (d->k == D_ENUM || (d->k == D_ABSTRACT && d->flags & DF_ENUM_ABSTRACT))
            return d;
        if (d->k != D_ABSTRACT || d->flags & DF_CORE)
            return NULL;
        ensure(c, d, PH_FIELDS);
        Type *only = NULL;
        for (int k = 0; k < d->from.n; k++) {
            Type *from = abstract_from_hint(c, t, d->from.v[k]);
            if (!from)
                continue;
            if (only)
                return NULL;
            only = from;
        }
        if (!only)
            return NULL;
        /* The header precedes methods. Only a unique source is followed. */
        if (d->from.v[0].t)
            ty_cast_target(c, d, 0, false);
        t = only;
    }
    return NULL;
}

/* Inside abstracts "this" is the represented value, a variable that inline functions may assign. */
static Acc access_this(Compiler *c, Pos p, int mode) {
    TExpr *e = this_expr(c, p);
    if (!c->this_var) {
        if (mode == MODE_SET)
            FAIL(c, "READ_ONLY", p, "This expression cannot be accessed for writing");
        return make_value_access(e, p);
    }
    if (mode == MODE_SET) {
        Field *f = c->sc->field;
        if (f->meth != M_INLINE && strcmp(f->name->s, "new"))
            FAIL(c, "ABSTRACT_TYPE", p,
                 "Abstract 'this' value can only be modified inside an inline function");
        f->flags |= FF_MOD_THIS;
        c->this_var->mutated = true;
    }
    if (c->sc->cls->under)
        e->t = c->sc->cls->under;
    return make_value_access(e, p);
}

/* "abstract" is "this" under the type of the abstract itself. */
static Acc access_abstract(Compiler *c, Pos p, int mode) {
    if (!c->sc->cls || c->sc->cls->k != D_ABSTRACT)
        FAIL(c, "INVALID_MODIFIER", p,
             "Property 'abstract' is reserved and only available in abstracts");
    if (mode == MODE_SET)
        FAIL(c, "READ_ONLY", p, "Property 'abstract' is read-only");
    TExpr *e = this_expr(c, p);
    e->t = c->sc->cls->self;
    return make_value_access(e, p);
}

static Acc access_super(Compiler *c, Pos p) {
    Decl *d = c->sc->cls;
    if (!d || !d->super)
        FAIL(c, "INVALID_ACCESS", p, "Current class does not have a superclass");
    if (c->fn->is_static)
        FAIL(c, "INVALID_ACCESS", p, "Cannot access super inside a static function");
    if (c->fn->up)
        FAIL(c, "INVALID_ACCESS", p, "Cannot access super inside a local function");
    return make_value_access(tx(c, X_SUPER, d->super, p), p);
}

static Acc access_null(Compiler *c, Pos p, int mode, WithType w) {
    TExpr *e = tx(c, X_NULL, NULL, p);
    Type *of = ty_mono(c);
    VPUSH(CA(c), &c->open_monos, ((OpenMono){of, p}));
    if (w.k == W_TYPE) {
        Type *t = ty_follow_null(c, w.t);
        /* An unresolved expected type becomes nullable here, before the surrounding branches meet.
         * Its inferred fields do not close it. */
        if (t->k == TY_MONO && !t->m.cons.n)
            ty_bind(c, t, ty_null(c, of));
        e->t = w.t;
    } else {
        e->t = ty_null(c, of);
    }
    if (mode == MODE_SET)
        FAIL(c, "READ_ONLY", p, "This expression cannot be accessed for writing");
    return make_value_access(e, p);
}

/* Names with a meaning of their own, which no declaration can take. */
static bool try_keyword(Compiler *c, const char *name, Pos p, int mode, WithType w, Acc *out) {
    if (!strcmp(name, "this")) {
        *out = access_this(c, p, mode);
    } else if (!strcmp(name, "abstract")) {
        *out = access_abstract(c, p, mode);
    } else if (!strcmp(name, "super")) {
        *out = access_super(c, p);
    } else if (!strcmp(name, "true") || !strcmp(name, "false")) {
        if (mode == MODE_SET)
            FAIL(c, "READ_ONLY", p, "This expression cannot be accessed for writing");
        *out = make_value_access(tx_bool(c, name[0] == 't', p), p);
    } else if (!strcmp(name, "null")) {
        *out = access_null(c, p, mode, w);
    } else {
        return false;
    }
    return true;
}

static Acc access_local(Compiler *c, Var *v, Pos p, int mode) {
    if (v->stat) { /* "static var" inside a function is stored like a static field */
        Acc a = make_access(A_FIELD, NULL, v->stat, v->type, p, p);
        a.od = v->stat->owner;
        return a;
    }
    if (v->is_inline && mode != MODE_CALL)
        FAIL(c, "INLINE", p,
             mode == MODE_SET ? "Cannot set inline closure"
                              : "Cannot create closure on inline closure");
    TExpr *e = tx_local(c, v, p);
    if (v->tps && v->tps->n)
        e->t = inst_params(c, v->tps, v->type, NULL);
    return make_value_access(e, p);
}

/* A member of the class being typed, named without "this.". Static code does not see those of a
 * class, but those of an abstract are an error there. */
static bool try_own_member(Compiler *c, Decl *cls, Atom *name, Pos p, int mode, Acc *out) {
    bool is_static = !c->fn || c->fn->is_static;
    TExpr *self;
    if (cls->k == D_ABSTRACT) {
        if (!decl_member(c, cls, name) && !find_cast_member(c, cls, name))
            return false;
        if (is_static)
            FAIL(c, "INVALID_ACCESS", p, "Cannot access non-static field %s from static method",
                 name->s);
        self = this_expr(c, p);
    } else {
        if (is_static)
            return false;
        Type *owner;
        Field *f = class_field(c, cls->self, name, &owner);
        if (!f)
            return false;
        /* an initializer may call what never touches the object, so that is no use of "this" */
        if (mode == MODE_CALL && is_in_initializer(c) && needs_no_this(c, f))
            self = tx(c, X_THIS, c->this_type, p);
        else
            self = this_expr(c, p);
    }
    self->t = cls->self;
    const FieldQuery q = {name, p, p, mode};
    return try_member(c, &q, self, cls->self, out, 0);
}

/* What the imports of the module bring in, the last one first: enum constructors of all imported
 * types before static fields imported by name or with a wildcard. */
static bool try_imports(Compiler *c, Atom *name, Pos p, int mode, Acc *out) {
    Module *m = scope_imports(c->sc);
    for (int i = m->imports.n - 1; i >= 0; i--) {
        Import *im = &m->imports.v[i];
        if (im->type && try_enum_value(c, im->type, name, p, mode, out))
            return true;
    }
    for (int i = m->imports.n - 1; i >= 0; i--) {
        Import *im = &m->imports.v[i];
        if (im->host && im->name == name && try_static(c, im->host, im->field, p, mode, out))
            return true;
        Decl *all = im->all;
        if (!all)
            continue;
        if (all->k == D_ENUM) {
            if (try_enum_value(c, all, name, p, mode, out))
                return true;
            continue;
        }
        if (all->flags & DF_MODULE_FIELDS && all->mod != c->sc->mod) {
            Field *f = decl_static(c, all, name);
            if (f && !(f->flags & FF_PUBLIC))
                continue; /* private fields of a module stay unseen */
        }
        if (try_static(c, all, name, p, mode, out))
            return true;
    }
    return false;
}

/* What a single name means. The first of these that knows it decides:
 *   1. this, abstract, super, true, false, null
 *   2. local variables, the innermost first
 *   3. members of the class at hand, then its static fields
 *   4. fields of the module
 *   5. constructors of the enum that is expected here
 *   6. enum constructors of this module, the last type first
 *   7. imports, see try_imports()
 * Types and packages are not looked at, resolve_dotted_path() goes on with those. False means that
 * nothing was found. */
bool find_ident(Compiler *c, Atom *name, Pos p, int mode, WithType w, Acc *out) {
    /* asked for first: loading the expected type may report an error */
    Decl *want = w.k == W_TYPE ? expected_enum(c, w.t) : NULL;
    if (try_keyword(c, name->s, p, mode, w, out))
        return true;

    Var *v = lookup_local(c, name);
    if (v) {
        *out = access_local(c, v, p, mode);
        return true;
    }

    Decl *cls = c->sc->cls;
    if (cls && cls->k != D_ENUM && cls->k != D_TYPEDEF) {
        if (try_own_member(c, cls, name, p, mode, out))
            return true;
        if (decl_static(c, cls, name))
            return try_static(c, cls, name, p, mode, out);
    }
    Module *m = c->sc->mod;
    if (m->statics && decl_static(c, m->statics, name))
        return try_static(c, m->statics, name, p, mode, out);

    if (want && try_enum_value(c, want, name, p, mode, out)) {
        if (want->k == D_ENUM && out->ft->k == TY_FUN)
            ty_unify_quiet(c, out->ft->fn.ret, w.t);
        return true;
    }
    for (int i = m->types.n - 1; i >= 0; i--) {
        if (try_enum_value(c, m->types.v[i], name, p, mode, out))
            return true;
    }
    return try_imports(c, name, p, mode, out);
}

/* "Kind.Some(x)" where a Kind is expected means that enum, even when another Kind is imported. A
 * value of that name and a type of the same module come first. f is what is called. */
bool expected_ctor(Compiler *c, Expr *f, WithType w, Acc *out) {
    if (f->k != E_FIELD || f->flag || w.k != W_TYPE)
        return false;
    const Expr *host = f->a;
    while (host->k == E_PAREN)
        host = host->a;
    if (host->k != E_IDENT || lower_ident(host->name->s))
        return false;
    Decl *want = expected_enum(c, w.t);
    Atom *name = host->name;
    if (!want || want->name != name || find_module_type(c->sc->mod, name))
        return false;
    Acc value;
    if (find_ident(c, name, host->pos, MODE_GET, WVAL, &value))
        return false;
    *out = field_access(c, type_type(c, want, host->pos), f->name, f->pos, f->npos, MODE_CALL);
    return true;
}

/* The error for a name that means nothing. more: something follows it after a dot. */
static _Noreturn void fail_unknown_ident(Compiler *c, Atom *name, Pos p, WithType w, bool more) {
    Decl *cls = c->sc->cls;
    if (cls && c->fn && c->fn->is_static && cls->k == D_CLASS && decl_member(c, cls, name))
        FAIL(c, "INVALID_ACCESS", p, "Cannot access %s in static function", name->s);

    Decl *want = w.k == W_TYPE ? expected_enum(c, w.t) : NULL;
    if (want) {
        VEC(Atom *) names = {0};
        for (int i = 0; i < want->statics.n; i++)
            VPUSH(CA(c), &names, want->statics.v[i]->name);
        FAIL(c, "NAME_UNKNOWN", p, "Identifier '%s' is not part of %s%s%s", name->s, decl_str(want),
             suggest_name(c, name->s, names.v, names.n), arg_note(c));
    }
    if (!lower_ident(name->s)) {
        Module *m = load_module(c, name, p, false);
        if (m && !find_module_type(m, name))
            FAIL(c, "TYPE_NOT_FOUND", p, "Module %s does not define type %s", m->path->s, name->s);
    }
    if (more && name->s[0] >= 'A' && name->s[0] <= 'Z')
        fail_unknown(c, "TYPE_NOT_FOUND", p, "Type not found :", name->s);
    fail_unknown(c, "NAME_UNKNOWN", p, "Unknown identifier :", name->s);
}

/* ---- dotted paths ---- */

static bool is_declared_or_imported(const Scope *s, const Decl *d, const Atom *name) {
    if (d->mod == s->mod)
        return true;
    const Module *m = scope_imports(s);
    for (int i = m->imports.n - 1; i >= 0; i--) {
        if (m->imports.v[i].type == d && m->imports.v[i].name == name)
            return true;
    }
    return false;
}

/* Whether "d.name" means something. */
static bool has_static(Compiler *c, Decl *d, Atom *name) {
    if (d->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        if (t->k != TY_INST || t->i.d->k == D_PARAM)
            return true;
        d = t->i.d;
    }
    if (decl_static(c, d, name) || (!strcmp(name->s, "new") && d->k != D_ENUM))
        return true;
    return d->k == D_ABSTRACT && is_forwarded(d, ":forwardStatics", name);
}

/* What "Module.name" starts with: one of its own fields, another type of it or its main type with
 * that static field. *used becomes 2 when name itself is part of the type. */
static Decl *find_in_module(Compiler *c, Module *m, Atom *name, int *used) {
    if (m->statics && decl_static(c, m->statics, name))
        return m->statics;
    /* A module path names its subtype before a static of the main type.
     * A directly imported type has already had its static lookup in resolve_type_name(). */
    Decl *sub = lower_ident(name->s) ? NULL : find_module_type(m, name);
    if (sub && (!(sub->flags & DF_PRIVATE) || m == c->sc->mod || c->priv_access)) {
        *used = 2;
        return sub;
    }
    Decl *top = find_module_type(m, m->name);
    if (top) {
        ensure(c, top, PH_FIELDS);
        if (top->k != D_TYPEDEF && decl_static(c, top, name))
            return top;
    }
    if (sub) { /* private: found all the same, and refused by make_type_access() */
        *used = 2;
        return sub;
    }
    return top && has_static(c, top, name) ? top : NULL;
}

/* The path starts with an upper case name: a type in scope, or a module when the type does not have
 * the field that follows. *used receives the number of parts that make up the result. */
static Decl *resolve_type_name(Compiler *c, Expr **parts, int n, int *used) {
    Atom *name = parts[0]->name;
    Pos p = parts[0]->pos;
    *used = 1;
    Decl *d = resolve_name(c, c->sc, name, p);
    /* A build macro can emit A_Impl_.field from Context.getLocalClass().
     * The implementation class is private to A's module. Its statics live on A. */
    const size_t suffix = sizeof "_Impl_" - 1;
    if (!d && n > 1 && name->len > suffix && !strcmp(name->s + name->len - suffix, "_Impl_")) {
        Atom *base = atom_n(c->at, name->s, name->len - suffix);
        Decl *local = find_module_type(c->sc->mod, base);
        if (local && local->k == D_ABSTRACT && decl_static(c, local, parts[1]->name))
            return local;
    }
    if (d && d->k == D_PARAM && !meta_has(d->meta, ":const")) {
        /* a value is asked for: types of that name are looked at as well */
        Scope outside = *c->sc;
        outside.tps = NULL;
        Decl *type = resolve_name(c, &outside, name, p);
        if (type)
            d = type;
    }
    if (!d && macro_listens(c, MACRO_TYPE_NOT_FOUND) && macro_hook(c, MACRO_TYPE_NOT_FOUND, name))
        d = resolve_name(c, c->sc, name, p);
    if (n == 1)
        return d;

    /* a type known by this name has the field, or the nearest module of this name is asked */
    if (d && d->k == D_PARAM)
        return d;
    if (d && is_declared_or_imported(c->sc, d, name) && has_static(c, d, parts[1]->name))
        return d;
    Module *m = resolve_module(c, c->sc, name, p);
    if (!m)
        return d;
    Decl *found = find_in_module(c, m, parts[1]->name, used);
    if (!found)
        found = find_module_type(m, m->name);
    return found ? found : d;
}

/* The names of parts from..to with dots between them. */
static Atom *join_parts(Compiler *c, Expr **parts, int from, int to) {
    Atom *path = ATOM(c, "");
    for (int i = from; i <= to; i++)
        path = atom_join(c, path, ".", parts[i]->name);
    return path;
}

/* The declaration that "pack.Module" and the names after it start with; at is the index of the
 * module name. Another type of the module comes first, then the main type unless a field of the
 * module has the name that follows, then that field. The last type of a name counts. */
static Decl *pick_module_decl(Compiler *c, Module *m, Expr **parts, int n, int at, int *used) {
    Atom *next = at + 1 < n ? parts[at + 1]->name : NULL;
    Decl *top = NULL;
    for (int i = 0; i < m->types.n; i++) {
        if (m->types.v[i]->name == parts[at]->name)
            top = m->types.v[i];
    }
    Decl *sub = NULL;
    for (int i = 0; next && i < m->types.n; i++) {
        Decl *d = m->types.v[i];
        /* a private type gives way to a main type that could have a field of that name */
        bool hidden = top && top->k != D_TYPEDEF && d->flags & DF_PRIVATE && m != c->sc->mod &&
                      !c->priv_access;
        if (d->name == next && !hidden)
            sub = d;
    }
    if (sub) {
        *used = at + 2;
        return sub;
    }
    *used = at + 1;
    bool own_field = next && m->statics && decl_static(c, m->statics, next);
    if (top && !own_field)
        return top;
    return own_field ? m->statics : NULL;
}

/* The path starts with a package. NULL when no part is a type name, or when untyped code may still
 * mean something else; a path to a type that does not exist is an error. */
static Decl *resolve_packaged_type(Compiler *c, Expr **parts, int n, int *used) {
    int at = 0;
    while (at < n && lower_ident(parts[at]->name->s))
        at++;
    if (at == n)
        return NULL;

    Pos p = pos_union(parts[0]->pos, parts[at]->pos);
    Atom *path = join_parts(c, parts, 0, at);
    Module *m = load_module(c, path, p, false);
    if (!m && at >= 1 && !strcmp(parts[0]->name->s, "std")) {
        /* "std" stands for the root of all packages */
        path = join_parts(c, parts, 1, at);
        m = load_module(c, path, p, false);
    }
    if (!m && macro_listens(c, MACRO_TYPE_NOT_FOUND) && macro_hook(c, MACRO_TYPE_NOT_FOUND, path))
        m = load_module(c, path, p, false);
    if (m) {
        Decl *d = pick_module_decl(c, m, parts, n, at, used);
        if (d)
            return d;
        bool names_type = at + 1 < n && !lower_ident(parts[at + 1]->name->s);
        FAIL(c, "TYPE_NOT_FOUND", p, "Module %s does not define type %s", m->path->s,
             names_type ? parts[at + 1]->name->s : parts[at]->name->s);
    }
    Decl *d = visible_type(c->sc, path);
    if (d) {
        *used = at + 1;
        return d;
    }
    /* the package exists only as text: report the type that was meant */
    if (!c->untyped)
        fail_type_not_found(c, p, strncmp(path->s, "std.", 4) ? path->s : path->s + 4);
    return NULL;
}

/* A type named in an expression. Definitions stand for their target, types without a run-time
 * counterpart are refused. whole: nothing follows the type. */
static Acc make_type_access(Compiler *c, Decl *d, Pos p, int mode, bool whole) {
    if (d->k == D_PARAM) {
        if (!meta_has(d->meta, ":const") && !(d->flags & DF_CONST_PARAM))
            FAIL(c, "TYPE_NOT_FOUND", p,
                 "Only @:const type parameters on @:generic classes can be used as value");
        TExpr *e = tx(c, X_TYPE, d->self, p);
        e->d = d;
        return make_value_access(e, p);
    }
    if (d->flags & DF_PRIVATE && !(d->flags & DF_MODULE_FIELDS) && d->mod != c->sc->mod &&
        !c->priv_access && !(c->sc->cls && meta_has(c->sc->cls->meta, ":access")))
        FAIL(c, "PRIVATE_ACCESS", p, "Cannot access private type %s in module %s", d->name->s,
             d->mod->path->s);

    if (d->generic_build) {
        Type *t = macro_generic(c, d, ty_inst_monos(c, d), NULL, -1, c->sc, p);
        t = ty_follow(c, t);
        if (t->k != TY_INST && t->k != TY_DYN)
            FAIL(c, "INVALID_VALUE", p, "%s is not a value", decl_str(d));
        d = t->k == TY_DYN ? c->d_dynamic : t->i.d;
    }
    if (d->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        if (t->k == TY_INST && t->i.d->k != D_PARAM)
            d = t->i.d;
        else if (t->k == TY_DYN && d->flags & DF_STD)
            d = c->d_dynamic;
        else
            FAIL(c, "INVALID_VALUE", p, "%s is not a value", decl_str(d));
    }
    if (d == c->d_void)
        FAIL(c, "INVALID_VALUE", p, "Void is not a value");
    if (d->k == D_ABSTRACT && d->flags & DF_CORE && !meta_has(d->meta, ":runtimeValue"))
        FAIL(c, "INVALID_VALUE", p, "%s is not a value", decl_str(d));
    TExpr *e = type_type(c, d, p);
    if (whole && mode == MODE_SET && !c->op_target)
        FAIL(c, "ASSIGN_TARGET", p, "Invalid assign");
    return make_value_access(e, p);
}

/* The leading parts that name a value or type; *used receives how many there are. Values come
 * before types, see find_ident(). An upper case name is a type or module, a lower case one a
 * package. */
static Acc resolve_path_start(Compiler *c, Expr **parts, int n, int mode, WithType w, int *used) {
    bool alone = n == 1;
    Atom *name = parts[0]->name;
    Pos p = parts[0]->pos;
    if (!alone)
        w = WVAL;
    Acc a;
    *used = 1;
    if (find_ident(c, name, p, alone ? mode : MODE_GET, w, &a))
        return a;

    Decl *d = NULL;
    if (!lower_ident(name->s))
        d = resolve_type_name(c, parts, n, used);
    else if (!alone)
        d = resolve_packaged_type(c, parts, n, used);
    if (d && d->k == D_PARAM && c->untyped && !is_generic_param(c, d))
        d = NULL; /* just a name, for a target that has such parameters */
    if (d)
        return make_type_access(c, d, parts[*used - 1]->pos, mode, *used == n);

    *used = 1;
    if (!c->untyped)
        fail_unknown_ident(c, name, p, w, !alone);
    TExpr *e = tx(c, X_IDENT, ty_mono(c), p);
    e->s = name;
    return make_value_access(e, p);
}

/* a.b.C.d: the longest start that is a name of its own, then one field access per remaining part.
 * All parts but the last are read. */
static Acc resolve_dotted_path(Compiler *c, Expr **parts, int n, int mode, WithType w) {
    int used;
    Acc a = resolve_path_start(c, parts, n, mode, w, &used);
    for (int i = used; i < n; i++) {
        TExpr *host = acc_get(c, &a, WVAL);
        /* a function of a module is named by the whole path */
        bool whole = host->k == X_TYPE && host->d && host->d->flags & DF_MODULE_FIELDS;
        Pos np = whole ? parts[i]->pos : parts[i]->npos;
        a = field_access(c, host, parts[i]->name, parts[i]->pos, np, i == n - 1 ? mode : MODE_GET);
    }
    return a;
}

/* ---- reading ---- */

/* The field itself, without accessors. A member of an abstract is a static function that takes the
 * value; its receiver is still kept in e->a. */
static TExpr *make_field_expr(Compiler *c, Acc *a) {
    Field *f = a->f;
    TExpr *e = tx(c, X_FIELD, a->ft, a->p);
    e->fld = f;
    e->s = f->name;
    e->owner = a->od ? a->od : f->owner;
    if (!a->e) {
        e->flag = FA_STATIC;
        return e;
    }
    e->a = a->e;
    if (a->impl)
        e->flag = FA_STATIC;
    else
        e->flag = f->owner && f->owner->k != D_ABSTRACT ? FA_INST : FA_ANON;
    return e;
}

static TExpr **prepend_arg(Compiler *c, TExpr *first, TExpr **args, int n) {
    TExpr **v = arena_alloc(CA(c), sizeof *v * (size_t)(n + 1));
    v[0] = first;
    for (int i = 0; i < n; i++)
        v[i + 1] = args[i];
    return v;
}

static void check_keeps_this(Compiler *c, Field *f, Pos p, const char *message) {
    type_field_body(c, f);
    if (f->flags & FF_MOD_THIS)
        FAIL(c, "READ_ONLY", p, "%s", message);
}

/* A method that reassigns "this" writes back through its receiver. Which ones do is only known once
 * every body has been typed, so receivers that may be affected are noted in this_mods, see
 * check_receivers(). For a receiver that can never be written, the body of an inline method is
 * typed here to find out at once. */
void note_receiver(Compiler *c, Field *f, TExpr *self, Pos p) {
    bool final_local = self->k == X_LOCAL && self->v->is_final;
    bool final_field = self->k == X_FIELD && self->fld && self->fld->flags & FF_FINAL;
    if ((final_local || final_field) && f->meth == M_INLINE)
        check_keeps_this(c, f, p,
                         final_local ? "Cannot modify abstract value of final local"
                                     : "Cannot modify abstract value of final field");

    /* the result of a call or an operator is no place to write back to */
    TExpr *at = self;
    while (at->k == X_PAREN || (at->k == X_CAST && !at->d))
        at = at->a;
    bool place = at->k == X_LOCAL || at->k == X_FIELD || at->k == X_ARRAY || at->k == X_ENUM_PARAM;
    bool inlined_call = at->k == X_CALL && at->a->k == X_FIELD && at->a->fld &&
                        at->a->fld->meth == M_INLINE;
    if (f->meth == M_INLINE && f->name != ATOM(c, "new") && !place && !inlined_call)
        check_keeps_this(c, f, self->pos,
                         "Cannot modify the abstract value, store it into a local first");

    if (self->k == X_LOCAL) {
        ThisMod mod = {c->sc->field, f, self->v, p, self->v == c->this_var};
        VPUSH(CA(c), &c->this_mods, mod);
    } else if (final_field) {
        ThisMod mod = {c->sc->field, f, NULL, p, false};
        VPUSH(CA(c), &c->this_mods, mod);
    }
}

/* Operator functions may end with an optional position argument. Returns v itself, or a longer copy
 * with *n one higher. */
TExpr **add_pos(Compiler *c, Field *f, TExpr **v, int *n, Pos p) {
    Type *ft = ty_follow(c, field_type(c, f));
    int at = *n - (f->flags & FF_IMPL ? 1 : 0);
    if (ft->k != TY_FUN || ft->fn.n <= at || !pos_infos_type(c, ft->fn.a[at].t))
        return v;
    TExpr **longer = arena_alloc(CA(c), sizeof *longer * (size_t)(*n + 1));
    memcpy(longer, v, sizeof *longer * (size_t)*n);
    longer[(*n)++] = pos_infos(c, p);
    return longer;
}

/* Calls a member of an abstract, a static function whose first argument is the value. */
static TExpr *call_impl_method(Compiler *c, Field *f, TExpr *self, TExpr **args, int n, Type *ret,
                               Pos p) {
    TExpr *callee = tx(c, X_FIELD, field_type(c, f), p);
    callee->fld = f;
    callee->s = f->name;
    callee->flag = FA_STATIC;
    callee->owner = f->owner;
    int total = n + 1;
    TExpr **all = add_pos(c, f, prepend_arg(c, self, args, n), &total, p);
    TExpr *call = tx_call(c, callee, all, total, ret, p);
    call->flag = 1; /* first argument is an abstract receiver */
    note_receiver(c, f, self, p);
    return call;
}

/* Resolve a property accessor and its receiver for type substitution. NULL when there is none. */
static Field *find_accessor(Compiler *c, Acc *a, Atom *name, Type **owner) {
    *owner = NULL;
    if (a->impl) {
        Field *f = decl_member(c, a->od, name);
        if (!f)
            return decl_static(c, a->od, name);
        *owner = a->owner;
        return f;
    }
    if (!a->e)
        return a->od ? decl_static(c, a->od, name) : NULL;
    Type *t = ty_follow(c, a->e->t);
    if (t->k == TY_INST && t->i.d->k != D_ABSTRACT)
        return class_field(c, t, name, owner);
    return t->k == TY_ANON ? anon_field(t->an, name) : NULL;
}

/* The type a setter asks its argument for when that differs from the property's, or NULL when the
 * property decides. The result of the assignment always has the property's type. *arg receives the
 * name of the parameter. *loose is set for undeclared platform setters, which take any argument. */
static Type *setter_input(Compiler *c, Acc *a, Atom **arg, bool *loose) {
    Type *owner;
    Atom *name = ATOM(c, hx_join(c->k, "set_", a->f->name->s, ""));
    Field *f = find_accessor(c, a, name, &owner);
    if (!f) {
        *loose = !a->impl && a->e;
        return NULL;
    }
    if (f->kind != F_METHOD || f->meth == M_MACRO || f->overloads.n ||
        f->flags & (FF_OVERLOAD | FF_GENERIC))
        return NULL;
    Type *declared = ty_follow(c, field_type(c, f));
    if (declared->k != TY_FUN || declared->fn.n != 1)
        return NULL;
    if (!a->impl && a->e && f->owner && (f->owner->flags & DF_STD) &&
        ty_is_dyn(c, declared->fn.a[0].t)) {
        *loose = true;
        return NULL;
    }
    /* still to be inferred: the property decides */
    if (ty_follow(c, declared->fn.a[0].t)->k == TY_MONO ||
        ty_follow(c, field_type(c, a->f))->k == TY_MONO)
        return NULL;

    Type *seen = ty_follow(c, field_type_in(c, f, owner));
    int mark = trail_mark(c);
    /* equal without settling anything */
    bool same = ty_eq(c, seen->fn.a[0].t, a->ft, EQ_STRICT) && trail_mark(c) == mark;
    trail_undo(c, mark);
    if (same)
        return NULL;
    Type *ft = f->params.n ? ty_follow(c, inst_method(c, f, owner)) : seen;
    bool takes = ty_unify_step(c, a->ft, ft->fn.a[0].t, true);
    trail_undo(c, mark);
    if (!takes) {
        check_setter(c, a->f);
        return NULL;
    }
    *arg = ft->fn.a[0].name;
    return ft->fn.a[0].t;
}

/* Calls get_x(), or set_x(value) when set. Without a declaration the accessor is looked up in the
 * object at run time. */
static TExpr *call_accessor(Compiler *c, Acc *a, bool set, TExpr *value, Pos p) {
    Atom *name = ATOM(c, hx_join(c->k, set ? "set_" : "get_", a->f->name->s, ""));
    int nargs = value ? 1 : 0;
    Type *owner;
    Field *f = find_accessor(c, a, name, &owner);
    if (a->impl && f && (f->flags & FF_IMPL))
        return call_impl_method(c, f, a->e, &value, nargs, a->ft, p);

    TExpr *callee;
    if (f) {
        Acc method = *a;
        method.f = f;
        method.ft = field_type_in(c, f, owner);
        method.owner = owner;
        method.od = owner ? owner->i.d : a->od;
        callee = make_field_expr(c, &method);
        if (a->super)
            callee->flag2 = CALL_SUPER;
    } else {
        if (a->impl || !a->e)
            fail_unknown(c, "INVALID_ACCESS", p, "Could not resolve accessor", name->s);
        callee = tx(c, X_FIELD, c->t_dyn, p);
        callee->s = name;
        callee->a = a->e;
        callee->flag = FA_ANON;
    }
    TExpr **args = arena_alloc(CA(c), sizeof *args);
    args[0] = value;
    return tx_call(c, callee, args, nargs, a->ft, p);
}

/* @:op(a.b) macro functions receive the object, the name and what is assigned */
static TExpr *call_resolve_macro(Compiler *c, Acc *a, Expr *value, Pos p) {
    Expr *name = mk_expr(c->k, E_STRING, a->npos);
    name->name = a->name;
    ExprVec args = {0};
    VPUSH(CA(c), &args, name);
    if (value)
        VPUSH(CA(c), &args, value);
    return macro_call(c, a->f, &args, a->e, WVAL, p);
}

/* The value of an inline variable stands where the variable was, or NULL when it has none yet. The
 * name is kept for messages, and for literals the variable itself. */
static TExpr *read_inline_constant(Compiler *c, Acc *a) {
    Field *f = a->f;
    TExpr *value = const_of(c, f, a->npos);
    if (!value)
        return NULL;
    warn_used(c, f, a->p);
    TExpr *e = copy_with_type(c, value, a->ft);
    e->pos = a->p;
    e->owner = f->owner;
    e->s2 = f->name;
    if (is_literal(e))
        e->fld = f;
    return e;
}

static TExpr *read_field(Compiler *c, Acc *a) {
    Field *f = a->f;
    check_readable(c, a);
    if (uses_accessor(c, a, false))
        return call_accessor(c, a, false, NULL, a->p);
    if (f->kind == F_VAR && f->read == ACC_INLINE) {
        TExpr *constant = read_inline_constant(c, a);
        if (constant)
            return constant;
    }
    if (a->impl && f->kind == F_METHOD)
        return impl_closure(c, a);
    return make_field_expr(c, a);
}

/* Calls the function behind @:op(a.b) with the name of the field. */
static TExpr *read_resolved(Compiler *c, Acc *a) {
    TExpr *args[1] = {tx_str(c, a->name, a->npos)};
    Type *ft = ty_follow(c, a->ft);
    if (a->f->meth == M_MACRO && !c->is_macro)
        return call_resolve_macro(c, a, NULL, a->p);
    if (is_nested_macro(c, a->f))
        return make_macro_stub(c, a->p);
    if (a->f->flags & FF_IMPL)
        return call_impl_method(c, a->f, a->e, args, 1, ft->fn.ret, a->p);
    int total = 2;
    TExpr **all = add_pos(c, a->f, prepend_arg(c, a->e, args, 1), &total, a->p);
    return tx_call(c, tx_static(c, a->f, a->p), all, total, ft->fn.ret, a->p);
}

/* The value of what was found. */
TExpr *acc_get(Compiler *c, Acc *a, WithType w) {
    (void)w;
    switch (a->k) {
    case A_EXPR:
        return a->e;
    case A_DYNFIELD: {
        TExpr *e = tx(c, X_FIELD, a->ft, a->p);
        e->a = a->e;
        e->s = a->name;
        e->flag = FA_DYN;
        return e;
    }
    case A_FIELD:
        return read_field(c, a);
    case A_EXT: {
        /* value.method becomes a closure over value */
        TExpr *fn = tx_static(c, a->f, a->p);
        fn->t = a->ft;
        return bind_first(c, fn, a->e, a->ft, a->p);
    }
    case A_ABSARR:
        return type_array_abs(c, a->e->t, a->e, a->idx, NULL, a->p);
    case A_RESOLVE:
        return read_resolved(c, a);
    }
    return a->e;
}

/* function(rest) return f(first, rest) with first evaluated now. fe is f, ft its type. */
TExpr *bind_first(Compiler *c, TExpr *fe, TExpr *first, Type *ft, Pos p) {
    Type *t = ty_follow(c, ft);
    TExpr *decl = NULL;
    TExpr *value = first;
    if (first->k != X_THIS)
        value = temp_var(c, first, &decl);

    TFunc *fn = ANEW(CA(c), TFunc);
    fn->depth = (c->fn ? c->fn->depth : 0) + 1;
    fn->nargs = t->fn.n - 1;
    fn->ret = t->fn.ret;
    fn->args = arena_alloc(CA(c), sizeof *fn->args * (size_t)t->fn.n);
    if (value->k == X_THIS) {
        fn->uses_this = true;
        mark_this_used(c);
    }
    if (value->k == X_LOCAL) {
        value = tx_local(c, value->v, p);
        value->t = first->t;
        value->v->captured = true;
    }

    TExpr **args = arena_alloc(CA(c), sizeof *args * (size_t)t->fn.n);
    args[0] = value;
    for (int i = 1; i < t->fn.n; i++) {
        const TArg *param = &t->fn.a[i];
        Var *v = new_var(c, param->name ? param->name : ATOM(c, "a"), param->t, p);
        v->fdepth = fn->depth;
        v->is_arg = v->declared = true;
        fn->args[i - 1].v = v;
        fn->args[i - 1].opt = param->opt;
        /* not tx_local(): the variable belongs to the new function and is not captured */
        TExpr *read = tx(c, X_LOCAL, v->type, p);
        read->v = v;
        args[i] = read;
    }
    TExpr *call = tx_call(c, fe, args, t->fn.n, t->fn.ret, p);
    if (fe->fld && fe->fld->flags & FF_IMPL)
        call->flag = 1;
    fn->body = call;
    if (!is_void(c, t->fn.ret)) {
        fn->body = tx(c, X_RETURN, c->t_dyn, p);
        fn->body->a = call;
    }

    TExpr *closure = tx(c, X_FUNC, ty_fun(c, t->fn.a + 1, t->fn.n - 1, t->fn.ret), p);
    closure->fn = fn;
    if (!decl)
        return closure;
    TExpr **both = arena_alloc(CA(c), sizeof *both * 2);
    both[0] = decl;
    both[1] = closure;
    return tx_block(c, both, 2, closure->t, p);
}

/* A member of an abstract as a function value, bound to its receiver. */
TExpr *impl_closure(Compiler *c, Acc *a) {
    Type *t = ty_follow(c, a->ft);
    TArg *args = arena_alloc(CA(c), sizeof *args * (size_t)(t->fn.n + 1));
    args[0].name = ATOM(c, "this");
    args[0].t = a->e->t;
    memcpy(args + 1, t->fn.a, sizeof *args * (size_t)t->fn.n);
    Type *full = ty_fun(c, args, t->fn.n + 1, t->fn.ret);
    TExpr *fn = tx_static(c, a->f, a->p);
    fn->t = full;
    return bind_first(c, fn, a->e, full, a->p);
}

/* ---- arguments ---- */

bool pos_infos_type(Compiler *c, Type *t) {
    for (int i = 0; i < 20; i++) {
        t = ty_resolve(t);
        if (t->k != TY_INST)
            return false;
        if (same_type_path(t->i.d, "haxe.PosInfos"))
            return true;
        if (t->i.d == c->d_null)
            t = t->i.p[0];
        else if (t->i.d->k == D_TYPEDEF)
            t = ty_expand_typedef(c, t);
        else
            return false;
    }
    return false;
}

/* The class name a position reports; for an abstract the class that holds its functions. */
static const char *pos_class_name(Compiler *c, const Decl *d) {
    if (!d)
        return "";
    if (d->k != D_ABSTRACT)
        return d->path->s;
    const Module *m = d->mod;
    return hx_sprintf(c->k, "%s%s_%s.%s_Impl_", m->pack->s, m->pack->len ? "." : "", m->name->s,
                      d->name->s);
}

/* The structure a haxe.PosInfos argument receives when the call leaves it out. */
TExpr *pos_infos(Compiler *c, Pos p) {
    static const char *const names[] = {"fileName", "lineNumber", "className", "methodName"};
    TExpr *e = tx(c, X_OBJECT, NULL, p);
    Type *t = ty_anon(c, AS_CLOSED);
    e->nargs = 4;
    e->args = arena_alloc(CA(c), sizeof *e->args * 4);
    e->names = arena_alloc(CA(c), sizeof *e->names * 4);
    for (int i = 0; i < 4; i++) {
        e->names[i] = ATOM(c, names[i]);
        Type *field = i == 1 ? c->t_int : c->t_string;
        VPUSH(CA(c), &t->an->f, new_field(c, e->names[i], field, p, F_VAR));
    }
    Decl *d = c->sc->cls;
    const char *cls = pos_class_name(c, d);
    /* the name within the class path when that is a full path, otherwise the way it was given */
    bool as_asked = !c->is_macro && p.f->asked && *p.f->path == '/';
    e->args[0] = tx_str(c, ATOM(c, as_asked ? p.f->asked : p.f->path), p);
    e->args[1] = tx_int(c, src_line(p.f, p.lo), p);
    e->args[2] = tx_str(c, ATOM(c, cls), p);
    const char *method = cur_method(c);
    if (d && d->k == D_ABSTRACT && !strcmp(method, "new"))
        method = "_new";
    e->args[3] = tx_str(c, ATOM(c, method), p);
    e->t = t;
    return e;
}

/* What an optional parameter without an argument receives: null, or the position of the call. */
static TExpr *make_skipped_arg(Compiler *c, Type *t, Pos p) {
    if (pos_infos_type(c, t))
        return pos_infos(c, p);
    TExpr *e = tx_null(c, p);
    e->t = ty_null(c, t);
    check_value(c, e);
    return e;
}

/* from is the first parameter of ft without an argument. */
static _Noreturn void fail_not_enough_args(Compiler *c, Type *ft, int from, Pos p) {
    Buf b;
    buf_init(&b, c->k->mem);
    buf_puts(&b, "Not enough arguments, expected ");
    bool first = true;
    for (int i = from; i < ft->fn.n; i++) {
        const TArg *param = &ft->fn.a[i];
        if (param->opt && pos_infos_type(c, param->t))
            continue;
        if (!first)
            buf_puts(&b, ", ");
        first = false;
        buf_puts(&b, param->name && param->name->len ? param->name->s : "");
        buf_puts(&b, ":");
        buf_puts(&b, short_type(c, param->t));
    }
    /* FAIL does not return: the text moves to the arena before the buffer is freed */
    char *s = arena_strndup(CA(c), buf_cstr(&b), strlen(buf_cstr(&b)));
    buf_free(&b);
    FAIL(c, "CALL_ARITY", p, "%s", s);
}

const char *short_type(Compiler *c, Type *t) {
    return ty_str(c, t);
}

/* e is the first argument that no parameter takes. */
_Noreturn static void fail_too_many_args(Compiler *c, const Expr *e) {
    if (e->k == E_MACRO && e->a)
        e = e->a;
    FAIL(c, "CALL_ARITY", e->pos, "Too many arguments");
}

static TExpr *type_arg_as(Compiler *c, Expr *e, Type *t) {
    TExpr *x = type_expr(c, e, WTYPE(t));
    x = coerce_raise(c, x, t, e->k == E_MACRO ? x->pos : e->pos);
    check_value(c, x);
    return x;
}

/* ---- speculative typing ---- */

/* What typing an expression changes in the compiler and a failed attempt has to put back. A new
 * piece of expression state in Compiler belongs here as well. A nested switch replaces the
 * null_places vector. For the other stacks only the previous length is needed. */
typedef struct TyperState {
    Scope *sc;
    FnCtx *fn;
    Local *locals;
    Type *this_type;
    Var *this_var;
    Atom *arg_name;
    int core_depth;
    int trail; /* mark of the type bindings, see trail_undo() */
    int ustack, estack, vstack, astack;
    int depth_typing, bypass, importing;
    bool in_loop, saw_return; /* of fn */
    Pos this_at;
    int macro_depth, generic_depth, struct_depth;
    int null_pattern_count;
    bool in_default, no_dyn_cast, folding, fn_value_ok;
    bool op_target, any_params, has_catch_all, reflect_expr;
    ExprVec *new_args;
    NullPlaces null_places;
    int cast_fields, open_monos, literals, open_vars;
    bool untyped, priv_access, eq_under;
    bool arg_opt, arg_shown;
    int trying;
} TyperState;

static TyperState save_typer_state(Compiler *c) {
    return (TyperState){
        .sc = c->sc,
        .fn = c->fn,
        .locals = c->locals,
        .this_type = c->this_type,
        .this_var = c->this_var,
        .arg_name = c->arg_name,
        .core_depth = c->k->depth,
        .trail = trail_mark(c),
        .ustack = c->ustack.n,
        .estack = c->estack.n,
        .vstack = c->vstack.n,
        .astack = c->astack.n,
        .depth_typing = c->depth_typing,
        .bypass = c->bypass,
        .importing = c->importing,
        .in_loop = c->fn ? c->fn->in_loop : false,
        .saw_return = c->fn && c->fn->saw_return,
        .this_at = c->fn ? c->fn->this_at : (Pos){0},
        .macro_depth = c->macro_depth,
        .generic_depth = c->generic_depth,
        .struct_depth = c->struct_depth,
        .null_pattern_count = c->null_pattern_count,
        .in_default = c->in_default,
        .no_dyn_cast = c->no_dyn_cast,
        .folding = c->folding,
        .fn_value_ok = c->fn_value_ok,
        .op_target = c->op_target,
        .any_params = c->any_params,
        .has_catch_all = c->has_catch_all,
        .reflect_expr = c->reflect_expr,
        .new_args = c->new_args,
        .null_places = c->null_places,
        .cast_fields = c->cast_fields.n,
        .open_monos = c->open_monos.n,
        .literals = c->literals.n,
        .open_vars = c->open_vars.n,
        .untyped = c->untyped,
        .priv_access = c->priv_access,
        .eq_under = c->eq_under,
        .arg_opt = c->arg_opt,
        .arg_shown = c->arg_shown,
        .trying = c->trying,
    };
}

/* Marks the diagnostic as seen. What was learned about types meanwhile stays. */
static void restore_typer_state(Compiler *c, const TyperState *s) {
    c->sc = s->sc;
    c->fn = s->fn;
    c->locals = s->locals;
    c->this_type = s->this_type;
    c->this_var = s->this_var;
    c->arg_name = s->arg_name;
    c->k->depth = s->core_depth;
    c->ustack.n = s->ustack;
    c->estack.n = s->estack;
    c->vstack.n = s->vstack;
    c->astack.n = s->astack;
    c->depth_typing = s->depth_typing;
    c->bypass = s->bypass;
    if (c->fn) {
        c->fn->in_loop = s->in_loop;
        c->fn->saw_return = s->saw_return;
        c->fn->this_at = s->this_at;
    }
    c->macro_depth = s->macro_depth;
    c->generic_depth = s->generic_depth;
    c->struct_depth = s->struct_depth;
    c->null_pattern_count = s->null_pattern_count;
    c->in_default = s->in_default;
    c->no_dyn_cast = s->no_dyn_cast;
    c->folding = s->folding;
    c->fn_value_ok = s->fn_value_ok;
    c->op_target = s->op_target;
    c->any_params = s->any_params;
    c->has_catch_all = s->has_catch_all;
    c->reflect_expr = s->reflect_expr;
    c->new_args = s->new_args;
    c->null_places = s->null_places;
    c->cast_fields.n = s->cast_fields;
    c->open_monos.n = s->open_monos;
    c->literals.n = s->literals;
    c->open_vars.n = s->open_vars;
    c->untyped = s->untyped;
    c->importing = s->importing;
    c->priv_access = s->priv_access;
    c->eq_under = s->eq_under;
    c->arg_opt = s->arg_opt;
    c->arg_shown = s->arg_shown;
    c->trying = s->trying;
    c->k->diag.set = false;
}

/* Puts the tentative errors from `mark` on in front of the one being raised, if there is one. */
static void gather_tentative(Compiler *c, int mark, bool raised) {
    Core *k = c->k;
    for (int i = k->tentative.n - 1; i >= mark; i--) {
        Diag *rest = NULL;
        if (raised) {
            rest = ANEW(CA(c), Diag);
            *rest = k->diag;
        }
        k->diag = k->tentative.v[i];
        k->diag.next = rest;
        raised = true;
    }
    k->tentative.n = mark;
}

/* Run fn under protection. On failure the typer state is rolled back and the diagnostic stays
 * readable in c->k->diag. An error that recover() went on after makes the attempt fail as well.
 * s and mark are not changed after setjmp, so they need no volatile. */
bool attempt(Compiler *c, void (*fn)(Compiler *, void *), void *ud) {
    const TyperState s = save_typer_state(c);
    const int mark = c->k->tentative.n;
    ErrFrame fr;
    TRY_BEGIN(c, fr);
    if (mem_setjmp(fr.jb) == 0) {
        c->trying++;
        fn(c, ud);
        c->trying--;
        TRY_END(c, fr);
        if (c->k->tentative.n == mark)
            return true;
        gather_tentative(c, mark, false);
    } else {
        TRY_END(c, fr);
        gather_tentative(c, mark, true);
        /* A probe may force a field body or a conversion declaration. Its errors cannot be rolled
         * back with the candidate expression. */
        if (c->depth_typing > s.depth_typing)
            hx_rethrow(c->k);
    }
    restore_typer_state(c, &s);
    trail_undo(c, s.trail);
    return false;
}

/* ---- going on after an error ---- */

/* Macros are told about the first error, and code of the macro side has to be sound to run. */
bool can_go_on(const Compiler *c) {
    return !c->is_macro && !c->k->caught && !(c->mac && c->mac->cur);
}

static bool has_error(const Diags *list, const Diag *d) {
    for (int i = 0; i < list->n; i++) {
        const Diag *q = &list->v[i];
        if (q->pos.f == d->pos.f && q->pos.lo == d->pos.lo && q->pos.hi == d->pos.hi &&
            !strcmp(q->msg, d->msg))
            return true;
    }
    return false;
}

/* Adds an error and those found with it, each once per place and text. */
void add_errors(Core *k, Diags *list, const Diag *d) {
    for (; d; d = d->next) {
        bool quiet = d->follows && list == &k->errors && list->n;
        if (!quiet && !has_error(list, d))
            VPUSH(&k->arena, list, *d);
    }
}

_Noreturn void fail_unknown(Compiler *c, const char *code, Pos p, const char *text,
                            const char *name) {
    NAME_ARGUMENT(c);
    hx_describe(c->k, code, p, "%s %s", text, name);
    for (int i = 0; i < c->lost_names.n; i++)
        c->k->diag.follows |= !strcmp(c->lost_names.v[i]->s, name);
    hx_rethrow(c->k);
}

/* Notes the error in c->k->diag, which counts as seen. */
static void note_error(Compiler *c) {
    c->k->diag.set = false;
    c->ue.n = 0;
    add_errors(c->k, c->trying ? &c->k->tentative : &c->k->errors, &c->k->diag);
}

/* Runs fn, which works on one part of the program that others do not build on. An error in it is
 * noted, the result is false and the caller goes on with the next part, so that one compilation
 * finds the mistakes of all of them. The error goes on to the top when it has left a declaration
 * half done: what follows would only complain about that.
 * s and unfinished are not changed after setjmp, so they need no volatile. */
bool recover(Compiler *c, void (*fn)(Compiler *, void *), void *ud) {
    if (!can_go_on(c)) {
        fn(c, ud);
        return true;
    }
    const TyperState s = save_typer_state(c);
    const int unfinished = c->k->unfinished;
    ErrFrame fr;
    TRY_BEGIN(c, fr);
    if (mem_setjmp(fr.jb) == 0) {
        fn(c, ud);
        TRY_END(c, fr);
        return true;
    }
    TRY_END(c, fr);
    if (c->k->unfinished > unfinished || !strcmp(c->k->diag.code, "LIMIT"))
        hx_rethrow(c->k);
    const bool saw_return = c->fn && c->fn == s.fn && c->fn->saw_return;
    restore_typer_state(c, &s);
    if (saw_return)
        c->fn->saw_return = true;
    note_error(c);
    return false;
}

void go_on_or_leave(Compiler *c) {
    if (!can_go_on(c))
        hx_rethrow(c->k);
    note_error(c);
}

/* A declaration is worked on whatever expression has asked for it, so errors in it are no longer
 * part of an attempt. Returns what end_declaration() takes. */
int begin_declaration(Compiler *c) {
    int trying = c->trying;
    c->trying = 0;
    c->k->unfinished++;
    return trying;
}

void end_declaration(Compiler *c, int trying) {
    c->k->unfinished--;
    c->trying = trying;
}

typedef struct ArgTry {
    Expr *e;
    Type *t;
    TExpr *out;
} ArgTry;

static void try_arg(Compiler *c, void *ud) {
    ArgTry *a = ud;
    a->out = type_arg_as(c, a->e, a->t);
}

/* Failures inside a nested call are final and never trigger argument skipping. */
static bool is_final_failure(const char *code) {
    return !strcmp(code, "CALL_ARITY") || !strcmp(code, "TYPE_NOT_FOUND") ||
           !strcmp(code, "LIMIT") || !strncmp(code, "PARSE", 5);
}

static bool is_rest_type(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    return t->k == TY_INST && same_type_path(t->i.d, "haxe.Rest");
}

/* The arguments from..args->n-1 become the array for a rest parameter of type rest. "...list"
 * passes a list on as it is, but only alone. */
static TExpr *type_rest_args(Compiler *c, ExprVec *args, int from, Type *rest, Pos p) {
    int nargs = args->n;
    Type *element = ty_follow(c, rest)->i.p[0];
    TExpr *list = tx(c, X_ARRAYDECL, ty_inst1(c, c->d_array, element), p);
    if (from == nargs - 1 && args->v[from]->k == E_UNOP && args->v[from]->op == OP_SPREAD) {
        TExpr *spread = type_expr(c, args->v[from]->a, WTYPE(rest));
        return coerce_raise(c, spread, rest, args->v[from]->pos);
    }

    list->args = arena_alloc(CA(c), sizeof *list->args * (size_t)(nargs - from + 1));
    /* the values agree on a type first when none is known */
    bool open = ty_follow(c, element)->k == TY_MONO && nargs > from;
    Pos all = p;
    if (nargs > from) {
        all = args->v[from]->pos;
        all.hi = args->v[nargs - 1]->pos.hi;
    }
    for (int i = from; i < nargs; i++) { /* before any of them is typed */
        if (args->v[i]->k == E_UNOP && args->v[i]->op == OP_SPREAD)
            FAIL(c, "TYPE_MISMATCH", args->v[i]->pos,
                 "Cannot spread arguments with additional rest arguments");
    }
    for (int i = from; i < nargs; i++) {
        TExpr *value;
        if (open) {
            value = type_expr(c, args->v[i], WVAL);
            check_value(c, value);
        } else {
            value = type_arg_as(c, args->v[i], element);
        }
        list->args[list->nargs++] = value;
    }
    if (open) {
        Type *common = min_type(c, list->args, list->nargs, p, true);
        if (!ty_unify(c, common, element)) {
            c->ue.n = 0;
            unify_fail(c, ty_inst1(c, c->d_array, common), rest, all);
        }
        for (int i = 0; i < list->nargs; i++)
            list->args[i] = coerce(c, list->args[i], element, list->args[i]->pos);
    }
    /* Eval converts a packed array exactly like a spread array.
     * Keep the implicit conversion visible to inline checks. */
    return coerce_raise(c, list, rest, all);
}

/* No arguments are left for the parameters from i on. True when one of them needs a value all the
 * same; plain optional ones at the end are left out of the call. */
static bool needs_trailing_args(Compiler *c, Type *ft, int i, Pos p) {
    bool need = false;
    for (int j = i; j < ft->fn.n; j++) {
        const TArg *param = &ft->fn.a[j];
        if (!param->opt && !is_rest_type(c, param->t))
            fail_not_enough_args(c, ft, i, p);
        if (param->opt && is_void(c, param->t))
            FAIL(c, "INVALID_VALUE", p, "Cannot use Void as value");
        need |= !param->opt || pos_infos_type(c, param->t) || is_rest_type(c, param->t);
    }
    return need;
}

static _Noreturn void rethrow_diag(Compiler *c, const Diag *d) {
    c->k->diag = *d;
    hx_rethrow(c->k);
}

/* Type arguments against a function type, inserting nulls for skipped optional ones. An optional
 * parameter is skipped when its argument does not fit and enough parameters are left for the
 * others. If the call fails later on, the first of those misfits is the error to report. *nout
 * receives the length of the result. c->arg_* describe the argument at hand for messages. */
TExpr **call_args(Compiler *c, ExprVec *args, Type *ft, int *nout, Pos p, const char *what) {
    (void)what;
    ft = ty_follow(c, ft);
    int nparams = ft->fn.n, nargs = args->n;
    TExpr **out = arena_alloc(CA(c), sizeof *out * (size_t)(nparams + nargs + 1));
    int n = 0;
    int next = 0; /* the first argument that no parameter has taken yet */
    Diag first_skip = {0};
    Atom *outer_name = c->arg_name;
    bool outer_opt = c->arg_opt, outer_shown = c->arg_shown;
    c->arg_shown = false;

    for (int i = 0; i < nparams; i++) {
        TArg *param = &ft->fn.a[i];
        bool rest = is_rest_type(c, param->t);
        c->arg_name = param->name;
        c->arg_opt = param->opt && !rest;
        if (i == nparams - 1 && rest) {
            out[n++] = type_rest_args(c, args, next, param->t, p);
            next = nargs;
            continue;
        }
        if (next >= nargs) {
            if (!param->opt) {
                if (first_skip.set)
                    rethrow_diag(c, &first_skip);
                fail_not_enough_args(c, ft, i, p);
            }
            if (!needs_trailing_args(c, ft, i, p))
                break;
            out[n++] = make_skipped_arg(c, param->t, p);
            continue;
        }

        bool may_skip = param->opt && nargs - next < nparams - i;
        if (!may_skip && !first_skip.set) {
            out[n++] = type_arg_as(c, args->v[next++], param->t);
            continue;
        }
        ArgTry t = {args->v[next], param->t, NULL};
        if (attempt(c, try_arg, &t)) {
            out[n++] = t.out;
            next++;
            continue;
        }
        if (!may_skip)
            rethrow_diag(c, &first_skip);
        if (is_final_failure(c->k->diag.code)) {
            c->k->diag.set = true;
            hx_rethrow(c->k);
        }
        if (!first_skip.set) {
            first_skip = c->k->diag;
            first_skip.set = true;
        }
        out[n++] = make_skipped_arg(c, param->t, p);
    }
    if (next < nargs) {
        if (first_skip.set)
            rethrow_diag(c, &first_skip);
        fail_too_many_args(c, args->v[next]);
    }
    c->arg_name = outer_name;
    c->arg_shown = outer_shown;
    c->arg_opt = outer_opt;
    *nout = n;
    return out;
}

/* ---- what an inlined call is ----
 *
 * The code of an inline function takes the place of its call, and the type of its last expression
 * takes the place of the declared type. That is visible in one case: a function declared to return
 * V may end with a Null<V>. */

/* How often a variable, or `this` when there is none, is read. In a loop once is twice. */
static int count_reads(TExpr *e, const Var *v) {
    if (!e)
        return 0;
    if (v ? e->k == X_LOCAL && e->v == v : e->k == X_THIS)
        return 1;
    if (e->k == X_FUNC)
        return count_reads(e->fn->body, v);
    int n = 0;
    for (int i = 0, count = child_count(e); i < count; i++)
        n += count_reads(iter_children(e, i), v);
    return e->k == X_WHILE ? 2 * n : n;
}

static bool is_plain_variable(const TExpr *e) {
    return e->k == X_FIELD && e->fld && e->fld->kind == F_VAR && e->fld->read != ACC_CALL;
}

/* A variable, or a chain of fields that starts with one. Reading it runs no code. */
static bool is_plain_read(TExpr *e) {
    while (e->k == X_PAREN || (e->a && is_plain_variable(e)))
        e = e->a;
    return e->k == X_LOCAL || e->k == X_THIS || e->k == X_TYPE || (!e->a && is_plain_variable(e));
}

/* Does the argument take the place of the parameter, without a variable of its own? v is NULL for
 * the receiver. */
static bool replaces_param(TExpr *arg, const Var *v, TExpr *body) {
    while (arg->k == X_PAREN)
        arg = arg->a;
    if (v && v->mutated)
        return false;
    if (arg->k == X_INT || arg->k == X_FLOAT || arg->k == X_STRING || arg->k == X_BOOL)
        return true;
    if (v && v->captured)
        return false;
    if (arg->k == X_LOCAL || arg->k == X_THIS || arg->k == X_TYPE || arg->k == X_SUPER)
        return true;
    return is_plain_read(arg) && count_reads(body, v) <= 1;
}

static bool returns_value(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_RETURN)
        return e->a != NULL;
    for (int i = 0, count = child_count(e); i < count; i++) {
        if (returns_value(iter_children(e, i)))
            return true;
    }
    return false;
}

/* May the value a body ends with be null, going by its own type rather than the declared one?
 * args are the n arguments of the call; a parameter counts with the type of its argument. */
static bool ends_nullable(Compiler *c, TExpr *e, TFunc *fn, TExpr **args, int n) {
    while (e && (e->k == X_PAREN || e->k == X_RETURN))
        e = e->a;
    if (!e || e->k == X_NULL)
        return false;
    if (e->k == X_BLOCK && e->nargs) {
        for (int i = 0; i < e->nargs - 1; i++) {
            /* "if (x) return y;" on the way ends the function as well */
            TExpr *item = e->args[i];
            if (item->k == X_IF && !item->c && returns_value(item->b) &&
                ends_nullable(c, item->b, fn, args, n))
                return true;
        }
        return ends_nullable(c, e->args[e->nargs - 1], fn, args, n);
    }

    bool statement = is_void(c, e->t); /* its branches decide */
    if (statement && e->k == X_IF) {
        return e->c &&
               (ends_nullable(c, e->b, fn, args, n) || ends_nullable(c, e->c, fn, args, n));
    }
    if (statement && e->k == X_SWITCH) {
        for (int i = 0; i < e->ncases; i++) {
            if (ends_nullable(c, e->cases[i].body, fn, args, n))
                return true;
        }
        return e->c && ends_nullable(c, e->c, fn, args, n);
    }
    if (statement && e->k == X_TRY) {
        for (int i = 0; i < e->ncases; i++) {
            if (ends_nullable(c, e->catches[i].body, fn, args, n))
                return true;
        }
        return ends_nullable(c, e->a, fn, args, n);
    }

    if (e->k == X_LOCAL) {
        for (int i = 0; i < fn->nargs && i < n; i++) {
            if (fn->args[i].v == e->v)
                return ty_is_null(c, args[i]->t);
        }
    }
    if (!ty_is_null(c, e->t))
        return false;
    /* only when it is the declared type apart from the Null */
    Type *inner = ty_follow(c, e->t);
    Type *ret = ty_follow(c, fn->ret);
    if (inner->k == TY_MONO || (inner->k == TY_INST && inner->i.d->k == D_PARAM))
        return false;
    int mark = trail_mark(c);
    bool same = ty_eq(c, inner, ret, EQ_STRICT);
    trail_undo(c, mark);
    return same;
}

/* The inline function that call e is replaced with, or NULL. f is NULL when a local function is
 * called. */
static TFunc *find_inlined_function(Compiler *c, TExpr *e, const Field *f) {
    if (f) {
        bool library = f->owner && f->owner->flags & DF_STD;
        if (f->meth != M_INLINE || library || !f->expr || f->expr->k != X_FUNC)
            return NULL;
        return f->expr->fn;
    }
    if (e->a->k != X_LOCAL || !e->a->v->is_inline)
        return NULL;
    TFunc *fn = e->a->v->inl;
    /* its break and continue may mean a loop around the function being typed */
    if (fn && fn->jumps && c->fn && c->fn->loop_around && !c->fn->in_loop)
        c->fn->fn->jumps = true;
    return fn;
}

/* Gives call e the type Null<V> when the inline function it stands for is declared as V and ends
 * with a value that may be null. An argument that needs a variable of its own brings the declared
 * type back. */
static TExpr *widen_inline_result(Compiler *c, TExpr *e, const Field *f) {
    if (e->k != X_CALL)
        return e;
    TFunc *fn = find_inlined_function(c, e, f);
    if (!fn || !fn->body || ty_is_null(c, e->t))
        return e;
    Type *ret = ty_follow(c, fn->ret);
    if (ret->k == TY_DYN || ret->k == TY_MONO || is_void(c, ret))
        return e;

    bool has_receiver = f && e->a->k == X_FIELD && !(f->flags & (FF_STATIC | FF_IMPL));
    TExpr *host = has_receiver ? e->a->a : NULL;
    if (host && !replaces_param(host, NULL, fn->body))
        return e;
    if (e->nargs > fn->nargs)
        return e;
    for (int i = 0; i < fn->nargs; i++) {
        const TExpr *def = fn->args[i].def;
        bool has_default = def && def->k != X_NULL;
        bool given = i < e->nargs && e->args[i]->k != X_NULL;
        if (!given && !has_default)
            return e;
        if (given && (has_default || !replaces_param(e->args[i], fn->args[i].v, fn->body)))
            return e;
    }
    if (ends_nullable(c, fn->body, fn, e->args, e->nargs))
        e->t = ty_null(c, e->t);
    return e;
}

/* ---- overloads ----
 *
 * Every candidate is typed in full by try_candidate() under attempt(). With @:overload metadata the
 * first one that fits is taken. "overload" functions are rated instead: the one whose parameters
 * are closest to the arguments wins, see rate_types() and find_best_overload(). */

/* How far an argument is from what a signature asks for: steps first, then differing type
 * parameters. */
typedef struct Rate {
    int64_t steps;
    int params;
} Rate;

enum {
    RATE_DYNAMIC = INT32_MAX,        /* anything passed as Dynamic: the worst that still fits */
    RATE_CONVERTED = INT32_MAX - 1   /* an implicit conversion took part */
};

typedef struct Cand {
    Compiler *c;
    Acc *a;
    Field *f;
    ExprVec *args;
    Pos p;
    TExpr *out; /* the typed call */
    Type *ft;   /* the signature with what the arguments settled */
    Rate *rate; /* one entry per argument of a required parameter */
    int nrate;
    int nopt;   /* optional parameters */
    bool rated; /* every argument could be compared */
    bool rest;  /* collects arguments in a haxe.Rest */
    bool dead;  /* another candidate has taken its place */
} Cand;

/* Types the arguments of a call whose callee may take anything. */
static TExpr **type_loose_args(Compiler *c, ExprVec *args) {
    TExpr **v = arena_alloc(CA(c), sizeof *v * (size_t)(args->n + 1));
    for (int i = 0; i < args->n; i++) {
        v[i] = type_expr(c, args->v[i], WVAL);
        check_value(c, v[i]);
    }
    return v;
}

/* Calls field f, found through a, with signature ft. f differs from a->f for an overload. */
static TExpr *call_field(Compiler *c, Acc *a, Field *f, Type *ft, ExprVec *args, Pos p) {
    ft = ty_follow(c, ft);
    if (ft->k == TY_DYN) {
        TExpr **v = type_loose_args(c, args);
        return tx_call(c, acc_get(c, a, WVAL), v, args->n, ty_mono(c), p);
    }
    if (ft->k != TY_FUN)
        FAIL(c, "NOT_CALLABLE", p, "%s cannot be called", ty_str(c, ft));

    int n;
    if (a->k == A_EXT) {
        TExpr *receiver = a->e;
        if (receiver->k == X_SUPER) { /* as an argument it is the object itself */
            receiver = tx(c, X_THIS, a->e->t, a->e->pos);
            mark_this_used(c);
        }
        Type *rest = ty_fun(c, ft->fn.a + 1, ft->fn.n - 1, ft->fn.ret);
        TExpr **v = call_args(c, args, rest, &n, p, f->name->s);
        TExpr *callee = tx_static(c, f, a->p);
        callee->t = ft;
        TExpr **all = prepend_arg(c, receiver, v, n);
        return widen_inline_result(c, tx_call(c, callee, all, n + 1, ft->fn.ret, p), f);
    }

    TExpr **v = call_args(c, args, ft, &n, p, f->name->s);
    if (a->impl) {
        TExpr *call = call_impl_method(c, f, a->e, v, n, ft->fn.ret, p);
        if (c->cross && call->k == X_CALL)
            call->a->t = ft;
        return widen_inline_result(c, call, f);
    }
    if (n == 1 && f->owner && same_type_path(f->owner, "Std") && !strcmp(f->name->s, "string")) {
        const TExpr *given = v[0];
        string_arg(c, &v[0]);
        if (c->cross && v[0] != given)
            return v[0];
    }
    Acc chosen = *a;
    chosen.f = f;
    chosen.ft = ft;
    TExpr *callee = make_field_expr(c, &chosen);
    if (a->super) {
        callee->flag2 = CALL_SUPER;
        if (f->flags & FF_ABSTRACT)
            FAIL(c, "INVALID_ACCESS", p, "abstract method %s cannot be accessed directly",
                 f->name->s);
        if (f->meth == M_DYNAMIC)
            FAIL(c, "INVALID_ACCESS", p, "Cannot call super.%s since it's a dynamic method",
                 f->name->s);
    }
    return widen_inline_result(c, tx_call(c, callee, v, n, ft->fn.ret, p), f);
}

/* For attempt(): types the call with this candidate. */
static void try_candidate(Compiler *c, void *ud) {
    Cand *k = ud;
    Type *ft = inst_method(c, k->f, k->a->owner);
    if (k->a->k == A_EXT) {
        Type *fn = ty_follow(c, ft);
        if (fn->k == TY_FUN && fn->fn.n)
            unify_or_raise(c, k->a->e->t, fn->fn.a[0].t, k->p);
    }
    k->out = call_field(c, k->a, k->f, ft, k->args, k->p);
    k->ft = k->out->a->t;
}

/* The type as rating sees it. Abstracts count as what they stand for, structures and unknown types
 * as Dynamic. Null<T> stays only where T itself cannot be null. */
static Type *rated_type(Compiler *c, Type *t, int depth) {
    t = ty_follow_null(c, t);
    if (t->k == TY_MONO || t->k == TY_ANON)
        return c->t_dyn;
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT || depth > 40)
        return t;
    Decl *d = t->i.d;
    if (d == c->d_null) {
        Type *inner = rated_type(c, t->i.p[0], depth + 1);
        if (inner->k != TY_INST)
            return inner;
        bool core = inner->i.d->k == D_ABSTRACT && inner->i.d->flags & DF_CORE;
        return inner->i.d->k == D_ENUM || core ? ty_null(c, inner) : inner;
    }
    if (d->flags & DF_CORE)
        return t;
    ensure(c, d, PH_HEADER);
    return d->under ? rated_type(c, underlying_type(c, d, t), depth + 1) : t;
}

/* a and b are of the same declaration. */
static int count_differing_params(Compiler *c, Type *a, Type *b) {
    int n = 0;
    for (int i = 0; i < a->i.d->params.n; i++)
        n += !ty_eq(c, a->i.p[i], b->i.p[i], EQ_STRICT);
    return n;
}

static Type *superclass_type(Compiler *c, Type *t) {
    return ty_apply(c, &t->i.d->params, t->i.p, t->i.d->super);
}

/* The distance from class type have up to want, and in *found the instance of want on the way.
 * Interfaces are looked for level by level, then once more from each superclass. */
static bool count_steps_to(Compiler *c, Type *have, Decl *want, int *steps, Type **found) {
    typedef struct Step {
        Type *t;
        int n;
    } Step;
    if (want->k != D_INTERFACE) {
        for (int n = 0; n < 100; n++) {
            if (have->i.d == want) {
                *steps = n;
                *found = have;
                return true;
            }
            ensure(c, have->i.d, PH_HEADER);
            if (!have->i.d->super)
                return false;
            have = superclass_type(c, have);
        }
        return false;
    }
    for (int up = 0; up < 100; up++) {
        VEC(Step) queue = {0};
        VPUSH(CA(c), &queue, ((Step){have, up}));
        for (int i = 0; i < queue.n && i < 1000; i++) {
            Step at = queue.v[i];
            Decl *d = at.t->i.d;
            if (d == want) {
                *steps = at.n;
                *found = at.t;
                return true;
            }
            ensure(c, d, PH_HEADER);
            for (int k = 0; k < d->impl.n; k++) {
                Type *base = ty_apply(c, &d->params, at.t->i.p, d->impl.v[k]);
                VPUSH(CA(c), &queue, ((Step){base, at.n + 1}));
            }
        }
        if (!have->i.d->super)
            return false;
        have = superclass_type(c, have);
    }
    return false;
}

static bool rate_types(Compiler *c, int64_t cost, Type *want, Type *have, Rate *r, int depth);

/* Two core abstracts: the same one, or a way over what either declares with from and to. */
static bool rate_abstracts(Compiler *c, int64_t cost, Type *want, Type *have, Rate *r, int depth) {
    Decl *w = want->i.d, *h = have->i.d;
    if (w == h) {
        *r = (Rate){cost, count_differing_params(c, want, have)};
        return true;
    }
    ensure(c, w, PH_HEADER);
    ensure(c, h, PH_HEADER);
    for (int i = 0; i < w->from.n; i++) {
        if (!w->from.v[i].t)
            continue;
        Type *from = ty_apply(c, &w->params, want->i.p, w->from.v[i].t);
        if (rate_types(c, cost + 1, from, have, r, depth + 1))
            return true;
    }
    for (int i = 0; i < h->to.n; i++) {
        if (!h->to.v[i].t)
            continue;
        Type *to = ty_apply(c, &h->params, have->i.p, h->to.v[i].t);
        if (rate_types(c, cost + 1, want, to, r, depth + 1))
            return true;
    }
    return false;
}

/* How far `have` is from `want`, added to cost. False when they have nothing to do with each other:
 * the candidate then counts as not rated. */
static bool rate_types(Compiler *c, int64_t cost, Type *want, Type *have, Rate *r, int depth) {
    if (depth > 40)
        return false;
    want = rated_type(c, want, 0);
    have = rated_type(c, have, 0);
    if (want->k == TY_DYN) {
        *r = (Rate){have->k == TY_DYN ? cost : RATE_DYNAMIC, 0};
        return true;
    }
    bool want_null = want->k == TY_INST && want->i.d == c->d_null;
    bool have_null = have->k == TY_INST && have->i.d == c->d_null;
    bool want_abstract = want->k == TY_INST && want->i.d->k == D_ABSTRACT;
    bool have_abstract = have->k == TY_INST && have->i.d->k == D_ABSTRACT;
    if (have->k == TY_DYN) {
        *r = (Rate){cost + (want_abstract && !want_null ? 2 : 1), 0};
        return true;
    }
    if (want_null && have_null)
        return rate_types(c, cost, want->i.p[0], have->i.p[0], r, depth + 1);
    if (want_null)
        return rate_types(c, cost + 1, want->i.p[0], have, r, depth + 1);
    if (have_null)
        return rate_types(c, cost + 1, want, have->i.p[0], r, depth + 1);
    if (want->k == TY_FUN && have->k == TY_FUN) {
        *r = (Rate){cost, 0};
        return true;
    }
    if (want->k != TY_INST || have->k != TY_INST)
        return false;
    if (want_abstract && have_abstract)
        return rate_abstracts(c, cost, want, have, r, depth);

    bool want_enum = want->i.d->k == D_ENUM;
    if (want_abstract || have_abstract || want_enum != (have->i.d->k == D_ENUM))
        return false;
    int steps = 0;
    Type *base = have;
    if (want_enum ? want->i.d != have->i.d : !count_steps_to(c, have, want->i.d, &steps, &base))
        return false;
    *r = (Rate){cost + steps, count_differing_params(c, want, base)};
    return true;
}

/* e is the typed argument, args the arguments as they are written. */
static bool rate_arg(Compiler *c, const ExprVec *args, Type *want, TExpr *e, Rate *r) {
    if (e->k == X_NULL) {
        *r = (Rate){0, 0};
        return true;
    }
    if (e->k == X_FLOAT) {
        /* an Int written where a Float is asked for is still an Int */
        for (int i = 0; i < args->n; i++) {
            const Expr *written = args->v[i];
            if (written->k == E_INT && written->pos.lo == e->pos.lo && written->pos.f == e->pos.f)
                return rate_types(c, 0, want, c->t_int, r, 0);
        }
    }
    if (e->implicit) {
        *r = (Rate){RATE_CONVERTED, 0};
        return true;
    }
    return rate_types(c, 0, want, e->t, r, 0);
}

/* Fills in how well the typed call of a candidate fits. */
static void rate_candidate(Compiler *c, Cand *k) {
    Type *ft = ty_follow(c, k->ft);
    if (ft->k != TY_FUN || k->out->k != X_CALL)
        return;
    /* The receiver is the first argument of an extension and of a member of an abstract, but only
     * the signature of the extension lists it. It is never rated. */
    bool extension = k->a->k == A_EXT;
    int first_param = extension ? 1 : 0;
    int first_arg = k->a->impl || extension ? 1 : 0;
    k->rate = arena_alloc(CA(c), sizeof *k->rate * (size_t)(ft->fn.n + 1));
    for (int i = first_param; i < ft->fn.n; i++)
        k->nopt += ft->fn.a[i].opt;

    k->rated = true;
    for (int i = first_param; k->rated && i < ft->fn.n; i++) {
        int at = i - first_param + first_arg;
        if (at >= k->out->nargs)
            break;
        const TArg *param = &ft->fn.a[i];
        TExpr *e = k->out->args[at];
        if (param->opt)
            continue;
        Rate *rate = &k->rate[k->nrate++];
        if (!is_rest_type(c, param->t)) {
            k->rated = rate_arg(c, k->args, param->t, e, rate);
            continue;
        }
        k->rest = true;
        if (e->k == X_ARRAYDECL) /* the values arrive converted to it */
            *rate = (Rate){RATE_CONVERTED, 0};
        else
            k->rated = rate_arg(c, k->args, ty_follow(c, param->t)->i.p[0], e, rate);
    }
}

/* No argument is further away than for the other one, and at least one is closer. */
static bool is_better_rated(const Cand *x, const Cand *y) {
    if (x->nrate != y->nrate)
        return false;
    bool closer = false;
    for (int i = 0; i < x->nrate; i++) {
        const Rate *a = &x->rate[i], *b = &y->rate[i];
        if (a->steps > b->steps || (a->steps == b->steps && a->params > b->params))
            return false;
        closer |= a->steps != b->steps || a->params != b->params;
    }
    return closer;
}

/* The candidate that fits best, or -1. Those with the fewest optional arguments come first, then
 * the ratings decide, then one without a rest parameter. *tie: two are equally good. */
static int find_best_overload(Compiler *c, Cand *v, int n, bool *tie) {
    /* of equal signatures only the first one counts */
    int fewest = INT32_MAX;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < i && !v[i].dead; k++)
            v[i].dead = !v[k].dead && ty_eq(c, v[i].ft, v[k].ft, EQ_STRICT);
        if (!v[i].dead && v[i].nopt < fewest)
            fewest = v[i].nopt;
    }
    int left = 0, best = -1;
    for (int i = 0; i < n; i++) {
        v[i].dead |= v[i].nopt > fewest;
        if (!v[i].dead) {
            left++;
            best = i;
        }
    }
    *tie = false;
    if (left == 1)
        return best;

    best = -1;
    for (int i = 0; i < n; i++) {
        if (v[i].dead || !v[i].rated)
            continue;
        if (best < 0 || is_better_rated(&v[i], &v[best])) {
            best = i;
            *tie = false;
        } else if (is_better_rated(&v[best], &v[i]) || (v[i].rest && !v[best].rest)) {
            continue;
        } else if (!v[i].rest && v[best].rest) {
            best = i;
            *tie = false;
        } else {
            *tie = true;
        }
    }
    return best;
}

/* No candidate fits: a mistake inside an argument is the better report. */
static void probe_args(Compiler *c, ExprVec *args) {
    for (int i = 0; i < args->n; i++) {
        if (args->v[i]->k != E_FUNCTION)
            type_expr(c, args->v[i], WVAL);
    }
}

/* Takes down why attempt() failed for one candidate. Leaves when no other candidate can help. */
void note_refusal(Compiler *c, Refusals *r) {
    const Diag *d = &c->k->diag;
    if (!strcmp(d->code, "NAME_UNKNOWN"))
        hx_rethrow(c->k); /* no other candidate would know the name */
    if (!r->n++) {
        r->first = *d;
        r->first.set = true;
        return;
    }
    const Diag *first = &r->first;
    if (first->pos.f != d->pos.f || first->pos.lo != d->pos.lo || first->pos.hi != d->pos.hi ||
        strcmp(first->msg, d->msg))
        r->differ = true;
}

/* The same complaint from every candidate is about the argument itself. */
_Noreturn void fail_no_overload(Compiler *c, Refusals *r, ExprVec *args, Pos p) {
    probe_args(c, args);
    if (r->n && !r->differ)
        rethrow_diag(c, &r->first);
    FAIL(c, "OVERLOAD", p, "Could not find a suitable overload, reasons follow");
}

typedef VEC(Field *) FieldList;

/* Adds the inherited overloads of f to all, except those that a listed one overrides. */
static void add_inherited_overloads(Compiler *c, Decl *d, Field *f, FieldList *all) {
    for (; d->super; d = d->super->i.d) {
        Field *first = decl_member(c, d->super->i.d, f->name);
        if (!first)
            continue;
        for (int i = -1; i < first->overloads.n; i++) {
            Field *inherited = i < 0 ? first : first->overloads.v[i];
            bool overridden = false;
            for (int k = 0; k < all->n; k++) {
                Field *own = all->v[k];
                overridden |= same_overload_args(c, own, field_type(c, own), inherited,
                                                 field_type(c, inherited));
            }
            if (!overridden)
                VPUSH(CA(c), all, inherited);
        }
    }
}

/* a->f is the first of several signatures with one name. */
static TExpr *call_overloaded(Compiler *c, Acc *a, ExprVec *args, Pos p) {
    Field *f = a->f;
    bool rated = f->flags & FF_OVERLOAD; /* and not @:overload */
    FieldList all = {0};
    VPUSH(CA(c), &all, f);
    for (int i = 0; i < f->overloads.n; i++)
        VPUSH(CA(c), &all, f->overloads.v[i]);
    if (rated && a->owner)
        add_inherited_overloads(c, a->owner->i.d, f, &all);

    Refusals no = {0};
    VEC(Cand) fits = {0};
    for (int i = 0; i < all.n; i++) {
        Cand k = {.c = c, .a = a, .f = all.v[i], .args = args, .p = p};
        /* an argument of unknown type keeps the one the first fitting candidate gave it */
        if (attempt(c, try_candidate, &k)) {
            VPUSH(CA(c), &fits, k);
            if (!rated)
                break;
        } else if (!strncmp(c->k->diag.msg, "Arrays of mixed", 15)) {
            hx_rethrow(c->k); /* wrong whatever the parameter is */
        } else {
            note_refusal(c, &no);
        }
    }
    if (!fits.n)
        fail_no_overload(c, &no, args, p);

    if (rated) {
        bool tie = false;
        int best = 0;
        for (int i = 0; i < fits.n; i++) {
            rate_candidate(c, &fits.v[i]);
            /* typing the winner again must not change what the others are compared with */
            fits.v[i].ft = ty_snapshot(c, fits.v[i].ft);
        }
        if (fits.n > 1)
            best = find_best_overload(c, fits.v, fits.n, &tie);
        if (tie)
            FAIL(c, "OVERLOAD", p, "Ambiguous overload, candidates follow");
        if (best < 0)
            fail_no_overload(c, &no, args, p);
        Cand *winner = &fits.v[best];
        try_candidate(c, winner);
        check_access(c, winner->f->owner, winner->f, NULL, a->npos);
        return winner->out;
    }

    Field *chosen = fits.v[0].f;
    TExpr *out = fits.v[0].out;
    if (chosen != f && out->k == X_CALL && out->a->k == X_FIELD && out->a->fld == chosen) {
        /* the other signatures of @:overload share one body */
        TExpr *callee = ANEW(CA(c), TExpr);
        *callee = *out->a;
        callee->fld = f;
        out->a = callee;
    }
    return out;
}

/* ---- calls ---- */

/* No name can be made of this type. Unknowns within structures and functions do not matter. */
static bool has_unknown_param(Type *t) {
    t = ty_resolve(t);
    if (t->k == TY_INST) {
        for (int i = 0; i < t->i.d->params.n; i++) {
            if (has_unknown_param(t->i.p[i]))
                return true;
        }
    }
    return t->k == TY_MONO;
}

/* The parameters of nested macro f from `from` on that have to be given, for a message. */
static _Noreturn void fail_missing_macro_args(Compiler *c, const Field *f, Type *ft, int from,
                                             Pos p) {
    const FunArg *params = f->ast->fn->args.v;
    char *all = "";
    for (int i = from; i < f->ast->fn->args.n; i++) {
        Type *t = ft->k == TY_FUN && i < ft->fn.n ? ty_resolve(ft->fn.a[i].t) : c->t_dyn;
        bool any = t->k == TY_MONO ||
                   (t->k == TY_INST && same_type_path(t->i.d, "haxe.macro.Expr"));
        all = hx_sprintf(c->k, "%s%s%s:%s", all, *all ? ", " : "", params[i].name->s,
                         any ? "Dynamic" : ty_str(c, t));
    }
    FAIL(c, "CALL_ARITY", p, "Not enough arguments, expected %s", all);
}

/* A macro called within a macro never runs. Only the number of its arguments is checked. */
static TExpr *call_nested_macro(Compiler *c, Acc *a, ExprVec *args, Pos p) {
    const Field *f = a->f;
    const FunArg *params = f->ast->fn->args.v;
    int nparams = f->ast->fn->args.n;
    int receiver = a->k == A_EXT || (a->e && a->impl) ? 1 : 0;
    int most = nparams - receiver;

    const FunArg *last = nparams ? &params[nparams - 1] : NULL;
    bool rest = false;
    if (last && last->type && last->type->k == CT_PATH) {
        const char *name = last->type->path.name->s;
        rest = !strcmp(name, "Array") || !strcmp(name, "Rest");
    }
    if (args->n > most && !rest)
        fail_too_many_args(c, args->v[most < 0 ? 0 : most]);
    Type *ft = ty_follow(c, a->ft);
    for (int i = args->n + receiver; i < nparams; i++) {
        const FunArg *param = &params[i];
        if (!param->opt && !param->value && !(param == last && rest))
            fail_missing_macro_args(c, f, ft, i, p);
    }
    return make_macro_stub(c, p);
}

/* @:generic needs to know its parameters right here. The expected type may settle the last ones. */
static void check_generic_call(Compiler *c, const Field *f, Type *ft, TExpr *call, WithType w,
                               Pos p) {
    if (f->body == BODY_TYPING)
        FAIL(c, "GENERIC", p, "Recursive @:generic function");
    if (w.k == W_TYPE)
        ty_unify_quiet(c, call->t, w.t);
    for (int i = 0; i < ft->fn.ngp && i < f->params.n; i++) {
        const Decl *param = f->params.v[i].d;
        bool unknown;
        if (ty_resolve(ft->fn.gp[i])->k == TY_MONO)
            unknown = !param->cons.n; /* otherwise the constraint stands in */
        else
            unknown = has_unknown_param(ft->fn.gp[i]);
        if (unknown)
            FAIL(c, "GENERIC", p, "Could not determine type for parameter %s", param->name->s);
    }
}

TExpr *acc_call(Compiler *c, Acc *a, ExprVec *args, WithType w, Pos p) {
    bool method = (a->k == A_FIELD || a->k == A_EXT) && a->f->kind == F_METHOD;
    if (!method)
        return call_value(c, acc_get(c, a, WVAL), args, w, p);

    Field *f = a->f;
    if (f->meth == M_MACRO && !c->is_macro)
        return macro_call(c, f, args, a->e, w, p);
    if (is_nested_macro(c, f))
        return call_nested_macro(c, a, args, p);
    if (f->overloads.n || f->flags & FF_OVERLOAD)
        return call_overloaded(c, a, args, p);
    TExpr *call = call_field(c, a, f, a->ft, args, p);
    Type *ft = ty_resolve(a->ft);
    if (f->flags & FF_GENERIC && ft->k == TY_FUN && ft->fn.gp)
        check_generic_call(c, f, ft, call, w, p);
    return call;
}

/* An abstract with @:op(a()) methods: with several of them the first that fits is called. */
static TExpr *call_by_operator(Compiler *c, TExpr *fe, Type *t, ExprVec *args, Pos p) {
    Decl *d = t->i.d;
    Refusals no = {0};
    for (int i = -1; i < d->call_more.n; i++) {
        Field *f = i < 0 ? d->call_op : d->call_more.v[i];
        Acc a = make_access(f->flags & FF_IMPL ? A_FIELD : A_EXT, fe, f, NULL, p, p);
        a.owner = t;
        a.od = d;
        a.impl = f->flags & FF_IMPL;
        a.ft = inst_method(c, f, t);
        if (!d->call_more.n)
            return call_field(c, &a, f, a.ft, args, p);
        Cand k = {.c = c, .a = &a, .f = f, .args = args, .p = p};
        if (attempt(c, try_candidate, &k))
            return k.out;
        note_refusal(c, &no);
    }
    fail_no_overload(c, &no, args, p);
}

/* Calls a value rather than a named method. An unknown type becomes a function of these
 * arguments. */
TExpr *call_value(Compiler *c, TExpr *fe, ExprVec *args, WithType w, Pos p) {
    (void)w;
    Type *t = ty_follow(c, fe->t);
    if (t->k == TY_INST && t->i.d->k == D_ABSTRACT && !(t->i.d->flags & DF_CORE)) {
        Decl *d = t->i.d;
        ensure(c, d, PH_FIELDS);
        if (d->call_op)
            return call_by_operator(c, fe, t, args, p);
        while (d->flags & DF_CALLABLE && d->under) {
            t = ty_follow(c, underlying_type(c, d, t));
            if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
                break;
            d = t->i.d;
        }
    }

    if (t->k == TY_FUN) {
        int n;
        TExpr **v = call_args(c, args, t, &n, p, NULL);
        return widen_inline_result(c, tx_call(c, fe, v, n, t->fn.ret, p), NULL);
    }
    if (t->k == TY_DYN) {
        TExpr **v = type_loose_args(c, args);
        return tx_call(c, fe, v, args->n, t->dyn ? t->dyn : ty_mono(c), p);
    }
    if (t->k == TY_MONO) {
        TExpr **v = type_loose_args(c, args);
        TArg *params = arena_alloc(CA(c), sizeof *params * (size_t)(args->n + 1));
        for (int i = 0; i < args->n; i++) {
            params[i].t = v[i]->t;
            params[i].name = ATOM(c, "");
        }
        Type *ret = ty_mono(c);
        unify_or_fail(c, fe->t, ty_fun(c, params, args->n, ret), fe->pos);
        return tx_call(c, fe, v, args->n, ret, p);
    }
    if (t->k == TY_INST && same_type_path(t->i.d, "haxe.Function")) {
        TExpr **v = arena_alloc(CA(c), sizeof *v * (size_t)(args->n + 1));
        for (int i = 0; i < args->n; i++)
            v[i] = type_expr(c, args->v[i], WVAL);
        return tx_call(c, fe, v, args->n, c->t_dyn, p);
    }
    if (c->untyped)
        return tx_call(c, fe, NULL, 0, ty_mono(c), p);
    for (int i = 0; i < args->n; i++) /* their mistakes come first */
        type_expr(c, args->v[i], WVAL);
    FAIL(c, "NOT_CALLABLE", fe->pos, "%s%s cannot be called", ty_str(c, fe->t),
         enum_params_text(c, ty_follow(c, fe->t)));
}

/* ---- writing ---- */

/* Asked once the new value is known: its mistakes come first. */
void check_final(Compiler *c, const TExpr *e) {
    /* Local statics use field storage but obey the local variable rules. */
    if (e->k == X_FIELD && e->fld && (e->fld->flags & FF_LOCAL_STATIC) &&
        (e->fld->flags & FF_FINAL))
        FAIL(c, "ASSIGN_FINAL", e->pos, "Cannot assign to final");
    if (e->k != X_LOCAL || e->v == c->this_var)
        return;
    if (e->v->is_final)
        FAIL(c, "ASSIGN_FINAL", e->pos, "Cannot assign to final");
    if (e->v->no_write)
        FAIL(c, "READ_ONLY", e->pos, "Loop variable cannot be modified");
}

/* Is e something that has a place to store to? A local variable is marked as mutated. */
static void check_storage(Compiler *c, TExpr *e) {
    switch (e->k) {
    case X_LOCAL:
        if (e->v == c->this_var)
            return;
        if (e->v->is_fun)
            FAIL(c, "READ_ONLY", e->pos, "Cannot access function %s for writing", e->v->name->s);
        e->v->mutated = true;
        return;
    case X_ARRAY:
    case X_IDENT:
        return;
    case X_FIELD:
        if (e->flag != FA_ENUM)
            return;
        break;
    case X_THIS:
    case X_TYPE:
        if (c->untyped)
            return;
        break;
    default:
        break;
    }
    FAIL(c, "ASSIGN_TARGET", e->pos, "Invalid assign");
}

void check_assignable(Compiler *c, TExpr *e) {
    if (e->k == X_LOCAL && !e->v->is_fun)
        check_final(c, e);
    check_storage(c, e);
}

/* Produce the expression being written when it is a plain storage location. NULL when writing calls
 * something: a setter, @:arrayAccess or @:op(a.b). The caller has to ask check_final. */
TExpr *acc_place(Compiler *c, Acc *a) {
    switch (a->k) {
    case A_EXPR:
        check_storage(c, a->e);
        return a->e;
    case A_DYNFIELD:
        return acc_get(c, a, WVAL);
    case A_FIELD:
        check_writable(c, a);
        return uses_accessor(c, a, true) ? NULL : make_field_expr(c, a);
    case A_EXT:
        FAIL(c, "ASSIGN_TARGET", a->p, "Invalid operation");
    case A_ABSARR:
    case A_RESOLVE:
        break;
    }
    return NULL;
}

/* Calls the @:op(a.b) function that writes, with the name of the field and the value. */
static TExpr *write_resolved(Compiler *c, Acc *a, TExpr *value, Pos p) {
    if (a->f->meth == M_MACRO && !c->is_macro)
        return call_resolve_macro(c, a, typed_code(c, value), p);
    if (is_nested_macro(c, a->f))
        return make_macro_stub(c, p);

    Type *ft = ty_follow(c, a->ft);
    TExpr *args[2] = {tx_str(c, a->name, a->npos), value};
    bool impl = a->f->flags & FF_IMPL;
    /* the signature of a static function starts with the object */
    const TArg *param = &ft->fn.a[impl ? 1 : 2];
    Atom *outer = c->arg_name;
    c->arg_name = param->name;
    args[1] = coerce_raise(c, value, param->t, value->pos);
    c->arg_name = outer;
    if (impl)
        return call_impl_method(c, a->f, a->e, args, 2, ft->fn.ret, p);
    int total = 3;
    TExpr **all = add_pos(c, a->f, prepend_arg(c, a->e, args, 2), &total, p);
    return tx_call(c, tx_static(c, a->f, p), all, total, ft->fn.ret, p);
}

/* Writes a value that is typed already. */
TExpr *acc_set(Compiler *c, Acc *a, TExpr *v, Pos p) {
    TExpr *place = acc_place(c, a);
    if (place) {
        v = coerce(c, v, place->t, v->pos);
        check_final(c, place);
        return tx_binop(c, OP_ASSIGN, place, v, place->t, p);
    }
    switch (a->k) {
    case A_FIELD:
        v = coerce(c, v, a->ft, v->pos);
        return call_accessor(c, a, true, v, p);
    case A_ABSARR:
        return type_array_abs(c, a->e->t, a->e, a->idx, v, p);
    case A_RESOLVE:
        return write_resolved(c, a, v, p);
    default:
        FAIL(c, "ASSIGN_TARGET", p, "Invalid assign");
    }
}

/* The same variable, or the same field of "this". */
static bool is_same_place(Compiler *c, TExpr *a, TExpr *b) {
    if (a->k == X_LOCAL && b->k == X_LOCAL) {
        /* "this" of an abstract under another type is a conversion */
        bool converted = c->this_var && a->v == c->this_var && a->t != b->t;
        return a->v == b->v && !converted;
    }
    return a->k == X_FIELD && b->k == X_FIELD && a->fld && a->fld == b->fld && a->a && b->a &&
           a->a->k == X_THIS && b->a->k == X_THIS;
}

/* The value given to a setter whose parameter has a type of its own. It is an argument: only that
 * parameter has a say, and messages name it. */
static TExpr *coerce_setter_arg(Compiler *c, TExpr *value, Type *want, Atom *param) {
    Atom *outer_name = c->arg_name;
    bool outer_opt = c->arg_opt;
    c->arg_name = param;
    c->arg_opt = false;
    value = coerce(c, value, want, value->pos);
    check_value(c, value);
    c->arg_name = outer_name;
    c->arg_opt = outer_opt;
    return value;
}

/* "a = v" with v still to be typed: the target supplies the expected type. */
TExpr *acc_set_expr(Compiler *c, Acc *a, Expr *v, Pos p) {
    if (a->k == A_RESOLVE && a->f->meth == M_MACRO && !c->is_macro)
        return call_resolve_macro(c, a, v, p);
    if (a->k == A_RESOLVE && is_nested_macro(c, a->f)) {
        type_expr(c, v, WVAL);
        return make_macro_stub(c, p);
    }
    /* no place to store to: the errors of the value come before that of the target */
    if (a->k == A_EXPR && a->e->k != X_LOCAL && a->e->k != X_FIELD && a->e->k != X_ARRAY)
        coerce(c, type_expr(c, v, WTYPE(a->e->t)), a->e->t, p);

    TExpr *place = acc_place(c, a);
    if (!place && a->k == A_FIELD) {
        bool loose = false;
        Atom *param = NULL;
        Type *input = setter_input(c, a, &param, &loose);
        TExpr *value = type_expr(c, v, loose ? WVAL : WTYPE(input ? input : a->ft));
        if (loose)
            return call_accessor(c, a, true, value, p);
        if (!input)
            return acc_set(c, a, value, p);
        value = coerce_setter_arg(c, value, input, param);
        return call_accessor(c, a, true, value, p);
    }
    if (!place)
        return acc_set(c, a, type_expr(c, v, WVAL), p);

    TExpr *value = type_expr(c, v, WTYPE(place->t));
    value = coerce(c, value, place->t, p);
    check_final(c, place);
    if (place->k == X_LOCAL && is_void(c, place->t))
        FAIL(c, "INVALID_VALUE", place->v->pos, "Variables of type Void are not allowed");
    if (is_same_place(c, place, value))
        FAIL(c, "INVALID_VALUE", p, "Assigning a value to itself");
    return tx_binop(c, OP_ASSIGN, place, value, place->t, p);
}

/* ---- expression to access ---- */

/* a[i]. An abstract with @:arrayAccess methods is kept as A_ABSARR, since only the use tells which
 * of them is meant. One without is looked through when it lets array access through. */
static Acc access_array(Compiler *c, Expr *e) {
    TExpr *host = type_expr(c, e->a, WVAL);
    Type *t = ty_follow(c, host->t);
    bool array = t->k == TY_INST && t->i.d == c->d_array;
    TExpr *index = type_expr(c, e->b, array ? WTYPE(c->t_int) : WVAL);
    for (int i = 0; i < 20 && t->k == TY_INST && t->i.d->k == D_ABSTRACT; i++) {
        Decl *d = t->i.d;
        if (d->flags & DF_CORE)
            break;
        ensure(c, d, PH_FIELDS);
        if (d->arr.n) {
            Acc a = make_access(A_ABSARR, copy_with_type(c, host, t), NULL, NULL, e->pos, e->pos);
            a.idx = index;
            return a;
        }
        Type *under = d->under ? ty_follow(c, underlying_type(c, d, t)) : NULL;
        if (!under)
            break;
        if (!is_forwarded(d, ":forward", ATOM(c, "[]")) && !meta_has(d->meta, ":arrayAccess") &&
            !same_type_path(d, "haxe.Rest"))
            break;
        t = under;
        host = view_as(c, host, under);
    }
    return make_value_access(array_access(c, host, index, e->pos), e->pos);
}

/* @:privateAccess target. Rights are looked at when an Acc is used, which is after the metadata has
 * ended, so the field is read or checked here while private access is still granted. */
static Acc access_privately(Compiler *c, Expr *target, int mode, WithType w) {
    bool outer = c->priv_access;
    c->priv_access = true;
    Acc a = type_access(c, target, mode, w);
    if (a.k == A_FIELD && mode == MODE_GET) {
        a = make_value_access(acc_get(c, &a, w), a.p);
    } else if (a.k == A_FIELD && mode == MODE_SET) {
        check_writable(c, &a);
        a.granted = true;
    }
    c->priv_access = outer;
    return a;
}

/* "f(x) = v" is only possible when f is a macro whose result can be written; true with *out filled
 * in. Any other call is refused, after the mistakes within it. */
static bool try_call_target(Compiler *c, Expr *e, WithType w, Acc *out) {
    Expr *callee = e->a;
    if (callee->k == E_IDENT && !strcmp(callee->name->s, "trace") &&
        !lookup_local(c, callee->name)) {
        type_expr(c, e, WVAL);
        FAIL(c, "ASSIGN_TARGET", callee->pos, "Invalid assign");
    }
    if (callee->k == E_IDENT || callee->k == E_FIELD) {
        Acc a = type_access(c, callee, MODE_CALL, WVAL);
        if (a.f && a.f->kind == F_METHOD && a.f->meth == M_MACRO) {
            Expr *expanded = macro_expand(c, a.f, &e->args, a.e, w, e->pos);
            *out = type_access(c, expanded, MODE_SET, w);
            return true;
        }
    }
    if (!c->untyped && !c->is_macro) {
        type_expr(c, callee, WVAL);
        FAIL(c, "ASSIGN_TARGET", e->pos, "Invalid assign");
    }
    return false;
}

/* What e refers to, for the use that mode tells. Its parts are typed here, once. */
Acc type_access(Compiler *c, Expr *e, int mode, WithType w) {
    switch (e->k) {
    case E_IDENT:
        return resolve_dotted_path(c, &e, 1, mode, w);
    case E_FIELD: {
        int n = dotted_length(e);
        if (n) {
            /* Keep short paths on the stack. parts[i] ends at the i-th name. */
            enum { LOCAL_PARTS = 16 };
            Expr *local[LOCAL_PARTS];
            Expr **parts = n <= LOCAL_PARTS ? local : arena_alloc(CA(c), sizeof *parts * (size_t)n);
            for (int i = n - 1; i >= 0; i--) {
                parts[i] = e;
                e = e->a;
            }
            return resolve_dotted_path(c, parts, n, mode, w);
        }
        if (!e->flag) {
            TExpr *host = type_expr(c, e->a, WVAL);
            return field_access(c, host, e->name, e->pos, e->npos, mode);
        }
        break;
    }
    case E_ARRAY:
        return access_array(c, e);
    case E_META:
        if (!strcmp(e->meta->name->s, ":bypassAccessor")) {
            int before = c->bypass++;
            Acc a = type_access(c, e->a, mode, w);
            check_bypass_used(c, e, before);
            return a;
        }
        if (!strcmp(e->meta->name->s, "fill in")) {
            /* from struct_init_ctor, no source can write this name */
            Acc a = type_access(c, e->a, mode, w);
            a.granted = true;
            return a;
        }
        if (!strcmp(e->meta->name->s, ":privateAccess"))
            return access_privately(c, e->a, mode, w);
        break;
    case E_CALL: {
        Acc a;
        if (mode == MODE_SET && try_call_target(c, e, w, &a))
            return a;
        break;
    }
    default:
        break;
    }
    return make_value_access(type_expr(c, e, w), e->pos);
}

/* Code for something typed already. A constant is handed over as it is written. */
Expr *typed_code(Compiler *c, TExpr *e) {
    if (e->k == X_INT || e->k == X_FLOAT || e->k == X_STRING || e->k == X_BOOL) {
        Expr *literal = typed_literal(c, e);
        if (literal)
            return literal;
    }
    Expr *code = mk_expr(c->k, E_TYPED, e->pos);
    code->typed = e;
    return code;
}

/* ---- array access ---- */

/* What is in a class that says it can be indexed, with "implements ArrayAccess<T>", or NULL. Its
 * subclasses can be as well, unless only the class itself is asked for. */
Type *indexed_class(Compiler *c, Type *t, bool itself) {
    if (t->k != TY_INST || t->i.d->k != D_CLASS || t->i.d == c->d_array)
        return NULL;
    for (Decl *d = t->i.d; d; d = d->super && !itself ? d->super->i.d : NULL) {
        ensure(c, d, PH_HEADER);
        for (int i = 0; i < d->impl.n; i++) {
            Type *base = ty_resolve(d->impl.v[i]);
            if (base->k != TY_INST || strcmp(base->i.d->path->s, "ArrayAccess"))
                continue;
            Type *own = ty_super(c, t, d);
            return own ? ty_apply(c, &d->params, own->i.p, base->i.p[0]) : NULL;
        }
    }
    return NULL;
}

/* A type parameter is indexed like the Array among its constraints. */
static Type *find_array_constraint(Compiler *c, Type *t) {
    Decl *d = t->i.d;
    ensure(c, d, PH_HEADER);
    for (int i = 0; i < d->cons.n; i++) {
        Type *con = ty_follow(c, d->cons.v[i]);
        if (con->k == TY_INST && con->i.d == c->d_array)
            return con;
    }
    return t;
}

/* h[i] without the methods of an abstract. A host of unknown type becomes an Array. */
TExpr *array_access(Compiler *c, TExpr *h, TExpr *i, Pos p) {
    Type *t = ty_follow(c, h->t);
    TExpr *e = tx(c, X_ARRAY, NULL, p);
    e->a = h;
    if (t->k == TY_INST && t->i.d->k == D_PARAM)
        t = find_array_constraint(c, t);
    if (t->k == TY_INST && t->i.d == c->d_array) {
        e->b = coerce(c, i, c->t_int, i->pos);
        e->t = t->i.p[0];
        return e;
    }
    if (t->k == TY_MONO || t->k == TY_DYN) {
        e->b = coerce(c, i, c->t_int, i->pos);
        Type *element = ty_mono(c);
        if (t->k == TY_MONO)
            unify_or_fail(c, h->t, ty_inst1(c, c->d_array, element), h->pos);
        else if (t->dyn)
            element = t->dyn;
        e->t = element;
        return e;
    }
    Type *indexed = indexed_class(c, t, false);
    if (!indexed && t->k == TY_INST && meta_has(t->i.d->meta, ":arrayAccess"))
        indexed = c->t_dyn;
    if (indexed) {
        e->b = coerce(c, i, c->t_int, i->pos);
        e->t = indexed;
        return e;
    }
    if (c->untyped) {
        e->b = i;
        e->t = ty_mono(c);
        return e;
    }

    int mark = trail_mark(c);
    Type *element = ty_mono(c);
    if (ty_unify_quiet(c, h->t, ty_inst1(c, c->d_array, element))) {
        e->b = coerce(c, i, c->t_int, i->pos);
        e->t = element;
        return e;
    }
    trail_undo(c, mark);
    FAIL(c, "NOT_INDEXABLE", h->pos, "Array access is not allowed on %s", ty_str(c, h->t));
}

typedef struct ArrTry {
    TExpr *idx, *val; /* val is NULL for reading */
    Type *ti, *tv;
} ArrTry;

static void try_array_args(Compiler *c, void *ud) {
    ArrTry *a = ud;
    a->idx = coerce_raise(c, a->idx, a->ti, a->idx->pos);
    if (a->val)
        a->val = coerce_raise(c, a->val, a->tv, a->val->pos);
}

/* The call or, for a method without a body, the plain access that method f of the abstract t stands
 * for. key and value are converted already; value is NULL for reading. */
static TExpr *call_array_method(Compiler *c, Type *t, Field *f, Type *ft, TExpr *host, TExpr *key,
                                TExpr *value, Pos p) {
    Decl *d = t->i.d;
    bool external = field_declared_extern(f);
    bool native = !f->ast->fn->body && !external;
    if (native) {
        TExpr *self = copy_with_type(c, host, underlying_type(c, d, t));
        TExpr *e = array_access_raw(c, self, key, value ? value->t : ft->fn.ret, p);
        return value ? tx_binop(c, OP_ASSIGN, e, value, ft->fn.ret, p) : e;
    }
    if (!(d->flags & DF_STD)) {
        type_field_body(c, f);
        if (f->body == BODY_TYPING || (!external && d->flags & DF_EXTERN && !f->expr))
            FAIL(c, "ABSTRACT_ACCESS", p, "Recursive array %s method", value ? "set" : "get");
    }
    TExpr *args[2] = {key, value};
    int nargs = value ? 2 : 1;
    if (f->flags & FF_IMPL)
        return call_impl_method(c, f, host, args, nargs, ft->fn.ret, p);
    TExpr *callee = tx_static(c, f, p);
    int total = nargs + 1;
    TExpr **all = add_pos(c, f, prepend_arg(c, host, args, nargs), &total, p);
    return tx_call(c, callee, all, total, ft->fn.ret, p);
}

/* @:arrayAccess and @:op([]) methods: the first whose parameters take the key and the value. ht is
 * the abstract type of the host, val is NULL for reading. */
TExpr *type_array_abs(Compiler *c, Type *ht, TExpr *host, TExpr *idx, TExpr *val, Pos p) {
    Type *t = ty_follow(c, ht);
    Decl *d = t->i.d;
    for (int i = 0; i < d->arr.n; i++) {
        Field *f = d->arr.v[i];
        Type *ft = ty_follow(c, inst_method(c, f, t));
        /* the signature of a static function starts with the host */
        int key = f->flags & FF_IMPL ? 0 : 1;
        int want = key + (val ? 2 : 1);
        bool with_pos = ft->fn.n > want && pos_infos_type(c, ft->fn.a[want].t);
        if (ft->fn.n != want && !with_pos)
            continue;
        if (key && !ty_unify_quiet(c, host->t, ft->fn.a[0].t))
            continue;
        ArrTry a = {idx, val, ft->fn.a[key].t, val ? ft->fn.a[key + 1].t : NULL};
        if (attempt(c, try_array_args, &a))
            return call_array_method(c, t, f, ft, host, a.idx, a.val, p);
    }
    if (val)
        FAIL(c, "NOT_INDEXABLE", p,
             "No @:arrayAccess function for %s accepts arguments of %s and %s", ty_str(c, host->t),
             ty_str(c, idx->t), ty_str(c, val->t));
    FAIL(c, "NOT_INDEXABLE", p, "No @:arrayAccess function for %s accepts argument of %s",
         ty_str(c, host->t), ty_str(c, idx->t));
}

/* The element itself, once the element type is known. */
TExpr *array_access_raw(Compiler *c, TExpr *h, TExpr *i, Type *t, Pos p) {
    TExpr *e = tx(c, X_ARRAY, t, p);
    Type *under = ty_under(c, h->t);
    if (under->k == TY_INST && under->i.d == c->d_array)
        i = coerce(c, i, c->t_int, i->pos);
    e->a = h;
    e->b = i;
    return e;
}
