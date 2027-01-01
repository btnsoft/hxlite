/* Type construction, traversal, unification and printing.
 *
 * Sections: construction and following, substitution, inheritance, monomorph binding, recursion
 * guards, kinds of fields, equality, subtyping, printing.
 *
 * Two questions are asked about a pair of types. equate() wants them to be the same type,
 * unify() wants a value of `a` to be usable where `b` is expected. Both may bind unknown types
 * (monomorphs) while they answer, and both leave the bindings behind even when the answer is no.
 * The public ty_* functions undo them through the trail; internal callers that try one of several
 * ways do the same with trail_mark() and trail_undo().
 *
 * Errors are collected in Compiler.ue, innermost first. A caller that recovers from a failure cuts
 * the list back to its earlier length, otherwise a later message would explain the wrong attempt.
 *
 * Recursive types would keep both questions busy forever. Every kind of comparison therefore has a
 * stack of the pairs it is working on, see "recursion guards" below. */
#include "typer.h"

#include <stdio.h>
#include <stdlib.h>

/* ---- construction and following ---- */

/* These look at the outermost type only. Call ty_resolve() first. */
static bool is_typedef(const Type *t) {
    return t->k == TY_INST && t->i.d->k == D_TYPEDEF;
}

static bool is_abstract(const Type *t) {
    return t->k == TY_INST && t->i.d->k == D_ABSTRACT;
}

static bool is_null_wrapper(const Compiler *c, const Type *t) {
    return t->k == TY_INST && t->i.d == c->d_null;
}

static bool is_void_instance(const Compiler *c, const Type *t) {
    return t->k == TY_INST && t->i.d == c->d_void;
}

/* Dynamic without an element type, as opposed to Dynamic<T>. */
static bool is_plain_dynamic(const Type *t) {
    return t->k == TY_DYN && !t->dyn;
}

/* Structures with fields of their own. The others are the static side of a declaration. */
static bool has_own_fields(const Anon *structure) {
    return structure->status <= AS_CONST;
}

Type *ty_new(Compiler *c, TypeKind k) {
    Type *type = ANEW(CA(c), Type);
    type->k = (uint8_t)k;
    return type;
}

Type *ty_mono(Compiler *c) {
    Type *t = ty_new(c, TY_MONO);
    t->m.id = c->next_mono++;
    return t;
}

Type *ty_inst(Compiler *c, Decl *d, Type **p) {
    if (d->params.n == 0 && d->self)
        return d->self;
    Type *t = ty_new(c, TY_INST);
    t->i.d = d;
    t->i.p = p;
    return t;
}

Type *ty_inst1(Compiler *c, Decl *d, Type *p) {
    Type **v = arena_alloc(CA(c), sizeof *v);
    v[0] = p;
    return ty_inst(c, d, v);
}

Type *ty_inst_monos(Compiler *c, Decl *d) {
    Type **v = arena_alloc(CA(c), sizeof *v * (size_t)(d->params.n + 1));
    for (int i = 0; i < d->params.n; i++)
        v[i] = ty_mono(c);
    return ty_inst(c, d, v);
}

Type *ty_fun(Compiler *c, TArg *a, int n, Type *ret) {
    Type *t = ty_new(c, TY_FUN);
    t->fn.a = a;
    t->fn.n = n;
    t->fn.ret = ret;
    return t;
}

Type *ty_anon(Compiler *c, AnonStatus s) {
    Type *t = ty_new(c, TY_ANON);
    t->an = ANEW(CA(c), Anon);
    t->an->status = s;
    return t;
}

Type *ty_null(Compiler *c, Type *t) {
    Type *resolved = ty_resolve(t);
    if (is_null_wrapper(c, resolved))
        return resolved;
    return ty_inst1(c, c->d_null, t);
}

Type *ty_resolve(Type *t) {
    while (t->k == TY_MONO && t->m.link)
        t = t->m.link;
    return t;
}

Type *ty_expand_typedef(Compiler *c, Type *t) {
    Decl *d = t->i.d;
    ensure(c, d, PH_HEADER);
    if (!d->under)
        FAIL(c, ERR_RECURSIVE_TYPE, d->npos, MSG_RECURSIVE_TYPEDEF);
    return ty_apply(c, &d->params, t->i.p, d->under);
}

/* Looks through bound unknown types and typedefs, and through Null<T> when asked to.
 * A chain that does not end is given up; the declaration that causes it is reported elsewhere. */
static Type *follow(Compiler *c, Type *t, bool through_null) {
    for (int guard = 0;; guard++) {
        t = ty_resolve(t);
        if (t->k != TY_INST)
            return t;
        if (t->i.d->k == D_TYPEDEF)
            t = ty_expand_typedef(c, t);
        else if (through_null && t->i.d == c->d_null)
            t = t->i.p[0];
        else
            return t;
        if (guard > 200)
            return t;
    }
}

Type *ty_follow(Compiler *c, Type *t) {
    return follow(c, t, true);
}

Type *ty_follow_null(Compiler *c, Type *t) {
    return follow(c, t, false);
}

/* Reports an abstract whose underlying types lead back to itself, with the way there. */
_Noreturn void abstract_chain(Compiler *c, Decl *d) {
    const char *chain = d->path->s;
    Decl *last = d;
    for (int i = 0; i < 40; i++) {
        Type *next = ty_follow(c, last->under);
        if (next->k != TY_INST || next->i.d->k != D_ABSTRACT)
            break;
        last = next->i.d;
        chain = hx_sprintf(c->k, "%s -> %s", chain, last->path->s);
        if (last == d)
            break;
    }
    FAIL(c, ERR_RECURSIVE_TYPE, d->pos, "Abstract chain detected: %s", chain);
}

Type *ty_under(Compiler *c, Type *t) {
    Type *first = NULL;
    for (int guard = 0; guard < 50; guard++) {
        t = ty_follow(c, t);
        if (guard == 0)
            first = t;
        else if (guard > 40 && is_abstract(t) && first->k == TY_INST && t->i.d == first->i.d)
            abstract_chain(c, first->i.d);
        if (!is_abstract(t) || t->i.d->flags & DF_CORE)
            return t;

        ensure(c, t->i.d, PH_HEADER);
        if (!t->i.d->under)
            return t;
        t = ty_apply(c, &t->i.d->params, t->i.p, t->i.d->under);
    }
    return t;
}

bool ty_is_null(Compiler *c, Type *t) {
    t = ty_follow_null(c, t);
    return is_null_wrapper(c, t);
}

Type *ty_strip_null(Compiler *c, Type *t) {
    while (ty_is_null(c, t))
        t = ty_follow_null(c, t)->i.p[0];
    return t;
}

bool ty_is(Compiler *c, Type *t, Decl *d) {
    t = ty_follow(c, t);
    return t->k == TY_INST && t->i.d == d;
}

bool ty_is_dyn(Compiler *c, Type *t) {
    return is_plain_dynamic(ty_follow(c, t));
}

/* Fields without a type yet are skipped, asking for it here could start a second typing of them. */
static bool mentions_mono(Compiler *c, Type *t, int depth) {
    if (depth > 20)
        return false;
    t = ty_resolve(t);
    switch (t->k) {
    case TY_MONO:
        return true;
    case TY_INST:
        for (int i = 0; i < t->i.d->params.n; i++) {
            if (mentions_mono(c, t->i.p[i], depth + 1))
                return true;
        }
        return false;
    case TY_FUN:
        for (int i = 0; i < t->fn.n; i++) {
            if (mentions_mono(c, t->fn.a[i].t, depth + 1))
                return true;
        }
        return mentions_mono(c, t->fn.ret, depth + 1);
    case TY_ANON:
        if (t->an->status > AS_CONST)
            return false;
        for (int i = 0; i < t->an->f.n; i++) {
            if (t->an->f.v[i]->type && mentions_mono(c, t->an->f.v[i]->type, depth + 1))
                return true;
        }
        return false;
    default:
        return t->dyn && mentions_mono(c, t->dyn, depth + 1);
    }
}

bool ty_has_mono(Compiler *c, Type *t) {
    return mentions_mono(c, t, 0);
}

/* ---- substitution ---- */

/* Type parameters ps are replaced by args. Recursive structures are met again while they are being
 * copied: from[i] has the copy to[i]. A structure past the table's end is copied once more. */
typedef struct Subst {
    const TParams *ps;
    Type **args;
    Anon *from[16];
    Type *to[16];
    int n;
    Type *unknown; /* takes the place of what is still unknown, NULL leaves it */
} Subst;

static Type *substitute(Compiler *c, Subst *s, Type *t);

static Type *substitute_instance(Compiler *c, Subst *s, Type *t) {
    Decl *d = t->i.d;
    if (d->k == D_PARAM) {
        for (int i = 0; i < s->ps->n; i++) {
            if (s->ps->v[i].d == d)
                return s->args[i];
        }
        return t;
    }

    int n = d->params.n;
    Type **changed = NULL; /* allocated at the first parameter that differs */
    for (int i = 0; i < n; i++) {
        Type *param = substitute(c, s, t->i.p[i]);
        if (param != t->i.p[i] && !changed) {
            changed = arena_alloc(CA(c), sizeof *changed * (size_t)n);
            memcpy(changed, t->i.p, sizeof *changed * (size_t)i);
        }
        if (changed)
            changed[i] = param;
    }
    if (!changed)
        return t;
    Type *inst = ty_inst(c, d, changed);
    inst->i.open_generic = t->i.open_generic;
    return inst;
}

