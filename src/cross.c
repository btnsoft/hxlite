/* A program without a target. It is typed for its macros, and those that write the code of another
 * language get it the way Haxe hands it to a generator: variables have names of their own, what
 * nothing uses is gone, and @:native names are in place. The program itself never runs, so its
 * trees and declarations are changed directly. */

#include "code.h"

#include <math.h>
#include <string.h>

static Meta *note_meta(Compiler *c, Meta **list, const char *name, Pos p);

/* ---- names of local variables ---- */

typedef struct Named {
    Var *v;
    Atom *base;
    VEC(Var *) beside; /* those whose name it must not have */
} Named;

/* A function or a block. A block that is written directly in another one is part of that. */
typedef struct Region {
    struct Region *up;
    VEC(Named *) locals;
    int loops;           /* those around the place at hand that began in this region */
    VEC(Var *) repeated; /* what these loops have used or declared so far */
} Region;

typedef struct Naming {
    Compiler *c;
    Region *in;
    VEC(Named *) all; /* in the order of the declarations */
} Naming;

static void note_in_loop(Naming *n, Region *r, Var *v) {
    if (!r->loops)
        return;
    for (int i = 0; i < r->repeated.n; i++) {
        if (r->repeated.v[i] == v)
            return;
    }
    VPUSH(CA(n->c), &r->repeated, v);
}

static void declare_local(Naming *n, Var *v) {
    Region *r = n->in;
    Named *l = ANEW(CA(n->c), Named);
    l->v = v;
    for (int i = 0; i < r->repeated.n; i++)
        VPUSH(CA(n->c), &l->beside, r->repeated.v[i]);
    VPUSH(CA(n->c), &r->locals, l);
    VPUSH(CA(n->c), &n->all, l);
    note_in_loop(n, r, v);
}

/* A variable that is still in use keeps its name from those declared since, in its own region and
 * in those around the place at hand. */
static void use_local(Naming *n, Var *v) {
    for (Region *r = n->in; r; r = r->up) {
        note_in_loop(n, r, v);
        for (int i = r->locals.n - 1; i >= 0; i--) {
            if (r->locals.v[i]->v == v)
                return;
            Named *l = r->locals.v[i];
            if (!l->beside.n || l->beside.v[l->beside.n - 1] != v)
                VPUSH(CA(n->c), &l->beside, v);
        }
    }
}

static void walk_locals(Naming *n, TExpr *e);

static void walk_parts(Naming *n, TExpr *block) {
    for (int i = 0; i < block->nargs; i++) {
        if (block->args[i]->k == X_BLOCK)
            walk_parts(n, block->args[i]);
        else
            walk_locals(n, block->args[i]);
    }
}

static void walk_function(Naming *n, TFunc *fn) {
    Region r = {.up = n->in};
    n->in = &r;
    for (int i = 0; i < fn->nargs; i++)
        declare_local(n, fn->args[i].v);
    for (int i = 0; i < fn->nargs; i++)
        use_local(n, fn->args[i].v);
    if (fn->body && fn->body->k == X_BLOCK)
        walk_parts(n, fn->body);
    else
        walk_locals(n, fn->body);
    n->in = r.up;
}

static void walk_locals(Naming *n, TExpr *e) {
    if (!e)
        return;
    Region r = {.up = n->in};
    switch (e->k) {
    case X_LOCAL:
        use_local(n, e->v);
        return;
    case X_VAR:
        if (e->v->is_fun) /* a named function can call itself */
            declare_local(n, e->v);
        walk_locals(n, e->a);
        if (!e->v->is_fun)
            declare_local(n, e->v);
        return;
    case X_FUNC:
        walk_function(n, e->fn);
        return;
    case X_BLOCK:
        n->in = &r;
        walk_parts(n, e);
        n->in = r.up;
        return;
    case X_WHILE:
        n->in->loops++;
        walk_locals(n, e->flag ? e->a : e->b);
        walk_locals(n, e->flag ? e->b : e->a);
        if (!--n->in->loops)
            n->in->repeated.n = 0;
        return;
    case X_SWITCH:
        walk_locals(n, e->a);
        for (int i = 0; i < e->ncases; i++) {
            for (int k = e->cases[i].n - 1; k >= 0; k--)
                walk_locals(n, e->cases[i].vals[k]);
            walk_locals(n, e->cases[i].body);
        }
        walk_locals(n, e->c);
        return;
    case X_TRY:
        walk_locals(n, e->a);
        for (int i = 0; i < e->ncases; i++) {
            n->in = &r;
            r = (Region){.up = r.up};
            declare_local(n, e->catches[i].v);
            if (e->catches[i].body->k == X_BLOCK)
                walk_parts(n, e->catches[i].body);
            else
                walk_locals(n, e->catches[i].body);
            n->in = r.up;
        }
        return;
    default:
        for (int i = 0; i < child_count(e); i++)
            walk_locals(n, iter_children(e, i));
    }
}

static bool is_taken(const Named *l, const Atom *name) {
    for (int i = 0; i < l->beside.n; i++) {
        if (l->beside.v[i]->name == name)
            return true;
    }
    return false;
}

/* The variables of one field. The compiler's own have hidden names, which begin with "`". */
static void name_locals(Compiler *c, TExpr *e) {
    Naming n = {.c = c};
    Region r = {0};
    n.in = &r;
    walk_locals(&n, e);

    /* only the names given before count: a later variable gives way itself */
    for (int i = 0; i < n.all.n; i++) {
        Named *l = n.all.v[i];
        l->base = l->v->name->s[0] == '`' ? ATOM(c, "_g") : l->v->name;
        l->v->name = ATOM(c, "`");
    }
    for (int i = 0; i < n.all.n; i++) {
        Named *l = n.all.v[i];
        const Atom *base = l->base, *self = ATOM(c, "this");
        Atom *name = l->base;
        for (int count = 1; name == self || is_taken(l, name); count++)
            name = atom(c->at, hx_sprintf(c->k, "%s%d", base->s, count));
        l->v->name = name;
    }
}

/* ---- shorter trees ---- */

static bool is_empty(const TExpr *e) {
    return e->k == X_NOP || (e->k == X_BLOCK && !e->nargs);
}

