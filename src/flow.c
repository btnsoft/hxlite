/* Control flow checks over typed trees.
 *
 * dead_end() and missing_return() serve the typer while it works on a body. The other passes run
 * once the bodies are typed; a method that is inlined is typed on demand when its body is looked
 * at. They report through FAIL (longjmp) or warn() and leave the tree as it is, except for the
 * void_in_* marks of inline local functions. Sections:
 *   child iteration        what a switch or try holds besides the children every node has
 *   endings                does control ever get past this expression, missing returns
 *   definite assignment    locals declared without a value, and "this" of an abstract constructor
 *   inline constructors    forced inline objects must not escape
 *   Void as a value        what only shows once an inline function replaces its call
 *
 * X_WHILE fields used here: flag = the condition is tested first, flag2 = the condition has
 * parentheses of its own, i = a range loop with constant bounds that runs at least once. */
#include "typer.h"

#include <stdlib.h>

/* ---- child iteration: a, b, c, args, cases, catches; closures are opaque ---- */

/* How many children case_child() adds: per case its values and its body, per catch its body. */
int case_count(TExpr *e) {
    int n = 0;
    if (e->k == X_SWITCH) {
        for (int i = 0; i < e->ncases; i++)
            n += e->cases[i].n + 1;
    }
    if (e->k == X_TRY)
        n += e->ncases;
    return n;
}

TExpr *case_child(TExpr *e, int i) {
    if (e->k == X_SWITCH) {
        for (int k = 0; k < e->ncases; k++) {
            TCase *branch = &e->cases[k];
            if (i < branch->n)
                return branch->vals[i];
            i -= branch->n;
            if (i-- == 0)
                return branch->body;
        }
        return NULL;
    }
    if (e->k == X_TRY && i < e->ncases)
        return e->catches[i].body;
    return NULL;
}

/* ---- endings ---- */

static TExpr *strip_parens(TExpr *e) {
    while (e && e->k == X_PAREN)
        e = e->a;
    return e;
}

static bool is_true(TExpr *e) {
    e = strip_parens(e);
    return e && e->k == X_BOOL && e->i;
}

/* A call of an inline local function, whose body takes the place of the call. */
static bool calls_inline_local(const TExpr *call) {
    return call->a->k == X_LOCAL && call->a->v->is_inline && call->a->v->inl;
}

/* A call of an inline local function that breaks out of the loop it is called in. */
static bool jumps_from_call(TExpr *e) {
    return e->k == X_CALL && e->a && calls_inline_local(e) && e->a->v->inl->jumps;
}

/* A break of this loop, not of an inner one. */
static bool has_break(TExpr *e) {
    if (!e || e->k == X_WHILE || e->k == X_FUNC)
        return false;
    if (e->k == X_BREAK || (jumps_from_call(e) && has_break(e->a->v->inl->body)))
        return true;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (has_break(iter_children(e, i)))
            return true;
    }
    return false;
}

/* A break or continue of this loop, not of an inner one. */
static bool has_loop_jump(TExpr *e) {
    if (!e || e->k == X_WHILE || e->k == X_FUNC)
        return false;
    if (e->k == X_BREAK || e->k == X_CONTINUE || jumps_from_call(e))
        return true;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (has_loop_jump(iter_children(e, i)))
            return true;
    }
    return false;
}

static bool has_return(TExpr *e) {
    if (!e || e->k == X_FUNC)
        return false;
    if (e->k == X_RETURN)
        return true;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (has_return(iter_children(e, i)))
            return true;
    }
    return false;
}

static bool never_completes(Compiler *c, TExpr *e, int inlined);

static bool loop_never_completes(Compiler *c, TExpr *loop, int inlined) {
    TExpr *cond = loop->a, *body = loop->b;
    if (never_completes(c, cond, inlined))
        return true;
    if (inlined && is_true(cond) && !has_break(body))
        return true;
    if (loop->i && never_completes(c, body, inlined))
        return true;
    /* The body runs at least once, and no break or continue leads around its end. */
    bool enters = !loop->flag || is_true(cond);
    return enters && !has_loop_jump(body) && never_completes(c, body, inlined);
}

/* The body that takes the place of a call, NULL for an ordinary call. Types it when needed. */
static TExpr *load_inlined_body(Compiler *c, TExpr *call) {
    TExpr *callee = call->a;
    Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (f && f->kind == F_METHOD && (f->meth == M_INLINE || callee->flag2 == CALL_INLINE)) {
        type_field_body(c, f);
        return f->expr && f->expr->k == X_FUNC ? f->expr->fn->body : NULL;
    }
    return calls_inline_local(call) ? callee->v->inl->body : NULL;
}

/* True when control surely does not get past e. `inlined` counts the inline bodies around e:
 * a return there only gives the value of the call. The limit ends recursive inline functions. */
