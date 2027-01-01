/* Objects that stay in one function, as Haxe hands them to a generator: when nothing but the fields
 * of a new object is ever used, there is a local variable for each field and no object. This is so
 * for classes with an inline constructor, structures and arrays with constant indexes. */

#include "code.h"

#include <string.h>

/* A field of the object and the variable that takes its place. */
typedef struct Part {
    Atom *name;
    Type *type;
    Var *v;
} Part;

/* A call of an inline method on the object, and what stands for it. */
typedef struct Expanded {
    TExpr *call, *body;
} Expanded;

typedef struct Split {
    Compiler *c;
    TExpr *made;        /* X_NEW, X_OBJECT or X_ARRAYDECL */
    TExpr *root;        /* the function around it */
    VEC(Var *) holders; /* the variable, and others that are only another name for it */
    VEC(Part *) parts;
    VEC(Expanded) calls;
    int depth;
} Split;

enum { MAX_EXPANSIONS = 20 };

static TExpr *without_casts(TExpr *e) {
    while (e && ((e->k == X_CAST && !e->flag) || e->k == X_PAREN))
        e = e->a;
    return e;
}

static bool is_holder(const Split *s, const TExpr *e) {
    if (!e || e->k != X_LOCAL)
        return false;
    for (int i = 0; i < s->holders.n; i++) {
        if (s->holders.v[i] == e->v)
            return true;
    }
    return false;
}

static Part *find_part(const Split *s, const Atom *name) {
    for (int i = 0; i < s->parts.n; i++) {
        if (s->parts.v[i]->name == name)
            return s->parts.v[i];
    }
    return NULL;
}

static void add_part(Split *s, Atom *name, Type *type) {
    Part *part = ANEW(CA(s->c), Part);
    part->name = name;
    part->type = type;
    VPUSH(CA(s->c), &s->parts, part);
}

/* The class and its parents all need an inline constructor of their own. */
static bool has_inline_ctors(Compiler *c, const Decl *d) {
    for (; d; d = d->super ? d->super->i.d : NULL) {
        const Field *f = d->ctor;
        if (d->k != D_CLASS || d->flags & (DF_EXTERN | DF_GENERIC) || !f || f->owner != d ||
            f->meth != M_INLINE || f->flags & FF_OVERLOAD || !f->expr || f->expr->k != X_FUNC)
            return false;
    }
    return c != NULL;
}

/* A call that is left for split.c, as the object it belongs to may be taken apart. */
bool waits_for_split(Compiler *c, const TExpr *call) {
    if (call->k != X_CALL || call->a->k != X_FIELD || !call->a->fld || call->a->flag == FA_STATIC)
        return false;
    const TExpr *object = without_casts(call->a->a);
    if (!object || object->k != X_LOCAL || object->v->is_arg)
        return false;
    const Type *t = ty_follow(c, object->v->type);
    return t->k == TY_INST && has_inline_ctors(c, t->i.d);
}

/* Is e a new object that may be split? Fills in its fields. */
static bool find_parts(Split *s, TExpr *e) {
    Compiler *c = s->c;
    s->made = e;
    if (!e)
        return false;
    if (e->k == X_OBJECT) {
        for (int i = 0; i < e->nargs; i++)
            add_part(s, e->names[i], e->args[i]->t);
        return e->nargs > 0;
    }
    if (e->k == X_ARRAYDECL) {
        for (int i = 0; i < e->nargs; i++)
            add_part(s, ATOM(c, hx_sprintf(c->k, "%d", i)), e->args[i]->t);
        return e->nargs > 0;
    }
    if (e->k != X_NEW || !has_inline_ctors(c, e->owner))
        return false;
    Type *t = ty_follow(c, e->t);
    if (t->k != TY_INST || t->i.d != e->owner)
        return false;
    for (Decl *d = e->owner; d; d = d->super ? d->super->i.d : NULL) {
        for (int i = 0; i < d->fields.n; i++) {
            Field *f = d->fields.v[i];
            if (f->kind != F_METHOD && !find_part(s, f->name))
                add_part(s, f->name, field_type_in(c, f, t));
        }
    }
    return true;
}