static bool is_plain_constant(const TExpr *e) {
    return e->k == X_INT || e->k == X_FLOAT || e->k == X_BOOL;
}

static bool is_bool(const TExpr *e, bool value) {
    return e->k == X_BOOL && (e->i != 0) == value;
}

static TExpr *shorten(Compiler *c, TExpr *e);
static TExpr *join_loop_body(Compiler *c, TExpr *e);

TExpr *shorten_tree(Compiler *c, TExpr *e) {
    return shorten(c, e);
}

static bool is_number(const TExpr *e, double value) {
    return (e->k == X_INT && e->i == value) || (e->k == X_FLOAT && e->f == value);
}

/* x + 0, x * 1 and the like without the constant, NULL for all else. */
static TExpr *without_neutral(Compiler *c, const TExpr *e) {
    const double neutral = e->op == OP_MULT;
    for (int i = 0; i < 2; i++) {
        TExpr *constant = i ? e->a : e->b, *other = i ? e->b : e->a;
        if (!is_number(constant, neutral))
            continue;
        Type *t = ty_follow(c, other->t);
        const bool is_float = ty_is(c, t, c->d_float);
        const bool fits = is_float || (ty_is(c, t, c->d_int) && constant->k == X_INT);
        if (e->op == OP_ADD || e->op == OP_MULT)
            return fits ? other : NULL;
        if (!i && (e->op == OP_SUB || e->op == OP_SHL || e->op == OP_SHR))
            return fits ? other : NULL;
    }
    return NULL;
}

/* !(a < b) as a >= b, NULL when that is not the same: with NaN neither is true. */
static TExpr *inverted(Compiler *c, const TExpr *e) {
    static const uint8_t other[][2] = {{OP_EQ, OP_NEQ}, {OP_LT, OP_GTE}, {OP_GT, OP_LTE}};
    TExpr *test = e->a;
    while (test->k == X_PAREN && !test->annotation)
        test = test->a;
    if (test->k == X_UNOP && test->op == OP_NOT)
        return ty_is(c, ty_follow(c, test->a->t), c->d_bool) ? test->a : NULL;
    if (test->k != X_BINOP)
        return NULL;
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 2; k++) {
            if (test->op != other[i][k])
                continue;
            if (i && (!ty_is(c, ty_strip_null(c, ty_follow(c, test->a->t)), c->d_int) ||
                      !ty_is(c, ty_strip_null(c, ty_follow(c, test->b->t)), c->d_int)))
                return NULL;
            return tx_binop(c, other[i][1 - k], test->a, test->b, e->t, e->pos);
        }
    }
    return NULL;
}

/* Works out what has constants on both sides, and drops a side that decides nothing. */
static TExpr *shorten_operation(Compiler *c, TExpr *e) {
    if (e->k == X_BINOP && (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR)) {
        const bool neutral = e->op == OP_BOOL_AND;
        if (is_bool(e->a, neutral))
            return e->b;
        if (is_bool(e->a, !neutral) || is_bool(e->b, neutral))
            return e->a;
        return e;
    }
    if (e->k == X_BINOP && e->op == (OP_ASSIGN_OP | OP_ADD) && ty_follow(c, e->a->t)->k == TY_DYN &&
        ty_is(c, ty_follow(c, e->b->t), c->d_string)) {
        TExpr *sum = tx_binop(c, OP_ADD, e->a, e->b, c->t_string, e->pos);
        return tx_binop(c, OP_ASSIGN, e->a, sum, e->t, e->pos);
    }
    if (e->k == X_UNOP && e->op == OP_NOT) {
        TExpr *test = inverted(c, e);
        if (test)
            return test;
    }
    if (e->k == X_BINOP && (e->op == OP_EQ || e->op == OP_NEQ) &&
        ((is_literal(e->a) && e->a->k != X_NULL && e->b->k == X_NULL) ||
         (is_literal(e->b) && e->b->k != X_NULL && e->a->k == X_NULL))) {
        TExpr *answer = tx(c, X_BOOL, e->t, e->pos);
        answer->i = e->op == OP_NEQ;
        return answer;
    }
    if (e->k == X_BINOP && (e->op == OP_EQ || e->op == OP_NEQ) && e->a->k == X_STRING &&
        e->b->k == X_STRING) {
        TExpr *answer = tx(c, X_BOOL, e->t, e->pos);
        answer->i = (e->a->s == e->b->s) == (e->op == OP_EQ);
        return answer;
    }
    if (e->k == X_BINOP) {
        TExpr *same = without_neutral(c, e);
        if (same)
            return same;
    }
    if (!is_plain_constant(e->a) || e->op == OP_MOD ||
        (e->k == X_BINOP && !is_plain_constant(e->b)))
        return e;
    TExpr *value = fold_const(c, e);
    return value && is_plain_constant(value) ? value : e;
}

/* a ?? b as the test it stands for. a ??= b is typed as a ?? (a = b). */
static TExpr *spell_out_coalescing(Compiler *c, TExpr *e) {
    const Pos p = e->pos;
    TExpr *tested = e->a, *other = e->b, *set = NULL;
    if (other->k == X_BINOP && other->op == OP_ASSIGN && other->a->k == tested->k &&
        (tested->k == X_LOCAL ? other->a->v == tested->v
                              : tested->k == X_FIELD && other->a->fld == tested->fld)) {
        set = other;
        other = set->b;
    }
    TExpr *value = tested;
    Var *v = NULL;
    if (!set) {
        v = new_var(c, ATOM(c, "tmp"), tested->t, p);
        value = tx(c, X_LOCAL, tested->t, p);
        value->v = v;
    }
    TExpr *choice = tx(c, X_IF, e->t, p);
    choice->a = tx_binop(c, OP_NEQ, value, tx_null(c, p), c->t_bool, p);
    choice->b = value;
    choice->c = other;
    if (set) {
        set->b = choice;
        return set;
    }
    TExpr **parts = arena_alloc(CA(c), sizeof *parts * 2);
    parts[0] = tx(c, X_VAR, c->t_void, p);
    parts[0]->v = v;
    parts[0]->a = tested;
    parts[1] = choice;
    return tx_block(c, parts, 2, e->t, p);
}