static bool never_completes(Compiler *c, TExpr *e, int inlined) {
    if (!e || inlined > 20)
        return false;
    switch (e->k) {
    case X_RETURN:
        return inlined ? never_completes(c, e->a, inlined) : true;
    case X_THROW:
    case X_BREAK:
    case X_CONTINUE:
        return true;
    case X_FUNC:
        return false;
    case X_BLOCK:
        for (int i = 0; i < e->nargs; i++) {
            TExpr *s = e->args[i];
            if (never_completes(c, s, inlined))
                return true;
            /* what follows "if (a) return;" is its other branch once inlined */
            if (inlined && s->k == X_IF && !s->c && has_return(s->b) &&
                !never_completes(c, s->b, inlined))
                return false;
        }
        return false;
    case X_IF:
        if (never_completes(c, e->a, inlined))
            return true;
        return e->c && never_completes(c, e->b, inlined) && never_completes(c, e->c, inlined);
    case X_BINOP:
        if (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR) {
            /* the right side only counts behind a constant that lets it run */
            TExpr *left = strip_parens(e->a);
            if (never_completes(c, e->a, inlined))
                return true;
            return left->k == X_BOOL && (left->i != 0) == (e->op == OP_BOOL_AND) &&
                   never_completes(c, e->b, inlined);
        }
        if (e->op == OP_NULL_COAL)
            return never_completes(c, e->a, inlined);
        break;
    case X_WHILE:
        return loop_never_completes(c, e, inlined);
    case X_SWITCH:
        if (never_completes(c, e->a, inlined))
            return true;
        if (!e->c && !e->flag)
            return false;       /* neither a default nor every value covered */
        for (int i = 0; i < e->ncases; i++) {
            if (!never_completes(c, e->cases[i].body, inlined))
                return false;
        }
        return e->c ? never_completes(c, e->c, inlined) : e->ncases > 0;
    case X_TRY:
        if (!never_completes(c, e->a, inlined))
            return false;
        for (int i = 0; i < e->ncases; i++) {
            if (!never_completes(c, e->catches[i].body, inlined))
                return false;
        }
        return true;
    case X_CALL: {
        TExpr *body = load_inlined_body(c, e);
        if (body && never_completes(c, body, inlined + 1))
            return true;
        break;
    }
    default:
        break;
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (never_completes(c, iter_children(e, i), inlined))
            return true;
    }
    return false;
}

bool dead_end(Compiler *c, TExpr *e) {
    return never_completes(c, e, 0);
}

static _Noreturn void fail_missing_return(Compiler *c, TExpr *e, Type *ret) {
    c->pr_monos.n = 0;
    FAIL(c, "MISSING_RETURN", e->pos, "Missing return: %s", ty_str(c, ret));
}

/* Fails unless every path through e, the body of a function that returns ret, gives a value or
 * never gets to its end. The error names the innermost expression that a path falls out of. */
void missing_return(Compiler *c, TExpr *e, Type *ret) {
    switch (e->k) {
    case X_RETURN:
    case X_THROW:
        return;
    case X_PAREN:
        missing_return(c, e->a, ret);
        return;
    case X_BLOCK:
        for (int i = 0; i < e->nargs; i++) {
            if (i == e->nargs - 1) {
                missing_return(c, e->args[i], ret);
                return;
            }
            if (dead_end(c, e->args[i]))
                return;
        }
        fail_missing_return(c, e, ret);
    case X_IF:
        if (!e->c)
            break;
        missing_return(c, e->b, ret);
        missing_return(c, e->c, ret);
        return;
    case X_SWITCH:
        if (!e->c && !e->flag)
            break;
        for (int i = 0; i < e->ncases; i++)
            missing_return(c, e->cases[i].body, ret);
        if (e->c)
            missing_return(c, e->c, ret);
        return;
    case X_TRY:
        missing_return(c, e->a, ret);
        for (int i = 0; i < e->ncases; i++)
            missing_return(c, e->catches[i].body, ret);
        return;
    case X_WHILE:
        if (e->i) {
            missing_return(c, e->b, ret);
            return;
        }
        /* while (true) in its usual spelling; while ((true)) is not taken for endless */
        if (e->a->k == X_BOOL && !e->flag2 && e->a->i && !has_break(e->b))
            return;
        break;
    default:
        break;
    }
    if (!dead_end(c, e))
        fail_missing_return(c, e, ret);
}

/* ---- definite assignment of locals declared without a value ----
 *
 * The state is one flag per tracked variable: 1 when it has a value on every path to this point.
 * A branch starts from a copy of the state before it, and where paths join a variable stays
 * assigned only if it is on all of them. A path that ends (return, throw, break) sets every flag,
 * so that it takes nothing away at the join.
 * Variables declared inside a branch stay in the list behind those of the copy. Restoring and
 * joining therefore touch only the prefix that existed when the copy was made. */

typedef struct Assign {
    Compiler *c;
    VEC(Var *) vars;
    VEC(char) set;        /* parallel to vars: 1 when assigned on every path so far */
    int outside;          /* variables below this index belong to an enclosing function */
    Var *self;            /* "this" of an abstract constructor, or NULL */
} Assign;

static char *copy_state(Assign *a, int *n) {
    *n = a->vars.n;
    char *copy = arena_alloc(CA(a->c), (size_t)*n + 1);
    if (*n)
        memcpy(copy, a->set.v, (size_t)*n);
    return copy;
}

static void restore_state(Assign *a, const char *state, int n) {
    if (n)
        memcpy(a->set.v, state, (size_t)n);
}

/* Joins two paths: into keeps only what both have assigned. */
static void join_state(char *into, const char *other, int n) {
    for (int i = 0; i < n; i++)
        into[i] = into[i] && other[i];
}

/* The path ends here. Variables of enclosing functions keep their state: this function may run
 * at any time and says nothing about them. */
static void mark_path_ended(Assign *a) {
    for (int i = a->outside; i < a->set.n; i++)
        a->set.v[i] = 1;
}

static int find_var(Assign *a, Var *v) {
    for (int i = a->vars.n - 1; i >= 0; i--) {
        if (a->vars.v[i] == v)
            return i;
    }
    return -1;
}

static void walk(Assign *a, TExpr *e);

static void walk_children(Assign *a, TExpr *e) {
    int n = child_count(e);
    for (int i = 0; i < n; i++)
        walk(a, iter_children(e, i));
}