static Type *substitute_function(Compiler *c, Subst *s, Type *t) {
    TArg *args = NULL;
    for (int i = 0; i < t->fn.n; i++) {
        Type *arg = substitute(c, s, t->fn.a[i].t);
        if (arg != t->fn.a[i].t && !args) {
            args = arena_alloc(CA(c), sizeof *args * (size_t)t->fn.n);
            memcpy(args, t->fn.a, sizeof *args * (size_t)t->fn.n);
        }
        if (args)
            args[i].t = arg;
    }
    Type *ret = substitute(c, s, t->fn.ret);
    Type **generic_params = NULL;
    if (t->fn.gp) {
        generic_params = arena_alloc(CA(c), sizeof *generic_params * (size_t)t->fn.ngp);
        for (int i = 0; i < t->fn.ngp; i++)
            generic_params[i] = substitute(c, s, t->fn.gp[i]);
    }
    if (!args && ret == t->fn.ret && !generic_params)
        return t;

    Type *f = ty_fun(c, args ? args : t->fn.a, t->fn.n, ret);
    f->fn.gp = generic_params;
    f->fn.ngp = t->fn.ngp;
    return f;
}

static Type *substitute_structure(Compiler *c, Subst *s, Type *t) {
    if (!has_own_fields(t->an))
        return t;
    for (int i = 0; i < s->n; i++) {
        if (s->from[i] == t->an)
            return s->to[i];
    }

    /* The copy is known before its fields are, they may lead back to it. */
    Type *copy = ty_anon(c, t->an->status);
    if (s->n < 16) {
        s->from[s->n] = t->an;
        s->to[s->n++] = copy;
    }
    bool changed = false;
    for (int i = 0; i < t->an->f.n; i++) {
        Field *field = t->an->f.v[i];
        Type *old_type = field_type(c, field);
        Type *new_type = substitute(c, s, old_type);
        if (new_type != old_type) {
            Field *own = ANEW(CA(c), Field);
            *own = *field;
            own->type = new_type;
            field = own;
            changed = true;
        }
        VPUSH(CA(c), &copy->an->f, field);
    }
    return changed ? copy : t;
}

/* Returns t itself when nothing in it changes, so callers may compare pointers. */
static Type *substitute(Compiler *c, Subst *s, Type *t) {
    t = ty_resolve(t);
    switch (t->k) {
    case TY_INST:
        return substitute_instance(c, s, t);
    case TY_FUN:
        return substitute_function(c, s, t);
    case TY_ANON:
        return substitute_structure(c, s, t);
    case TY_DYN: {
        if (!t->dyn)
            return t;
        Type *element = substitute(c, s, t->dyn);
        if (element == t->dyn)
            return t;
        Type *copy = ty_new(c, TY_DYN);
        copy->dyn = element;
        return copy;
    }
    case TY_MONO:
        return s->unknown ? s->unknown : t;
    default:
        return t;
    }
}

Type *ty_apply(Compiler *c, const TParams *ps, Type **args, Type *t) {
    if (ps->n == 0)
        return t;
    Subst subst = {ps, args, {0}, {0}, 0, NULL};
    return substitute(c, &subst, t);
}

/* Replaces no parameter. The walk alone copies types in which an unknown one has been bound. */
Type *ty_snapshot(Compiler *c, Type *t) {
    static const TParams none = {0};
    Subst subst = {&none, NULL, {0}, {0}, 0, NULL};
    return substitute(c, &subst, t);
}

/* What is still unknown inside of t becomes Dynamic. */
Type *ty_without_monos(Compiler *c, Type *t) {
    static const TParams none = {0};
    Subst subst = {&none, NULL, {0}, {0}, 0, c->t_dyn};
    return substitute(c, &subst, t);
}

/* ---- inheritance ---- */

/* `t` seen as an instance of target: itself, then its parent, its interfaces, and for a type
 * parameter its constraints. The first way that leads there wins. */
static Type *find_super(Compiler *c, Type *t, Decl *target, int depth) {
    Decl *d = t->i.d;
    if (d == target)
        return t;
    if (depth > 100)
        return NULL;
    ensure(c, d, PH_HEADER);

    if (d->super) {
        Type *super = ty_apply(c, &d->params, t->i.p, d->super);
        Type *found = find_super(c, super, target, depth + 1);
        if (found)
            return found;
    }
    for (int i = 0; i < d->impl.n; i++) {
        Type *interface = ty_apply(c, &d->params, t->i.p, d->impl.v[i]);
        Type *found = find_super(c, interface, target, depth + 1);
        if (found)
            return found;
    }
    if (d->k != D_PARAM)
        return NULL;
    for (int i = 0; i < d->cons.n; i++) {
        Type *bound = ty_follow(c, d->cons.v[i]);
        if (bound->k != TY_INST || bound->i.d->k == D_ABSTRACT || bound->i.d->k == D_ENUM)
            continue;
        Type *found = find_super(c, bound, target, depth + 1);
        if (found)
            return found;
    }
    return NULL;
}

Type *ty_super(Compiler *c, Type *inst, Decl *target) {
    return find_super(c, inst, target, 0);
}

Field *anon_field(Anon *a, Atom *name) {
    for (int i = 0; i < a->f.n; i++) {
        if (a->f.v[i]->name == name)
            return a->f.v[i];
    }
    return NULL;
}

/* ---- monomorph binding ---- */

/* Undo inferred fields before detaching their structure. Undoing a link to another
 * monomorph also cuts the requirements that were merged into it. */

int trail_mark(Compiler *c) {
    return c->trail.n;
}

void trail_undo(Compiler *c, int mark) {
    while (c->trail.n > mark) {
        TypeChange change = c->trail.v[--c->trail.n];
        switch (change.kind) {
        case TC_STRUCTURAL:
            change.member->structural = false;
            continue;
        case TC_OPEN:
            change.mono->m.open = NULL;
            continue;
        case TC_ADD_FIELD:
            change.shape->f.n--;
            continue;
        case TC_WRITABLE:
            change.member->write = ACC_NO;
            continue;
        case TC_BIND:
            break;
        }
        Type *bound = change.mono, *target = bound->m.link;
        bound->m.link = NULL;
        if (target && target->k == TY_MONO && bound->m.old_cons >= 0) {
            target->m.cons.n = bound->m.old_cons;
            target->m.ups.n = bound->m.old_ups;
        }
    }
}

/* Links without any check. Requirements are merged by the caller, after this has noted how many the
 * target had before. */
void ty_bind(Compiler *c, Type *mono, Type *to) {
    mono->m.link = to;
    mono->m.old_cons = to->k == TY_MONO ? to->m.cons.n : -1;
    mono->m.old_ups = to->k == TY_MONO ? to->m.ups.n : -1;
    VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_BIND, .mono = mono}));
}

void infer_field(Compiler *c, Anon *shape, Field *field) {
    VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_ADD_FIELD, .shape = shape}));
    VPUSH(CA(c), &shape->f, field);
}

/* Adds one line to the explanation of a failure. The kind decides which of the values count. */
void note_unify_error(Compiler *c, UErrKind k, Type *a, Type *b, Atom *name, const char *s, int i,
                      int n) {
    UErr err = {k, a, b, name, s, i, n};
    VPUSH(CA(c), &c->ue, err);
}

/* Always false, for `return ok || note_mismatch(c, a, b)`. */
static bool note_mismatch(Compiler *c, Type *a, Type *b) {
    note_unify_error(c, UE_CANNOT, a, b, NULL, NULL, 0, 0);
    return false;
}

static bool unify(Compiler *c, Type *a, Type *b, int allow_casts);
static bool unify_structure_fields(Compiler *c, Type *a, Type *b);

/* Would binding mono to t make a type that contains itself? Asks for no field types. */
static bool occurs_in(Compiler *c, Type *mono, Type *t, int depth) {
    t = ty_resolve(t);
    if (t == mono)
        return true;
    if (depth > 12)
        return false;
    if (t->k == TY_INST) {
        for (int i = 0; i < t->i.d->params.n; i++) {
            if (occurs_in(c, mono, t->i.p[i], depth + 1))
                return true;
        }
    } else if (t->k == TY_FUN) {
        for (int i = 0; i < t->fn.n; i++) {
            if (occurs_in(c, mono, t->fn.a[i].t, depth + 1))
                return true;
        }
        return occurs_in(c, mono, t->fn.ret, depth + 1);
    } else if (t->k == TY_ANON && has_own_fields(t->an)) {
        for (int i = 0; i < t->an->f.n; i++) {
            Type *ft = t->an->f.v[i]->type;
            if (ft && occurs_in(c, mono, ft, depth + 1))
                return true;
        }
    }
    return false;
}

/* Several required structures are reported as one with the fields of them all. The innermost
 * message already names the single requirement that failed. */
static void note_all_required_fields(Compiler *c, Type *t, const Type *mono) {
    Type *all = ty_anon(c, AS_CLOSED);
    int parts = 0;
    for (int i = 0; i < mono->m.cons.n; i++) {
        const Type *part = ty_follow(c, mono->m.cons.v[i].t);
        if (part->k != TY_ANON || !has_own_fields(part->an))
            continue;
        parts++;
        for (int j = 0; j < part->an->f.n; j++) {
            if (!anon_field(all->an, part->an->f.v[j]->name))
                VPUSH(CA(c), &all->an->f, part->an->f.v[j]);
        }
    }
    if (parts < 2 || !c->ue.n)
        return;
    UErr *last = &c->ue.v[c->ue.n - 1];
    if (last->k == UE_CANNOT)
        last->b = all;
    else if (last->k == UE_NOFIELD)
        note_mismatch(c, t, all);
}

/* Is t usable as everything mono has to be? Requirements that still name an unknown type only
 * count once it is known; those of that type are asked instead. */
