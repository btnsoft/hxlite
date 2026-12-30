/* Checks of whole declarations: what a class owes its parents and interfaces, and the shape of
 * properties, operators and casts.
 *
 * Order of events. typeload.c calls check_decl() once the fields of a declaration are loaded.
 * What needs the fields of other declarations as well is put on Compiler.late_checks by
 * add_late_check() and done by run_late_checks(), in the order that by_late_order() gives.
 * check_overriding() follows each method body, check_types_done() closes the typing stage.
 *
 * A failed check leaves through FAIL (longjmp). Checks that compare types tell why they refuse
 * through Compiler.ue, the unification errors that unify_message() turns into text; they clear it
 * first when they have a reason of their own.
 *
 * Overloaded methods: a Field holds its other signatures in `overloads`. Loops over all of them
 * go through overload_count() and get_overload(), which count the field itself as the first. */
#include "typer.h"

#include <stdlib.h>

bool is_enum_abstract(Compiler *c, Type *t, Decl **out) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT || !(t->i.d->flags & DF_ENUM_ABSTRACT))
        return false;
    if (out)
        *out = t->i.d;
    return true;
}

static bool has_param(TParams *params, Decl *d) {
    for (int i = 0; i < params->n; i++) {
        if (params->v[i].d == d)
            return true;
    }
    return false;
}

/* Whether type parameter d, seen from the current scope, belongs to something @:generic. */
bool is_generic_param(Compiler *c, Decl *d) {
    Scope *s = c->sc;
    if (s->field && has_param(&s->field->params, d))
        return s->field->flags & FF_GENERIC;
    if (s->cls && has_param(&s->cls->params, d))
        return s->cls->flags & DF_GENERIC;
    return false;
}

/* "new T()" for a type parameter: the constructor is chosen by each instance. */
TExpr *new_param(Compiler *c, Type *t, TExpr **args, int n, Pos p) {
    TExpr *e = tx(c, X_NEW, t, p);
    e->args = args;
    e->nargs = n;
    return e;
}

/* ---- walking parents and overloads ---- */

/* The parent of a class instance with the type arguments filled in, or NULL. */
static Type *get_super(Compiler *c, Type *inst) {
    Decl *d = inst->i.d;
    return d->super ? ty_apply(c, &d->params, inst->i.p, d->super) : NULL;
}

static int overload_count(const Field *f) {
    return 1 + f->overloads.n;
}

static Field *get_overload(Field *f, int i) {
    return i == 0 ? f : f->overloads.v[i - 1];
}

/* The signature of g, a field of the class instance `owner`, that takes the same arguments as f
 * does with type t, or NULL. */
static Field *find_same_overload(Compiler *c, Field *f, Type *t, Field *g, Type *owner) {
    for (int i = 0; i < overload_count(g); i++) {
        Field *candidate = get_overload(g, i);
        if (same_overload_args(c, f, t, candidate, field_type_in(c, candidate, owner)))
            return candidate;
    }
    return NULL;
}

/* ---- comparing signatures ---- */

/* Null<T> around something that could not be null otherwise. */
static bool is_explicit_null(Compiler *c, Type *t) {
    t = ty_resolve(t);
    if (t->k == TY_INST && t->i.d->k == D_TYPEDEF)
        return is_explicit_null(c, ty_expand_typedef(c, t));
    if (t->k != TY_INST || t->i.d != c->d_null)
        return false;
    t = ty_follow(c, t);
    if (t->k == TY_MONO || t->k == TY_FUN)
        return true;
    if (t->k != TY_INST || t->i.d->k != D_ABSTRACT)
        return false;
    t = ty_under(c, t);
    if (t->k != TY_INST)
        return false;
    Decl *d = t->i.d;
    return d == c->d_int || d == c->d_float || d == c->d_bool || d->k == D_PARAM;
}

/* Whether a can stand for b in a redefinition: like unification, but stricter about Null<T> and
 * about giving Dynamic for a known type. */
static bool redefines_type(Compiler *c, Type *a, Type *b) {
    if (!ty_unify(c, a, b))
        return false;
    if (is_explicit_null(c, a) == is_explicit_null(c, b) &&
        !(ty_is_dyn(c, a) && !ty_is_dyn(c, b)))
        return true;
    c->ue.n = 0;
    note_unify_error(c, UE_CANNOT, a, b, NULL, NULL, 0, 0);
    return false;
}

/* Always false, with a reason of its own instead of what the last comparison left behind. */
static bool refuse_because(Compiler *c, const char *why) {
    c->ue.n = 0;
    note_unify_error(c, UE_CUSTOM, NULL, NULL, NULL, why, 0, 0);
    return false;
}

/* Always false. Adds to the reason which part of the signatures a and b it is about. */
static bool refuse_part(Compiler *c, UErrKind part, Type *a, Type *b, int arg) {
    note_unify_error(c, part, NULL, NULL, NULL, NULL, arg, a->fn.n);
    note_unify_error(c, UE_CANNOT, a, b, NULL, NULL, 0, 0);
    return false;
}

/* A type written in the class of `owner`, with the type arguments that owner gives it. */
static Type *seen_from(Compiler *c, Type *owner, Type *t) {
    if (!owner || owner->k != TY_INST || !owner->i.d->params.n)
        return t;
    return ty_apply(c, &owner->i.d->params, owner->i.p, t);
}

/* The type parameters of f as arguments, to express another method with as many in terms of f. */
static Type **own_params(Compiler *c, const Field *f) {
    Type **own = arena_alloc(CA(c), sizeof *own * (size_t)f->params.n);
    for (int i = 0; i < f->params.n; i++)
        own[i] = f->params.v[i].t;
    return own;
}

static bool same_constraints(Compiler *c, Field *f1, Type *owner1, Field *f2, Type *owner2,
                             Type **own) {
    for (int i = 0; i < f1->params.n; i++) {
        Decl *a = f1->params.v[i].d, *b = f2->params.v[i].d;
        ensure(c, a, PH_HEADER);
        ensure(c, b, PH_HEADER);
        if (a->cons.n != b->cons.n)
            return refuse_because(c, "Different number of constraints");
        for (int k = 0; k < a->cons.n; k++) {
            Type *mine = seen_from(c, owner1, a->cons.v[k]);
            Type *theirs = ty_apply(c, &f2->params, own, seen_from(c, owner2, b->cons.v[k]));
            if (!ty_eq(c, mine, theirs, EQ_STRICT))
                return refuse_because(c, "Constraints differ");
        }
    }
    return true;
}