static Atom *field_name(const TExpr *e) {
    return e->fld ? e->fld->name : e->s;
}

static bool only_parts_used(Split *s, TExpr *e);

/* A call o.f(...) of an inline method of the class, also when o is seen as a structure. */
static bool expand_method(Split *s, TExpr *call) {
    Compiler *c = s->c;
    const TExpr *callee = call->a;
    for (int i = 0; i < s->calls.n; i++) {
        if (s->calls.v[i].call == call)
            return true;
    }
    if (s->made->k != X_NEW || s->depth >= MAX_EXPANSIONS)
        return false;
    Type *owner;
    Field *f = class_field(c, ty_follow(c, s->made->t), field_name(callee), &owner);
    if (!f || f->kind != F_METHOD || f->meth != M_INLINE)
        return false;
    TExpr *self = tx(c, X_LOCAL, s->made->t, callee->pos);
    self->v = s->holders.v[0];
    TExpr *member = ANEW(CA(c), TExpr);
    *member = *callee;
    member->a = self;
    member->fld = f;
    member->owner = f->owner;
    member->flag = FA_INST;
    TExpr *direct = ANEW(CA(c), TExpr);
    *direct = *call;
    direct->a = member;
    const bool before = c->typing.splitting;
    c->typing.splitting = true;
    TExpr *body = inlined_call(c, direct);
    c->typing.splitting = before;
    if (!body)
        return false;
    s->depth++;
    body = shorten_tree(c, body);
    const bool ok = only_parts_used(s, body);
    s->depth--;
    const Expanded done = {call, body};
    VPUSH(CA(c), &s->calls, done);
    return ok;
}

/* False when e uses the object in another way than through its fields. */
static bool only_parts_used(Split *s, TExpr *e) {
    if (!e)
        return true;
    if (is_holder(s, e))
        return false;
    if (e->k == X_FUNC)
        return only_parts_used(s, e->fn->body);
    if (e->k == X_CALL && e->a->k == X_FIELD && is_holder(s, without_casts(e->a->a)) &&
        !find_part(s, field_name(e->a))) {
        for (int i = 0; i < e->nargs; i++) {
            if (!only_parts_used(s, e->args[i]))
                return false;
        }
        return expand_method(s, e);
    }
    if (e->k == X_FIELD && is_holder(s, without_casts(e->a)))
        return find_part(s, field_name(e)) ||
               (s->made->k == X_ARRAYDECL && !strcmp(field_name(e)->s, "length"));
    if (e->k == X_ARRAY && is_holder(s, without_casts(e->a)))
        return s->made->k == X_ARRAYDECL && e->b->k == X_INT && e->b->i >= 0 &&
               e->b->i < s->made->nargs;
    if (e->k == X_VAR && is_holder(s, without_casts(e->a)))
        return is_holder(s, &(TExpr){.k = X_LOCAL, .v = e->v});
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (!only_parts_used(s, iter_children(e, i)))
            return false;
    }
    return true;
}

/* How often v gets a value after its declaration. */
static int count_writes(const Var *v, TExpr *e) {
    if (!e)
        return 0;
    if (e->k == X_FUNC)
        return count_writes(v, e->fn->body);
    int n = 0;
    if ((e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP)) ||
        (e->k == X_UNOP && (e->op == OP_INCR || e->op == OP_DECR)))
        n = e->a->k == X_LOCAL && e->a->v == v;
    for (int i = 0, count = child_count(e); i < count; i++)
        n += count_writes(v, iter_children(e, i));
    return n;
}

/* var b = a; is only another name when neither changes. */
static void find_aliases(Split *s, TExpr *e) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        find_aliases(s, e->fn->body);
        return;
    }
    if (e->k == X_VAR && is_holder(s, without_casts(e->a)) && !count_writes(e->v, s->root))
        VPUSH(CA(s->c), &s->holders, e->v);
    for (int i = 0, n = child_count(e); i < n; i++)
        find_aliases(s, iter_children(e, i));
}