static bool meets_requirements(Compiler *c, Type *t, Type *mono, int depth) {
    for (int i = 0; i < mono->m.cons.n; i++) {
        if (ty_is_dyn(c, t))
            return true;
        Type *required = ty_resolve(mono->m.cons.v[i].t);
        if (required == t || required == mono)
            continue;
        if (required->k == TY_MONO) {
            if (depth < 20 && !meets_requirements(c, t, required, depth + 1))
                return false;
            continue;
        }
        if (unify(c, t, required, 1))
            continue;
        if (ty_follow(c, required)->k == TY_ANON)
            note_all_required_fields(c, t, mono);
        else
            note_unify_error(c, UE_CONSTRAINT, t, required, NULL, mono->m.cons.v[i].owner, 0, 0);
        return false;
    }
    return true;
}

/* The other direction: is everything that has to be usable as mono usable as t? */
static bool meets_dependents(Compiler *c, Type *t, Type *mono, int depth) {
    for (int i = 0; i < mono->m.ups.n; i++) {
        Type *dependent = ty_resolve(mono->m.ups.v[i].t);
        if (dependent == t || dependent == mono)
            continue;
        if (dependent->k == TY_MONO) {
            if (depth < 20 && !meets_dependents(c, t, dependent, depth + 1))
                return false;
            continue;
        }
        if (!unify(c, dependent, t, 1)) {
            note_unify_error(c, UE_CONSTRAINT, dependent, t, NULL, mono->m.ups.v[i].owner, 0, 0);
            return false;
        }
    }
    return true;
}

/* Moves what is known about one unknown type to another that survives it. */
static bool merge_monos(Compiler *c, Type *from, Type *into) {
    ty_bind(c, from, into);
    for (int i = 0; i < from->m.cons.n; i++) {
        bool duplicate = false;
        for (int j = 0; j < into->m.cons.n; j++)
            duplicate |= into->m.cons.v[j].t == from->m.cons.v[i].t;
        if (!duplicate && ty_resolve(from->m.cons.v[i].t) != into)
            VPUSH(CA(c), &into->m.cons, from->m.cons.v[i]);
    }
    for (int i = 0; i < from->m.ups.n; i++)
        VPUSH(CA(c), &into->m.ups, from->m.ups.v[i]);

    if (from->m.open && !into->m.open) {
        VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_OPEN, .mono = into}));
        into->m.open = from->m.open;
    } else if (from->m.open) {
        for (int i = 0; i < from->m.open->f.n; i++) {
            if (!anon_field(into->m.open, from->m.open->f.v[i]->name))
                infer_field(c, into->m.open, from->m.open->f.v[i]);
        }
    }

    /* everything below the variable has to fit everything above it */
    for (int i = 0; i < into->m.ups.n; i++) {
        Type *lower = ty_resolve(into->m.ups.v[i].t);
        for (int k = 0; k < into->m.cons.n && lower->k != TY_MONO; k++) {
            Type *upper = ty_resolve(into->m.cons.v[k].t);
            if (upper->k != TY_MONO && !unify(c, lower, upper, 1))
                return false;
        }
    }
    return true;
}

/* The structure an unknown type with requested fields (open) is bound to instead of t.
 * Closing an inferred structure must not grant writes to a field only read so far. The declared
 * type of the field is kept for the check that follows, and t itself is not changed.
 * narrower: t is only what is expected of the value. */
static Type *close_open_structure(Compiler *c, Anon *open, const Type *t, bool narrower) {
    Type *merged = ty_anon(c, AS_CLOSED);
    for (int i = 0; i < t->an->f.n; i++) {
        Field *field = t->an->f.v[i];
        Field *prior = anon_field(open, field->name);
        if (prior && field->kind == F_VAR && field->read == ACC_NORMAL &&
            (field->write == ACC_NORMAL || (narrower && field->write == ACC_NO))) {
            Field *copy = ANEW(CA(c), Field);
            *copy = *field;
            copy->write = prior->write;
            copy->flags &= ~FF_OPTIONAL;
            field = copy;
        }
        VPUSH(CA(c), &merged->an->f, field);
    }
    /* An expected shape may leave fields out. A supplied value must have the requested ones. */
    if (narrower) {
        for (int i = 0; i < open->f.n; i++) {
            Field *field = open->f.v[i];
            if (!anon_field(merged->an, field->name))
                VPUSH(CA(c), &merged->an->f, field);
        }
    }
    return merged;
}

/* One of the two is an unknown type and becomes the other. It is bound before its requirements are
 * checked, because they may mention it. After a failure the link stays until the trail is undone.
 * subtype: a is used as b, otherwise the two have to be equal. */
static bool link_mono(Compiler *c, Type *a, Type *b, bool subtype) {
    Type *mono = a->k == TY_MONO ? a : b;
    Type *t = mono == a ? b : a;
    if (t == mono)
        return true;
    if (is_plain_dynamic(t))
        return true; /* Dynamic says nothing about an unknown type */
    if (t->k == TY_MONO)
        return merge_monos(c, mono, t);

    if (mono->m.open && t->k == TY_ANON && has_own_fields(t->an)) {
        bool narrower = subtype && a == mono && t->an->status == AS_CLOSED;
        t = close_open_structure(c, mono->m.open, t, narrower);
    }
    if (occurs_in(c, mono, t, 0)) {
        /* Null<T> of itself collapses; any other cycle is an error */
        if (ty_resolve(ty_follow(c, t)) == mono)
            return true;
        return note_mismatch(c, a, b);
    }

    ty_bind(c, mono, t);
    if (!meets_dependents(c, t, mono, 0) || !meets_requirements(c, t, mono, 0))
        return false;
    if (mono->m.open && !ty_is_dyn(c, t)) {
        Type *requested = ty_new(c, TY_ANON);
        requested->an = mono->m.open;
        return unify(c, t, requested, 1);
    }
    return true;
}

/* When a function ends, its object literals no longer take optional fields. Entries before `from`
 * belong to the functions around it. */
void close_literals(Compiler *c, int from) {
    for (int i = from; i < c->literals.n; i++) {
        if (c->literals.v[i]->status == AS_CONST)
            c->literals.v[i]->status = AS_CLOSED;
    }
    c->literals.n = from;
}

/* What is known about an unknown type at the end of its function is all there is: it becomes the
 * structure of the fields asked of it, the one met last first. It may not contain itself. One that
 * has been bound to another unknown type meanwhile is no longer looked at, so `x = x.next` leaves x
 * open while `x.next = x` is refused. */
void close_open_monos(Compiler *c, int from) {
    for (int i = c->open_monos.n - 1; i >= from; i--) {
        Type *mono = c->open_monos.v[i].m;
        if (mono->m.link || !mono->m.open)
            continue;
        for (int k = 0; k < mono->m.open->f.n; k++) {
            Field *field = mono->m.open->f.v[k];
            if (!occurs_in(c, mono, field->type, 0))
                continue;
            Pos at = c->open_monos.v[i].p;
            /* Print the field first so the repeated unknown has the same index as the one in the
             * requirement that contains it. */
            const char *value = ty_str(c, field->type);
            const char *unknown = ty_str(c, mono);
            FAIL(c, ERR_RECURSIVE_TYPE, at, "Recursive type\n%s appears in { %s: %s }", unknown,
                 field->name->s, value);
        }
        if (mono->m.cons.n)
            continue;
        Type *closed = ty_new(c, TY_ANON);
        closed->an = mono->m.open;
        ty_bind(c, mono, closed);
    }
    c->open_monos.n = from;
}

/* Structures are compared in the order of the names, so the first difference does not depend on how
 * they are written. */
static int compare_field_names(const void *a, const void *b) {
    return strcmp((*(Field *const *)a)->name->s, (*(Field *const *)b)->name->s);
}

Field **named_fields(Compiler *c, const Anon *a) {
    Field **sorted = arena_alloc(CA(c), sizeof *sorted * (size_t)(a->f.n + 1));
    if (a->f.n)
        memcpy(sorted, a->f.v, sizeof *sorted * (size_t)a->f.n);
    qsort(sorted, (size_t)a->f.n, sizeof *sorted, compare_field_names);
    return sorted;
}

/* ---- recursion guards ----
 *
 * A pair that is met again while it is still being compared adds nothing new, so the inner
 * comparison may assume an answer. Which one depends on the question:
 *
 *   ustack  unify()                   structures and typedefs assume yes, conversions assume no
 *   estack  equate()                  yes
 *   vstack  unify_invariant()         typedefs assume yes, conversions assume no
 *   astack  structures within it      yes, but nothing an outer unify() has assumed counts there
 *
 * The limits stop types that grow with every round and never repeat a pair. A comparison that ends
 * by longjmp leaves its pairs behind; attempt() restores the lengths. */

/* Compares without following typedefs, binding anything or loading field types. Used to recognize a
 * pair again, so "no" is always a safe answer: it only costs another round. */
static bool is_same_type(Compiler *c, Type *a, Type *b, int depth) {
    a = ty_resolve(a);
    b = ty_resolve(b);
    if (a == b)
        return true;
    if (a->k != b->k || depth > 6)
        return false;
    switch (a->k) {
    case TY_INST:
        if (a->i.d != b->i.d)
            return false;
        for (int i = 0; i < a->i.d->params.n; i++) {
            if (!is_same_type(c, a->i.p[i], b->i.p[i], depth + 1))
                return false;
        }
        return true;
    case TY_ANON:
        return a->an == b->an;
    case TY_DYN:
        return !a->dyn && !b->dyn;
    case TY_FUN:
        if (a->fn.n != b->fn.n)
            return false;
        for (int i = 0; i < a->fn.n; i++) {
            if (!is_same_type(c, a->fn.a[i].t, b->fn.a[i].t, depth + 1))
                return false;
        }
        return is_same_type(c, a->fn.ret, b->fn.ret, depth + 1);
    default:
        return false;
    }
}