static TExpr *made_int(Compiler *c, double value, Pos p) {
    if (!(value >= INT32_MIN && value <= INT32_MAX))
        return NULL;
    TExpr *e = tx(c, X_INT, c->t_int, p);
    e->i = (int32_t)value;
    return e;
}

static TExpr *made_string(Compiler *c, const char *text, size_t n, Pos p) {
    TExpr *e = tx(c, X_STRING, std_type(c, "String")->self, p);
    e->s = atom_n(c->at, text, n);
    return e;
}

/* A call of the library whose answer is known, NULL for any other. */
static TExpr *answer_call(Compiler *c, const TExpr *e) {
    const Field *f = e->a->k == X_FIELD ? e->a->fld : NULL;
    if (!f || !f->owner || !(f->flags & FF_STATIC) || e->nargs != 1)
        return NULL;
    const TExpr *arg = e->args[0];
    const char *owner = f->owner->path->s, *name = f->name->s;
    const bool is_number = arg->k == X_INT || arg->k == X_FLOAT;
    const double number = arg->k == X_INT ? arg->i : arg->k == X_FLOAT ? arg->f : 0;
    if (!strcmp(owner, "Std") && !strcmp(name, "int") && is_number)
        return made_int(c, trunc(number), e->pos);
    if (!strcmp(owner, "Math") && !strcmp(name, "floor") && is_number)
        return made_int(c, floor(number), e->pos);
    if (!strcmp(owner, "Math") && !strcmp(name, "ceil") && is_number)
        return made_int(c, ceil(number), e->pos);
    if (!strcmp(owner, "String") && !strcmp(name, "fromCharCode") && arg->k == X_INT &&
        arg->i > 0 && arg->i < 128) {
        const char letter = (char)arg->i;
        return made_string(c, &letter, 1, e->pos);
    }
    if (!strcmp(owner, "Std") && !strcmp(name, "string")) {
        if (arg->k == X_STRING)
            return e->args[0];
        const char *text = arg->k == X_INT    ? hx_sprintf(c->k, "%d", arg->i)
                           : arg->k == X_BOOL ? (arg->i ? "true" : "false")
                                              : NULL;
        return text ? made_string(c, text, strlen(text), e->pos) : NULL;
    }
    return NULL;
}

static TExpr **one_part(Compiler *c, TExpr *e) {
    TExpr **parts = arena_alloc(CA(c), sizeof *parts);
    *parts = e;
    return parts;
}

/* A loop with so few rounds that Haxe writes them out, which for_loop() has noted: a block with the
 * counter, sometimes the array, and the loop. */
static TExpr *write_out_rounds(Compiler *c, TExpr *e) {
    TExpr *loop = e->nargs ? e->args[e->nargs - 1] : NULL;
    if (!loop || loop->k != X_WHILE || !loop->i || loop->a->k != X_BINOP || loop->b->k != X_BLOCK ||
        e->args[0]->k != X_VAR || !e->args[0]->a || e->args[0]->a->k != X_INT)
        return e;
    const TExpr *array = e->nargs == 3 ? e->args[1] : NULL;
    if (array && (array->k != X_VAR || !array->a || array->a->k != X_ARRAYDECL))
        return e;
    if (!array && loop->a->b->k != X_INT)
        return e;
    Var *counter = e->args[0]->v;
    TExpr *first = loop->b->args[0], *body = loop->b->args[loop->b->nargs - 1];
    const bool range = first->a->k == X_UNOP; /* var i = counter++ */
    const int from = e->args[0]->a->i, to = array ? array->a->nargs : loop->a->b->i;
    TExpr **rounds = arena_alloc(CA(c), sizeof *rounds * (size_t)(to - from + 1));
    for (int i = from; i < to; i++) {
        TExpr *value = tx_int(c, i, first->pos);
        if (range) {
            rounds[i - from] = copy_for_place(c, body, first->v, value);
            continue;
        }
        TExpr *parts[2] = {first, body}, *decl = ANEW(CA(c), TExpr);
        *decl = *first;
        if (array)
            decl->a = array->a->args[i];
        parts[0] = decl;
        rounds[i - from] = copy_for_place(
            c, join_loop_body(c, tx_block(c, parts, 2, body->t, body->pos)), counter, value);
    }
    return tx_block(c, rounds, to - from, e->t, e->pos);
}

/* Without what is empty; one expression needs no block around it. */
static TExpr *shorten_block(Compiler *c, TExpr *e) {
    e = write_out_rounds(c, e);
    int n = 0;
    for (int i = 0; i < e->nargs; i++) {
        TExpr *part = shorten(c, e->args[i]);
        if (!is_empty(part))
            e->args[n++] = part;
    }
    e->nargs = n;
    return n == 1 && e->args[0]->k != X_VAR ? e->args[0] : e;
}

static const char *first_name(const TExpr *block) {
    return block->args[0]->k == X_VAR ? block->args[0]->v->name->s : "";
}

/* The body of a for stands in one block with the variable of the loop. That of for (k => v in x)
 * keeps its own. */
static TExpr *join_loop_body(Compiler *c, TExpr *e) {
    TExpr *last = e->k == X_BLOCK && e->nargs ? e->args[e->nargs - 1] : NULL;
    if (!last || last->k != X_BLOCK || !strcmp(first_name(e), "`kv"))
        return e;
    const TExpr *first = last->nargs ? last->args[0] : NULL;
    if (first && first->k == X_VAR && first->v->name->s[0] == '`')
        return e; /* another loop with variables of its own, not a block of the program */
    const int before = e->nargs - 1;
    TExpr **all = arena_alloc(CA(c), sizeof *all * (size_t)(before + last->nargs + 1));
    memcpy(all, e->args, sizeof *all * (size_t)before);
    memcpy(all + before, last->args, sizeof *all * (size_t)last->nargs);
    return tx_block(c, all, before + last->nargs, e->t, e->pos);
}