/* An inline method called on "this" may be the one that gives it its value. */
static void note_this_assigned_by_call(Assign *a, TExpr *call) {
    Field *f = call->a->k == X_FIELD ? call->a->fld : NULL;
    if (!f || f->meth != M_INLINE || !call->nargs)
        return;
    TExpr *receiver = call->args[0];
    if (receiver->k != X_LOCAL || receiver->v != a->self)
        return;
    int i = find_var(a, a->self);
    if (i < 0 || a->set.v[i])
        return;
    type_field_body(a->c, f);
    if (f->flags & FF_MOD_THIS)
        a->set.v[i] = 1;
}

/* An unset variable of this function is an error. One of an enclosing function only gets a
 * warning: it may have a value by the time the closure runs. */
static void check_use(Assign *a, TExpr *e) {
    Compiler *c = a->c;
    int i = find_var(a, e->v);
    if (i < 0 || a->set.v[i])
        return;
    if (i >= a->outside) {
        if (e->v == a->self)
            FAIL(c, "ABSTRACT_TYPE", e->pos, "Missing this = value");
        if (c->is_macro)
            return;         /* null, a macro is not checked for it */
        FAIL(c, "UNINITIALIZED", e->pos, "Local variable %s used without being initialized",
             e->v->name->s);
    }
    if (!c->is_macro)
        warn(c, c->sc, "WVarInit", e->pos,
             e->v == a->self ? "this might be used before assigning a value to it"
                             : "Local variable %s might be used before being initialized",
             e->v->name->s);
}

/* An enum whose only constructor has no arguments: a switch on it never looks at the value. */
static bool has_single_value(Type *t) {
    if (t->k != TY_INST || t->i.d->k != D_ENUM || t->i.d->statics.n != 1)
        return false;
    EnumCtorDecl *ctor = t->i.d->statics.v[0]->east;
    return ctor && !ctor->args.n;
}

static void walk_switch(Assign *a, TExpr *e) {
    Compiler *c = a->c;
    Type *of = e->a && e->a->t ? ty_follow(c, e->a->t) : c->t_dyn;
    if (!has_single_value(of) || !e->a || e->a->k != X_LOCAL)
        walk(a, e->a);

    int n, ignored;
    char *before = copy_state(a, &n);
    char *joined = NULL;        /* all cases so far, NULL before the first */
    for (int i = 0; i < e->ncases; i++) {
        TCase *branch = &e->cases[i];
        restore_state(a, before, n);
        /* vals[1..] declare the bindings, the test in vals[0] is what writes them */
        for (int k = 1; k < branch->n; k++)
            walk(a, branch->vals[k]);
        for (int k = n; k < a->vars.n; k++)
            a->set.v[k] = 1;
        walk(a, branch->vals[0]);
        walk(a, branch->body);
        char *after = copy_state(a, &ignored);
        if (!joined)
            joined = after;
        else
            join_state(joined, after, n);
    }

    restore_state(a, before, n);
    if (e->c) {
        walk(a, e->c);
        if (joined)
            join_state(a->set.v, joined, n);
    } else if (e->flag && joined) {
        restore_state(a, joined, n);        /* the cases cover every value */
    }
}

static void walk(Assign *a, TExpr *e) {
    if (!e)
        return;
    Compiler *c = a->c;
    int n, ignored;
    char *before, *after;
    hx_enter(c->k, e->pos);
    switch (e->k) {
    case X_CALL:
        note_this_assigned_by_call(a, e);
        if (dead_end(c, e)) {
            for (int i = 0; i < e->nargs; i++)
                walk(a, e->args[i]);
            mark_path_ended(a);
            break;
        }
        walk_children(a, e);
        break;
    case X_LOCAL:
        check_use(a, e);
        break;
    case X_VAR:
        if (e->a && e->v->was_static)
            check_static_init(c, e->a);
        if (e->a) {
            walk(a, e->a);
        } else {
            VPUSH(CA(c), &a->vars, e->v);
            VPUSH(CA(c), &a->set, e->v->assumed);
        }
        break;
    case X_BLOCK: {
        Field *local_static = e->flag && e->v ? e->v->stat : NULL;
        if (local_static && local_static->flags & FF_LOCAL_STATIC && local_static->expr)
            check_static_init(c, local_static->expr);
        for (int i = 0; i < e->nargs; i++)
            walk(a, e->args[i]);
        break;
    }
    case X_BINOP:
        if (e->op == OP_ASSIGN && e->a->k == X_LOCAL) {
            int i = find_var(a, e->a->v);
            /* a function value cannot run before the assignment is done */
            if (i >= 0 && e->b->k == X_FUNC)
                a->set.v[i] = 1;
            walk(a, e->b);
            if (i >= 0)
                a->set.v[i] = 1;
            break;
        }
        if (e->op == OP_NULL_COAL) {
            /* the right side may not run */
            walk(a, e->a);
            before = copy_state(a, &n);
            walk(a, e->b);
            restore_state(a, before, n);
            break;
        }
        walk(a, e->a);
        walk(a, e->b);
        break;
    case X_IF:
        walk(a, e->a);
        before = copy_state(a, &n);
        walk(a, e->b);
        after = copy_state(a, &ignored);
        restore_state(a, before, n);
        if (e->c) {
            walk(a, e->c);
            join_state(a->set.v, after, n);
        }
        break;
    case X_WHILE:
        /* one pass is enough: another round can only have assigned more */
        if (!e->flag) {
            walk(a, e->b);
            walk(a, e->a);
            break;
        }
        walk(a, e->a);
        before = copy_state(a, &n);
        walk(a, e->b);
        if (!is_true(e->a) && !e->i)
            restore_state(a, before, n);        /* the body may not run at all */
        break;
    case X_SWITCH:
        walk_switch(a, e);
        break;
    case X_TRY:
        /* the body may stop anywhere, so each catch starts from the state before it */
        before = copy_state(a, &n);
        walk(a, e->a);
        after = copy_state(a, &ignored);
        for (int i = 0; i < e->ncases; i++) {
            restore_state(a, before, n);
            walk(a, e->catches[i].body);
            join_state(after, a->set.v, n);
        }
        restore_state(a, after, n);
        break;
    case X_RETURN:
    case X_THROW:
    case X_BREAK:
    case X_CONTINUE:
        walk(a, e->a);
        mark_path_ended(a);
        break;
    case X_FUNC: {
        int enclosing = a->outside;
        a->outside = a->vars.n;
        walk(a, e->fn->body);
        a->outside = enclosing;
        break;
    }
    default:
        walk_children(a, e);
    }
    hx_leave(c->k);
}