#define PUSH_PAIR(stack, x, y)                                                                     \
    do {                                                                                           \
        UPair p_ = {(x), (y)};                                                                     \
        VPUSH(CA(c), &c->stack, p_);                                                               \
    } while (0)
#define POP_PAIR(stack) (c->stack.n--)

static bool has_pair(Compiler *c, const UPair *pairs, int n, Type *a, Type *b) {
    for (int i = n - 1; i >= 0; i--) {
        if (is_same_type(c, pairs[i].a, a, 0) && is_same_type(c, pairs[i].b, b, 0))
            return true;
    }
    return false;
}

static bool is_unifying(Compiler *c, Type *a, Type *b) {
    return has_pair(c, c->ustack.v, c->ustack.n, a, b) || c->ustack.n > 150;
}

static bool is_equating(Compiler *c, Type *a, Type *b) {
    return has_pair(c, c->estack.v, c->estack.n, a, b) || c->estack.n > 150;
}

/* A recursive field comparison is a check of its own. A pending assignment that forced the
 * conversion is not a cycle in this check. */
static bool is_checking_invariant(Compiler *c, Type *a, Type *b) {
    return has_pair(c, c->vstack.v, c->vstack.n, a, b) || c->vstack.n > 60;
}

/* The limit is lower than the one above: endless structures have to end here, before the
 * conversions around them give up. */
static bool is_checking_structure(Compiler *c, Type *a, Type *b) {
    return c->astack.n > 40 || has_pair(c, c->astack.v, c->astack.n, a, b);
}

/* ---- kinds of fields ---- */

/* May a variable with access a stand for one with access b? Less may be asked than there is. */
static bool allows_access(AccKind a, AccKind b) {
    return a == b || b == ACC_NO || b == ACC_NEVER || (a == ACC_INLINE && b == ACC_NORMAL);
}

static bool is_direct_access(AccKind a) {
    return a != ACC_CALL;
}

/* May member a stand for field b of a structure, as far as reading, writing and calling go? */
static bool is_compatible_kind(Field *a, Field *b) {
    if (a->kind == F_VAR && b->kind == F_VAR)
        return allows_access(a->read, b->read) && allows_access(a->write, b->write);
    if (a->kind == F_VAR)
        return a->read == ACC_NORMAL &&
               (b->meth == M_NORMAL || (b->meth == M_DYNAMIC && a->write == ACC_NORMAL));
    if (b->kind == F_VAR) {
        if (a->meth == M_DYNAMIC)
            return is_direct_access(b->read) && is_direct_access(b->write);
        if (a->meth == M_MACRO)
            return false;
        return b->read == ACC_NORMAL && (b->write == ACC_NO || b->write == ACC_NEVER);
    }
    return a->meth == b->meth || (b->meth == M_NORMAL && a->meth != M_MACRO);
}

static bool has_same_kind(const Field *a, const Field *b) {
    if (a->kind != b->kind)
        return false;
    return a->kind == F_VAR ? a->read == b->read && a->write == b->write : a->meth == b->meth;
}

static const char *describe_kind(Compiler *c, Field *f) {
    if (f->kind == F_METHOD) {
        switch (f->meth) {
        case M_DYNAMIC:
            return "dynamic method";
        case M_INLINE:
            return "inline method";
        case M_MACRO:
            return "macro method";
        case M_NORMAL:
            break;
        }
        return "method";
    }
    if (f->read == ACC_NORMAL && f->write == ACC_NORMAL)
        return "var";
    return hx_sprintf(c->k, "(%s,%s)", accessor_name(f->read, true),
                      accessor_name(f->write, false));
}

static const char *describe_kind_mismatch(Compiler *c, Field *a, Field *b) {
    if (a->kind != F_VAR || b->kind != F_VAR)
        return hx_sprintf(c->k, "Field %s is %s but should be %s", a->name->s, describe_kind(c, a),
                          describe_kind(c, b));
    if (a->read == b->read)
        return hx_sprintf(c->k, "Inconsistent setter for field %s : %s should be %s", a->name->s,
                          accessor_name(a->write, false), accessor_name(b->write, false));
    if (a->write == b->write)
        return hx_sprintf(c->k, "Inconsistent getter for field %s : %s should be %s", a->name->s,
                          accessor_name(a->read, true), accessor_name(b->read, true));
    return hx_sprintf(c->k, "Inconsistent access for field %s : (%s,%s) should be (%s,%s)",
                      a->name->s, accessor_name(a->read, true), accessor_name(a->write, false),
                      accessor_name(b->read, true), accessor_name(b->write, false));
}

/* ---- equality ---- */

static bool equate(Compiler *c, Type *a, Type *b, int mode);

static bool equate_parameters(Compiler *c, Type *a, Type *b, int mode) {
    for (int i = 0; i < a->i.d->params.n; i++) {
        if (!equate(c, a->i.p[i], b->i.p[i], mode)) {
            note_unify_error(c, UE_INVARIANT, NULL, NULL, NULL, NULL, i + 1, 0);
            return note_mismatch(c, a, b);
        }
    }
    return true;
}

/* Expands one typedef, the left one first. The other gets its turn in the next round. */
static bool equate_typedefs(Compiler *c, Type *a, Type *b, int mode) {
    if (is_equating(c, a, b))
        return true;
    PUSH_PAIR(estack, a, b);
    Type *left = is_typedef(a) ? ty_expand_typedef(c, a) : a;
    Type *right = left == a && is_typedef(b) ? ty_expand_typedef(c, b) : b;
    bool ok = equate(c, left, right, mode);
    POP_PAIR(estack);
    return ok || note_mismatch(c, a, b);
}

static bool equate_functions(Compiler *c, Type *a, Type *b, int mode) {
    if (!equate(c, a->fn.ret, b->fn.ret, mode)) {
        note_unify_error(c, UE_RET, NULL, NULL, NULL, NULL, 0, 0);
        return note_mismatch(c, a, b);
    }
    for (int i = 0; i < a->fn.n; i++) {
        bool ok = a->fn.a[i].opt == b->fn.a[i].opt;
        if (!ok)
            note_unify_error(c, UE_NOTOPT, NULL, NULL, a->fn.a[i].name, NULL, 0, 0);
        else
            ok = equate(c, a->fn.a[i].t, b->fn.a[i].t, mode);
        if (!ok) {
            note_unify_error(c, UE_ARG, NULL, NULL, NULL, NULL, i + 1, a->fn.n);
            return note_mismatch(c, a, b);
        }
    }
    return true;
}

/* Both have the same names, and every field the same kind and an equal type. */
static bool equate_fields(Compiler *c, Type *a, Type *b, int mode) {
    Field **left = named_fields(c, a->an);
    Field **right = named_fields(c, b->an);
    /* Both arrays are snapshots. A comparison may add optional fields to either literal. */
    int nleft = a->an->f.n, nright = b->an->f.n;
    for (int i = 0; i < nleft; i++) {
        Field *f = left[i], *g = anon_field(b->an, f->name);
        if (!g) {
            note_unify_error(c, UE_NOFIELD, b, NULL, f->name, NULL, 0, 0);
            return false;
        }
        if (!has_same_kind(f, g) && (mode == EQ_STRICT || !is_compatible_kind(f, g))) {
            note_unify_error(c, UE_KIND, NULL, NULL, f->name, describe_kind_mismatch(c, f, g), 0,
                             0);
            return false;
        }
        Type *f_type = field_type(c, f);
        if (!equate(c, f_type, field_type(c, g), mode)) {
            note_unify_error(c, UE_FIELDTYPE, NULL, NULL, f->name, NULL, 0, 0);
            return false;
        }
    }
    for (int i = 0; i < nright; i++) {
        if (!anon_field(a->an, right[i]->name)) {
            note_unify_error(c, UE_NOFIELD, a, NULL, right[i]->name, NULL, 0, 0);
            return false;
        }
    }
    return true;
}

static bool equate_structures(Compiler *c, Type *a, Type *b, int mode) {
    if (a->an == b->an)
        return true;
    if (!has_own_fields(a->an) || !has_own_fields(b->an)) {
        bool same_side = a->an->status == b->an->status && a->an->of == b->an->of;
        return same_side || note_mismatch(c, a, b);
    }
    if (is_equating(c, a, b))
        return true;
    PUSH_PAIR(estack, a, b);
    bool ok = equate_fields(c, a, b, mode);
    POP_PAIR(estack);
    return ok || note_mismatch(c, a, b);
}

/* The type an abstract stands for, or NULL when there is none to look at. */
static Type *underlying_type(Compiler *c, Type *t) {
    if (!is_abstract(t) || !t->i.d->under)
        return NULL;
    Type *under = ty_resolve(t->i.d->under);
    if (under->k == TY_INST && under->i.d == t->i.d)
        return NULL; /* it stands for itself */
    return ty_apply(c, &t->i.d->params, t->i.p, under);
}

/* Are the two the same type? The mode tells how much looseness is allowed:
 *   EQ_STRICT      Null<T> equals T, Dynamic only itself, fields need the same kind
 *   EQ_RIGHT_DYN   the same, but Dynamic on the right accepts everything
 *   EQ_BOTH_DYN    Dynamic on either side accepts everything
 *   EQ_NO_NULL     Null<T> differs from T
 * With TypingState.eq_under abstracts equal what they stand for.
 * Unknown types are bound; the caller undoes that when the answer is no. */