/* The class that t, a Map or another abstract with @:multiType, is at run time; NULL for others. */
Type *chosen_class(Compiler *c, Type *t) {
    t = ty_follow(c, t);
    if (t->k != TY_INST || !(t->i.d->flags & DF_MULTITYPE))
        return NULL;
    Type *chosen = multi_type(c, t, NULL);
    return chosen && chosen->k == TY_INST && chosen->i.d->k == D_CLASS ? chosen : NULL;
}

/* A new object of that class, or a member of it that was looked up in its interface. */
static void choose_class(Compiler *c, TExpr *e) {
    if (e->k == X_NEW) {
        Type *chosen = chosen_class(c, e->t);
        if (chosen) {
            e->owner = chosen->i.d;
            e->t = chosen;
        }
        return;
    }
    if (!e->a || !e->fld || !e->fld->owner || e->fld->owner->k != D_INTERFACE)
        return;
    TExpr *object = e->a;
    while (object->k == X_CAST && !object->flag)
        object = object->a;
    Type *held = object->k == X_LOCAL ? object->v->seen_as : NULL, *owner;
    Type *chosen = held ? held : chosen_class(c, object->t);
    Field *f = chosen ? class_field(c, chosen, e->fld->name, &owner) : NULL;
    if (f) {
        e->fld = f;
        e->owner = f->owner;
        e->t = field_type_in(c, f, chosen);
        e->a = ANEW(CA(c), TExpr);
        *e->a = *object;
        if (!held)
            e->a->t = chosen;
        else {
            e->a = tx(c, X_CAST, held, object->pos);
            e->a->a = object;
        }
    }
}

static TExpr *shorten(Compiler *c, TExpr *e) {
    if (!e)
        return NULL;
    if (e->k == X_CALL) {
        for (int i = 0; i < e->nargs; i++)
            e->args[i] = shorten(c, e->args[i]);
        TExpr *answer = answer_call(c, e);
        if (answer)
            return answer;
    }
    if (e->k == X_CALL && e->a->k == X_FIELD)
        choose_class(c, e->a);
    const bool waits = c->may_split && waits_for_split(c, e);
    TExpr *replaced = e->k == X_CALL && !waits ? inlined_call(c, e) : NULL;
    if (replaced) {
        c->typing.inline_depth++;
        replaced = shorten(c, replaced);
        c->typing.inline_depth--;
        return replaced;
    }
    if (e->k == X_BLOCK)
        return shorten_block(c, e);
    if (e->k == X_WHILE && e->op)
        e->b = join_loop_body(c, e->b), e->op = 0; /* not again after another inlining */
    e->a = shorten(c, e->a);
    e->b = shorten(c, e->b);
    e->c = shorten(c, e->c);
    for (int i = 0; i < e->nargs; i++)
        e->args[i] = shorten(c, e->args[i]);
    switch (e->k) {
    case X_BINOP:
        if (e->op == OP_NULL_COAL)
            return spell_out_coalescing(c, e);
        return shorten_operation(c, e);
    case X_UNOP:
        return shorten_operation(c, e);
    case X_PAREN: /* add_parens() puts back those that are needed */
        return e->annotation || e->flag ? e : e->a;
    case X_NEW:
    case X_FIELD:
        choose_class(c, e);
        break;
    case X_CAST:
        if (!e->flag && ty_is_null(c, e->a->t) == ty_is_null(c, e->t) &&
            ty_eq(c, ty_follow(c, e->a->t), ty_follow(c, e->t), EQ_STRICT))
            return e->a;
        break;
    case X_IF:
        if (e->a->k != X_BOOL) {
            if (e->b->k == X_IF) /* or an else could be read as that of the inner one */
                e->b = tx_block(c, one_part(c, e->b), 1, e->b->t, e->b->pos);
            break;
        }
        if (e->a->i)
            return e->b;
        return e->c ? e->c : tx(c, X_NOP, c->t_void, e->pos);
    case X_WHILE:
        if (e->flag && is_bool(e->a, false))
            return tx(c, X_NOP, c->t_void, e->pos);
        break;
    case X_SWITCH:
        for (int i = 0; i < e->ncases; i++) {
            for (int k = 0; k < e->cases[i].n; k++)
                e->cases[i].vals[k] = shorten(c, e->cases[i].vals[k]);
            e->cases[i].body = shorten(c, e->cases[i].body);
        }
        break;
    case X_TRY:
        for (int i = 0; i < e->ncases; i++)
            e->catches[i].body = shorten(c, e->catches[i].body);
        break;
    case X_FUNC: {
        TExpr *body = shorten(c, e->fn->body);
        if (body && body->k == X_BLOCK && body->nargs) {
            const TExpr *last = body->args[body->nargs - 1];
            if (last->k == X_RETURN && !last->a)
                body->nargs--;
            if (body->nargs == 1 && body->args[0]->k == X_BLOCK)
                body = body->args[0];
        }
        if (body && body->k != X_BLOCK) {
            body = tx_block(c, one_part(c, body), 1, body->t, body->pos);
        }
        e->fn->body = body;
        break;
    }
    default:
        break;
    }
    return e;
}

/* The loop around an expression, for a break that stands in a switch: where a break leaves the
 * switch, as in C, it needs the name of the loop. */
typedef struct Loop {
    TExpr *e;
    int number;     /* counted in each function */
    bool in_switch; /* on the way from the loop to here */
} Loop;

static void label_loops(TExpr *e, Loop *in, int *count) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        int own = 0;
        label_loops(e->fn->body, NULL, &own);
        return;
    }
    if (e->k == X_BREAK && in && in->in_switch)
        e->ncases = in->e->ncases = in->number;
    Loop here = {e, 0, false};
    if (e->k == X_WHILE) {
        here.number = ++*count;
        in = &here;
    } else if (e->k == X_SWITCH && in) {
        here = *in;
        here.in_switch = true;
        in = &here;
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        label_loops(iter_children(e, i), in, count);
}

/* What split_objects() leaves of declarations. */
static void drop_empty(TExpr *e) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        drop_empty(e->fn->body);
        return;
    }
    if (e->k == X_BLOCK) {
        int n = 0;
        for (int i = 0; i < e->nargs; i++) {
            if (e->args[i]->k != X_NOP)
                e->args[n++] = e->args[i];
        }
        e->nargs = n;
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        drop_empty(iter_children(e, i));
}