void check_flow(Compiler *c, TExpr *body, Var *abs_this) {
    Assign a = {.c = c, .self = abs_this};
    walk(&a, body);
}

/* A body is checked in its own scope, whose @:haxe.warning settings warn() asks. */
static void check_one_flow(Compiler *c, void *ud) {
    const FlowCheck *q = ud;
    Scope *old = c->sc;
    c->sc = q->sc;
    check_flow(c, q->body, q->self);
    c->sc = old;
}

/* Looks for locals without a value once all bodies are known to be right, so that errors of typing
 * come first. */
void check_flows(Compiler *c) {
    for (int i = 0; i < c->flows.n; i++) {
        FlowCheck q = c->flows.v[i];
        recover(c, check_one_flow, &q);
    }
    c->flows.n = 0;
}

/* ---- inline constructors ----
 *
 * Forced constructors ("inline new T()", extern inline) cannot fall back to an ordinary allocation:
 * the object must never be needed as a whole. The pass keeps the original allocation through
 * aliases, including writes through another name. */

typedef struct Held {
    Var *v;
    TExpr *source;        /* the X_NEW it holds, NULL when it may hold anything else */
    TExpr *call;          /* without v: the call of an inline function that gives source back */
} Held;

typedef struct Write {
    TExpr *source;
    Field *field;         /* NULL when a method was called, which may have written any of them */
} Write;

typedef struct Escape {
    Compiler *c;
    VEC(Held) held;
    VEC(Write) writes;
    bool may_return;      /* the function walked is an inlined one whose result may be the object */
} Escape;

static bool is_forced_new(TExpr *e) {
    return e->k == X_NEW && e->flag;
}

static bool is_extern_new(TExpr *e) {
    return e->k == X_NEW && e->fld && e->fld->flags & FF_EXTERN && e->fld->meth == M_INLINE;
}

static Held *find_held(Escape *x, Var *v) {
    for (int i = 0; i < x->held.n; i++) {
        if (x->held.v[i].v == v)
            return &x->held.v[i];
    }
    return NULL;
}

/* The forced allocation that is the value of e, directly or through a variable, or NULL. */
static TExpr *find_new_source(Escape *x, TExpr *e) {
    for (;;) {
        if (!e)
            return NULL;
        if (e->k == X_PAREN || (e->k == X_CAST && !e->flag))
            e = e->a;
        else if (e->k == X_BLOCK && e->nargs)
            e = e->args[e->nargs - 1];
        else
            break;
    }
    if (e->k == X_LOCAL) {
        Held *held = find_held(x, e->v);
        return held ? held->source : NULL;
    }
    for (int i = 0; e->k == X_CALL && i < x->held.n; i++) {
        if (x->held.v[i].call == e)
            return x->held.v[i].source;
    }
    return is_extern_new(e) || is_forced_new(e) ? e : NULL;
}

/* The first block in e that declares a static local, or NULL. */
static TExpr *find_static_local(TExpr *e) {
    if (!e || (e->k == X_BLOCK && e->flag && e->v && e->v->stat))
        return e;
    if (e->k == X_FUNC)
        return find_static_local(e->fn->body);
    TExpr *found = NULL;
    for (int i = 0, n = child_count(e); i < n && !found; i++)
        found = find_static_local(iter_children(e, i));
    return found;
}

/* Fails when the body of the constructor cannot take the place of its call. */
static void check_ctor_inlinable(Compiler *c, TExpr *e) {
    Field *ctor = e->fld;
    if (!ctor || (ctor->meth != M_INLINE && !is_forced_new(e)))
        return;
    if (e->owner && ctor->owner != e->owner && ctor->meth != M_INLINE)
        FAIL(c, "INLINE", e->owner->pos, "Cannot inline function containing super");
    if (!ctor->expr || ctor->expr->k != X_FUNC)
        return;

    TExpr *body = ctor->expr->fn->body;
    TExpr *local_static = is_extern_new(e) ? find_static_local(body) : NULL;
    if (local_static)
        FAIL(c, "INLINE", local_static->v->pos, "Inline functions cannot have static locals");
    TExpr *early = find_early_return(body, true);
    if (!early)
        return;
    if (early->k == X_SUPER)
        FAIL(c, "INLINE", early->pos, "Cannot inline function containing super");
    if (ctor->meth == M_INLINE)
        FAIL(c, "INLINE", early->pos, "Cannot inline a not final return");
    FAIL(c, "INLINE", e->pos, "Function new cannot be inlined because of a not final return");
}

/* Fails when a plain member variable of the object is read before anything has written it. */
static void check_field_read(Escape *x, TExpr *source, Field *f, Pos pos) {
    if (!f || f->kind != F_VAR || !field_is_physical(f) || f->flags & FF_HAS_INIT)
        return;
    if (f->owner != source->owner || !source->fld || !source->fld->expr)
        return;
    for (int i = 0; i < x->writes.n; i++) {
        Write w = x->writes.v[i];
        if (w.source == source && (!w.field || w.field == f))
            return;
    }
    Compiler *c = x->c;
    warn(c, c->sc, "WConstructorInliningCancelled", pos,
         "Constructor inlining cancelled because of use of uninitialized member field %s",
         f->name->s);
    FAIL(c, "INLINE", source->pos, "Forced inline constructor could not be inlined");
}