static bool equate(Compiler *c, Type *a, Type *b, int mode) {
    a = ty_resolve(a);
    b = ty_resolve(b);
    if (a == b)
        return true;
    if (a->k == TY_MONO || b->k == TY_MONO) {
        /* A failed constraint must not leave a link for the next conversion candidate. */
        int mark = trail_mark(c);
        if (link_mono(c, a, b, false))
            return true;
        trail_undo(c, mark);
        return false;
    }

    /* Dynamic */
    bool a_dynamic = is_plain_dynamic(a), b_dynamic = is_plain_dynamic(b);
    if (a_dynamic && b_dynamic)
        return true;
    if (a_dynamic && mode == EQ_BOTH_DYN)
        return true;
    if (b_dynamic && (mode == EQ_RIGHT_DYN || mode == EQ_BOTH_DYN))
        return true;
    if (a->k == TY_DYN && b->k == TY_DYN && a->dyn && b->dyn)
        return equate(c, a->dyn, b->dyn, mode);

    /* Null<T> */
    bool a_null = is_null_wrapper(c, a), b_null = is_null_wrapper(c, b);
    if (a_null && b_null)
        return equate(c, a->i.p[0], b->i.p[0], mode);
    if (mode != EQ_NO_NULL && a_null)
        return equate(c, a->i.p[0], b, mode);
    if (mode != EQ_NO_NULL && b_null)
        return equate(c, a, b->i.p[0], mode);

    if (a->k == TY_INST && b->k == TY_INST) {
        if (a->i.d->flags & b->i.d->flags & DF_CONST_PARAM)
            return true; /* constants are not compared */
        if (a->i.d == b->i.d)
            return equate_parameters(c, a, b, mode);
    }
    if (is_typedef(a) || is_typedef(b))
        return equate_typedefs(c, a, b, mode);
    if (a->k == TY_FUN && b->k == TY_FUN && a->fn.n == b->fn.n)
        return equate_functions(c, a, b, mode);
    if (a->k == TY_ANON && b->k == TY_ANON)
        return equate_structures(c, a, b, mode);

    if (c->typing.eq_under) {
        Type *under = underlying_type(c, a);
        if (under)
            return equate(c, under, b, mode);
        under = underlying_type(c, b);
        if (under)
            return equate(c, a, under, mode);
    }
    return note_mismatch(c, a, b);
}

/* Bindings stay when the answer is yes. The reasons of a no are not kept. */
bool ty_eq(Compiler *c, Type *a, Type *b, int mode) {
    int mark = trail_mark(c), errors = c->ue.n;
    if (equate(c, a, b, mode)) {
        c->ue.n = errors;
        return true;
    }
    trail_undo(c, mark);
    c->ue.n = errors;
    return false;
}

/* ---- subtyping ----
 *
 * unify() goes through its rules in a fixed order; the first one that knows the pair of kinds
 * decides. The bigger rules have functions of their own in front of it.
 *
 * allow_casts: may an abstract be left or entered through its declared to and from types? One such
 * step ends the permission for the types behind it, unless the abstract is a core type or
 * @:transitive. Such an abstract may be passed even without the permission. */

static bool unify_invariant(Compiler *c, Type *a, Type *b, bool casts, int mode);

/* Holds one member against the field that a structure requires. given_type is the member's type.
 *
 * The rule follows from what may be done with the field afterwards: one that is only written is
 * compared the other way round, one that is only read has to be usable, and one that is both has to
 * have the same type. */
static bool unify_member(Compiler *c, Field *given, Type *given_type, Field *wanted) {
    Type *wanted_type = field_type(c, wanted);
    if (wanted->kind == F_VAR && (wanted->read == ACC_NO || wanted->read == ACC_NEVER))
        return unify(c, wanted_type, given_type, 1);

    bool read_only;
    if (wanted->kind == F_METHOD)
        read_only = wanted->meth == M_NORMAL || wanted->meth == M_INLINE;
    else
        read_only =
            wanted->write == ACC_NO || wanted->write == ACC_NEVER || wanted->flags & FF_FINAL;
    if (read_only) {
        /* the methods of a final class are not final by themselves */
        bool from_class = given->kind == F_METHOD && given->owner &&
                          given->owner->flags & DF_FINAL && given->ast &&
                          !(given->ast->flags & AC_FINAL);
        bool is_final = given->flags & FF_FINAL && !from_class;
        if (is_final != ((wanted->flags & FF_FINAL) != 0)) {
            note_unify_error(c, UE_FINAL, NULL, NULL, given->name, NULL, 0, 0);
            return false;
        }
        return unify(c, given_type, wanted_type, 1);
    }

    /* mutable fields are invariant, up to compatible representations */
    int mark = trail_mark(c), errors = c->ue.n;
    if (equate(c, given_type, wanted_type, EQ_BOTH_DYN))
        return true;
    trail_undo(c, mark);
    c->ue.n = errors;
    given_type = ty_strip_null(c, given_type);
    wanted_type = ty_strip_null(c, wanted_type);
    return unify_invariant(c, given_type, wanted_type, true, EQ_BOTH_DYN);
}

/* The type of the i-th `to` or `from` of an abstract, in terms of its own parameters.
 * A declared from/to is lazy: whether the declaration itself makes sense is checked at its first
 * use, or at finalization, and before type arguments are substituted. Leaves by FAIL if not. */
Type *ty_cast_target(Compiler *c, Decl *d, int i, bool to) {
    AbsCast *conversion = to ? &d->to.v[i] : &d->from.v[i];
    if (!conversion->t || conversion->checked)
        return conversion->t;
    if (!d->under || d->flags & (DF_STD | DF_CORE) || d->phase < PH_CHECKED)
        return conversion->t;

    conversion->checked = true; /* a recursive reference sees the type being checked */
    if (++c->typing.depth_typing > 180)
        FAIL(c, ERR_LIMIT, d->pos, MSG_NESTED_TOO_DEEP);
    bool eq_under = c->typing.eq_under;
    c->typing.eq_under = false;
    bool ok;
    if (to)
        ok = ty_unify_quiet(c, d->under, conversion->t);
    else
        ok = ty_is(c, d->under, c->d_any) || ty_unify_quiet(c, conversion->t, d->under);
    if (!ok) {
        Pos at = to ? d->ast->to.v[i]->pos : d->ast->from.v[i]->pos;
        hx_fail(c->k, ERR_ABSTRACT_TYPE, at, "You can only declare from/to with compatible types");
    }
    c->typing.eq_under = eq_under;
    c->typing.depth_typing--;
    return conversion->t;
}

/* Core types and @:transitive abstracts may be one step among several. */
static bool is_transitive(Decl *d) {
    return d->flags & DF_CORE || meta_has(d->meta, ":transitive");
}

static int conversion_count(const Decl *d, bool to) {
    return to ? d->to.n : d->from.n;
}

/* The function behind the i-th conversion, or NULL when it only names a type. The latter changes
 * nothing at run time, which is all that unification may use. */
static Field *conversion_function(const Decl *d, int i, bool to) {
    return to ? d->to.v[i].f : d->from.v[i].f;
}

/* One conversion on the way, declared by a (to) or by b (from), then the representations have to
 * agree. */
static bool convert_invariant_side(Compiler *c, Type *a, Type *b, bool to, bool casts, int mode) {
    Type *abstract_type = to ? a : b;
    Decl *d = abstract_type->i.d;
    ensure(c, d, PH_HEADER);
    bool chain = is_transitive(d);
    if ((!casts && !chain) || is_checking_invariant(c, a, b))
        return false;

    PUSH_PAIR(vstack, a, b);
    bool ok = false;
    for (int i = 0, n = conversion_count(d, to); !ok && i < n; i++) {
        if (conversion_function(d, i, to))
            continue;
        Type *target = ty_apply(c, &d->params, abstract_type->i.p, ty_cast_target(c, d, i, to));
        ok = to ? unify_invariant(c, target, b, casts && chain, mode)
                : unify_invariant(c, a, target, casts && chain, mode);
    }
    POP_PAIR(vstack);
    return ok;
}

/* What an abstract with @:forward.variance stands for, NULL for every other type. */
static Type *forwarded_type(Compiler *c, Type *t) {
    if (!is_abstract(t) || !meta_has(t->i.d->meta, ":forward.variance"))
        return NULL;
    ensure(c, t->i.d, PH_HEADER);
    return t->i.d->under ? ty_apply(c, &t->i.d->params, t->i.p, t->i.d->under) : NULL;
}

static Type *strip_null_wrappers(Compiler *c, Type *t) {
    t = ty_resolve(t);
    while (is_null_wrapper(c, t))
        t = ty_resolve(t->i.p[0]);
    return t;
}

/* The rules for two types that are not equal, tried in this order. */
static bool share_representation(Compiler *c, Type *a, Type *b, bool casts, int mode) {
    if (a->k == TY_INST && b->k == TY_INST && a->i.d == b->i.d) {
        for (int i = 0; i < a->i.d->params.n; i++) {
            if (!unify_invariant(c, a->i.p[i], b->i.p[i], true, mode))
                return false;
        }
        return true;
    }
    if (is_typedef(a) || is_typedef(b)) {
        if (is_checking_invariant(c, a, b))
            return true;
        PUSH_PAIR(vstack, a, b);
        bool ok = is_typedef(a) ? unify_invariant(c, ty_expand_typedef(c, a), b, casts, mode)
                                : unify_invariant(c, a, ty_expand_typedef(c, b), casts, mode);
        POP_PAIR(vstack);
        return ok;
    }

    Type *forwarded = forwarded_type(c, a);
    if (forwarded)
        return unify_invariant(c, forwarded, b, casts, mode);
    forwarded = forwarded_type(c, b);
    if (forwarded)
        return unify_invariant(c, a, forwarded, casts, mode);

    if (a->k == TY_ANON && b->k == TY_ANON) {
        if (is_checking_structure(c, a, b))
            return true;
        PUSH_PAIR(astack, a, b);
        bool ok = unify_structure_fields(c, a, b);
        POP_PAIR(astack);
        return ok;
    }
    if (a->k == TY_FUN && b->k == TY_FUN && a->fn.n == b->fn.n) {
        for (int i = 0; i < a->fn.n; i++) {
            if (!unify_invariant(c, a->fn.a[i].t, b->fn.a[i].t, true, mode))
                return false;
        }
        return unify_invariant(c, a->fn.ret, b->fn.ret, true, mode);
    }

    bool converts = is_abstract(a) && convert_invariant_side(c, a, b, true, casts, mode);
    if (!converts)
        converts = is_abstract(b) && convert_invariant_side(c, a, b, false, casts, mode);
    if (!converts)
        return false;
    /* A declared conversion is not enough, the values have to look alike as well. */
    bool eq_under = c->typing.eq_under;
    c->typing.eq_under = true;
    bool ok = ty_eq(c, a, b, EQ_BOTH_DYN);
    c->typing.eq_under = eq_under;
    return ok;
}