/* Results may be narrower and arguments wider than in the method that is redefined. */
static bool is_valid_method_type(Compiler *c, Type *t1, Type *t2) {
    t1 = ty_follow(c, t1);
    t2 = ty_follow(c, t2);
    if (t1->k != TY_FUN || t2->k != TY_FUN || t1->fn.n != t2->fn.n)
        return refuse_because(c, "Different number of function arguments");
    if (!redefines_type(c, t1->fn.ret, t2->fn.ret))
        return refuse_part(c, UE_RET, t1, t2, 0);
    for (int i = 0; i < t1->fn.n; i++) {
        TArg *a = &t1->fn.a[i], *b = &t2->fn.a[i];
        c->ue.n = 0;
        if (a->opt != b->opt) {
            note_unify_error(c, UE_NOTOPT, NULL, NULL, a->name, NULL, 0, 0);
        } else {
            if (redefines_type(c, b->t, a->t))
                continue;
            /* the message names the types the other way around */
            c->ue.n = 0;
            note_unify_error(c, UE_CANNOT, a->t, b->t, NULL, NULL, 0, 0);
        }
        return refuse_part(c, UE_ARG, t1, t2, i + 1);
    }
    return true;
}

/* Whether field f1 of type t1 can take the place of f2 of type t2. owner1 and owner2 are the types
 * that declare the fields, as the class being checked sees them; NULL when nothing is to be filled
 * in. When it cannot, Compiler.ue holds the reason. */
static bool is_valid_redefinition(Compiler *c, Field *f1, Type *t1, Type *owner1, Field *f2,
                                  Type *t2, Type *owner2) {
    if (f1->params.n == f2->params.n && f1->params.n) {
        Type **own = own_params(c, f1);
        if (!same_constraints(c, f1, owner1, f2, owner2, own))
            return false;
        t2 = ty_apply(c, &f2->params, own, t2);
    }
    if (f1->kind == F_METHOD && f2->kind == F_METHOD && f1->meth != M_DYNAMIC &&
        f2->meth != M_DYNAMIC)
        return is_valid_method_type(c, t1, t2);

    /* A variable that is only read may be narrower, one that is only written may be wider. */
    if (f2->kind == F_VAR && (f2->write == ACC_NO || f2->write == ACC_NEVER))
        return redefines_type(c, t1, t2);
    if (f2->kind == F_VAR && (f2->read == ACC_NO || f2->read == ACC_NEVER))
        return redefines_type(c, t2, t1);
    if (f2->flags & FF_FINAL)
        return redefines_type(c, t1, t2);
    if (ty_eq(c, t1, t2, EQ_STRICT) && is_explicit_null(c, t1) == is_explicit_null(c, t2))
        return true;
    c->ue.n = 0;
    note_unify_error(c, UE_CANNOT, t1, t2, NULL, NULL, 0, 0);
    return false;
}

static const char *redefinition_note(Compiler *c, const char *where) {
    const char *code;
    return hx_sprintf(c->k, "\n%s field is defined here\n%s", where, unify_message(c, &code));
}

/* Whether two overloads cannot be told apart by their arguments. Results do not count. */
bool same_overload_args(Compiler *c, Field *f1, Type *t1, Field *f2, Type *t2) {
    if (f1->params.n != f2->params.n)
        return false;
    if (f1->params.n) {
        for (int i = 0; i < f1->params.n; i++) {
            /* parameters of another name or with other constraints make another signature */
            Decl *p1 = f1->params.v[i].d, *p2 = f2->params.v[i].d;
            if (p1->name != p2->name || p1->cons.n != p2->cons.n)
                return false;
            for (int k = 0; k < p1->cons.n; k++) {
                if (!ty_eq(c, p1->cons.v[k], p2->cons.v[k], EQ_STRICT))
                    return false;
            }
        }
        t2 = ty_apply(c, &f2->params, own_params(c, f1), t2);
    }
    t1 = ty_follow(c, t1);
    t2 = ty_follow(c, t2);
    if (t1->k != TY_FUN || t2->k != TY_FUN || t1->fn.n != t2->fn.n)
        return false;
    for (int i = 0; i < t1->fn.n; i++) {
        if (!ty_eq(c, t1->fn.a[i].t, t2->fn.a[i].t, EQ_STRICT))
            return false;
    }
    return true;
}

/* ---- overriding ---- */

/* The name given with @:native, or NULL. Fails for an argument that is not a string. */
static Atom *read_native_name(Compiler *c, Meta *list) {
    Meta *m = meta_find(list, ":native");
    if (!m || !m->params.n)
        return NULL;
    if (m->params.n > 1 || m->params.v[0]->k != E_STRING)
        FAIL(c, "METADATA", m->pos, "String expected");
    return m->params.v[0]->name;
}

static bool same_kind(Field *a, Field *b) {
    if (a->kind != b->kind)
        return false;
    if (a->kind == F_METHOD)
        return a->meth == b->meth;
    return a->read == b->read && a->write == b->write;
}

/* An inline method may override an ordinary one. */
static bool can_override_kind(Field *f, Field *g) {
    if (same_kind(f, g))
        return true;
    return f->kind == F_METHOD && g->kind == F_METHOD && f->meth == M_INLINE &&
           g->meth == M_NORMAL;
}

/* The nearest parent signature with the arguments of overload f. *owner receives the parent as d
 * sees it, and stays as it was when there is none. */
static Field *find_overridden_overload(Compiler *c, Decl *d, Field *f, Type **owner) {
    for (Type *t = d->super; t; t = get_super(c, t)) {
        Field *g = decl_member(c, t->i.d, f->name);
        if (!g)
            continue;
        if (g->kind == F_VAR)
            FAIL(c, "OVERRIDE", f->pos,
                 "A variable named '%s' was already declared in a superclass", f->name->s);
        Field *found = find_same_overload(c, f, field_type(c, f), g, t);
        if (found) {
            *owner = t;
            return found;
        }
    }
    return NULL;
}

/* "override" on something that no parent has. Suggests the methods of the parents. */
static _Noreturn void fail_nothing_to_override(Compiler *c, Decl *d, Field *f) {
    VEC(Atom *) names = {0};
    for (Type *t = d->super; t; t = t->i.d->super) {
        for (int i = t->i.d->fields.n - 1; i >= 0; i--) {
            Field *m = t->i.d->fields.v[i];
            if (m->kind != F_METHOD)
                continue;
            bool seen = false;
            for (int k = 0; k < names.n; k++)
                seen |= names.v[k] == m->name;
            if (!seen)
                VPUSH(CA(c), &names, m->name);
        }
    }
    const char *s = suggest_name(c, f->name->s, names.v, names.n);
    FAIL(c, "OVERRIDE", f->npos,
         "Field %s is declared 'override' but doesn't override any field%s", f->name->s,
         s ? s : "");
}

/* Checks a field of class d, which has a parent, against the parent field of the same name.
 * Marks f with FF_OVERRIDE where the word may be left out. The scope is that of the class.
 * The order of the checks decides which error is reported. */