/* Follows the reads and writes of this.field in an inlined body, without revisiting nested
   method calls. Those may initialize any field on the receiver. */
static void walk_this_fields(Escape *x, TExpr *source, TExpr *e, Pos pos) {
    if (!e || e->k == X_FUNC)
        return;
    TExpr *a = e->a;
    if (e->k == X_BINOP && e->op == OP_ASSIGN && a->k == X_FIELD && a->a && a->a->k == X_THIS) {
        walk_this_fields(x, source, e->b, pos);
        VPUSH(CA(x->c), &x->writes, ((Write){source, a->fld}));
        return;
    }
    if (e->k == X_FIELD && a && a->k == X_THIS && e->fld) {
        if (e->fld->kind == F_METHOD)
            VPUSH(CA(x->c), &x->writes, ((Write){source, NULL}));
        else
            check_field_read(x, source, e->fld, pos);
        return;
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        walk_this_fields(x, source, iter_children(e, i), pos);
}

static void check_escape(Escape *x, TExpr *e, bool ok);

/* The function whose body takes the place of a call, or NULL. */
TFunc *inlined_function(const TExpr *callee) {
    const Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || f->kind != F_METHOD || (f->meth != M_INLINE && callee->flag2 != CALL_INLINE) ||
        !f->expr || f->expr->k != X_FUNC)
        return NULL;
    return f->expr->fn;
}

/* The value an inlined body returns at its end, or NULL. */
static TExpr *final_value(TExpr *body) {
    while (body && body->k == X_BLOCK && body->nargs)
        body = body->args[body->nargs - 1];
    return body && body->k == X_RETURN ? body->a : NULL;
}

/* The arguments of a call. A forced object may go to a function that is inlined as well: there the
 * parameter is another name for it, so the body is walked with that in mind. */
static void check_arguments(Escape *x, TExpr *e, bool ok) {
    TFunc *fn = inlined_function(e->a);
    int outer = x->held.n;
    VEC(Held) given = {0};
    for (int i = 0; i < e->nargs; i++) {
        /* what Dynamic holds has to be a whole object */
        bool alias = fn && i < fn->nargs && ty_follow(x->c, fn->args[i].v->type)->k != TY_DYN;
        TExpr *source = alias ? find_new_source(x, e->args[i]) : NULL;
        check_escape(x, e->args[i], source != NULL);
        if (source)
            VPUSH(CA(x->c), &given, ((Held){fn->args[i].v, source, NULL}));
    }
    if (!given.n)
        return;
    for (int i = 0; i < given.n; i++)
        VPUSH(CA(x->c), &x->held, given.v[i]);
    bool may_return = x->may_return;
    x->may_return = ok;
    check_escape(x, fn->body, true);
    x->may_return = may_return;
    TExpr *result = find_new_source(x, final_value(fn->body));
    x->held.n = outer; /* the next call has other arguments */
    if (result)
        VPUSH(CA(x->c), &x->held, ((Held){NULL, result, e}));
}

/* Walks e in evaluation order. `ok`: the place that takes the value of e may hold a forced object,
 * for instance a variable, the object of a field access or a block whose value is not used. */
static void check_escape(Escape *x, TExpr *e, bool ok) {
    if (!e)
        return;
    Compiler *c = x->c;
    hx_enter(c->k, e->pos);
    switch (e->k) {
    case X_NEW:
        if (is_extern_new(e) && !ok)
            FAIL(c, "INLINE", e->pos, "Extern constructor could not be inlined");
        if (ok)
            check_ctor_inlinable(c, e);
        for (int i = 0; i < e->nargs; i++)
            check_escape(x, e->args[i], false);
        if (ok && (is_extern_new(e) || is_forced_new(e)) && e->fld && e->fld->expr &&
            e->fld->expr->k == X_FUNC)
            walk_this_fields(x, e, e->fld->expr->fn->body, e->pos);
        break;
    case X_LOCAL: {
        Held *held = find_held(x, e->v);
        if (held && held->source && !ok)
            FAIL(c, "INLINE", held->source->pos, "Forced inline constructor could not be inlined");
        break;
    }
    case X_PAREN:
        check_escape(x, e->a, ok);
        break;
    case X_CAST:
        check_escape(x, e->a, ok && !e->flag);
        break;
    case X_BLOCK:
        for (int i = 0; i < e->nargs; i++)
            check_escape(x, e->args[i], i < e->nargs - 1 || ok);
        break;
    case X_VAR: {
        check_escape(x, e->a, true);
        TExpr *source = find_new_source(x, e->a);
        if (!e->a || source)
            VPUSH(CA(c), &x->held, ((Held){e->v, source, NULL}));
        break;
    }
    case X_BINOP: {
        if (e->op == OP_ASSIGN && e->a->k == X_LOCAL) {
            Held *held = find_held(x, e->a->v);
            if (held && held->source)
                FAIL(c, "INLINE", held->source->pos,
                     "Forced inline constructor could not be inlined");
            check_escape(x, e->b, held != NULL);
            held = find_held(x, e->a->v);       /* the walk may have moved the list */
            if (held)
                held->source = find_new_source(x, e->b);
            break;
        }
        TExpr *source = NULL;
        if (e->op == OP_ASSIGN && e->a->k == X_FIELD)
            source = find_new_source(x, e->a->a);
        if (source) {
            check_escape(x, e->a->a, true);
            check_escape(x, e->b, false);
            VPUSH(CA(c), &x->writes, ((Write){source, e->a->fld}));
            break;
        }
        check_escape(x, e->a, false);
        check_escape(x, e->b, false);
        break;
    }
    case X_FIELD: {
        Field *f = e->fld;
        check_escape(x, e->a,
                     !f || f->kind == F_VAR || f->meth == M_INLINE || e->flag2 == CALL_INLINE);
        TExpr *source = find_new_source(x, e->a);
        if (source)
            check_field_read(x, source, f, e->a->pos);
        break;
    }
    case X_CALL: {
        check_escape(x, e->a, false);
        check_arguments(x, e, ok);
        TExpr *source = e->a->k == X_FIELD ? find_new_source(x, e->a->a) : NULL;
        if (source) {
            Field *f = e->a->fld;
            if (f && f->kind == F_METHOD && f->expr && f->expr->k == X_FUNC)
                walk_this_fields(x, source, f->expr->fn->body, e->a->a->pos);
        }
        break;
    }
    case X_RETURN:
        check_escape(x, e->a, x->may_return);
        break;
    case X_ARRAY:
        check_escape(x, e->a, true);
        check_escape(x, e->b, false);
        break;
    case X_OBJECT:
    case X_ARRAYDECL:
        for (int i = 0; i < e->nargs; i++)
            check_escape(x, e->args[i], true);
        break;
    case X_FUNC: {
        bool may_return = x->may_return;
        x->may_return = false;
        check_escape(x, e->fn->body, true);
        x->may_return = may_return;
        break;
    }
    case X_IF: {
        TExpr *cond = strip_parens(e->a);
        if (cond->k == X_BOOL) {
            check_escape(x, cond->i ? e->b : e->c, ok);     /* the other branch is not compiled */
        } else {
            check_escape(x, e->a, false);
            check_escape(x, e->b, false);
            check_escape(x, e->c, false);
        }
        break;
    }
    case X_WHILE: {
        TExpr *cond = strip_parens(e->a);
        check_escape(x, e->a, false);
        if (!e->flag || cond->k != X_BOOL || cond->i)
            check_escape(x, e->b, false);
        break;
    }
    default: {
        int n = child_count(e);
        for (int i = 0; i < n; i++)
            check_escape(x, iter_children(e, i), false);
    }
    }
    hx_leave(c->k);
}