/* Type parameters and mutable fields: the types have to be equal, yet they may still differ in name
 * when both sides share one representation, so that values pass either way unchanged. */
static bool unify_invariant(Compiler *c, Type *a, Type *b, bool casts, int mode) {
    int mark = trail_mark(c), errors = c->ue.n;
    if (equate(c, a, b, mode))
        return true;
    trail_undo(c, mark);
    int errors_of_equate = c->ue.n; /* they explain the failure better than what follows */
    bool ok =
        share_representation(c, strip_null_wrappers(c, a), strip_null_wrappers(c, b), casts, mode);
    c->ue.n = ok ? errors : errors_of_equate;
    return ok;
}

/* a and b are instances of one declaration. The message names the types they were found in. */
static bool unify_params(Compiler *c, Type *a, Type *b, Type *whole_a, Type *whole_b) {
    for (int i = 0; i < a->i.d->params.n; i++) {
        if (!unify_invariant(c, a->i.p[i], b->i.p[i], true, EQ_RIGHT_DYN)) {
            note_unify_error(c, UE_INVARIANT, NULL, NULL, NULL, NULL, i + 1, 0);
            return note_mismatch(c, whole_a, whole_b);
        }
    }
    return true;
}

/* One side of a conversion between a value and an abstract: the `to` types of a or the `from` types
 * of b. The exact round only accepts what is written, the other lets unify() go on from there. */
static bool convert_side(Compiler *c, Type *a, Type *b, Type *abstract_type, bool to, bool exact,
                         int allow_casts) {
    if (!abstract_type || !is_abstract(abstract_type))
        return false;
    Decl *d = abstract_type->i.d;
    ensure(c, d, PH_HEADER);
    bool chain = is_transitive(d);
    if (!allow_casts && !chain)
        return false;

    int casts_behind = chain ? allow_casts : 0;
    for (int i = 0, n = conversion_count(d, to); i < n; i++) {
        if (conversion_function(d, i, to))
            continue;
        Type *target = ty_apply(c, &d->params, abstract_type->i.p, ty_cast_target(c, d, i, to));
        if (exact) {
            /* Earlier parameters constrain the following candidates even if a later one
             * differs. A generic @:from must not infer them again from the whole value. */
            if (to ? equate(c, target, b, EQ_STRICT) : equate(c, a, target, EQ_RIGHT_DYN))
                return true;
            continue;
        }
        int mark = trail_mark(c);
        bool ok = to ? unify(c, target, b, casts_behind) : unify(c, a, target, casts_behind);
        if (ok)
            return true;
        trail_undo(c, mark);
    }
    return false;
}

/* What either side declares goes before any longer way. */
static bool convert_declared(Compiler *c, Type *a, Type *b, Type *to, Type *from, bool loose,
                             int allow_casts) {
    if (convert_side(c, a, b, to, true, true, allow_casts) ||
        convert_side(c, a, b, from, false, true, allow_casts))
        return true;
    if (!loose)
        return false;
    return convert_side(c, a, b, to, true, false, allow_casts) ||
           convert_side(c, a, b, from, false, false, allow_casts);
}

/* Do the declared types of `to` or `from` lead from a to b? Loose also takes longer ways. */
bool ty_declared(Compiler *c, Type *a, Type *b, Type *to, Type *from, bool loose) {
    if (is_unifying(c, a, b))
        return false;
    int errors = c->ue.n;
    PUSH_PAIR(ustack, a, b);
    bool ok = convert_declared(c, a, b, to, from, loose, 1);
    POP_PAIR(ustack);
    c->ue.n = errors;
    return ok;
}

/* At least one side is an abstract. Only the pair is reported, not the ways that were tried. */
static bool unify_by_conversion(Compiler *c, Type *a, Type *b, int allow_casts) {
    int errors = c->ue.n;
    if (is_unifying(c, a, b))
        return note_mismatch(c, a, b);
    PUSH_PAIR(ustack, a, b);
    bool ok = convert_declared(c, a, b, a, b, true, allow_casts);
    if (!ok && is_abstract(a) && a->i.d->flags & DF_MULTITYPE &&
        !(b->k == TY_INST && b->i.d == a->i.d)) {
        /* The value already is an instance of the class its parameters select. */
        Type *selected = multi_type(c, a, NULL);
        ok = selected && unify(c, selected, b, allow_casts);
        if (selected && !ok) {
            /* Or b is what the abstract wraps: a key S.K:String is no String to the letter. */
            Type *wrapped = ty_apply(c, &a->i.d->params, a->i.p, a->i.d->under);
            ok = unify(c, wrapped, b, allow_casts);
        }
    }
    POP_PAIR(ustack);
    c->ue.n = errors;
    return ok || note_mismatch(c, a, b);
}

/* Kind and visibility of a member that is held against a required field. */
static bool has_required_access(Compiler *c, Field *given, Field *wanted) {
    if (!is_compatible_kind(given, wanted)) {
        note_unify_error(c, UE_KIND, NULL, NULL, wanted->name,
                         describe_kind_mismatch(c, given, wanted), 0, 0);
        return false;
    }
    if (wanted->flags & FF_PUBLIC && !(given->flags & FF_PUBLIC)) {
        note_unify_error(c, UE_VISIBILITY, NULL, NULL, wanted->name, NULL, 0, 0);
        return false;
    }
    return true;
}

/* Every field that structure b requires has to be in a. An object literal may leave out optional
 * ones and gain them on successful unification. Callers guard against recursion. */
static bool unify_structure_fields(Compiler *c, Type *a, Type *b) {
    Anon *given = a->an, *wanted = b->an;
    if (!has_own_fields(wanted))
        return given->status == wanted->status && given->of == wanted->of;

    Field **fields = named_fields(c, wanted);
    for (int i = 0, n = wanted->f.n; i < n; i++) {
        Field *g = fields[i], *f = anon_field(given, g->name);
        if (!f && given->status == AS_CLASS)
            f = decl_static(c, given->of, g->name);
        if (!f) {
            if (given->status == AS_CONST && g->flags & FF_OPTIONAL) {
                infer_field(c, given, g);
                continue;
            }
            note_unify_error(c, UE_NOFIELD, a, NULL, g->name, NULL, 0, 0);
            return false;
        }
        if (f == g)
            continue;
        if (!has_required_access(c, f, g))
            return false;
        if (!unify_member(c, f, field_type(c, f), g)) {
            note_unify_error(c, UE_FIELDTYPE, NULL, NULL, g->name, NULL, 0, 0);
            return false;
        }
    }
    return true;
}

static bool unify_structures(Compiler *c, Type *a, Type *b) {
    if (a->an == b->an)
        return true;
    if (is_unifying(c, a, b))
        return true;
    PUSH_PAIR(ustack, a, b);
    bool ok = unify_structure_fields(c, a, b);
    POP_PAIR(ustack);
    return ok || note_mismatch(c, a, b);
}

/* The nearest instance, from t upwards, whose class has a constructor. NULL if there is none. */
static Type *find_constructed(Compiler *c, Type *t) {
    while (t) {
        Decl *d = t->i.d;
        ensure(c, d, PH_FIELDS);
        if (d->ctor)
            return t;
        t = d->super ? ty_apply(c, &d->params, t->i.p, d->super) : NULL;
    }
    return NULL;
}

/* haxe.Constructible<F>: a has a public constructor that is usable as the function type F. */
static bool unify_constructible(Compiler *c, Type *a, Type *b) {
    Decl *d = a->i.d;
    ensure(c, d, PH_HEADER);
    if (d->k == D_PARAM) {
        for (int i = 0; i < d->cons.n; i++) {
            Type *bound = ty_follow(c, d->cons.v[i]);
            if (bound->k == TY_INST && bound->i.d == b->i.d &&
                ty_eq(c, bound->i.p[0], b->i.p[0], EQ_RIGHT_DYN))
                return true;
        }
        return note_mismatch(c, a, b);
    }

    Type *owner = find_constructed(c, a);
    if (!owner) {
        note_unify_error(c, UE_NOFIELD, a, NULL, ATOM(c, "new"), NULL, 0, 0);
        return false;
    }
    Field *ctor = owner->i.d->ctor;
    if (!(ctor->flags & FF_PUBLIC)) {
        note_unify_error(c, UE_VISIBILITY, NULL, NULL, ATOM(c, "new"), NULL, 0, 0);
        return false;
    }
    return unify(c, field_type_in(c, ctor, owner), b->i.p[0], 1) || note_mismatch(c, a, b);
}

/* haxe.FlatEnum takes enums in which no constructor has arguments. */
static bool is_flat_enum(Compiler *c, Decl *d) {
    ensure(c, d, PH_FIELDS);
    for (int i = 0; i < d->statics.n; i++) {
        if (field_type(c, d->statics.v[i])->k == TY_FUN)
            return false;
    }
    return true;
}