static void check_override(Compiler *c, Decl *d, Field *f) {
    const char *name = f->name->s;
    Pos p = f->npos;
    Type *owner = NULL;
    Field *g = class_field(c, d->super, f->name, &owner);
    if (g && g->read == ACC_REQUIRE)
        g = NULL;
    if (g && f->flags & FF_OVERLOAD) {
        g = find_overridden_overload(c, d, f, &owner);
        if (!g && f->flags & FF_OVERRIDE)
            FAIL(c, "OVERRIDE", p,
                 "Field %s is declared 'override' but no compatible overload was found", name);
    }
    if (!g) {
        if (f->flags & FF_OVERRIDE)
            fail_nothing_to_override(c, d, f);
        return;
    }

    if (f->kind == F_VAR && !(d->flags & DF_EXTERN))
        FAIL(c, "OVERRIDE", p,
             "Redefinition of variable %s in subclass is not allowed. Previously declared at %s",
             name, g->owner->path->s);
    Atom *native = read_native_name(c, f->meta);
    if (native && native != read_native_name(c, g->meta))
        FAIL(c, "INVALID_DECLARATION", meta_find(f->meta, ":native")->params.v[0]->pos,
             "Field %s has different @:native value than in superclass", name);
    if (g->flags & FF_ABSTRACT) {
        if (f->flags & FF_OVERRIDE)
            FAIL(c, "OVERRIDE", p,
                 "Field %s is declared 'override' but parent field %s is 'abstract' and does not "
                 "provide any implementation to override",
                 name, name);
        f->flags |= FF_OVERRIDE;
    }
    if (g->flags & FF_OVERLOAD && !(f->flags & FF_OVERLOAD))
        FAIL(c, "OVERLOAD", p,
             "Field %s should be declared with overload since it was already declared as overload "
             "in superclass",
             name);
    if (!(f->flags & FF_OVERRIDE)) {
        if (!(d->flags & DF_EXTERN))
            FAIL(c, "OVERRIDE", p,
                 "Field %s should be declared with 'override' since it is inherited from "
                 "superclass %s",
                 name, d->super->i.d->path->s);
        f->flags |= FF_OVERRIDE;
    } else if (!(f->flags & FF_PUBLIC) && g->flags & FF_PUBLIC) {
        FAIL(c, "INVALID_MODIFIER", p,
             "Field %s has less visibility (public/private) than superclass one", name);
    } else if (g->kind == F_METHOD && g->meth == M_INLINE) {
        FAIL(c, "OVERRIDE", p, "Field %s is inlined and cannot be overridden", name);
    } else if (!can_override_kind(f, g)) {
        FAIL(c, "OVERRIDE", p, "Field %s has different property access than in superclass", name);
    }
    if (g->flags & FF_FINAL)
        FAIL(c, "OVERRIDE", p, "Cannot override final method %s", name);
    if (!is_valid_redefinition(c, f, field_type(c, f), NULL, g, field_type_in(c, g, owner), owner))
        FAIL(c, "TYPE_MISMATCH", p,
             "Field %s overrides parent class with different or incomplete type%s", name,
             redefinition_note(c, "Base"));
}

/* Called as soon as the body of a method is typed. */
void check_overriding(Compiler *c, Field *f) {
    Decl *d = f->owner;
    if (!d || d->k != D_CLASS || d->flags & DF_EXTERN || !d->super)
        return;
    if (!f->ast || f->kind != F_METHOD || f->flags & FF_STATIC)
        return;
    Scope *old = c->sc;
    c->sc = scope_new(c, d->mod, d, NULL, tp_push(c, &d->params, NULL));
    check_override(c, d, f);
    c->sc = old;
}

/* ---- interfaces ---- */

/* Queues a check for run_late_checks(). `at` keeps the order of the requests. */
static void add_late_check(Compiler *c, LateCheck q) {
    q.at = c->late_checks.n;
    VPUSH(CA(c), &c->late_checks, q);
}

/* Whether an access as a class declares it will do where an interface requests another. */
static bool access_satisfies(AccKind declared, AccKind requested) {
    if (declared == requested || requested == ACC_NO || requested == ACC_NEVER)
        return true;
    return requested == ACC_NORMAL && declared == ACC_INLINE;
}

static bool kind_satisfies(const Field *declared, const Field *requested) {
    if (declared->kind != requested->kind)
        return false;
    if (requested->kind == F_VAR) {
        if (requested->flags & FF_FINAL && !(declared->flags & FF_FINAL))
            return false;
        return access_satisfies(declared->read, requested->read) &&
               access_satisfies(declared->write, requested->write);
    }
    if (requested->kind == F_METHOD)
        return (requested->meth == M_DYNAMIC) == (declared->meth == M_DYNAMIC) &&
               (requested->meth == M_MACRO) == (declared->meth == M_MACRO);
    return true;
}

static const char *describe_kind(Compiler *c, Field *f) {
    if (f->kind == F_METHOD) {
        switch (f->meth) {
        case M_DYNAMIC: return "dynamic method";
        case M_INLINE: return "inline method";
        case M_MACRO: return "macro method";
        default: return "method";
        }
    }
    if (f->read == ACC_NORMAL && f->write == ACC_NORMAL)
        return "var";
    if (f->read == ACC_NORMAL && f->write == ACC_NEVER && f->flags & FF_FINAL &&
        !(f->flags & FF_STATIC))
        return "(default,ctor)";        /* the constructor sets it */
    return hx_sprintf(c->k, "(%s,%s)", accessor_name(f->read, true),
                      accessor_name(f->write, false));
}

static int by_name(const void *a, const void *b) {
    return strcmp((*(Field *const *)a)->name->s, (*(Field *const *)b)->name->s);
}

/* LC_INTERFACE: field g of the class against field f that the interface requests. */
static void check_requested_field(Compiler *c, const LateCheck *q) {
    Field *f = q->f, *g = q->g;
    const char *name = f->name->s;
    const char *in = q->t->i.d->path->s;
    Pos p = g->npos;
    Type *requested = field_type_in(c, f, q->t);
    Type *declared = field_type_in(c, g, q->own);
    if (f->flags & FF_PUBLIC && !(g->flags & FF_PUBLIC))
        FAIL(c, "INVALID_MODIFIER", p, "Field %s should be public as requested by %s", name, in);
    if (!kind_satisfies(g, f))
        FAIL(c, "TYPE_MISMATCH", p,
             "Field %s has different property access than in %s (%s should be %s)", name, in,
             describe_kind(c, g), describe_kind(c, f));
    if (!is_valid_redefinition(c, g, declared, q->own, f, requested, q->t))
        FAIL(c, "TYPE_MISMATCH", p, "Field %s has different type than in %s%s", name, in,
             redefinition_note(c, "Interface"));
}

/* The field of class d or a parent that answers to field f of an interface, whose type there is t.
 * *owner receives the class that has it. A field with overloads must have the signature. */