/* The lower, the tighter an operator binds in the languages written, which is not how Haxe reads
 * them: "a & b == c" compares first there. */
static int binding(int op) {
    if (op & OP_ASSIGN_OP)
        return 14;
    switch (op) {
    case OP_MOD:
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
    case OP_GT:
    case OP_GTE:
    case OP_LT:
    case OP_LTE:
        return 5;
    case OP_EQ:
    case OP_NEQ:
        return 6;
    case OP_AND:
        return 7;
    case OP_XOR:
        return 8;
    case OP_OR:
        return 9;
    case OP_INTERVAL:
        return 10;
    case OP_BOOL_AND:
        return 11;
    case OP_BOOL_OR:
        return 12;
    default:
        return 14;
    }
}

/* Does an operand of e need parentheses when it is written out? */
static bool needs_parens(const TExpr *e, const TExpr *operand, bool left) {
    while (operand && operand->k == X_CAST && !operand->flag)
        operand = operand->a;
    if (!operand || (operand->k != X_BINOP && operand->k != X_IF && operand->k != X_UNOP))
        return false;
    if (e->k != X_BINOP)
        return true;
    if (operand->k == X_UNOP)
        return false;
    const int outer = binding(e->op), inner = operand->k == X_IF ? 14 : binding(operand->op);
    return left ? inner == 14 || inner > outer : outer != 14 && outer <= inner;
}

static TExpr *in_needed_parens(Compiler *c, TExpr *e, TExpr *operand, bool left) {
    if (!needs_parens(e, operand, left) || (e->k == X_BINOP && is_made_string(c, e, operand)))
        return operand;
    TExpr *parens = tx(c, X_PAREN, operand->t, operand->pos);
    parens->a = operand;
    return parens;
}

static TExpr *without_parens(TExpr *e) {
    while (e && e->k == X_PAREN && !e->annotation && !e->flag)
        e = e->a;
    return e;
}

/* The written parentheses go; those stay out that the operators around do not need, and what was
 * inlined gets the ones it does need. */
static TExpr *add_parens(Compiler *c, TExpr *e) {
    if (!e)
        return e;
    e->a = without_parens(e->a);
    e->b = without_parens(e->b);
    e->c = without_parens(e->c);
    for (int i = 0; i < e->nargs; i++)
        e->args[i] = without_parens(e->args[i]);
    if (e->k == X_BINOP) {
        e->a = in_needed_parens(c, e, e->a, true);
        e->b = in_needed_parens(c, e, e->b, false);
    } else if (e->k == X_UNOP || e->k == X_CALL || e->k == X_FIELD || e->k == X_ARRAY) {
        e->a = in_needed_parens(c, e, e->a, true);
    }
    if (e->k == X_FUNC)
        add_parens(c, e->fn->body);
    for (int i = 0, n = child_count(e); i < n; i++)
        add_parens(c, iter_children(e, i));
    return e;
}

/* Hands the tree of every field to step, which gives what takes its place. */
static void change_trees(Compiler *c, TExpr *(*step)(Compiler *c, TExpr *e)) {
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        for (int k = 0; k <= d->fields.n + d->statics.n; k++) {
            Field *f = k < d->fields.n                  ? d->fields.v[k]
                       : k < d->fields.n + d->statics.n ? d->statics.v[k - d->fields.n]
                                                        : d->ctor;
            if (f && f->expr)
                f->expr = step(c, f->expr);
        }
    }
}

/* The calls that waited for split.c and are still there. */
static void expand_waiting(Compiler *c, TExpr *e) {
    if (!e)
        return;
    if (e->k == X_FUNC) {
        expand_waiting(c, e->fn->body);
        return;
    }
    if (waits_for_split(c, e))
        *e = *shorten(c, e);
    for (int i = 0, n = child_count(e); i < n; i++)
        expand_waiting(c, iter_children(e, i));
}

static TExpr *split_tree(Compiler *c, TExpr *e) {
    split_objects(c, e);
    expand_waiting(c, e);
    drop_empty(e);
    return add_parens(c, e);
}

static TExpr *name_tree(Compiler *c, TExpr *e) {
    int loops = 0;
    label_loops(e, NULL, &loops);
    name_locals(c, e);
    return e;
}

/* What onGenerate finds. */
void prepare_for_output(Compiler *c) {
    if (c->entry)
        note_meta(c, &c->entry->meta, ":keep", c->entry->pos);
    c->may_split = true;
    change_trees(c, shorten);
    c->may_split = false;
    change_trees(c, split_tree);
    change_trees(c, name_tree);
    c->output = true;
}

/* ---- what is left of the program ---- */

/* The members and types that are used, found as Haxe finds them. */
typedef struct Uses {
    Compiler *c;
    VEC(Field *) work; /* bodies still to be looked at */
    VEC(Decl *) types;
    VEC(Type *) stack; /* those use_type_of() is in */
    bool all, none;    /* -dce full and -dce no */
} Uses;

/* Are the unused members of d removed? With -dce no they stay, but their marks are the same. */
static bool is_reduced(const Uses *u, const Decl *d) {
    if (d->flags & DF_EXTERN && (d->k == D_CLASS || d->k == D_INTERFACE))
        return false;
    return (u->all || d->flags & DF_STD || is_library_file(u->c, d->pos.f)) &&
           !meta_find(d->meta, ":keep");
}

static bool is_method_or_value(const Field *f) {
    return f->kind == F_METHOD || f->kind == F_CTOR || f->read == ACC_NORMAL || f->read == ACC_NO ||
           f->read == ACC_INLINE || f->write == ACC_NORMAL || f->write == ACC_NO ||
           meta_find(f->meta, ":isVar");
}

static void use_type(Uses *u, Decl *d) {
    if (!d->elide || d->k == D_PARAM)
        return;
    d->elide = false;
    VPUSH(CA(u->c), &u->types, d);
}

static void use_directly(Uses *u, Decl *d) {
    d->direct = true;
    use_type(u, d);
}

static void use_field(Uses *u, Field *f);