/* A type parameter is usable as whatever one of its constraints is usable as. No error is kept: the
 * caller goes on and reports the pair itself. */
static bool unify_constraint(Compiler *c, Decl *param, Type *b, int allow_casts) {
    ensure(c, param, PH_HEADER);
    int errors = c->ue.n;
    bool ok = false;
    for (int i = 0; i < param->cons.n && !ok; i++) {
        int mark = trail_mark(c);
        ok = unify(c, param->cons.v[i], b, allow_casts);
        if (!ok)
            trail_undo(c, mark);
    }
    c->ue.n = errors;
    return ok;
}

static bool unify_same_declaration(Compiler *c, Type *a, Type *b, int allow_casts) {
    int errors = c->ue.n;
    if (unify_params(c, a, b, a, b))
        return true;
    if (a->i.d->k != D_ABSTRACT)
        return false;
    /* An abstract may still convert to itself with other parameters. Those settled before the one
     * that differs stay settled. */
    int errors_of_params = c->ue.n;
    bool ok = unify_by_conversion(c, a, b, allow_casts);
    c->ue.n = ok ? errors : errors_of_params;
    return ok;
}

/* Both are applied declarations, neither a typedef nor Null<T>. */
static bool unify_instances(Compiler *c, Type *a, Type *b, int allow_casts) {
    Decl *from = a->i.d, *to = b->i.d;
    if (from == to)
        return unify_same_declaration(c, a, b, allow_casts);
    if (from == c->d_void || to == c->d_void)
        return note_mismatch(c, a, b);

    /* abstracts of the library that stand for a whole kind of types */
    if (to->k == D_ABSTRACT) {
        const char *path = to->path->s;
        if (!strcmp(path, "haxe.NotVoid"))
            return true;
        if (from->k == D_ENUM && to == c->d_enumvalue)
            return true;
        if (from->k == D_ENUM && !strcmp(path, "haxe.FlatEnum"))
            return is_flat_enum(c, from) || note_mismatch(c, a, b);
        if ((from->k == D_CLASS || from->k == D_PARAM) && !strcmp(path, "haxe.Constructible"))
            return unify_constructible(c, a, b);
    }
    if (from->k == D_ABSTRACT)
        return unify_by_conversion(c, a, b, allow_casts);

    if (to->k != D_ABSTRACT &&
        (from->k == D_CLASS || from->k == D_INTERFACE || from->k == D_PARAM)) {
        Type *view = ty_super(c, a, to);
        if (view)
            return unify_params(c, view, b, a, b);
    }
    if (from->k == D_PARAM && unify_constraint(c, from, b, allow_casts))
        return true;
    if (to->k == D_ABSTRACT)
        return unify_by_conversion(c, a, b, allow_casts);
    return note_mismatch(c, a, b);
}

/* Results are covariant, arguments contravariant. */
static bool unify_functions(Compiler *c, Type *a, Type *b) {
    if (a->fn.n != b->fn.n)
        return note_mismatch(c, a, b);

    /* Any result may be dropped. One still unknown becomes Void instead, but not a Null of it. */
    bool drops_result =
        is_void_instance(c, ty_follow(c, b->fn.ret)) && ty_resolve(a->fn.ret)->k != TY_MONO;
    if (!drops_result && !unify(c, a->fn.ret, b->fn.ret, 1)) {
        note_unify_error(c, UE_RET, NULL, NULL, NULL, NULL, 0, 0);
        return note_mismatch(c, a, b);
    }
    for (int i = 0; i < a->fn.n; i++) {
        bool ok = !(b->fn.a[i].opt && !a->fn.a[i].opt);
        if (!ok)
            note_unify_error(c, UE_OPTIONAL_ARG, NULL, NULL, NULL, NULL, 0, 0);
        else
            ok = unify(c, b->fn.a[i].t, a->fn.a[i].t, 1);
        if (!ok) {
            note_unify_error(c, UE_ARG, NULL, NULL, NULL, NULL, i + 1, a->fn.n);
            return note_mismatch(c, a, b);
        }
    }
    return true;
}

/* Holds the member of an instance against a required field. *out is the member once it is found. */
static bool unify_instance_member(Compiler *c, Type *a, Field *wanted, Field **out) {
    Type *owner = NULL;
    Field *given = class_field(c, a, wanted->name, &owner);
    if (!given && !strcmp(wanted->name->s, "new")) {
        owner = find_constructed(c, a);
        given = owner ? owner->i.d->ctor : NULL;
    }
    if (!given) {
        note_unify_error(c, UE_NOFIELD, a, NULL, wanted->name, NULL, 0, 0);
        return false;
    }
    *out = given;
    if (!has_required_access(c, given, wanted))
        return false;

    Type *given_type = field_type_in(c, given, owner);
    if (given->params.n) {
        Type **monos = arena_alloc(CA(c), sizeof *monos * (size_t)given->params.n);
        for (int i = 0; i < given->params.n; i++)
            monos[i] = ty_mono(c);
        given_type = ty_apply(c, &given->params, monos, given_type);
    }
    if (!unify_member(c, given, given_type, wanted)) {
        note_unify_error(c, UE_FIELDTYPE, NULL, NULL, wanted->name, NULL, 0, 0);
        return false;
    }
    return true;
}

/* A class, interface or type parameter where a structure is expected. */
static bool unify_instance_with_structure(Compiler *c, Type *a, Type *b) {
    Anon *wanted = b->an;
    if (!has_own_fields(wanted))
        return note_mismatch(c, a, b);
    ensure(c, a->i.d, PH_HEADER);
    if (a->i.d->k == D_PARAM && wanted->f.n == 0) {
        /* {} takes a parameter only if a constraint makes it an object */
        for (int i = 0; i < a->i.d->cons.n; i++) {
            Type *bound = ty_follow(c, a->i.d->cons.v[i]);
            if (bound->k == TY_ANON ||
                (bound->k == TY_INST && bound->i.d->k != D_ABSTRACT && bound->i.d->k != D_ENUM))
                return true;
        }
        return note_mismatch(c, a, b);
    }
    if (is_unifying(c, a, b))
        return true;

    PUSH_PAIR(ustack, a, b);
    bool ok = true;
    Field **fields = named_fields(c, wanted);
    int count = wanted->f.n;
    Field **members = c->prune_std && count && a->i.d->k == D_CLASS
                          ? arena_alloc(CA(c), (size_t)count * sizeof *members)
                          : NULL;
    for (int i = 0; ok && i < count; i++) {
        Field *member = NULL;
        ok = unify_instance_member(c, a, fields[i], &member);
        if (members)
            members[i] = member;
    }
    /* A structural call has no class on its receiver. Remember the members that may answer it, so
     * that dead code elimination keeps them, and only after the whole structure matched. */
    for (int i = 0; ok && members && i < count; i++) {
        if (members[i]->structural)
            continue;
        VPUSH(CA(c), &c->trail, ((TypeChange){.kind = TC_STRUCTURAL, .member = members[i]}));
        members[i]->structural = true;
    }
    POP_PAIR(ustack);
    return ok || note_mismatch(c, a, b);
}

/* Dynamic<T> takes structures in which every field is a T. */
static bool unify_structure_with_dynamic(Compiler *c, Type *a, Type *b) {
    for (int i = 0; i < a->an->f.n; i++) {
        Field *field = a->an->f.v[i];
        if (!equate(c, field_type(c, field), b->dyn, EQ_STRICT)) {
            note_unify_error(c, UE_FIELDTYPE, NULL, NULL, field->name, NULL, 0, 0);
            return note_mismatch(c, a, b);
        }
    }
    return true;
}

/* Expands one typedef, the left one first. */
static bool unify_typedefs(Compiler *c, Type *a, Type *b, int allow_casts) {
    if (is_same_type(c, a, b, 0))
        return true;
    if (is_unifying(c, a, b))
        return true;
    PUSH_PAIR(ustack, a, b);
    bool ok = is_typedef(a) ? unify(c, ty_expand_typedef(c, a), b, allow_casts)
                            : unify(c, a, ty_expand_typedef(c, b), allow_casts);
    POP_PAIR(ustack);
    return ok || note_mismatch(c, a, b);
}