static TExpr *part_local(Split *s, Part *part, Type *t, Pos p) {
    TExpr *e = tx(s->c, X_LOCAL, t, p);
    e->v = part->v;
    return e;
}

static TExpr *nothing(Compiler *c, Pos p) {
    return tx(c, X_NOP, c->t_void, p);
}

/* Puts the variables where the fields were. */
static void use_parts(Split *s, TExpr *e) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        use_parts(s, e->fn->body);
        return;
    }
    if (e->k == X_CALL) {
        for (int i = 0; i < s->calls.n; i++) {
            if (s->calls.v[i].call == e) {
                s->calls.v[i].call = NULL; /* the body can be a call as well */
                *e = *s->calls.v[i].body;
                use_parts(s, e);
                return;
            }
        }
    }
    if (e->k == X_VAR && e->a && is_holder(s, &(TExpr){.k = X_LOCAL, .v = e->v})) {
        *e = *nothing(s->c, e->pos);
        return;
    }
    if (e->k == X_FIELD && is_holder(s, without_casts(e->a))) {
        Part *part = find_part(s, field_name(e));
        if (part)
            *e = *part_local(s, part, e->t, e->pos);
        else
            *e = *tx_int(s->c, s->made->nargs, e->pos);
        return;
    }
    if (e->k == X_ARRAY && is_holder(s, without_casts(e->a))) {
        *e = *part_local(s, s->parts.v[e->b->i], e->t, e->pos);
        return;
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        use_parts(s, iter_children(e, i));
}

typedef VEC(TExpr *) Parts;

/* The parts of a block one by one. */
static void add_flat(Compiler *c, Parts *out, TExpr *e) {
    if (e->k == X_BLOCK) {
        for (int i = 0; i < e->nargs; i++)
            add_flat(c, out, e->args[i]);
    } else if (e->k != X_NOP) {
        VPUSH(CA(c), out, e);
    }
}

/* What gives the fields their first values, as uses of the first holder. NULL when the constructor
 * is not to be expanded. */
static TExpr *filled_parts(Split *s) {
    Compiler *c = s->c;
    TExpr *made = s->made;
    TExpr *self = tx(c, X_LOCAL, made->t, made->pos);
    self->v = s->holders.v[0];
    if (made->k == X_NEW)
        return inlined_ctor(c, made, self);
    TExpr **out = arena_alloc(CA(c), sizeof *out * (size_t)(made->nargs + 1));
    for (int i = 0; i < made->nargs; i++) {
        TExpr *place = tx(c, X_FIELD, made->args[i]->t, made->args[i]->pos);
        place->a = self;
        place->s = s->parts.v[i]->name;
        out[i] = tx_binop(c, OP_ASSIGN, place, made->args[i], place->t, place->pos);
    }
    return tx_block(c, out, made->nargs, c->t_void, made->pos);
}

/* Is there a value for each field that is read? */
static bool is_part_in(Split *s, const Part *part, TExpr *e, bool written) {
    if (!e)
        return false;
    if (e->k == X_FUNC)
        return is_part_in(s, part, e->fn->body, written);
    if (written && e->k == X_BINOP && e->op == OP_ASSIGN)
        e = e->a;
    else if (written && e->k != X_BLOCK)
        return false;
    if (e->k == X_FIELD && is_holder(s, without_casts(e->a)) && field_name(e) == part->name)
        return true;
    for (int i = 0, n = child_count(e); i < n; i++) {
        if (is_part_in(s, part, iter_children(e, i), written))
            return true;
    }
    return false;
}

static bool drop_unused_parts(Split *s, TExpr *filled) {
    int n = 0;
    for (int i = 0; i < s->parts.n; i++) {
        Part *part = s->parts.v[i];
        if (is_part_in(s, part, filled, true)) {
            s->parts.v[n++] = part;
            continue;
        }
        bool used = is_part_in(s, part, filled, false) || is_part_in(s, part, s->root, false);
        for (int k = 0; k < s->calls.n; k++)
            used = used || is_part_in(s, part, s->calls.v[k].body, false);
        if (used)
            return false;
    }
    s->parts.n = n;
    return true;
}