/* ---- Void where an inlined function needs a value ---- */

/* What a type parameter became, read off the declared type and the type of one use. */
static Type *find_bound_type(Compiler *c, Type *decl, Type *use, Decl *param) {
    decl = ty_resolve(decl);
    use = ty_resolve(use);
    if (decl->k == TY_INST && decl->i.d == param)
        return use;
    if (decl->k == TY_FUN) {
        use = ty_follow(c, use);
        if (use->k != TY_FUN || use->fn.n != decl->fn.n)
            return NULL;
        for (int i = 0; i < decl->fn.n; i++) {
            Type *t = find_bound_type(c, decl->fn.a[i].t, use->fn.a[i].t, param);
            if (t)
                return t;
        }
        return find_bound_type(c, decl->fn.ret, use->fn.ret, param);
    }
    if (decl->k != TY_INST || use->k != TY_INST || decl->i.d != use->i.d)
        return NULL;
    for (int i = 0; i < decl->i.d->params.n; i++) {
        Type *t = find_bound_type(c, decl->i.p[i], use->i.p[i], param);
        if (t)
            return t;
    }
    return NULL;
}

/* Whether the i-th child of e gives a value that is used, when `value` says so of e itself. */
static bool child_is_used(TExpr *e, int i, bool value) {
    bool is_head = iter_children(e, i) == e->a;       /* the callee, or the condition of an if */
    switch (e->k) {
    case X_VAR:
    case X_BINOP:
    case X_ARRAYDECL:
    case X_OBJECT:
    case X_NEW:
        return true;
    case X_CALL:
        return !is_head;
    case X_PAREN:
    case X_CAST:
        return value;
    case X_BLOCK:
        return value && i == child_count(e) - 1;
    case X_IF:
        return value && !is_head;
    default:
        return false;
    }
}

/* A parameter that e calls and whose result, of type param, is used as a value, or NULL. */
static Var *find_called_param(Compiler *c, TExpr *e, Decl *param, bool value) {
    if (!e || e->k == X_FUNC)
        return NULL;
    if (value && e->k == X_CALL && e->a && e->a->k == X_LOCAL && e->a->v->is_arg) {
        Type *t = ty_resolve(e->t);
        if (t->k == TY_INST && t->i.d == param)
            return e->a->v;
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        Var *v = find_called_param(c, iter_children(e, i), param, child_is_used(e, i, value));
        if (v)
            return v;
    }
    return NULL;
}

/* "return f();" with a Void f is kept as a block of the call and an empty return at its place. */
static bool is_void_return_block(const TExpr *e) {
    return e->k == X_BLOCK && e->nargs == 2 && e->args[1]->k == X_RETURN && !e->args[1]->a &&
           e->args[1]->pos.lo == e->pos.lo;
}

/* A function literal is inlined into its call, where its body then is the value. Returns false when
 * the body does no harm there, else puts the place of the offending expression in *at (unchanged
 * for an empty body that was returned). Fails right away for what never is a value. */
static bool find_void_in_body(Compiler *c, TExpr *body, Pos *at) {
    bool returned = false;
    for (;;) {
        bool returns = body && ((body->k == X_RETURN && body->a) || is_void_return_block(body));
        bool wraps_one = body && body->k == X_BLOCK && body->nargs == 1;
        if (!returns && !wraps_one)
            break;
        returned |= returns;
        body = body->k == X_BLOCK ? body->args[0] : body->a;
    }
    if (!body || (body->k == X_BLOCK && !body->nargs))
        return returned;
    if (body->k == X_THROW)
        return false;
    if (body->k == X_VAR || body->k == X_WHILE)
        FAIL(c, "INVALID_VALUE", body->pos, "Cannot use this expression as value");
    *at = body->pos;
    return true;
}