static void use_ctors(Uses *u, const Decl *d) {
    for (; d; d = d->super ? d->super->i.d : NULL)
        use_field(u, d->ctor);
}

static void use_field(Uses *u, Field *f) {
    if (!f || !f->elide)
        return;
    f->elide = false;
    VPUSH(CA(u->c), &u->work, f);
    if (f->owner && f->owner->k == D_ABSTRACT)
        f->owner->impl_used = true;
    if (f->owner && f->kind != F_CTOR && !(f->flags & FF_STATIC) && is_method_or_value(f))
        use_ctors(u, f->owner);
}

/* The types a value of type t is made of. What a structure or typedef names is not looked at. */
static void use_type_of(Uses *u, Type *t) {
    Compiler *c = u->c;
    t = t ? ty_follow(c, t) : NULL;
    if (!t || (t->k != TY_INST && t->k != TY_FUN))
        return;
    for (int i = 0; i < u->stack.n; i++) {
        if (u->stack.v[i] == t || ty_eq(c, u->stack.v[i], t, EQ_STRICT))
            return;
    }
    VPUSH(CA(c), &u->stack, t);
    if (t->k == TY_FUN) {
        for (int i = 0; i < t->fn.n; i++)
            use_type_of(u, t->fn.a[i].t);
        use_type_of(u, t->fn.ret);
    } else {
        Decl *d = t->i.d;
        Type *chosen = d->flags & DF_MULTITYPE ? multi_type(c, t, NULL) : NULL;
        if (chosen) {
            use_type_of(u, chosen);
        } else {
            use_type(u, d);
            for (int i = 0; i < d->params.n; i++)
                use_type_of(u, t->i.p[i]);
            if (d->k == D_ABSTRACT && !(d->flags & DF_CORE) && d->under)
                use_type_of(u, ty_apply(c, &d->params, t->i.p, d->under));
        }
    }
    u->stack.n--;
}

/* A value that becomes text needs the toString() of its class. */
static void use_to_string(Uses *u, Type *t) {
    t = ty_follow(u->c, t);
    if (t->k == TY_INST && t->i.d->k == D_ABSTRACT && !(t->i.d->flags & DF_CORE))
        t = ty_under(u->c, t);
    if (t->k == TY_INST && (t->i.d->k == D_CLASS || t->i.d->k == D_INTERFACE))
        use_field(u, class_field(u->c, t, ATOM(u->c, "toString"), NULL));
}

/* What trace() prints: its first argument, and those behind it within the position. */
static void use_traced(Uses *u, const TExpr *call) {
    if (!call->nargs)
        return;
    use_to_string(u, call->args[0]->t);
    const TExpr *place = call->nargs > 1 ? call->args[1] : NULL;
    for (int i = 0; place && place->k == X_OBJECT && i < place->nargs; i++) {
        const TExpr *rest = place->args[i];
        if (place->names[i] != ATOM(u->c, "customParams") || rest->k != X_ARRAYDECL)
            continue;
        for (int k = 0; k < rest->nargs; k++)
            use_to_string(u, rest->args[k]->t);
    }
}

/* What is thrown may be printed, and Haxe counts all that it is made of. */
static void use_thrown(Uses *u, TExpr *e) {
    if (!e)
        return;
    if (e->t)
        use_to_string(u, e->t);
    for (int i = 0, n = child_count(e); i < n; i++)
        use_thrown(u, iter_children(e, i));
}

static void use_expr(Uses *u, TExpr *e) {
    if (!e)
        return;
    use_type_of(u, e->t);
    switch (e->k) {
    case X_FUNC:
        for (int i = 0; i < e->fn->nargs; i++) {
            use_type_of(u, e->fn->args[i].v->type);
            use_expr(u, e->fn->args[i].def);
        }
        use_expr(u, e->fn->body);
        return;
    case X_FIELD:
        if (!e->fld || !e->fld->owner)
            break;
        use_type(u, e->fld->owner);
        use_field(u, e->fld);
        if (e->fld->flags & FF_STATIC || e->fld->owner->k == D_ABSTRACT)
            e->fld->owner->direct = true;
        break;
    case X_NEW:
        use_directly(u, e->owner);
        if (e->fld && e->fld->owner == e->owner)
            use_field(u, e->fld);
        use_ctors(u, e->owner);
        break;
    case X_CALL: {
        const Field *f = e->a->k == X_FIELD ? e->a->fld : NULL;
        if (f && f->owner && f->name == ATOM(u->c, "string") &&
            f->owner->path == ATOM(u->c, "Std") && e->nargs)
            use_to_string(u, e->args[0]->t);
        if (f && f->owner && f->name == ATOM(u->c, "trace") &&
            f->owner->path == ATOM(u->c, "haxe.Log"))
            use_traced(u, e);
        if (e->a->k == X_SUPER && ty_follow(u->c, e->a->t)->k == TY_INST)
            use_ctors(u, ty_follow(u->c, e->a->t)->i.d);
        break;
    }
    case X_BINOP:
        if (is_made_string(u->c, e, e->a))
            use_to_string(u, e->a->t);
        if (is_made_string(u->c, e, e->b))
            use_to_string(u, e->b->t);
        break;
    case X_THROW:
        use_thrown(u, e->a);
        break;
    case X_TYPE:
    case X_ISTYPE:
        use_directly(u, e->d);
        break;
    case X_CAST:
        if (e->flag && e->d)
            use_directly(u, e->d);
        break;
    case X_VAR:
        use_type_of(u, e->v->type);
        break;
    case X_TRY:
        for (int i = 0; i < e->ncases; i++) {
            use_type_of(u, e->catches[i].v->type);
            const Type *t = ty_follow(u->c, e->catches[i].v->type);
            if (t->k == TY_INST)
                use_directly(u, t->i.d);
        }
        break;
    default:
        break;
    }
    for (int i = 0; i < child_count(e); i++)
        use_expr(u, iter_children(e, i));
}