static Field *find_implementation(Compiler *c, Decl *d, Field *f, Type *t, Type **owner) {
    for (Type *q = d->self; q; q = get_super(c, q)) {
        Field *g = decl_member(c, q->i.d, f->name);
        *owner = q;
        if (g && (g->overloads.n || g->flags & FF_OVERLOAD))
            g = find_same_overload(c, f, t, g, q);
        if (g)
            return g;
    }
    return NULL;
}

/* An abstract class may leave a method of its interface open; it then has it as an abstract one. */
static void add_abstract_method(Compiler *c, Decl *d, const Field *f, Type *t) {
    Field *copy = ANEW(CA(c), Field);
    *copy = *f;
    copy->type = t;
    copy->sig = SIG_READY; /* the signature is ready */
    copy->flags |= FF_ABSTRACT;
    copy->owner = d;
    copy->overloads.n = copy->overloads.cap = 0;
    copy->overloads.v = NULL;
    Field *base = decl_member(c, d, f->name);
    if (base)
        VPUSH(CA(c), &base->overloads, copy);
    else
        VPUSH(CA(c), &d->fields, copy);
}

static _Noreturn void fail_missing_member(Compiler *c, Decl *d, const char *name, Decl *in) {
    FAIL(c, "MISSING_FIELD", d->npos, "Field %s needed by %s is missing", name, in->path->s);
}

/* The accessors of a property belong to the interface as well. */
static void check_requested_accessors(Compiler *c, Decl *d, Field *f, Decl *in) {
    if (f->kind != F_VAR || d->k != D_CLASS || d->flags & (DF_EXTERN | DF_ABSTRACT))
        return;
    for (int write = 0; write < 2; write++) {
        if ((write ? f->write : f->read) != ACC_CALL)
            continue;
        const char *accessor = hx_sprintf(c->k, "%s_%s", write ? "set" : "get", f->name->s);
        Type *owner = NULL;
        if (!class_field(c, d->self, ATOM(c, accessor), &owner))
            fail_missing_member(c, d, accessor, in);
    }
}

typedef struct InterfaceField {
    Decl *d;
    Type *it;
    Field *f;
} InterfaceField;

/* Finds what d has for one field of the interface instance `it` and queues the comparison. */
static void check_interface_field(Compiler *c, void *ud) {
    const InterfaceField *q = ud;
    Decl *d = q->d;
    Type *it = q->it;
    Field *f = q->f;
    Decl *in = it->i.d;
    Type *t = field_type_in(c, f, it);
    Type *owner = NULL;
    Field *g = find_implementation(c, d, f, t, &owner);
    if (!g) {
        if (d->k == D_INTERFACE)
            return;
        if (d->flags & DF_ABSTRACT && f->kind == F_METHOD) {
            add_abstract_method(c, d, f, t);
            return;
        }
        if (d->flags & DF_EXTERN)
            return;
        const char *missing = f->name->s;
        if (f->kind == F_VAR && f->read == ACC_CALL) {
            /* names are asked for in their order, so the getter may be missed first */
            const char *getter = hx_sprintf(c->k, "get_%s", missing);
            if (strcmp(getter, missing) < 0 &&
                !class_field(c, d->self, ATOM(c, getter), &owner))
                missing = getter;
        }
        fail_missing_member(c, d, missing, in);
    }
    check_requested_accessors(c, d, f, in);
    add_late_check(c, (LateCheck){.k = LC_INTERFACE, .stage = 1, .d = d, .f = f, .g = g,
                                  .t = it, .own = owner});
}

/* Checks d against the interface instance `it` and those it extends, which come first. */
static void check_interface(Compiler *c, Decl *d, Type *it, int depth) {
    Decl *in = it->i.d;
    if (depth > 60)
        return;
    ensure(c, in, PH_FIELDS);
    for (int i = 0; i < in->impl.n; i++)
        check_interface(c, d, ty_apply(c, &in->params, it->i.p, in->impl.v[i]), depth + 1);

    /* The order of names decides which missing field is reported. */
    Field **sorted = arena_alloc(CA(c), sizeof *sorted * (size_t)(in->fields.n + 1));
    if (in->fields.n)
        memcpy(sorted, in->fields.v, sizeof *sorted * (size_t)in->fields.n);
    qsort(sorted, (size_t)in->fields.n, sizeof *sorted, by_name);
    for (int i = 0; i < in->fields.n; i++) {
        for (int k = 0; k < overload_count(sorted[i]); k++) {
            InterfaceField q = {d, it, get_overload(sorted[i], k)};
            recover(c, check_interface_field, &q);
        }
    }
}

/* ---- abstract classes ---- */

/* Whether d or a parent above `stop` has a body for the abstract method f, whose type is t. */
static bool is_implemented(Compiler *c, Decl *d, Field *f, Type *t, Decl *stop) {
    for (Type *q = d->self; q && q->i.d != stop; q = get_super(c, q)) {
        Field *g = decl_member(c, q->i.d, f->name);
        for (int i = 0; g && i < overload_count(g); i++) {
            Field *candidate = get_overload(g, i);
            if (candidate->flags & FF_ABSTRACT)
                continue;
            /* Even a single abstract method requires a matching signature. */
            if (same_overload_args(c, f, t, candidate, field_type_in(c, candidate, q)))
                return true;
        }
    }
    return false;
}

typedef struct MissingMethod {
    Field *f;
    Type *t; /* seen from the class that lacks it */
} MissingMethod;

typedef VEC(MissingMethod) MissingMethods;

/* Keeps the list in the order of names. An abstract method that a nearer parent declares again
 * is asked for once. */
static void add_missing(Compiler *c, MissingMethods *list, Field *f, Type *t) {
    int at = 0;
    for (int i = 0; i < list->n; i++) {
        const MissingMethod *m = &list->v[i];
        int order = strcmp(m->f->name->s, f->name->s);
        if (order == 0 && same_overload_args(c, m->f, m->t, f, t))
            return;
        if (order <= 0)
            at = i + 1;
    }
    VPUSH(CA(c), list, ((MissingMethod){f, t}));
    memmove(list->v + at + 1, list->v + at, sizeof *list->v * (size_t)(list->n - 1 - at));
    list->v[at] = (MissingMethod){f, t};
}

/* "name(a:Int, b:String)", with the types as they are declared. */
static const char *show_method(Compiler *c, Field *f) {
    Type *t = ty_follow(c, field_type(c, f));
    const char *args = "";
    for (int i = 0; t->k == TY_FUN && i < t->fn.n; i++) {
        const TArg *arg = &t->fn.a[i];
        args = hx_sprintf(c->k, "%s%s%s:%s", args, i ? ", " : "", arg->name->s, ty_str(c, arg->t));
    }
    return hx_sprintf(c->k, "%s(%s)", f->name->s, args);
}