/* A call of an inline method whose type parameter became Void, while its body uses the result of a
 * parameter with that type: the argument given for the parameter is at fault. */
static void check_void_params(Compiler *c, TExpr *call) {
    Field *f = call->a->fld;
    TExpr *fn = f->expr;
    if (!fn || fn->k != X_FUNC)
        return;
    for (int i = 0; i < f->params.n; i++) {
        Decl *param = f->params.v[i].d;
        Type *t = find_bound_type(c, f->type, call->a->t, param);
        if (!t || !is_void(c, t))
            continue;
        Var *v = find_called_param(c, fn->fn->body, param, false);
        if (!v)
            continue;

        TExpr *arg = NULL;
        for (int k = 0; k < fn->fn->nargs && k < call->nargs; k++) {
            if (fn->fn->args[k].v == v)
                arg = call->args[k];
        }
        arg = strip_parens(arg);
        Pos p = call->pos;
        if (arg && arg->k == X_FUNC && !find_void_in_body(c, arg->fn->body, &p))
            continue;
        FAIL(c, "INVALID_VALUE", p, "Cannot use Void as value");
    }
}

static bool makes_enum(TExpr *e) {
    e = strip_parens(e);
    return e && e->k == X_CALL && e->a && e->a->k == X_FIELD && e->a->flag == FA_ENUM;
}

static TExpr *last_expression(TExpr *e) {
    while (e && e->k == X_BLOCK && e->nargs)
        e = e->args[e->nargs - 1];
    return e;
}

static TExpr *find_returned_value(TExpr *e) {
    e = last_expression(e);
    return e && e->k == X_RETURN ? e->a : NULL;
}

/* At an inline call, branches ending in separate returns become one
 * expression. A conversion to Any at the function boundary no longer
 * hides incompatible branch values: min_type() fails for them.
 * A single return keeps its own type. */
static void check_inlined_branches(Compiler *c, TExpr *body, Pos p) {
    TExpr *e = last_expression(body);
    if (!e || (e->k != X_IF && e->k != X_SWITCH))
        return;
    int n = e->k == X_IF ? 2 : e->ncases + 1;
    int used = 0;
    TExpr **values = arena_alloc(CA(c), (size_t)n * sizeof *values);
    for (int i = 0; i < n; i++) {
        TExpr *branch;
        if (e->k == X_IF)
            branch = i ? e->c : e->b;
        else
            branch = i == e->ncases ? e->c : e->cases[i].body;
        TExpr *value = find_returned_value(branch);
        if (!value) {
            check_inlined_branches(c, branch, p);
            continue;
        }
        values[used] = ANEW(CA(c), TExpr);
        *values[used] = *value;
        values[used++]->pos = p;
    }
    if (used > 1)
        min_type(c, values, used, p, false);
}

/* A constructor parameter inferred from the enclosing method can still
 * refer to that method's owner. Inlining must preserve the constructor
 * signature when those parameters are replaced by concrete types. */
static void check_nested_constructors(Compiler *c, TExpr *e, Type *host, Pos p) {
    if (!e)
        return;
    if (e->k == X_NEW && e->fld && e->fld->meth == M_INLINE) {
        Type *declared = field_type(c, e->fld);
        Type *mapped = ty_apply(c, &host->i.d->params, host->i.p, declared);
        if (declared != mapped)
            unify_or_fail(c, declared, mapped, p);
    }
    for (int i = 0, n = child_count(e); i < n; i++)
        check_nested_constructors(c, iter_children(e, i), host, p);
}

/* The body of a method of the program that takes the place of the call, or NULL. The methods of
 * the library are known to be fine. */
static TExpr *find_program_inline(const TExpr *callee) {
    const Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    if (!f || f->kind != F_METHOD || (f->meth != M_INLINE && callee->flag2 != CALL_INLINE))
        return NULL;
    if (!f->owner || f->owner->flags & DF_STD || !f->expr || f->expr->k != X_FUNC)
        return NULL;
    return f->expr->fn->body;
}

/* What replaces the call has to come to its value at the end. */
static void check_inlined_body(Compiler *c, TExpr *call) {
    TExpr *callee = call->a;
    Field *f = callee->k == X_FIELD ? callee->fld : NULL;
    TExpr *body = find_program_inline(callee);
    if (!body && calls_inline_local(call))
        body = callee->v->inl->body;
    if (!body)
        return;

    if (ty_is(c, ty_strip_null(c, call->t), c->d_any))
        check_inlined_branches(c, body, call->pos);
    if (f && (f->flags & FF_INLINE_NEW) && f->owner->params.n) {
        TExpr *receiver = callee->a;
        if (f->flags & FF_IMPL)
            receiver = call->nargs ? call->args[0] : NULL;
        Type *host = receiver ? ty_follow(c, receiver->t) : NULL;
        if (host && host->k == TY_INST && host->i.d == f->owner)
            check_nested_constructors(c, body, host, call->pos);
    }
    TExpr *local_static = find_static_local(body);
    if (local_static)
        FAIL(c, "INLINE", local_static->v->pos, "Inline functions cannot have static locals");
    TExpr *early = find_early_return(body, true);
    if (early)
        FAIL(c, "INLINE", early->pos,
             early->k == X_SUPER ? "Cannot inline function containing super"
                                 : "Cannot inline a not final return");
}

/* An untyped cast hides the operand's type. Check it after inference,
 * in value positions only. Inline locals are checked at their use site. */
typedef enum ValueUse {
    DISCARDED,
    NEEDED,
    RETURNED              /* the result of a function: needed only if the call's value is */
} ValueUse;