/* The declarations, the last name first. */
static void declare_parts(Split *s, Parts *out, Atom *base, Pos p) {
    Compiler *c = s->c;
    const char *prefix = base->s[0] == '`' ? "_g" : base->s;
    VEC(Part *) sorted = {0};
    for (int i = 0; i < s->parts.n; i++) {
        Part *part = s->parts.v[i];
        VPUSH(CA(c), &sorted, part);
        int k = sorted.n - 1;
        for (; k > 0 && strcmp(sorted.v[k - 1]->name->s, part->name->s) < 0; k--)
            sorted.v[k] = sorted.v[k - 1];
        sorted.v[k] = part;
    }
    for (int i = 0; i < sorted.n; i++) {
        Part *part = sorted.v[i];
        part->v =
            new_var(c, ATOM(c, hx_sprintf(c->k, "%s_%s", prefix, part->name->s)), part->type, p);
        part->v->mutated = part->v->is_part = true;
        TExpr *decl = tx(c, X_VAR, c->t_void, p);
        decl->v = part->v;
        VPUSH(CA(c), out, decl);
    }
}

/* The last value of a block, whose other parts go to out. */
static TExpr *last_value(Compiler *c, TExpr *e, Parts *out) {
    e = without_casts(e);
    while (e && e->k == X_BLOCK && e->nargs) {
        for (int i = 0; i < e->nargs - 1; i++)
            VPUSH(CA(c), out, e->args[i]);
        e = without_casts(e->args[e->nargs - 1]);
    }
    return e;
}

typedef struct Place {
    TExpr *block;
    int at;
} Place;

/* The only assignment to v, when it stands behind the declaration and always runs. */
static bool find_assignment(const Var *v, TExpr *block, int from, Place *found) {
    for (int i = from; i < block->nargs; i++) {
        TExpr *e = block->args[i];
        if (e->k == X_BINOP && e->op == OP_ASSIGN && e->a->k == X_LOCAL && e->a->v == v) {
            *found = (Place){block, i};
            return true;
        }
        if (e->k == X_BLOCK && find_assignment(v, e, 0, found))
            return true;
    }
    return false;
}

static void insert_at(Compiler *c, TExpr *block, int at, const Parts *parts) {
    TExpr **all = arena_alloc(CA(c), sizeof *all * (size_t)(block->nargs + parts->n + 1));
    memcpy(all, block->args, sizeof *all * (size_t)at);
    memcpy(all + at, parts->v, sizeof *all * (size_t)parts->n);
    memcpy(all + at + parts->n, block->args + at, sizeof *all * (size_t)(block->nargs - at));
    block->args = all;
    block->nargs += parts->n;
}

static void replace_at(Compiler *c, TExpr *block, int at, const Parts *with) {
    TExpr **all = arena_alloc(CA(c), sizeof *all * (size_t)(block->nargs + with->n + 1));
    int n = 0;
    for (int i = 0; i < at; i++)
        all[n++] = block->args[i];
    for (int i = 0; i < with->n; i++)
        all[n++] = with->v[i];
    for (int i = at + 1; i < block->nargs; i++)
        all[n++] = block->args[i];
    block->args = all;
    block->nargs = n;
}

/* Splits the object that the declaration block->args[at] or the only assignment to it makes. The
 * new declarations go to block->args[front]. */