/* The methods follow the error. The classic format shows where each of them is declared. */
static _Noreturn void fail_unimplemented(Compiler *c, Decl *d, const MissingMethods *list) {
    Core *k = c->k;
    bool one = list->n == 1;
    char *advice = hx_sprintf(k, "Implement %s or make %s abstract as well", one ? "it" : "them",
                              d->name->s);
    const char *more = k->classic ? "" : hx_join(k, "\n", advice, "");
    Diag *lines = NULL; /* of the classic format */
    for (int i = list->n - 1; i >= 0; i--) {
        Field *f = list->v[i].f;
        Diag *line = ANEW(CA(c), Diag);
        *line = (Diag){.pos = f->npos, .msg = hx_join(k, "... ", show_method(c, f), ""),
                       .next = lines};
        lines = line;
    }
    for (int i = 0; i < list->n && !k->classic; i++)
        more = hx_join(k, more, "\n", show_method(c, list->v[i].f));
    hx_describe(k, "MISSING_FIELD", d->npos,
                "This class extends abstract class %s but doesn't implement the following method%s%s",
                d->super->i.d->path->s, one ? "" : "s", more);
    if (k->classic) {
        k->diag.next = ANEW(CA(c), Diag);
        *k->diag.next = (Diag){.pos = d->npos, .msg = advice, .next = lines};
    }
    hx_rethrow(k);
}

/* LC_ABSTRACT: a class that is not abstract has every method its abstract parents ask for. */
static void check_abstract_methods(Compiler *c, Decl *d) {
    MissingMethods missing = {0};
    for (Type *q = d->super; q; q = get_super(c, q)) {
        Decl *parent = q->i.d;
        ensure(c, parent, PH_CHECKED);
        for (int i = 0; i < parent->fields.n; i++) {
            Field *f = parent->fields.v[i];
            for (int k = 0; k < overload_count(f); k++) {
                Field *g = get_overload(f, k);
                if (!(g->flags & FF_ABSTRACT))
                    continue;
                Type *t = field_type_in(c, g, q);
                if (!is_implemented(c, d, g, t, parent))
                    add_missing(c, &missing, g, t);
            }
        }
    }
    if (missing.n)
        fail_unimplemented(c, d, &missing);
}

/* ---- final fields ---- */

typedef VEC(Field *) FieldVec;

/* Removes from `left` every field that e assigns through this, on whatever path. */
static void remove_assigned(TExpr *e, FieldVec *left) {
    if (!e)
        return;
    if (e->k == X_BINOP && e->op == OP_ASSIGN && e->a->k == X_FIELD) {
        TExpr *target = e->a;
        if (target->a && target->a->k == X_THIS && target->fld) {
            for (int i = 0; i < left->n; i++) {
                if (left->v[i] == target->fld)
                    left->v[i--] = left->v[--left->n];
            }
        }
    }
    if (e->k == X_FUNC) {
        remove_assigned(e->fn->body, left);
        return;
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++)
        remove_assigned(iter_children(e, i), left);
}

static bool is_open_final(const Field *f) {
    return f->kind == F_VAR && f->flags & FF_FINAL && !(f->flags & FF_EXTERN) && f->ast &&
           f->ast->kind == FD_VAR && !f->ast->init;
}

/* Final fields without a value need a constructor that assigns them. Those of abstract parents
 * without a constructor are left to the class below. */
void check_final_vars(Compiler *c, Decl *d) {
    if (d->k != D_CLASS || d->flags & DF_EXTERN)
        return;
    if (meta_has(d->meta, ":structInit") && !d->ctor)
        return;

    FieldVec left = {0};
    for (Decl *q = d;;) {
        for (int i = 0; i < q->fields.n; i++) {
            if (is_open_final(q->fields.v[i]))
                VPUSH(CA(c), &left, q->fields.v[i]);
        }
        Decl *parent = q->super ? q->super->i.d : NULL;
        if (!parent || !(parent->flags & DF_ABSTRACT) || parent->ctor)
            break;
        q = parent;
    }
    if (!left.n)
        return;

    if (!d->ctor) {
        if (d->flags & DF_ABSTRACT)
            return;
        FAIL(c, "UNINITIALIZED", d->pos,
             "This class has uninitialized final vars, which requires a constructor");
    }
    if (!d->ctor->expr)
        return;
    remove_assigned(d->ctor->expr->fn->body, &left);
    if (left.n)
        FAIL(c, "UNINITIALIZED", d->npos, "Some final fields are uninitialized in this class");
}

/* ---- properties ---- */

/* Why property f has no usable accessor `name`. */
static _Noreturn void fail_missing_accessor(Compiler *c, Decl *d, Field *f, Atom *name) {
    bool is_static = f->flags & FF_STATIC;
    Field *other = is_static ? decl_member(c, d, name) : decl_static(c, d, name);
    if (other && d->k == D_ABSTRACT)
        FAIL(c, "INVALID_DECLARATION", other->pos,
             "Mixing abstract implementation and static properties/accessors is not allowed");
    if (other)
        FAIL(c, "INVALID_DECLARATION", other->pos,
             "Method %s is no valid accessor for %s because it is %sstatic", name->s, f->name->s,
             is_static ? "not " : "");
    VPUSH(CA(c), &c->lost_names, name);
    FAIL(c, "MISSING_FIELD", f->pos, "Method %s required by property %s is missing", name->s,
         f->name->s);
}

/* Checks that the getter or setter of property f exists. Whether its type fits is a late check: the
 * first call only queues LC_ACCESSOR, which calls again with `compare`. */
static void check_accessor(Compiler *c, Decl *d, Field *f, bool set, bool compare) {
    Atom *name = ATOM(c, hx_sprintf(c->k, "%s_%s", set ? "set" : "get", f->name->s));
    Type *owner = d->self, *t = field_type(c, f);
    Field *g;
    if (f->flags & FF_STATIC)
        g = decl_static(c, d, name);
    else if (d->k == D_ABSTRACT)
        g = decl_member(c, d, name);
    else
        g = class_field(c, d->self, name, &owner);
    if (!g || g->kind != F_METHOD) {
        if (d->flags & DF_EXTERN)
            return;
        fail_missing_accessor(c, d, f, name);
    }
    if (!compare) {
        add_late_check(c, (LateCheck){.k = LC_ACCESSOR, .stage = 1, .d = d, .f = f, .set = set});
        return;
    }

    if (g->meth == M_MACRO)
        FAIL(c, "INVALID_DECLARATION", f->pos,
             "%s: Macro methods cannot be used as property accessor", name->s);
    /* () -> T or (value:T) -> T */
    TArg *arg = arena_alloc(CA(c), sizeof *arg);
    *arg = (TArg){.name = ATOM(c, "value"), .t = t};
    Type *want = ty_fun(c, arg, set, t);
    if (g->overloads.n)
        return;
    if (!ty_unify(c, owner ? field_type_in(c, g, owner) : field_type(c, g), want)) {
        const char *code, *why = unify_message(c, &code);
        FAIL(c, "TYPE_MISMATCH", g->pos, "In method %s required by property %s\n%s", name->s,
             f->name->s, why);
    }
}