/* A method that a parent or interface of the class declares and that is used there. */
static bool is_used_above(const Uses *u, const Decl *d, Atom *name) {
    if (d->super) {
        const Field *f = decl_member(u->c, d->super->i.d, name);
        if ((f && !f->elide) || is_used_above(u, d->super->i.d, name))
            return true;
    }
    for (int i = 0; i < d->impl.n; i++) {
        const Decl *iface = d->impl.v[i]->i.d;
        const Field *f = decl_member(u->c, d->impl.v[i]->i.d, name);
        if ((f && !f->elide) || is_used_above(u, iface, name))
            return true;
    }
    return false;
}

/* Extern code may call what a class puts in place of a method or constructor of its extern parent.
 */
static bool stands_for_extern(Compiler *c, const Decl *d, const Field *f) {
    if (d->flags & DF_EXTERN || f->flags & FF_STATIC)
        return false;
    const bool is_ctor = f == d->ctor;
    for (int i = 0; i < d->impl.n; i++) {
        Decl *iface = d->impl.v[i]->i.d;
        if (iface->flags & DF_EXTERN && decl_member(c, iface, f->name))
            return true;
    }
    while (d->super) {
        Decl *up = d->super->i.d;
        if (!(is_ctor ? up->ctor && up->ctor->owner == up : decl_member(c, up, f->name) != NULL))
            return false;
        d = up;
        if (d->flags & DF_EXTERN)
            return true;
    }
    return false;
}

/* Is what @:ifFeature names in use: "pack.Type.field", or "pack.Type.*" for any part of it? */
static bool is_feature_used(const Uses *u, const Atom *name) {
    const char *dot = strrchr(name->s, '.');
    if (!dot)
        return false;
    const size_t npath = (size_t)(dot - name->s);
    for (int i = 0; i < u->c->decls.n; i++) {
        const Decl *d = u->c->decls.v[i];
        if (d->path->len != npath || memcmp(d->path->s, name->s, npath) != 0)
            continue;
        if (!strcmp(dot, ".*"))
            return !d->elide;
        for (int k = 0; k < d->fields.n + d->statics.n; k++) {
            const Field *f = k < d->fields.n ? d->fields.v[k] : d->statics.v[k - d->fields.n];
            if (!strcmp(f->name->s, dot + 1))
                return !f->elide;
        }
    }
    return false;
}

/* The members that are there only when something else is. */
static void use_conditional(Uses *u) {
    for (int i = 0; i < u->c->decls.n; i++) {
        Decl *d = u->c->decls.v[i];
        for (int k = 0; k < d->fields.n + d->statics.n; k++) {
            Field *f = k < d->fields.n ? d->fields.v[k] : d->statics.v[k - d->fields.n];
            const Meta *when = f->elide ? meta_find(f->meta, ":ifFeature") : NULL;
            for (int q = 0; when && q < when->params.n; q++) {
                const Expr *name = when->params.v[q];
                if (name->k == E_STRING && is_feature_used(u, name->name))
                    use_field(u, f);
            }
        }
    }
}

static void find_uses(Uses *u) {
    Compiler *c = u->c;
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        d->elide = true;
        for (int k = 0; k < d->fields.n + d->statics.n; k++)
            (k < d->fields.n ? d->fields.v[k] : d->statics.v[k - d->fields.n])->elide = true;
        if (d->ctor)
            d->ctor->elide = true;
        if (d->init)
            d->init->elide = true;
    }
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        const bool whole = !is_reduced(u, d) && (!(d->flags & DF_EXTERN) || d->k == D_INTERFACE);
        if (whole && d->k == D_ENUM)
            use_type(u, d);
        for (int k = 0; k < d->fields.n + d->statics.n; k++) {
            Field *f = k < d->fields.n ? d->fields.v[k] : d->statics.v[k - d->fields.n];
            if (whole || meta_find(f->meta, ":keep") || stands_for_extern(c, d, f))
                use_field(u, f);
        }
        if (d->ctor &&
            (whole || meta_find(d->ctor->meta, ":keep") || stands_for_extern(c, d, d->ctor)))
            use_field(u, d->ctor);
        if (whole)
            use_field(u, d->init);
    }

    int done = 0;
    do {
        while (done < u->work.n) {
            const Field *f = u->work.v[done++];
            if (f->owner && f->owner->k != D_ABSTRACT && is_method_or_value(f))
                use_type(u, f->owner);
            use_type_of(u, f->type);
            if (!f->owner || !(f->owner->flags & DF_EXTERN))
                use_expr(u, f->expr);
        }
        for (int i = 0; i < u->types.n; i++) {
            Decl *d = u->types.v[i];
            if (d->super)
                use_type_of(u, d->super);
            if (d->super && d->super->i.d->flags & DF_EXTERN)
                use_directly(u, d->super->i.d);
            for (int k = 0; k < d->impl.n; k++) {
                if (d->impl.v[k]->i.d->flags & DF_EXTERN)
                    use_directly(u, d->impl.v[k]->i.d);
            }
            for (int k = 0; k < d->fields.n; k++) {
                Field *f = d->fields.v[k];
                if (f->elide && (f->structural || is_used_above(u, d, f->name)))
                    use_field(u, f);
            }
        }
        use_conditional(u);
    } while (done < u->work.n);
}

/* A macro, inlined everywhere, or only the pattern for others. */
static bool leaves_nothing(const Field *f) {
    const bool in_abstract = f->owner && f->owner->k == D_ABSTRACT;
    const bool has_body = !f->ast || !f->ast->fn || f->ast->fn->body;
    if (f->meth == M_MACRO || (in_abstract && f == f->owner->ctor && !has_body))
        return true;
    if (f->kind == F_CTOR || meta_find(f->meta, ":keep"))
        return false;
    const bool is_inline = f->kind == F_METHOD
                               ? f->meth == M_INLINE
                               : f->read == ACC_INLINE && !(f->flags & FF_ENUM_VALUE);
    return f->flags & FF_GENERIC || (f->ast && f->ast->flags & AC_EXTERN) ||
           (is_inline && in_abstract && f->owner->flags & DF_EXTERN &&
            !meta_find(f->meta, ":runtime"));
}

static bool is_left(const Uses *u, const Field *f) {
    return (u->none || !f->elide || !is_reduced(u, f->owner)) && !leaves_nothing(f);
}