/* Fails for a used Void, except in an inline local function: it only gets a mark, as the call
 * decides whether the value is needed. */
static void report_void_operand(Compiler *c, Pos p, ValueUse use, TFunc *local) {
    if (use == DISCARDED || c->k->caught)
        return;
    if (!local)
        FAIL(c, "INVALID_VALUE", p, "Cannot use Void as value");
    if (use == RETURNED)
        local->void_in_result = true;
    else
        local->void_in_body = true;
}

/* How the i-th child of e is used, given how e is. Children 0..2 are a, b and c. */
static ValueUse child_use(TExpr *e, int i, ValueUse use) {
    switch (e->k) {
    case X_BLOCK:
        return i == 2 + e->nargs ? use : DISCARDED;     /* only the last statement gives a value */
    case X_IF:
    case X_SWITCH:
        return i == 0 ? NEEDED : use;
    case X_TRY:
    case X_PAREN:
    case X_CAST:
    case X_FIELD:
    case X_UNOP:
        return use;
    case X_WHILE:
        return i == 0 ? NEEDED : DISCARDED;
    case X_RETURN:
        return RETURNED;
    default:
        return NEEDED;
    }
}

static bool ends_control(const TExpr *e) {
    return e->k == X_THROW || e->k == X_BREAK || e->k == X_RETURN || e->k == X_CONTINUE;
}

static void check_enum_comparison(Compiler *c, TExpr *e) {
    if (e->k != X_BINOP || (e->op != OP_EQ && e->op != OP_NEQ))
        return;
    if (!makes_enum(e->a) && !makes_enum(e->b))
        return;
    TExpr *other = strip_parens(makes_enum(e->b) ? e->a : e->b);
    if (other->k != X_NULL)
        FAIL(c, "OPERATOR_TYPE", e->pos,
             "You cannot directly compare enums with arguments. Use either `switch`, `match` or "
             "`Type.enumEq`");
}

/* The operands of e that need a value. Repeats the check of the typer for types that were still
 * open then and turned out to be Void. */
static void check_operands(Compiler *c, TExpr *e) {
    if (e->k == X_CALL || e->k == X_NEW || e->k == X_ARRAYDECL || e->k == X_OBJECT) {
        for (int i = 0; i < e->nargs; i++) {
            if (e->args[i])
                check_value(c, e->args[i]);
        }
    }
    if ((e->k == X_VAR || e->k == X_THROW || e->k == X_ISTYPE) && e->a)
        check_value(c, e->a);
}

/* Checks e and all below it. `local` is the inline local function around e, or NULL. */
static void check_values(Compiler *c, TExpr *e, ValueUse use, TFunc *local) {
    if (!e)
        return;
    hx_enter(c->k, e->pos);
    check_enum_comparison(c, e);
    if (e->k == X_CALL && e->a) {
        check_inlined_body(c, e);
        Field *f = e->a->k == X_FIELD ? e->a->fld : NULL;
        if (f && f->kind == F_METHOD && f->meth == M_INLINE)
            check_void_params(c, e);
    }
    check_operands(c, e);
    if (e->k == X_CAST && use != DISCARDED && e->a && is_void(c, e->a->t) && !ends_control(e->a))
        report_void_operand(c, e->a->pos, use, local);
    if (e->k == X_CALL && e->a && e->a->k == X_LOCAL && e->a->v->is_inline) {
        /* the declaration was walked before its calls and has left its marks */
        TFunc *fn = e->a->v->inl;
        if (fn && (fn->void_in_body || fn->void_in_result))
            report_void_operand(c, e->pos, fn->void_in_body ? NEEDED : use, local);
    }
    if (e->k == X_BINOP) {
        check_value(c, e->a);
        check_value(c, e->b);
    }

    if (e->k == X_VAR && e->v && e->v->is_inline && e->v->inl && e->a && e->a->k == X_FUNC) {
        check_values(c, e->a->fn->body, DISCARDED, e->v->inl);
    } else if (e->k == X_FUNC) {
        check_values(c, e->fn->body, DISCARDED, NULL);
    } else {
        for (int i = 0, n = child_count(e); i < n; i++)
            check_values(c, iter_children(e, i), child_use(e, i, use), local);
    }
    hx_leave(c->k);
}

static void check_field_values(Compiler *c, Field *f) {
    /* an extern inline function has no body of its own, only its calls do */
    bool only_inlined = f->flags & FF_EXTERN && f->meth == M_INLINE;
    /* Constructor bodies, including parent constructors, are now available. */
    if ((f->flags & FF_INLINE_NEW) && !c->is_macro && !only_inlined) {
        Scope *old = c->sc;
        c->sc = f->scope;
        Escape x = {.c = c};
        check_escape(&x, f->expr, false);
        c->sc = old;
    }
    if (!(f->flags & FF_EXTERN) && !TEMPLATE_F(f))
        check_values(c, f->expr, f->kind == F_VAR ? NEEDED : DISCARDED, NULL);
}

/* Runs both inline passes over every class and abstract of the program. */
void check_inlined_voids(Compiler *c) {
    for (int i = 0; i < c->decls.n; i++) {
        Decl *d = c->decls.v[i];
        if ((d->k != D_CLASS && d->k != D_ABSTRACT) || d->phase < PH_TYPED || d->flags & DF_STD)
            continue;
        if (d->init)
            check_field_values(c, d->init);
        if (d->ctor)
            check_field_values(c, d->ctor);
        for (int k = 0; k < d->fields.n; k++)
            check_field_values(c, d->fields.v[k]);
        for (int k = 0; k < d->statics.n; k++)
            check_field_values(c, d->statics.v[k]);
    }
}