/* Whether the access is written as the plain word `set`, which stands for the method set_name. */
static bool has_setter(const Field *f) {
    return f->write == ACC_CALL && !strcmp(f->ast->set->s, "set");
}

static bool has_getter(const Field *f) {
    return f->read == ACC_CALL && !strcmp(f->ast->get->s, "get");
}

/* The same check when a write meets the setter first. */
void check_setter(Compiler *c, Field *f) {
    Decl *d = f->owner;
    if (!d || (d->k != D_CLASS && d->k != D_ABSTRACT) || d->flags & DF_STD)
        return;
    if (!f->ast || f->ast->kind != FD_PROP || !has_setter(f))
        return;
    /* an error here is not about the argument being typed */
    Scope *old = c->sc;
    Atom *arg = c->arg_name;
    c->sc = scope_new(c, d->mod, d, NULL, tp_push(c, &d->params, NULL));
    c->arg_name = NULL;
    check_accessor(c, d, f, true, true);
    c->arg_name = arg;
    c->sc = old;
}

static void check_property(Compiler *c, void *ud) {
    Field *f = ud;
    if (has_setter(f))
        check_accessor(c, f->owner, f, true, false);
    if (has_getter(f))
        check_accessor(c, f->owner, f, false, false);
}

static void check_properties(Compiler *c, Decl *d) {
    for (int is_static = 0; is_static < 2; is_static++) {
        for (int i = 0; i < (is_static ? d->statics.n : d->fields.n); i++) {
            Field *f = is_static ? d->statics.v[i] : d->fields.v[i];
            if (f->owner != d || f->kind != F_VAR || !f->ast || f->ast->kind != FD_PROP)
                continue;
            recover(c, check_property, f);
        }
    }
}

static void check_params(Compiler *c, TParams *params) {
    for (int i = 0; i < params->n; i++)
        ensure(c, params->v[i].d, PH_HEADER);
    for (int i = 0; i < params->n; i++)
        load_default_type(c, &params->v[i]);
}

/* ---- operators, overloads and casts of abstracts ---- */

/* Whether a function has n arguments, or one more that receives the position of the call. */
static bool takes_only(Compiler *c, Type *ft, int n) {
    if (ft->fn.n == n)
        return true;
    return ft->fn.n == n + 1 && ft->fn.a[n].opt && pos_infos_type(c, ft->fn.a[n].t);
}

/* Whether an argument is of abstract d, or not known yet. */
static bool may_be(Compiler *c, Type *t, Decl *d) {
    t = ty_follow(c, t);
    return t->k == TY_MONO || ty_is(c, t, d);
}

/* `self` and `under` are the names of the abstract and its underlying type for messages.
 * `own` is 1 when `this` is an operand that the type ft does not list. */
static void check_unary_operator(Compiler *c, Decl *d, const FieldDecl *fd, Type *ft, int own,
                                 const char *self, const char *under) {
    bool is_static = fd->flags & AC_STATIC;
    if (ft->fn.n == 1 - own) {
        if (is_static && !may_be(c, ft->fn.a[0].t, d))
            FAIL(c, "OPERATOR_TYPE", fd->pos, "%s should be %s", ty_str(c, ft->fn.a[0].t), self);
        return;
    }
    const char *args = own ? hx_sprintf(c->k, "this : %s", under) : "";
    for (int i = 0; i < ft->fn.n; i++) {
        TArg *a = &ft->fn.a[i];
        args = hx_sprintf(c->k, "%s%s%s%s : %s", args, *args ? ", " : "", a->opt ? "?" : "",
                          a->name->s, ty_str(c, a->t));
    }
    FAIL(c, "OPERATOR_TYPE", fd->pos, "(%s) -> %s should be %s -> Unknown<0>", args,
         ty_str(c, ft->fn.ret), is_static ? self : under);
}

/* The function behind @:op must have the shape of its operator. */
static void check_operator(Compiler *c, Decl *d, const AbsOp *o, const char *self,
                           const char *under) {
    const FieldDecl *fd = o->f->ast;
    if (!fd || fd->kind != FD_FUN)
        return;
    bool is_static = fd->flags & AC_STATIC;
    Type *ft = ty_follow(c, field_type(c, o->f));
    if (ft->k != TY_FUN)
        return;
    int own = is_static ? 0 : 1;        /* `this` is not listed */
    if (fd->fn->args.n != ft->fn.n)
        own = 0;
    if (o->unary) {
        check_unary_operator(c, d, fd, ft, own, self, under);
        return;
    }
    if (!takes_only(c, ft, 2 - own))
        FAIL(c, "OPERATOR_TYPE", fd->pos,
             is_static ? "Static @:op functions must accept exactly two arguments"
                       : "Member @:op functions must accept exactly one argument");
    if (!is_static)
        return;
    if (o->commutative && ty_is(c, ft->fn.a[1].t, d))
        FAIL(c, "METADATA", fd->pos,
             "Invalid metadata: @:commutative is only allowed if the right argument is not %s",
             self);
    if (!may_be(c, ft->fn.a[0].t, d) && !may_be(c, ft->fn.a[1].t, d))
        FAIL(c, "OPERATOR_TYPE", fd->pos, "The left or right argument type must be %s", self);
}

static bool is_written_method(const Field *f) {
    return f && f->ast && f->ast->kind == FD_FUN && f->meth != M_MACRO;
}

/* The two @:resolve functions: (name) -> T to read and (name, value) -> T to write. */
static void check_resolvers(Compiler *c, Decl *d, const char *self, const char *under) {
    Field *write = d->res_write;
    if (is_written_method(write)) {
        Type *ft = ty_follow(c, field_type(c, write));
        bool is_static = write->ast->flags & AC_STATIC;
        if (ft->k == TY_FUN && !takes_only(c, ft, is_static ? 3 : 2))
            FAIL(c, "OPERATOR_TYPE", write->ast->pos,
                 "Field type of resolve must be %s -> String -> T", is_static ? self : under);
    }
    Field *read = d->res_read;
    if (is_written_method(read)) {
        Type *ft = ty_follow(c, field_type(c, read));
        if (ft->k != TY_FUN)
            return;
        Pos p = read->ast->pos;
        /* a static one takes `this` before the name */
        int name_index = read->ast->flags & AC_STATIC ? 1 : 0;
        if (ft->fn.n <= name_index)
            FAIL(c, "OPERATOR_TYPE", p, "Field type of resolve must be %s -> String -> T",
                 name_index ? self : under);
        if (name_index && !read->ast->fn->was_macro && !may_be(c, ft->fn.a[0].t, d))
            FAIL(c, "OPERATOR_TYPE", p, "First argument type must be %s", self);
        if (!may_be(c, ft->fn.a[name_index].t, c->t_string->i.d))
            FAIL(c, "OPERATOR_TYPE", p, "Second argument type must be String");
    }
}