static void drop_unused(const Uses *u, Decl *d) {
    if (d->k == D_ENUM)
        return;
    int n = 0;
    for (int i = 0; i < d->fields.n; i++) {
        if (is_left(u, d->fields.v[i]))
            d->fields.v[n++] = d->fields.v[i];
    }
    d->fields.n = n;
    n = 0;
    for (int i = 0; i < d->statics.n; i++) {
        if (is_left(u, d->statics.v[i]))
            d->statics.v[n++] = d->statics.v[i];
    }
    d->statics.n = n;
    if (d->ctor && !is_left(u, d->ctor))
        d->ctor = NULL;
}

/* Puts metadata of the compiler in front of what was written. */
static Meta *note_meta(Compiler *c, Meta **list, const char *name, Pos p) {
    Meta *note = ANEW(CA(c), Meta);
    note->name = ATOM(c, name);
    note->pos = p;
    note->next = *list;
    *list = note;
    return note;
}

/* The name given with @:native. What it replaces is noted as @:realPath. NULL without one. */
static Atom *take_native_name(Compiler *c, Meta **list, Atom *real) {
    const Meta *native = meta_find(*list, ":native");
    if (!native || native->params.n != 1 || native->params.v[0]->k != E_STRING)
        return NULL;
    Expr *path = mk_expr(c->k, E_STRING, native->pos);
    path->name = real;
    Meta *note = note_meta(c, list, ":realPath", native->pos);
    VPUSH(CA(c), &note->params, path);
    return native->params.v[0]->name;
}

/* The name of an abstract itself stays, the class with its functions gets the one that is given. */
static void rename_impl(Compiler *c, Decl *d) {
    const char *path = impl_class_path(c, d);
    d->impl_path = take_native_name(c, ensure_impl_meta(c, d), ATOM(c, path));
}

static void take_native_names(Compiler *c, Decl *d) {
    for (int k = 0; k < d->fields.n + d->statics.n; k++) {
        Field *f = k < d->fields.n ? d->fields.v[k] : d->statics.v[k - d->fields.n];
        Atom *name = take_native_name(c, &f->meta, f->name);
        if (name)
            f->name = name;
    }
    if (d->k == D_ABSTRACT) {
        rename_impl(c, d);
        return;
    }
    Atom *path = take_native_name(c, &d->meta, d->path);
    if (path) {
        d->path = path;
        split_path(c, path, &d->pack, &d->name);
    }
}

/* The values of the variables of an object, as assignments that open its constructor. */
static void move_values_to_ctor(Compiler *c, Decl *d) {
    if (d->k != D_CLASS || !d->ctor || d->ctor->owner != d || !d->ctor->expr ||
        d->ctor->expr->k != X_FUNC)
        return;
    TFunc *fn = d->ctor->expr->fn;
    int n = 0;
    const bool is_block = fn->body->k == X_BLOCK;
    const int nbody = is_block ? fn->body->nargs : 1;
    TExpr **all = arena_alloc(CA(c), sizeof *all * (size_t)(d->fields.n + nbody + 1));
    for (int i = d->fields.n - 1; i >= 0; i--) {
        Field *f = d->fields.v[i];
        if (f->kind == F_METHOD || !f->expr)
            continue;
        TExpr *place = tx(c, X_FIELD, f->type, f->pos);
        place->a = tx(c, X_THIS, d->self, f->pos);
        place->fld = f;
        all[n++] = tx_binop(c, OP_ASSIGN, place, f->expr, f->type, f->pos);
        f->expr = NULL;
    }
    if (!n)
        return;
    for (int i = 0; i < nbody; i++)
        all[n++] = is_block ? fn->body->args[i] : fn->body;
    fn->body = tx_block(c, all, n, fn->body->t, fn->body->pos);
}

/* The class with the functions of an abstract is marked on its own. */
static void note_impl_use(const Uses *u, Decl *d) {
    Meta **list = ensure_impl_meta(u->c, d);
    if (d->impl_used)
        note_meta(u->c, list, ":used", d->pos);
    if (d->direct)
        note_meta(u->c, list, ":directlyUsed", d->pos);
}

static void note_uses(const Uses *u, Decl *d) {
    Compiler *c = u->c;
    const bool is_impl = d->k == D_ABSTRACT;
    if (is_impl)
        note_impl_use(u, d);
    if (!d->elide)
        note_meta(c, &d->meta, ":used", d->pos);
    if (d->direct && !is_impl)
        note_meta(c, &d->meta, ":directlyUsed", d->pos);
    if (d->k != D_ENUM && !(d->flags & DF_EXTERN) && is_reduced(u, d) && !u->none)
        note_meta(c, is_impl ? ensure_impl_meta(c, d) : &d->meta, ":keep", d->pos);
}

/* What onAfterGenerate finds. */
void finish_for_output(Compiler *c) {
    for (int i = 0; i < c->decls.n; i++) {
        if (!(c->decls.v[i]->flags & DF_EXTERN))
            add_implied_ctor(c, c->decls.v[i]);
    }
    const Atom *dce = define_get(c->defs, ATOM(c, "dce"));
    Uses u = {.c = c, .all = dce && !strcmp(dce->s, "full"), .none = dce && !strcmp(dce->s, "no")};
    find_uses(&u);

    int n = 0;
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        if (d->k == D_PARAM || d->k == D_TYPEDEF) {
            c->decls.v[n++] = d;
            continue;
        }
        const bool stays = (d->k != D_CLASS && d->k != D_INTERFACE && d->k != D_ENUM) ||
                           !d->elide || d->flags & DF_EXTERN || u.none || !is_reduced(&u, d);
        /* also of a type that goes, as macros may have it from onAfterTyping; the marks come after
         * it, because they change the answer of is_reduced() */
        drop_unused(&u, d);
        d->impl_gone = !d->impl_used && !u.none && is_reduced(&u, d);
        note_uses(&u, d);
        if (!stays)
            continue;
        c->decls.v[n++] = d;
        if (!(d->flags & DF_EXTERN))
            move_values_to_ctor(c, d);
        if (!(d->flags & DF_STD))
            take_native_names(c, d);
    }
    c->decls.n = n;
}