static bool split_at(Compiler *c, TExpr *root, TExpr *block, int at, int front) {
    TExpr *decl = block->args[at];
    if (decl->k != X_VAR || decl->v->stat || decl->v->is_fun || decl->v->is_inline)
        return false;
    Place place = {0};
    TExpr *assignment = !decl->a && find_assignment(decl->v, block, at + 1, &place)
                            ? place.block->args[place.at]
                            : NULL;
    TExpr *init = decl->a ? decl->a : assignment ? assignment->b : NULL;
    Parts before = {0};
    Split s = {.c = c, .root = root};
    if (!init || !find_parts(&s, last_value(c, init, &before)))
        return false;
    if (count_writes(decl->v, root) != (assignment != NULL))
        return false;
    VPUSH(CA(c), &s.holders, decl->v);
    for (int n = 0; n != s.holders.n;) { /* another name can have one itself */
        n = s.holders.n;
        s.holders.n = 1;
        find_aliases(&s, root);
    }

    TExpr *filled = filled_parts(&s);
    if (!filled)
        return false;
    filled = shorten_tree(c, filled);
    /* the declaration itself is no use of the object, nor is the assignment */
    TExpr *kept_decl = decl->a, kept;
    decl->a = NULL;
    if (assignment) {
        kept = *assignment;
        *assignment = *nothing(c, kept.pos);
    }
    const bool ok =
        only_parts_used(&s, root) && only_parts_used(&s, filled) && drop_unused_parts(&s, filled);
    if (!ok) {
        decl->a = kept_decl;
        if (assignment)
            *assignment = kept;
        return false;
    }
    Parts out = {0}, values = {0};
    declare_parts(&s, &out, s.holders.v[s.holders.n - 1]->name, decl->pos);
    use_parts(&s, root);
    use_parts(&s, filled);
    for (int i = 0; i < before.n; i++)
        add_flat(c, &values, before.v[i]);
    add_flat(c, &values, filled);
    if (assignment) {
        replace_at(c, place.block, place.at, &values);
        values.n = 0;
    }
    replace_at(c, block, at, &values);
    insert_at(c, block, front, &out);
    return true;
}

/* A field read directly from a new object: the object gets a variable, and goes with it. */
static void split_value(Compiler *c, TExpr *e) {
    if (e->k != X_FIELD && e->k != X_ARRAY)
        return;
    TExpr *made = without_casts(e->a);
    if (!made || (made->k != X_NEW && made->k != X_OBJECT && made->k != X_ARRAYDECL))
        return;
    const char *name = made->k == X_NEW      ? hx_sprintf(c->k, "inl%s", made->owner->name->s)
                       : made->k == X_OBJECT ? "inlobj"
                                             : "inlarr";
    Var *v = new_var(c, ATOM(c, name), made->t, made->pos);
    TExpr **parts = arena_alloc(CA(c), sizeof *parts * 2);
    parts[0] = tx(c, X_VAR, c->t_void, made->pos);
    parts[0]->v = v;
    parts[0]->a = made;
    parts[1] = ANEW(CA(c), TExpr);
    *parts[1] = *e;
    parts[1]->a = tx(c, X_LOCAL, made->t, made->pos);
    parts[1]->a->v = v;
    TExpr *block = tx_block(c, parts, 2, e->t, e->pos);
    if (split_at(c, block, block, 0, 0))
        *e = *block;
}

/* var a = {var b; ...; b}: with the parts of the inner block in front, b may be split. */
static bool split_inner(Compiler *c, TExpr *root, TExpr *block, int at) {
    TExpr *decl = block->args[at];
    Parts parts = {0};
    if (decl->k != X_VAR || !decl->a || decl->a->k != X_BLOCK)
        return false;
    TExpr *value = last_value(c, decl->a, &parts);
    int inner = -1;
    for (int i = 0; i < parts.n; i++) {
        if (value->k == X_LOCAL && parts.v[i]->k == X_VAR && parts.v[i]->v == value->v)
            inner = i;
    }
    if (inner < 0)
        return false;
    const TExpr before = *block, whole = *decl;
    decl->a = value;
    VPUSH(CA(c), &parts, decl);
    replace_at(c, block, at, &parts);
    if (split_at(c, root, block, at + inner, at))
        return true;
    *block = before;
    *decl = whole;
    return false;
}

static void split_in(Compiler *c, TExpr *root, TExpr *e) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        split_in(c, root, e->fn->body);
        return;
    }
    split_value(c, e);
    if (e->k == X_BLOCK) {
        for (int i = 0; i < e->nargs;) {
            if (!split_at(c, root, e, i, i) && !split_inner(c, root, e, i))
                i++;
        }
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        split_in(c, root, iter_children(e, i));
}

void split_objects(Compiler *c, TExpr *fn) {
    if (fn->k == X_FUNC)
        split_in(c, fn, fn);
}