/* Is a value of type a usable as b? Changes the bindings of unknown types either way. */
static bool unify(Compiler *c, Type *a, Type *b, int allow_casts) {
    a = ty_resolve(a);
    b = ty_resolve(b);
    if (a == b)
        return true;
    if (a->k == TY_MONO || b->k == TY_MONO)
        return link_mono(c, a, b, true);
    if (a->k == TY_INST && b->k == TY_INST && a->i.d == b->i.d && a->i.d->params.n == 0)
        return true;

    /* names and wrappers that only stand for another type */
    if (is_typedef(a) || is_typedef(b))
        return unify_typedefs(c, a, b, allow_casts);
    if (is_null_wrapper(c, a))
        return unify(c, a->i.p[0], b, allow_casts) || note_mismatch(c, a, b);
    if (is_null_wrapper(c, b))
        return unify(c, a, b->i.p[0], allow_casts) || note_mismatch(c, a, b);

    /* Dynamic goes with everything but Void, unless its use as a typed value is switched off */
    if (is_plain_dynamic(b))
        return !is_void_instance(c, a) || note_mismatch(c, a, b);
    if (is_plain_dynamic(a)) {
        if (c->typing.no_dyn_cast)
            return note_mismatch(c, a, b);
        return !is_void_instance(c, b) || note_mismatch(c, a, b);
    }

    /* the same kind on both sides */
    if (a->k == TY_INST && b->k == TY_INST)
        return unify_instances(c, a, b, allow_casts);
    if (a->k == TY_FUN && b->k == TY_FUN)
        return unify_functions(c, a, b);
    if (a->k == TY_ANON && b->k == TY_ANON)
        return unify_structures(c, a, b);

    /* objects as structures, declarations as values */
    if (a->k == TY_INST && b->k == TY_ANON && a->i.d->k != D_ABSTRACT && a->i.d->k != D_ENUM)
        return unify_instance_with_structure(c, a, b);
    if (a->k == TY_ANON && b->k == TY_INST) {
        bool as_class = b->i.d == c->d_class && a->an->status == AS_CLASS;
        bool as_enum = b->i.d == c->d_enum && a->an->status == AS_ENUM;
        if (as_class || as_enum)
            return unify(c, ty_inst_monos(c, a->an->of), b->i.p[0], allow_casts) ||
                   note_mismatch(c, a, b);
    }
    if (a->k == TY_FUN && b->k == TY_INST && !strcmp(b->i.d->path->s, "haxe.Function"))
        return true;

    /* Dynamic<T> */
    if (a->k == TY_DYN && b->k == TY_DYN)
        return equate(c, a->dyn, b->dyn, EQ_RIGHT_DYN) || note_mismatch(c, a, b);
    if (a->k == TY_DYN)
        return is_abstract(b) ? unify_by_conversion(c, a, b, allow_casts) : note_mismatch(c, a, b);
    if (b->k == TY_DYN) {
        if (a->k == TY_ANON && has_own_fields(a->an))
            return unify_structure_with_dynamic(c, a, b);
        return is_abstract(a) ? unify_by_conversion(c, a, b, allow_casts) : note_mismatch(c, a, b);
    }

    /* what is left needs a conversion or a constraint */
    if (is_abstract(a))
        return unify_by_conversion(c, a, b, allow_casts);
    if (a->k == TY_INST && a->i.d->k == D_PARAM) {
        if (b->k == TY_FUN)
            ensure(c, a->i.d, PH_HEADER);
        else if (unify_constraint(c, a->i.d, b, allow_casts))
            return true;
    }
    if (is_abstract(b))
        return unify_by_conversion(c, a, b, allow_casts);
    return note_mismatch(c, a, b);
}

/* The errors of a failure are left in Compiler.ue for unify_message(). */
bool ty_unify(Compiler *c, Type *a, Type *b) {
    int mark = trail_mark(c);
    c->ue.n = 0;
    int depth = c->ustack.n;
    if (unify(c, a, b, 1))
        return true;
    c->ustack.n = depth;
    trail_undo(c, mark);
    return false;
}

/* As above without errors, and with or without a second conversion on the way (chain). */
bool ty_unify_step(Compiler *c, Type *a, Type *b, bool chain) {
    int mark = trail_mark(c), errors = c->ue.n;
    if (unify(c, a, b, chain)) {
        c->ue.n = errors;
        return true;
    }
    trail_undo(c, mark);
    c->ue.n = errors;
    return false;
}

/* As ty_unify(), but earlier errors stay and those of a failure are dropped. */
bool ty_unify_quiet(Compiler *c, Type *a, Type *b) {
    int errors = c->ue.n, mark = trail_mark(c);
    bool ok = unify(c, a, b, 1);
    if (!ok) {
        c->ue.n = errors;
        trail_undo(c, mark);
    }
    return ok;
}

/* ---- printing ---- */

typedef struct Printer {
    Buf b;
    Compiler *c;
    int depth;
} Printer;

static void print_type(Printer *p, Type *t);

/* Unknown types are numbered in the order in which one message meets them. Whoever starts a message
 * empties Compiler.pr_monos. */
static void print_mono(Printer *p, Type *t) {
    Compiler *c = p->c;
    int index = 0;
    while (index < c->pr_monos.n && c->pr_monos.v[index] != t)
        index++;
    if (index < c->pr_monos.n) {
        /* its requirements were shown already */
        buf_printf(&p->b, "Unknown<%d>", index);
        return;
    }
    VPUSH(CA(c), &c->pr_monos, t);
    if (t->m.open && t->m.open->f.n) {
        Type shape = {.k = TY_ANON, .an = t->m.open};
        buf_printf(&p->b, "Unknown<%d> : ", index);
        print_type(p, &shape);
        return;
    }
    buf_printf(&p->b, "Unknown<%d", index);
    for (int k = 0; k < t->m.cons.n; k++) {
        buf_puts(&p->b, k ? " & " : "> : ");
        print_type(p, t->m.cons.v[k].t);
    }
    if (!t->m.cons.n)
        buf_putc(&p->b, '>');
}

/* Rest arguments may be left out, but are not written as optional. */
static bool is_shown_optional(const TArg *a) {
    const Type *t = ty_resolve(a->t);
    return a->opt && !(t->k == TY_INST && !strcmp(t->i.d->path->s, "haxe.Rest"));
}

/* An argument or result. Functions, and Void as an argument, need parentheses there. */
static void print_function_part(Printer *p, Type *t, bool arg) {
    t = ty_resolve(t);
    if (t->k == TY_FUN || (arg && t->k == TY_INST && t->i.d == p->c->d_void)) {
        buf_putc(&p->b, '(');
        print_type(p, t);
        buf_putc(&p->b, ')');
    } else
        print_type(p, t);
}

static int compare_field_names_desc(const void *x, const void *y) {
    return strcmp((*(Field *const *)y)->name->s, (*(Field *const *)x)->name->s);
}

static void print_instance(Printer *p, Type *t) {
    Decl *d = t->i.d;
    if (d->k == D_PARAM && d->flags & DF_CONST_PARAM) {
        buf_puts(&p->b, expr_text(p->c, d->scope)); /* the constant itself */
        return;
    }
    buf_puts(&p->b, decl_str(d));
    for (int i = 0; i < d->params.n; i++) {
        buf_puts(&p->b, i ? ", " : "<");
        print_type(p, t->i.p[i]);
    }
    if (d->params.n)
        buf_putc(&p->b, '>');
}

static bool is_named_argument(const TArg *arg) {
    return arg->name && arg->name->len;
}

/* () -> R, a single unnamed argument without parentheses, all others as (a : A, ?b : B) -> R. */
static void print_function(Printer *p, Type *t) {
    if (t->fn.n == 0)
        buf_puts(&p->b, "()");
    else if (t->fn.n == 1 && !is_named_argument(&t->fn.a[0])) {
        if (is_shown_optional(&t->fn.a[0]))
            buf_putc(&p->b, '?');
        print_function_part(p, t->fn.a[0].t, true);
    } else {
        buf_putc(&p->b, '(');
        for (int i = 0; i < t->fn.n; i++) {
            const TArg *arg = &t->fn.a[i];
            if (i)
                buf_puts(&p->b, ", ");
            if (is_shown_optional(arg))
                buf_putc(&p->b, '?');
            if (is_named_argument(arg)) {
                buf_puts(&p->b, arg->name->s);
                buf_puts(&p->b, " : ");
            }
            print_function_part(p, arg->t, true);
        }
        buf_putc(&p->b, ')');
    }
    buf_puts(&p->b, " -> ");
    if (t->fn.ret)
        print_function_part(p, t->fn.ret, false);
    else
        buf_puts(&p->b, "-Tuple"); /* several switched values, see match.c */
}

static void print_structure(Printer *p, const Anon *structure) {
    if (!has_own_fields(structure)) {
        const char *kind = structure->status == AS_CLASS  ? "Class"
                           : structure->status == AS_ENUM ? "Enum"
                                                          : "Abstract";
        buf_printf(&p->b, "%s<%s>", kind, decl_str(structure->of));
        return;
    }
    int n = structure->f.n;
    if (n == 0) {
        buf_puts(&p->b, "{ }");
        return;
    }
    Field **fields = arena_alloc(CA(p->c), sizeof *fields * (size_t)n);
    memcpy(fields, structure->f.v, sizeof *fields * (size_t)n);
    qsort(fields, (size_t)n, sizeof *fields, compare_field_names_desc);
    buf_puts(&p->b, "{ ");
    for (int i = 0; i < n; i++) {
        if (i)
            buf_puts(&p->b, ", ");
        if (fields[i]->flags & FF_OPTIONAL)
            buf_putc(&p->b, '?');
        buf_puts(&p->b, fields[i]->name->s);
        buf_puts(&p->b, " : ");
        print_type(p, field_type(p->c, fields[i]));
    }
    buf_puts(&p->b, " }");
}

static void print_type(Printer *p, Type *t) {
    t = ty_resolve(t);
    if (p->depth > 12) {
        buf_puts(&p->b, "...");
        return;
    }
    p->depth++;
    switch (t->k) {
    case TY_MONO:
        print_mono(p, t);
        break;
    case TY_INST:
        print_instance(p, t);
        break;
    case TY_FUN:
        print_function(p, t);
        break;
    case TY_ANON:
        print_structure(p, t->an);
        break;
    case TY_DYN:
        buf_puts(&p->b, "Dynamic");
        if (t->dyn) {
            buf_putc(&p->b, '<');
            print_type(p, t->dyn);
            buf_putc(&p->b, '>');
        }
        break;
    default:
        break;
    }
    p->depth--;
}

/* The text lives as long as the compilation. */
const char *ty_str(Compiler *c, Type *t) {
    Printer printer = {.c = c};
    buf_init(&printer.b, c->k->mem);
    print_type(&printer, t);
    char *text = arena_strndup(CA(c), printer.b.n ? printer.b.s : "", printer.b.n);
    buf_free(&printer.b);
    return text;
}

const char *decl_str(Decl *d) {
    return d->path->s;
}