static void check_operators(Compiler *c, Decl *d) {
    const char *self = ty_str(c, d->self), *under = ty_str(c, d->under);
    for (int i = 0; i < d->ops.n; i++)
        check_operator(c, d, &d->ops.v[i], self, under);
    check_resolvers(c, d, self, under);
}

/* LC_OVERLOADS: no two signatures of one name take the same arguments. */
static void check_overloads(Compiler *c, Field **fields, int n) {
    for (int i = 0; i < n; i++) {
        Field *f = fields[i];
        for (int a = 1; a < overload_count(f); a++) {
            for (int b = 0; b < a; b++) {
                Field *later = get_overload(f, a), *earlier = get_overload(f, b);
                if (same_overload_args(c, earlier, field_type(c, earlier), later,
                                       field_type(c, later)))
                    FAIL(c, "OVERLOAD", earlier->pos,
                         "Another overloaded field of same signature was already declared : %s",
                         f->name->s);
            }
        }
    }
}

/* LC_CASTS: @:to functions accept the underlying type, and every `from` and `to` type loads. */
static void check_casts(Compiler *c, Decl *d) {
    for (int i = 0; i < d->to.n; i++) {
        Field *f = d->to.v[i].f;
        if (!f || !(f->flags & FF_STATIC) || !f->ast || f->ast->kind != FD_FUN ||
            d->flags & DF_MULTITYPE)
            continue;
        Type *t = ty_follow(c, field_type(c, f));
        Type *under = ty_apply(c, &d->params, ty_inst_monos(c, d)->i.p, d->under);
        if (t->k == TY_FUN && t->fn.n)
            unify_or_fail(c, under, t->fn.a[0].t, f->pos);
    }
    /* Unused declarations are forced in reverse source order. */
    int from = d->ast->from.n, to = d->ast->to.n;
    while (from || to) {
        bool from_is_last =
            !to || (from && d->ast->from.v[from - 1]->pos.lo > d->ast->to.v[to - 1]->pos.lo);
        if (from_is_last)
            ty_cast_target(c, d, --from, false);
        else
            ty_cast_target(c, d, --to, true);
    }
}

/* ---- late checks ---- */

/* The order of late checks, which decides the error that is seen first: the module asked for last
 * comes first (Module.late), then the higher stage. Within one stage the last request comes first,
 * except that stage 0 keeps the order of the classes. */
static int by_late_order(const void *a, const void *b) {
    const LateCheck *x = a, *y = b;
    if (x->d->mod != y->d->mod)
        return y->d->mod->late - x->d->mod->late;
    if (x->stage != y->stage)
        return y->stage - x->stage;
    if (x->stage == 0 && x->d != y->d)
        return x->at - y->at;
    return y->at - x->at;
}

void add_final_check(Compiler *c, Decl *d) {
    add_late_check(c, (LateCheck){.k = LC_FINALS, .stage = 2, .d = d});
}

static void run_late_check(Compiler *c, void *ud) {
    const LateCheck *q = ud;
    Decl *d = q->d;
    Scope *old = c->sc;
    c->sc = scope_new(c, d->mod, d, NULL, tp_push(c, &d->params, NULL));
    switch (q->k) {
    case LC_INTERFACE:
        check_requested_field(c, q);
        break;
    case LC_ACCESSOR:
        check_accessor(c, d, q->f, q->set, true);
        break;
    case LC_ABSTRACT:
        check_abstract_methods(c, d);
        break;
    case LC_CASTS:
        check_casts(c, d);
        break;
    case LC_FINALS:
        check_final_vars(c, d);
        break;
    case LC_OVERLOADS:
        check_overloads(c, d->fields.v, d->fields.n);
        check_overloads(c, d->statics.v, d->statics.n);
        break;
    }
    c->sc = old;
}

/* A check may load further declarations, whose own checks then make up the next round. Each round
 * works on a copy, as the list can grow and move meanwhile. */
void run_late_checks(Compiler *c) {
    while (c->late_checks.n) {
        int n = c->late_checks.n;
        LateCheck *round = arena_alloc(CA(c), sizeof *round * (size_t)n);
        memcpy(round, c->late_checks.v, sizeof *round * (size_t)n);
        c->late_checks.n = 0;
        /* a module gets the place of its first request */
        for (int i = n - 1; i >= 0; i--)
            round[i].d->mod->late = i;
        qsort(round, (size_t)n, sizeof *round, by_late_order);
        for (int i = 0; i < n; i++)
            recover(c, run_late_check, &round[i]);
    }
}

static void check_override_in_scope(Compiler *c, void *ud) {
    Field *f = ud;
    check_override(c, f->owner, f);
}

/* Methods are compared with those they override by check_overriding(), after their bodies. */
static void check_overridden_vars(Compiler *c, Decl *d) {
    for (int i = 0; i < d->fields.n; i++) {
        for (int k = 0; k < overload_count(d->fields.v[i]); k++) {
            Field *f = get_overload(d->fields.v[i], k);
            if (f->owner != d || !f->ast)
                continue;
            if (d->super) {
                if (f->kind == F_VAR)
                    recover(c, check_override_in_scope, f);
            } else if (f->flags & FF_OVERRIDE) {
                FAIL_LATER(c, "OVERRIDE", f->pos,
                       "Invalid modifier: override on field of class that has no parent");
            }
        }
    }
}

/* The entry for one declaration, whose fields are loaded. */
void check_decl(Compiler *c, Decl *d) {
    /* A class first loaded while typing a body can reach this point before its
     * parent. An abstract parent installs the methods left open by its interfaces
     * during its own check, before we decide which methods need override. */
    if (d->super && (d->super->i.d->flags & DF_ABSTRACT))
        ensure(c, d->super->i.d, PH_CHECKED);
    check_params(c, &d->params);
    for (int i = 0; i < d->fields.n; i++)
        check_params(c, &d->fields.v[i]->params);
    for (int i = 0; i < d->statics.n; i++)
        check_params(c, &d->statics.v[i]->params);

    Scope *old = c->sc;
    c->sc = scope_new(c, d->mod, d, NULL, tp_push(c, &d->params, NULL));
    if ((d->k == D_CLASS || d->k == D_ABSTRACT) && !(d->flags & DF_STD))
        check_properties(c, d);
    if (d->k == D_CLASS || d->k == D_INTERFACE) {
        if (!d->ctor)
            check_final_vars(c, d);
        add_late_check(c, (LateCheck){.k = LC_OVERLOADS, .d = d});
        if (d->k == D_CLASS && d->super && !(d->flags & (DF_ABSTRACT | DF_EXTERN)))
            add_late_check(c, (LateCheck){.k = LC_ABSTRACT, .d = d});
        for (int i = 0; i < d->impl.n; i++)
            check_interface(c, d, d->impl.v[i], 0);
        if (d->k == D_CLASS && !(d->flags & DF_EXTERN))
            check_overridden_vars(c, d);
    }
    if (d->k == D_ABSTRACT && !(d->flags & (DF_CORE | DF_STD)) && d->under) {
        check_operators(c, d);
        add_late_check(c, (LateCheck){.k = LC_CASTS, .stage = -1, .d = d});
    }
    c->sc = old;
}

/* ---- after typing ---- */

/* A call of a method that assigns `this` of an abstract changes the variable it is called on, and
 * a method doing so with its own `this` assigns it as well. Repeats until no method is added. */
static void check_receivers(Compiler *c) {
    for (bool again = true; again;) {
        again = false;
        for (int i = 0; i < c->this_mods.n; i++) {
            ThisMod *m = &c->this_mods.v[i];
            if (!(m->callee->flags & FF_MOD_THIS))
                continue;
            if (!m->v || m->v->is_final)
                FAIL(c, "READ_ONLY", m->p, "Cannot modify abstract value of final field");
            m->v->mutated = true;
            if (!m->self || !m->caller || m->caller->flags & FF_MOD_THIS)
                continue;
            if (m->caller->meth != M_INLINE && strcmp(m->caller->name->s, "new"))
                FAIL(c, "ABSTRACT_TYPE", m->p,
                     "Abstract 'this' value can only be modified inside an inline function. '%s' "
                     "modifies 'this'",
                     m->callee->name->s);
            m->caller->flags |= FF_MOD_THIS;
            again = true;
        }
    }
}

/* Whether e surely returns. Coarser than dead_end() in flow.c: only a return counts. */
static bool always_returns(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    switch (e->k) {
    case X_RETURN:
        return true;
    case X_IF:
        return e->c && always_returns(e->b) && always_returns(e->c);
    case X_SWITCH:
        if (!e->c)
            return false;
        for (int i = 0; i < e->ncases; i++) {
            if (!always_returns(e->cases[i].body))
                return false;
        }
        return always_returns(e->c);
    case X_TRY:
        for (int i = 0; i < e->ncases; i++) {
            if (!always_returns(e->catches[i].body))
                return false;
        }
        return always_returns(e->a);
    case X_WHILE:
        if (e->flag)
            return false;
        break;      /* the body of do ... while surely runs */
    default:
        break;
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (always_returns(iter_children(e, i)))
            return true;
    }
    return false;
}

/* The first return in e that inlining cannot replace, or NULL. Inlining copies a body to the place
 * of a call, so only its last action may return: `last` says that e is that. A call of a parent
 * constructor that is not inline is found too, as an X_SUPER. */
TExpr *find_early_return(TExpr *e, bool last) {
    if (!e || e->k == X_FUNC)
        return NULL;
    TExpr *r;
    switch (e->k) {
    case X_RETURN:
        return last ? find_early_return(e->a, true) : e;
    case X_BLOCK:
        for (int i = 0; i < e->nargs; i++) {
            TExpr *s = e->args[i];
            bool is_final = last && i == e->nargs - 1;
            /* in "if (a) return b; c" what follows is the other branch */
            if (last && !is_final && s->k == X_IF && !s->c && always_returns(s->b)) {
                r = find_early_return(s->a, false);
                if (!r)
                    r = find_early_return(s->b, true);
            } else {
                r = find_early_return(s, is_final);
            }
            if (r)
                return r;
        }
        return NULL;
    case X_IF:
        r = find_early_return(e->a, false);
        if (!r)
            r = find_early_return(e->b, last && e->c);
        return r ? r : find_early_return(e->c, last);
    case X_SUPER:
        /* An inline parent constructor expands to its own body. */
        if (e->fld && e->fld->meth == M_INLINE && e->fld->expr && e->fld->expr->k == X_FUNC)
            return find_early_return(e->fld->expr->fn->body, true);
        return e;
    case X_SWITCH:
        r = find_early_return(e->a, false);
        for (int i = 0; i < e->ncases && !r; i++)
            r = find_early_return(e->cases[i].body, last && (e->c || e->flag));
        return r ? r : find_early_return(e->c, last);
    case X_TRY:
        for (int i = 0; i < e->ncases; i++) {
            r = find_early_return(e->catches[i].body, last);
            if (r)
                return r;
        }
        return find_early_return(e->a, last);
    case X_PAREN:
    case X_CAST:
        return find_early_return(e->a, last);
    default: {
        int n = child_count(e);
        for (int i = 0; i < n; i++) {
            r = find_early_return(iter_children(e, i), false);
            if (r)
                return r;
        }
        return NULL;
    }
    }
}

/* An inlined call always runs the body it names, which is wrong once a subclass has another. */
static void check_not_overridden(Compiler *c, const InlineCheck *q) {
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        if (d->k != D_CLASS || d == q->f->owner)
            continue;
        bool is_subclass = false;
        for (Decl *u = d; u->super && !is_subclass; u = u->super->i.d)
            is_subclass = u->super->i.d == q->f->owner;
        if (is_subclass && decl_member(c, d, q->f->name))
            FAIL(c, "INLINE", q->p, "Cannot force inline-call to %s because it is overridden",
                 q->f->name->s);
    }
}

static void check_inline_request(Compiler *c, void *ud) {
    const InlineCheck *q = ud;
    Field *f = q->f;
    if (f->expr && f->expr->k == X_FUNC) {
        TExpr *r = find_early_return(f->expr->fn->body, true);
        if (r && r->k == X_SUPER) {
            if (strcmp(f->name->s, "new"))
                FAIL(c, "INLINE", r->pos, "Cannot inline function containing super");
            return;
        }
        if (r && f->meth == M_INLINE)
            FAIL(c, "INLINE", r->pos, "Cannot inline a not final return");
        if (r)
            FAIL(c, "INLINE", q->p,
                 "Function %s cannot be inlined because of a not final return", f->name->s);
    }
    if (q->virt)
        check_not_overridden(c, q);
}

/* Checks that need every loaded type. */
void check_types_done(Compiler *c) {
    run_late_checks(c);
    check_receivers(c);
    for (int i = 0; i < c->type_values.n; i++)
        check_type_value(c, c->type_values.v[i].d, c->type_values.v[i].p);
    if (c->abs_cycles.n)
        FAIL(c, "RECURSIVE_TYPE", c->abs_cycles.v[0]->pos,
             "Abstract underlying type cannot be recursive");
    for (int i = 0; i < c->inline_checks.n; i++)
        recover(c, check_inline_request, &c->inline_checks.v[i]);
}
