/* Code generator: turns the typed tree into register bytecode and the declarations into the
 * classes, constructors and prototypes the VM works with.
 *
 * Every function has a window of registers: the receiver, the parameters, then locals and
 * temporaries in the order in which they come up. Fs.top is the first free register; freeing means
 * setting it back. There are three ways to compile an expression:
 *
 *   expr_reg(f, e)
 *       The value is in the register that comes back. For a plain local that is the register of
 *       the variable itself: read it before anything else can assign the variable and never write
 *       to it. expr_reg_stable() makes a copy when a later operand may change the variable.
 *   emit_expr_into(f, e, dst)
 *       The value goes to dst. dst may hold an operand of the same expression, so it is written
 *       last.
 *   emit_stmt(f, e)
 *       Only the effects count. Reading a variable produces no code at all.
 *
 * What is put back afterwards:
 *
 *   Fs.top   emit_expr_into() and emit_jump_if() leave it as it was. expr_reg() keeps the one
 *            register it returns, if it needed one. emit_stmt() keeps the register of a variable
 *            that the statement declares, a block frees those of its own variables at its end.
 *   Fs.at    The position given to the next instruction. All of them set it to the expression and
 *            put the old one back. Operands put it back too, but the helpers for calls and
 *            operators set it to the whole operation in front of an instruction that can fail.
 *   Jumps    A forward jump is emitted with an open target and noted in a list. The one who made
 *            the list fills it in with patch_jumps_here() or patch_jumps_to(), exactly once.
 *
 * Fused instructions are chosen from the tree, never by looking back at instructions already
 * emitted. So any instruction may become a jump target, except the I_JT or I_JF of a fused
 * comparison, which emit_jump_if() always emits together with it.
 *
 * FAIL leaves all of this by longjmp; the unfinished function is dropped with the compiler's
 * arena.
 *
 * Names ending in _for return the entry of a table or the runtime twin of a declaration and create
 * it when it is missing: proto_index_for(), class_for(), constant_index_for() and so on.
 *
 * Sections: instructions and registers, constants and symbols, types at the border to the host,
 * prototypes and statics, reachable library code, classes, finished functions, variables, looking
 * at expressions, places, conditions, calls, new objects, switch, try and throw, values,
 * statements, functions, initialization order, metadata, the whole program, the compile time
 * machine. */
#include "code.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

/* Indices of jumps whose target is still open. */
typedef VEC(int) Jumps;

typedef struct UpVar {
    Var *v;
    bool is_this;
} UpVar;

typedef struct Loop {
    struct Loop *up;
    Jumps brk, cont;
} Loop;

/* The body of a function standing in place of a call. A return puts the value in dst and goes on
 * behind the body. */
typedef struct Expansion {
    struct Expansion *up;
    int dst;
    Jumps end;
} Expansion;

/* An inline method of a multi type abstract, compiled for receivers that stand for one class. */
typedef struct Special {
    Field *f;
    Type *as;      /* the class the receiver stands for */
    int id;        /* its function */
} Special;

/* A function being compiled. */
typedef struct Fs {
    struct Fs *up;               /* the function around it */
    const Special *special;      /* also set for the functions inside */
    struct Gen *g;
    TFunc *fn;

    /* what becomes the prototype, see finish_proto() */
    VEC(Insn) code;
    VEC(int32_t) pos;            /* one source offset for each instruction */
    VEC(Pos) spans;              /* whole ranges, only for macros and classic messages */
    VEC(InlineSite) inline_sites;
    VEC(Handler) handlers;
    VEC(Site) sites;
    VEC(CapDesc) caps;
    VEC(UpVar) upvars;           /* what each of caps stands for */

    int top;                     /* first free register */
    int max;                     /* most registers in use at once */
    int locals;                  /* functions inside that got a number */
    bool has_this;
    bool discard;                /* the next emit_expr_into() may leave dst unwritten */
    Loop *loop;
    Expansion *expansion;
    SrcFile *file;
    Pos at;                      /* where the next instruction comes from */
} Fs;

/* A program being generated. Lists without a remark live as long as the compiler. */
typedef struct Gen {
    Compiler *c;
    VM *vm;
    Program *p;
    Arena *ca;                   /* permanent arena: everything the program keeps */
    VEC(Field *) funcs;          /* bodies left to emit */
    VEC(Special *) specials;
    int nspecial;                /* how many of them are emitted */
    VEC(Field *) globals;
    int *const_hash;             /* open addressing: 1 + the index of a constant, 0 when free */
    int const_hash_cap;

    /* only the compile time machine, whose program grows with every macro */
    int verified;                /* prototypes already checked */
    VEC(Field *) library_inits;  /* statics of the library still to be initialized */
    VEC(Field *) program_inits;  /* those of the program with its __init__ functions, in order */
    int seen_decls;              /* Compiler.decls.n when declarations were last taken over */
    int seen_wanted;             /* Compiler.wanted at that time */
} Gen;

static int expr_reg(Fs *f, TExpr *e);
static void emit_expr_into(Fs *f, TExpr *e, int dst);
static void emit_stmt(Fs *f, TExpr *e);
static void emit_jump_if(Fs *f, TExpr *e, bool when, Jumps *out);
static Proto *compile_function(Gen *g, Fs *up, TFunc *fn, Fs *f, bool has_this, Field *field);

#define CC(f) ((f)->g->c)

/* ---- instructions and registers ---- */

/* Adds an instruction that comes from f->at and returns its index. */
static int emit(Fs *f, int op, int a, int b, int c) {
    Insn in;
    memset(&in, 0, sizeof in);
    in.op = (uint16_t)op;
    in.a = (uint16_t)a;
    in.u.r.b = (uint16_t)b;
    in.u.r.c = (uint16_t)c;
    VPUSH(CA(CC(f)), &f->code, in);
    VPUSH(CA(CC(f)), &f->pos, f->at.lo);
    if (CC(f)->is_macro || CC(f)->k->classic)
        VPUSH(CA(CC(f)), &f->spans, f->at);
    return f->code.n - 1;
}

/* The form with one wide operand d in place of b and c. */
static int emit_d(Fs *f, int op, int a, int32_t d) {
    int pc = emit(f, op, a, 0, 0);
    f->code.v[pc].u.d = d;
    return pc;
}

/* Where an argument starts in its file, in characters, or -1 when it was not written there. */
static int32_t argument_offset(const Fs *f, const TExpr *arg) {
    Pos p = arg ? arg->pos : (Pos){0};
    if (!p.f || p.f != f->file || !p.f->text)
        return -1;
    if (p.lo < 0 || (size_t)p.lo > p.f->len)
        return -1;
    return src_chars(p.f, p.lo);
}

/* A call; inlined is its tree when the function stands for its body, else NULL. The same function
 * can be called directly, forced inline, or used as a closure, so only the call site knows if the
 * frame belongs to its caller. */
static void emit_call_insn(Fs *f, int op, int a, int b, int c, TExpr *inlined) {
    if (op == I_CALLF) {
        const Proto *callee = f->g->p->protos.v[c];
        if (callee->map_op && b == callee->nargs)
            op = callee->map_op;
    }
    int pc = emit(f, op, a, b, c);
    if (!inlined)
        return;
    InlineSite site = {.pc = pc, .nargs = inlined->nargs};
    if (site.nargs) {
        site.args = arena_alloc(f->g->ca, (size_t)site.nargs * sizeof *site.args);
        for (int i = 0; i < site.nargs; i++)
            site.args[i] = argument_offset(f, inlined->args[i]);
    }
    VPUSH(CA(CC(f)), &f->inline_sites, site);
}

/* A jump whose target is filled in later through the list. */
static void emit_jump(Fs *f, int op, int a, Jumps *list) {
    int pc = emit_d(f, op, a, 0);
    VPUSH(CA(CC(f)), list, pc);
}

static void patch_jumps_to(Fs *f, Jumps *list, int target) {
    for (int i = 0; i < list->n; i++)
        f->code.v[list->v[i]].u.d = target;
}

/* The next instruction becomes the target. */
static void patch_jumps_here(Fs *f, Jumps *list) {
    patch_jumps_to(f, list, f->code.n);
}

static int alloc_reg(Fs *f) {
    int r = f->top++;
    if (f->top > f->max)
        f->max = f->top;
    if (f->top > 60000)
        FAIL(CC(f), "LIMIT", f->at, "Function needs too many registers");
    return r;
}

/* An instruction writes below top without the register having been allocated. */
static void reserve_regs(Fs *f, int top) {
    if (top > f->max)
        f->max = top;
}

/* ---- constants and symbols ---- */

/* Indices of tables have 16 bits in an instruction. */
static int require_u16(Gen *g, int n, Pos p) {
    if (n > 65535)
        FAIL(g->c, "LIMIT", p, "Program is too large");
    return n;
}

static uint32_t hash_constant(Value v) {
    if (v.t == V_FLOAT)
        return 7u;
    if (v.t == V_OBJ)
        return (uint32_t)((uintptr_t)v.u.o >> 4);
    return (uint32_t)v.u.i;
}

/* Floats are the same when their bits are: 0.0 and -0.0 stay apart. */
static bool is_same_constant(Value a, Value b) {
    if (a.t != b.t)
        return false;
    if (a.t == V_FLOAT)
        return !memcmp(&a.u.f, &b.u.f, sizeof a.u.f);
    return a.t == V_OBJ ? a.u.o == b.u.o : a.u.i == b.u.i;
}

static void grow_const_hash(Gen *g) {
    const Program *p = g->p;
    int cap = g->const_hash_cap ? g->const_hash_cap * 2 : 256;
    uint32_t mask = (uint32_t)(cap - 1);
    int *table = arena_alloc(CA(g->c), sizeof *table * (size_t)cap);
    for (int i = 0; i < p->consts.n; i++) {
        uint32_t slot = hash_constant(p->consts.v[i]) & mask;
        while (table[slot])
            slot = (slot + 1) & mask;
        table[slot] = i + 1;
    }
    g->const_hash = table;
    g->const_hash_cap = cap;
}

static int constant_index_for(Gen *g, Value v) {
    Program *p = g->p;
    if (p->consts.n * 2 >= g->const_hash_cap)
        grow_const_hash(g);
    uint32_t mask = (uint32_t)(g->const_hash_cap - 1);
    uint32_t slot = hash_constant(v) & mask;
    for (; g->const_hash[slot]; slot = (slot + 1) & mask) {
        int index = g->const_hash[slot] - 1;
        if (is_same_constant(p->consts.v[index], v))
            return index;
    }
    VPUSH(g->ca, &p->consts, v);
    g->const_hash[slot] = p->consts.n;
    return p->consts.n - 1;
}

/* The first @:native with one string argument wins. Ignore malformed entries. */
static Atom *find_native_name(Meta *meta) {
    for (; meta; meta = meta->next) {
        if (strcmp(meta->name->s, ":native") != 0)
            continue;
        if (meta->params.n != 1)
            continue;

        Expr *argument = meta->params.v[0];
        if (argument->k == E_STRING)
            return argument->name;
    }
    return NULL;
}

/* @:native renames the entry, and overrides follow the inherited name. The search goes up from the
 * owner and ends at an extern class of the program, whose names belong to the host. */
static Atom *native_or_own_name(const Field *f) {
    bool is_static = (f->flags & FF_STATIC) != 0;
    for (Decl *d = f->owner; d; d = d->super && !is_static ? d->super->i.d : NULL) {
        if (d->flags & DF_EXTERN && !(d->flags & DF_STD))
            break;
        const Field *same = d == f->owner ? f : NULL;
        for (int i = 0; !same && i < d->fields.n; i++) {
            if (d->fields.v[i]->name == f->name)
                same = d->fields.v[i];
        }
        Atom *native = same ? find_native_name(same->meta) : NULL;
        if (native)
            return native;
    }
    return f->name;
}

/* The name of a field in the tables of its class at run time. */
static Atom *runtime_name(Gen *g, Field *f) {
    if (!(f->flags & FF_OVERLOAD) || f->kind != F_METHOD)
        return native_or_own_name(f);

    /* overloads keep separate table entries named after their argument types */
    Compiler *c = g->c;
    Type *t = ty_follow(c, field_type(c, f));
    char *name = hx_sprintf(c->k, "%s(", f->name->s);
    c->pr_monos.n = 0;
    for (int i = 0; i < t->fn.n; i++) {
        Type *arg = ty_follow(c, t->fn.a[i].t);
        if (arg->k == TY_INST && arg->i.d->k == D_PARAM)
            name = hx_sprintf(c->k, "%s%d,", name, i);
        else
            name = hx_sprintf(c->k, "%s%s,", name, ty_str(c, arg));
    }
    return atom(c->at, name);
}

/* A new access by name, with its own inline cache. */
static int add_site(Fs *f, Atom *name) {
    Site site;
    memset(&site, 0, sizeof site);
    site.name = name;
    site.idx = -1;
    VPUSH(CA(CC(f)), &f->sites, site);
    return require_u16(f->g, f->sites.n - 1, f->at);
}

/* What an access answers when there is no object, NUL_*. compound: the field of x.f += y and the
 * like is read first. */
static int null_access_rule(Gen *g, TExpr *e, bool compound) {
    const Field *field = e->fld;
    if (!field)
        return NUL_READS_NULL;
    if (!field->owner)      /* of a structure */
        return compound ? NUL_READS_NULL : NUL_FIELD;
    if (field->kind == F_METHOD && field->meth != M_DYNAMIC)
        return NUL_READS_NULL;
    if (compound || field->owner == g->c->d_array)
        return NUL_ACCESS;
    const char *owner = field->owner->path->s;
    if (!strcmp(owner, "haxe.io.Bytes") || !strcmp(owner, "eval.Vector"))
        return NUL_ACCESS;
    return NUL_FIELD;
}

/* The only kind of value that has a member, by the name errors give it, or NULL when several do. */
static const char *sole_owner_name(Gen *g, Field *field, bool call) {
    if (!field || !field->owner || field->owner->k != D_CLASS)
        return NULL;
    const Decl *owner = field->owner;
    if (owner == g->c->d_string)
        return call ? "string" : "instance";
    if (owner == g->c->d_array)
        return call ? "array" : "Array";
    if (!strcmp(owner->path->s, "haxe.io.Bytes"))
        return call ? "bytes" : "Bytes";
    return owner->flags & (DF_STD | DF_EXTERN) ? NULL : "instance";
}

/* Declared by a class of the program itself. */
static bool is_program_member(Field *field) {
    return field && field->owner && field->owner->k == D_CLASS &&
           !(field->owner->flags & (DF_STD | DF_EXTERN));
}

/* A site for the field access e, with what happens to values that do not have the field. */
static int add_access_site(Fs *f, TExpr *e, Atom *name, bool compound) {
    int index = add_site(f, name);
    f->sites.v[index].nul = null_access_rule(f->g, e, compound);
    f->sites.v[index].want = sole_owner_name(f->g, e->fld, false);
    return index;
}

/* Has code at a fixed place; a dynamic function is stored like a variable. */
static bool is_method_field(Field *f) {
    return f->kind == F_METHOD && f->meth != M_DYNAMIC;
}

/* Templates need specialization and extern inline bodies need a call site.
 * Neither supplies a standalone static method for reflection or startup. */
static bool has_static_method(Field *f) {
    return !TEMPLATE_F(f) && !(f->meth == M_INLINE && (f->flags & FF_EXTERN));
}

/* An extern inline function of the program: only the calls have its code. */
static bool is_only_inlined(const Field *f) {
    return f->meth == M_INLINE && f->flags & FF_EXTERN &&
           !(f->owner && f->owner->flags & DF_STD);
}

static bool is_in_abstract(Field *f) {
    return f->owner && f->owner->k == D_ABSTRACT;
}

static Class *class_for(Gen *g, Decl *d);
static int proto_index_for(Gen *g, Field *f);

static Proto *proto_for(Gen *g, Field *f) {
    int id = proto_index_for(g, f);      /* may move the table */
    return g->p->protos.v[id];
}

/* ---- types at the border to the host ---- */

static int core_kind_of(const Compiler *c, const Decl *d) {
    if (d == c->d_int)
        return CORE_INT;
    if (d == c->d_float)
        return CORE_FLOAT;
    if (d == c->d_bool)
        return CORE_BOOL;
    if (d == c->d_dynamic)
        return CORE_DYNAMIC;
    if (d == c->d_void)
        return CORE_VOID;
    if (d == c->d_class)
        return CORE_CLASS;
    if (d == c->d_enum)
        return CORE_ENUM;
    if (d == c->d_string)
        return CORE_STRING;
    if (d == c->d_array)
        return CORE_ARRAY;
    return CORE_OTHER;
}

static bool is_native_type(const Decl *d);

/* What values of the type look like, as far as the host can be told: CORE_*, TAG_* or 0. */
static Tag make_tag(Gen *g, Type *t, bool opt) {
    Compiler *c = g->c;
    Tag tag = {.null = opt || ty_is_null(c, t), .opt = opt};
    Type *under = ty_under(c, t);
    if (under->k == TY_ANON) {
        tag.kind = under->an->status <= AS_CONST ? TAG_OBJECT : 0;
    } else if (under->k == TY_FUN) {
        tag.kind = TAG_FUNC;
    } else if (under->k == TY_INST) {
        const Decl *d = under->i.d;
        int kind = core_kind_of(c, d);
        if (kind == CORE_DYNAMIC) {
            kind = 0;
        } else if (kind == CORE_OTHER) {
            bool named = d->k == D_CLASS || d->k == D_INTERFACE || d->k == D_ENUM;
            named = named && !is_native_type(d) && !(d->flags & DF_GENERIC);
            kind = named ? TAG_CLASS : 0;
            tag.cls = d->path;
        }
        tag.kind = (uint8_t)kind;
    }
    if (tag.kind != CORE_INT && tag.kind != CORE_FLOAT && tag.kind != CORE_BOOL)
        tag.null = true;
    return tag;
}

/* The type as errors write it, kept with the program. */
static const char *copy_type_text(Gen *g, Type *t) {
    g->c->pr_monos.n = 0;
    const char *text = ty_str(g->c, t);
    return arena_strndup(g->ca, text, strlen(text));
}

/* A structure being spelled, to find one within itself. */
typedef struct Around {
    const Anon *an;
    struct Around *up;
} Around;

/* The same type spelled out down to what values look like: type definitions and abstracts with
 * their target. Two programs agree on the values of a type when these texts are equal. Classes and
 * enums stand for themselves, their contents are compared where a value is met. */
typedef struct Shaped {
    Buf b;
    const char *seen[32];      /* definitions already spelled out once */
    int nseen;
    Around *in;
} Shaped;

/* True when the definition is spelled out already, or when there are too many to remember. */
static bool mark_shape_seen(Gen *g, Shaped *s, const char *name) {
    for (int i = 0; i < s->nseen; i++) {
        if (!strcmp(s->seen[i], name))
            return true;
    }
    if (s->nseen == 32)
        return true;
    s->seen[s->nseen++] = arena_strndup(CA(g->c), name, strlen(name));
    return false;
}

/* qsort: fields by name. */
static int compare_field_names(const void *a, const void *b) {
    const Field *x = *(Field *const *)a, *y = *(Field *const *)b;
    return strcmp(x->name->s, y->name->s);
}

static void spell_shape(Gen *g, Shaped *s, Type *t);

/* Fields in the order of their names. A structure within itself is given by its distance: ^0 for
 * the innermost one around. */
static void spell_structure(Gen *g, Shaped *s, const Anon *an) {
    int distance = 0;
    for (const Around *a = s->in; a; a = a->up, distance++) {
        if (a->an == an) {
            buf_printf(&s->b, "^%d", distance);
            return;
        }
    }
    Around here = {an, s->in};
    s->in = &here;
    int n = an->f.n;
    Field **fields = arena_alloc(CA(g->c), sizeof *fields * (size_t)(n + 1));
    if (n)
        memcpy(fields, an->f.v, sizeof *fields * (size_t)n);
    if (n > 1)
        qsort(fields, (size_t)n, sizeof *fields, compare_field_names);
    buf_putc(&s->b, '{');
    for (int i = 0; i < n; i++) {
        const char *optional = fields[i]->flags & FF_OPTIONAL ? "?" : "";
        buf_printf(&s->b, "%s%s:", optional, fields[i]->name->s);
        spell_shape(g, s, field_type(g->c, fields[i]));
        buf_putc(&s->b, ';');
    }
    buf_putc(&s->b, '}');
    s->in = here.up;
}

/* A declared type with its arguments, and for an abstract "=" with what it stands for. */
static void spell_named(Gen *g, Shaped *s, Type *t) {
    Compiler *c = g->c;
    Decl *d = t->i.d;
    buf_puts(&s->b, d->path->s);
    for (int i = 0; i < d->params.n; i++) {
        buf_putc(&s->b, i ? ',' : '<');
        spell_shape(g, s, t->i.p[i]);
    }
    if (d->params.n)
        buf_putc(&s->b, '>');
    if (d->k != D_ABSTRACT || d == c->d_null || d->flags & DF_CORE)
        return;
    Type *under = ty_under(c, t);
    if ((under->k == TY_INST && under->i.d == d) || mark_shape_seen(g, s, ty_str(c, t)))
        return;
    buf_putc(&s->b, '=');
    spell_shape(g, s, under);
}

static void spell_shape(Gen *g, Shaped *s, Type *t) {
    Compiler *c = g->c;
    if (t->k == TY_INST && t->i.d->k == D_TYPEDEF) {
        const char *name = ty_str(c, t);
        if (mark_shape_seen(g, s, name)) {
            buf_printf(&s->b, "@%s", name);
            return;
        }
    }
    t = ty_follow_null(c, t);
    switch (t->k) {
    case TY_DYN:
        buf_puts(&s->b, "Dynamic");
        if (t->dyn) {
            buf_putc(&s->b, '<');
            spell_shape(g, s, t->dyn);
            buf_putc(&s->b, '>');
        }
        break;
    case TY_MONO:
        buf_puts(&s->b, "Unknown");
        break;
    case TY_FUN:
        buf_puts(&s->b, "function");
        break;
    case TY_ANON:
        spell_structure(g, s, t->an);
        break;
    case TY_INST:
        spell_named(g, s, t);
        break;
    }
}

static const char *copy_type_shape(Gen *g, Type *t) {
    Shaped s = {.nseen = 0};
    buf_init(&s.b, g->c->k->mem);
    g->c->pr_monos.n = 0;
    spell_shape(g, &s, t);
    const char *text = arena_strndup(g->ca, buf_cstr(&s.b), s.b.n);
    buf_free(&s.b);
    return text;
}

/* Records the declared types of a method: Proto.tags, rest, ret and sig. */
static void record_signature(Gen *g, Proto *p, Type *t) {
    Compiler *c = g->c;
    if (c->is_macro || t->k != TY_FUN)
        return;
    int n = t->fn.n;
    Buf text;
    buf_init(&text, c->k->mem);
    buf_putc(&text, '(');
    p->tags = arena_alloc(g->ca, sizeof *p->tags * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        TArg arg = t->fn.a[i];
        p->tags[i] = make_tag(g, arg.t, arg.opt);
        c->pr_monos.n = 0;
        const char *type = ty_str(c, arg.opt ? ty_strip_null(c, arg.t) : arg.t);
        buf_printf(&text, "%s%s%s", i ? ", " : "", arg.opt ? "?" : "", type);
    }
    Type *last = n ? ty_follow(c, t->fn.a[n - 1].t) : NULL;
    p->rest = last && last->k == TY_INST && same_type_path(last->i.d, "haxe.Rest");
    p->ret = make_tag(g, t->fn.ret, false);
    c->pr_monos.n = 0;
    buf_printf(&text, ") -> %s", ty_str(c, t->fn.ret));
    p->sig = arena_strndup(g->ca, buf_cstr(&text), text.n);
    buf_free(&text);
}

/* ---- prototypes and statics ---- */

static Field *find_aliased_field(Gen *g, Field *f);
/* A method of the same class that has a body and takes the name of f with @:native. */
static Field *find_native_provider(Gen *g, const Field *f) {
    const Decl *d = f->owner;
    for (int side = 0; side < 2; side++) {
        int n = side ? d->statics.n : d->fields.n;
        for (int i = 0; i < n; i++) {
            Field *other = side ? d->statics.v[i] : d->fields.v[i];
            if (other == f || other->kind != F_METHOD || other->name == f->name)
                continue;
            if (!other->ast || !other->ast->fn || !other->ast->fn->body)
                continue;
            if ((other->flags ^ f->flags) & FF_STATIC)
                continue;
            if (runtime_name(g, other) == f->name)
                return other;
        }
    }
    return NULL;
}

/* A method without a body: a function of the library written in C, or one the host has to provide.
 * Hosts registered before the program was compiled are compared with the declaration at once. */
static void bind_native(Gen *g, Proto *p, const Field *f) {
    const Decl *owner = f->owner;
    const char *name = hx_join(g->c->k, owner->path->s, ".", f->name->s);
    p->native = native_find(name);
    p->cls = owner->path->s;
    if (p->native)
        return;
    p->host = -1;
    p->foreign = owner->flags & DF_EXTERN && !(owner->flags & DF_STD);
    for (int i = 0; i < g->vm->nhosts; i++) {
        const HostFn *host = &g->vm->hosts[i];
        if (strcmp(host->name, name))
            continue;
        const char *provided = host->one ? "(Int) -> Int" : host->sig;
        if (provided && p->sig && !same_signature(provided, p->sig))
            FAIL(g->c, "HOST_SIGNATURE", f->npos, "%s is declared as %s, the host provides %s",
                 name, p->sig, provided);
    }
}

/* The instruction for a function of the library that gets to an entry of a map, see I_MAPGET. */
static int map_op_for(const Field *f) {
    if (!f->owner || !(f->owner->flags & DF_STD))
        return 0;
    const bool of_abstract = !strcmp(f->owner->path->s, "haxe.ds.Map");
    if (!of_abstract && strcmp(f->owner->path->s, "haxe.ds.NativeMap"))
        return 0;
    const char *name = f->name->s;
    if (!strcmp(name, "get"))
        return I_MAPGET;
    if (!strcmp(name, "set"))
        return I_MAPSET;
    if (!strcmp(name, "exists"))
        return I_MAPHAS;
    return of_abstract && !strcmp(name, "arrayWrite") ? I_MAPPUT : 0;
}

/* Index of the function compiled for a method. A body is only queued in Gen.funcs, so functions
 * that call each other find the index already set. */
static int proto_index_for(Gen *g, Field *f) {
    if (f->fnid >= 0)
        return f->fnid;
    Field *real = find_aliased_field(g, f);
    if (real)
        return f->fnid = proto_index_for(g, real);
    if (g->c->is_macro) {
        /* bodies are typed when first needed, and that may already have asked for this one */
        type_field_body(g->c, f);
        generic_walk_field(g->c, f);
    }
    if (f->fnid >= 0)
        return f->fnid;
    bool has_body = f->expr && f->expr->k == X_FUNC;
    if (f->flags & FF_EXTERN && !has_body && f->owner) {
        Field *provider = find_native_provider(g, f);
        if (provider)
            return f->fnid = proto_index_for(g, provider);
    }

    Proto *p = ANEW(g->ca, Proto);
    p->name = f->name;
    p->cls = f->owner ? f->owner->path->s : "";
    VPUSH(g->ca, &g->p->protos, p);
    f->fnid = require_u16(g, g->p->protos.n - 1, f->pos);
    Type *t = ty_follow(g->c, field_type(g->c, f));
    bool of_library = f->owner && f->owner->flags & DF_STD;
    if (!of_library || f->owner->flags & DF_EXTERN)
        record_signature(g, p, t);
    bool has_receiver = !(f->flags & FF_STATIC) && f->name != ATOM(g->c, "__init__");
    p->nargs = (t->k == TY_FUN ? t->fn.n : 0) + (has_receiver ? 1 : 0);
    p->map_op = (uint8_t)map_op_for(f);
    if (has_body)
        VPUSH(CA(g->c), &g->funcs, f);
    else
        bind_native(g, p, f);
    return f->fnid;
}

/* The compile time machine takes over the types of the program with everything in them, those of
 * the library piece by piece. */
static bool is_adopted_whole(const Decl *d) {
    return !(d->flags & DF_STD) &&
           (d->k == D_CLASS || d->k == D_ABSTRACT || d->k == D_INTERFACE);
}

/* Index of the storage of a static variable. */
static int global_index_for(Gen *g, Field *f) {
    if (f->slot >= 0)
        return f->slot;
    Field *real = find_aliased_field(g, f);
    if (real)
        return f->slot = global_index_for(g, real);
    VPUSH(CA(g->c), &g->globals, f);
    f->slot = g->globals.n - 1;
    int slot = f->slot;
    if (g->c->is_macro) {
        type_field_body(g->c, f);
        generic_walk_field(g->c, f);
        if (f->expr && !(f->owner && is_adopted_whole(f->owner)))
            VPUSH(CA(g->c), &g->library_inits, f);
    }
    return slot;
}

static int class_index_for(Gen *g, Class *class, Pos p) {
    for (int i = 0; i < g->p->classes.n; i++) {
        if (g->p->classes.v[i] == class)
            return i;
    }
    VPUSH(g->ca, &g->p->classes, class);
    return require_u16(g, g->p->classes.n - 1, p);
}

/* The constructor of an enum. With index it also gets an entry in the table of the program. */
static Ctor *ctor_for(Gen *g, Field *f, int *index) {
    Ctor *ctor = class_for(g, f->owner)->ctors[f->index];
    if (!index)
        return ctor;
    for (int i = 0; i < g->p->ctors.n; i++) {
        if (g->p->ctors.v[i] == ctor) {
            *index = i;
            return ctor;
        }
    }
    VPUSH(g->ca, &g->p->ctors, ctor);
    *index = require_u16(g, g->p->ctors.n - 1, f->pos);
    return ctor;
}

/* ---- reachable library code ---- */

/* Types that are built in: reflection names their public methods only. */
static bool is_native_type(const Decl *d) {
    static const char *const names[] = {
        "Array", "Date", "EReg", "StringBuf",
        "haxe.io.Bytes", "haxe.ds.StringMap", "haxe.ds.IntMap", "haxe.ds.ObjectMap",
    };
    if (!(d->flags & DF_STD))
        return false;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (!strcmp(d->path->s, names[i]))
            return true;
    }
    return false;
}

/* The eval target keeps user code by default. Only statically reachable library members have to
 * exist in method tables. Direct inline calls need their bodies, but do not by themselves make a
 * method reflectable.
 *
 * Field.elide: the member stays out of the tables. Field.traced: its body was already queued. */
typedef struct ReachUse {
    Atom *name;
    Decl *iface;
} ReachUse;

typedef struct Reach {
    Compiler *c;
    VEC(Field *) work;          /* bodies to walk through */
    VEC(ReachUse) structural;   /* calls through an interface seen so far */
    bool eof_used;              /* haxe.io.Eof is named outside of FileInput */
    bool native_input;          /* the body at hand belongs to sys.io.FileInput */
} Reach;

/* Queues the body. expose: the member is also looked up by name, not only inlined. */
static void reach_field(Reach *r, Field *f, bool expose) {
    if (!f)
        return;
    if (expose)
        f->elide = false;
    if (f->traced)
        return;
    f->traced = true;
    if (f->expr)
        VPUSH(CA(r->c), &r->work, f);
}

/* An implementation may live on a parent that does not itself declare the interface. */
static void reach_member(Reach *r, Decl *d, Atom *name) {
    for (; d; d = d->super ? d->super->i.d : NULL) {
        Field *f = decl_member(r->c, d, name);
        if (f) {
            reach_field(r, f, true);
            return;
        }
    }
}

/* A member called through an interface exists in every class that implements it. */
static void reach_structural(Reach *r, Atom *name, Decl *iface) {
    if (!name)
        return;
    for (int i = 0; i < r->structural.n; i++) {
        if (r->structural.v[i].name == name && r->structural.v[i].iface == iface)
            return;
    }
    ReachUse use = {name, iface};
    VPUSH(CA(r->c), &r->structural, use);
    for (int i = 0; i < r->c->decls.n; i++) {
        Decl *d = r->c->decls.v[i];
        if (d->k == D_CLASS && d->impl.n && ty_super(r->c, d->self, iface))
            reach_member(r, d, name);
    }
}

/* Turning a value of the type into text may call its toString. */
static void reach_string(Reach *r, Type *t) {
    if (!t)
        return;
    Compiler *c = r->c;
    t = ty_under(c, t);
    if (t->k != TY_INST || t->i.d->k != D_CLASS)
        return;
    reach_member(r, t->i.d, ATOM(c, "toString"));
}

static void reach_trace(Reach *r, TExpr *value) {
    /* A block with statements is lowered to a Dynamic temporary by trace. */
    if (value && !(value->k == X_BLOCK && value->nargs > 1))
        reach_string(r, value->t);
}

/* Assigning a class to a structural type exposes its whole contract, including methods not called
 * on the particular local variable. */
static void reach_contract(Reach *r, Type *want, TExpr *value) {
    if (!want || !value)
        return;
    Type *target = ty_follow(r->c, want);
    if (target->k != TY_ANON || !value->t)
        return;
    Type *from = ty_under(r->c, value->t);
    if (from->k != TY_INST || from->i.d->k != D_CLASS)
        return;
    for (int i = 0; i < target->an->f.n; i++)
        reach_member(r, from->i.d, target->an->f.v[i]->name);
}

/* Constructing a class runs the constructors of its parents as well. */
static void reach_ctor(Reach *r, Decl *d) {
    for (; d; d = d->super ? d->super->i.d : NULL)
        reach_field(r, d->ctor, true);
}

/* FileInput is native on eval: constructing Eof in its implementation does not itself keep the
 * script prototype live. A typed catch, local, argument or other reachable use does. */
static void reach_eof(Reach *r, Type *t) {
    if (!t || r->eof_used || r->native_input)
        return;
    t = ty_resolve(t);
    if (t->k == TY_INST && same_type_path(t->i.d, "haxe.io.Eof"))
        r->eof_used = true;
}

static void reach_eof_in(Reach *r, const TExpr *e) {
    if (r->eof_used || r->native_input)
        return;
    reach_eof(r, e->t);
    if (e->k == X_VAR)
        reach_eof(r, e->v->type);
    if (e->k == X_TYPE && e->d && same_type_path(e->d, "haxe.io.Eof"))
        r->eof_used = true;
    if (e->k == X_TRY) {
        for (int i = 0; i < e->ncases; i++)
            reach_eof(r, e->catches[i].t);
    }
    if (e->k == X_FUNC) {
        reach_eof(r, e->fn->ret);
        for (int i = 0; i < e->fn->nargs; i++)
            reach_eof(r, e->fn->args[i].v->type);
    }
}

/* Calls of the library that turn their arguments into text. */
static void reach_text_call(Reach *r, const TExpr *e, const Field *method) {
    Compiler *c = r->c;
    if (method->name == ATOM(c, "join") && method->owner == c->d_array && e->a->a) {
        Type *array = ty_follow(c, e->a->a->t);
        if (array->k == TY_INST && array->i.d == c->d_array && array->i.p)
            reach_string(r, array->i.p[0]);
    }
    if (method->name == ATOM(c, "string") && same_type_path(method->owner, "Std"))
        reach_string(r, e->args[0]->t);
    if (method->name != ATOM(c, "trace") || !same_type_path(method->owner, "haxe.Log"))
        return;

    /* trace(v, ...more) passes the others in PosInfos.customParams */
    reach_trace(r, e->args[0]);
    const TExpr *info = e->nargs > 1 ? e->args[1] : NULL;
    if (!info || info->k != X_OBJECT)
        return;
    for (int i = 0; i < info->nargs; i++) {
        const TExpr *value = info->args[i];
        if (value->k != X_ARRAYDECL || info->names[i] != ATOM(c, "customParams"))
            continue;
        for (int j = 0; j < value->nargs; j++)
            reach_trace(r, value->args[j]);
    }
}

/* Reachability and bytecode generation must agree on which branches can execute. */
static int constant_condition(Compiler *c, TExpr *e) {
    const TExpr *value = c->is_macro ? NULL : fold_const(c, e);
    return value && value->k == X_BOOL ? value->i != 0 : -1;
}

/* A switch with no bindings and a statically decided prefix. The default may be absent. */
static bool constant_case(Compiler *c, TExpr *e, TExpr **body) {
    for (int i = 0; i < e->ncases; i++) {
        TCase *k = &e->cases[i];
        if (k->n != 1)
            return false;
        int match = constant_condition(c, k->vals[0]);
        if (match < 0)
            return false;
        if (match) {
            *body = k->body;
            return true;
        }
    }
    *body = e->c;
    return true;
}

/* Marks what the expression uses. The parts are walked through at the end, except for a method
 * that is inlined: its name is not looked up. */
static void reach_expr(Reach *r, TExpr *e) {
    if (!e)
        return;
    Compiler *c = r->c;
    reach_eof_in(r, e);
    if (e->k == X_IF) {
        int choice = constant_condition(c, e->a);
        if (choice >= 0) {
            reach_expr(r, choice ? e->b : e->c);
            return;
        }
    } else if (e->k == X_SWITCH) {
        TExpr *body;
        if (constant_case(c, e, &body)) {
            reach_expr(r, body);
            return;
        }
    } else if (e->k == X_WHILE && e->flag && constant_condition(c, e->a) == 0) {
        return;
    } else if (e->k == X_BINOP && (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR) &&
               constant_condition(c, e->a) == (e->op == OP_BOOL_OR)) {
        return;
    }
    if (e->k == X_FUNC) {
        for (int i = 0; i < e->fn->nargs; i++)
            reach_expr(r, e->fn->args[i].def);
        reach_expr(r, e->fn->body);
    } else if (e->k == X_NEW) {
        reach_ctor(r, e->owner);
    } else if (e->k == X_THROW && e->a) {
        reach_string(r, e->a->t);
    } else if (e->k == X_VAR) {
        reach_contract(r, e->v->type, e->a);
    } else if (e->k == X_BINOP && e->op == OP_ASSIGN) {
        reach_contract(r, e->a->t, e->b);
    } else if (e->k == X_FIELD) {
        if (e->fld && e->fld->owner && e->fld->owner->k == D_INTERFACE)
            reach_structural(r, e->fld->name, e->fld->owner);
        if (e->fld)
            reach_field(r, e->fld, true);
    } else if (e->k == X_CALL && e->a->k == X_FIELD && e->a->fld) {
        Field *method = e->a->fld;
        if (method->owner && e->nargs)
            reach_text_call(r, e, method);
        if (method->meth == M_INLINE && method->expr && method->owner &&
            method->owner->k == D_CLASS && !(method->flags & FF_OVERLOAD)) {
            reach_field(r, method, false);
            reach_expr(r, e->a->a);
            for (int i = 0; i < e->nargs; i++)
                reach_expr(r, e->args[i]);
            return;
        }
    } else if (e->k == X_BINOP && (e->op == OP_ADD || e->op == (OP_ADD | OP_ASSIGN_OP))) {
        Type *t = ty_follow(c, e->t);
        if (t->k == TY_INST && t->i.d == c->d_string) {
            reach_string(r, e->a->t);
            reach_string(r, e->b->t);
        }
    }
    for (int i = 0; i < child_count(e); i++)
        reach_expr(r, iter_children(e, i));
}

/* @:keepSub on the class, a parent or an interface. */
static bool has_keep_sub(Decl *d) {
    if (meta_has(d->meta, ":keepSub"))
        return true;
    if (d->super && has_keep_sub(d->super->i.d))
        return true;
    for (int i = 0; i < d->impl.n; i++) {
        if (has_keep_sub(d->impl.v[i]->i.d))
            return true;
    }
    return false;
}

/* May members of the class go when nothing reaches them? */
static bool is_trimmed(Decl *d) {
    if ((d->k != D_CLASS && d->k != D_INTERFACE) ||
        !((d->flags & DF_STD) || meta_has(d->meta, ":dce")))
        return false;
    return !(d->flags & DF_EXTERN) && !is_native_type(d) && !meta_has(d->meta, ":keep") &&
           !has_keep_sub(d) && !same_type_path(d, "sys.thread.EventLoop");
}

/* Members of a trimmed class that stay even when nothing reaches them. */
static bool is_kept_member(Compiler *c, const Decl *main, const Decl *d, Field *f) {
    if (f->structural || f->overloads.n || (f->flags & (FF_EXTERN | FF_LOCAL_STATIC)))
        return true;
    if (is_method_field(f)) {
        if (!f->expr)
            return true;
    } else if (f->expr && !(f->flags & FF_STATIC) && (d->flags & DF_STD)) {
        return true;
    }
    if (meta_has(f->meta, ":keep"))
        return true;
    return d == main && f->name == ATOM(c, "main") && (f->flags & FF_STATIC);
}

/* The starting points, and Field.elide for everything that has to be reached first. */
static void reach_declaration(Reach *r, Decl *d, const Decl *main) {
    bool trim = is_trimmed(d);
    /* The VM wraps thrown values itself. Multi-type abstracts can also construct their
     * implementing classes without a literal X_NEW. */
    if (!trim || d->impl.n || same_type_path(d, "haxe.ValueException") ||
        (d->ctor && meta_has(d->ctor->meta, ":keep")))
        reach_ctor(r, d);
    else if (d->ctor && d->ctor->owner == d && !d->ctor->traced)
        d->ctor->elide = true;
    reach_field(r, d->init, true);
    for (int i = 0; i < d->fields.n + d->statics.n; i++) {
        Field *f = i < d->fields.n ? d->fields.v[i] : d->statics.v[i - d->fields.n];
        if (!trim || is_kept_member(r->c, main, d, f))
            reach_field(r, f, true);
        else
            f->elide = true;
        for (int k = 0; k < f->overloads.n; k++)
            reach_field(r, f->overloads.v[k], true);
    }
}

/* Virtual calls can reach overrides whose names never occur on the derived type. */
static void reach_overrides(Reach *r, const Decl *d) {
    if (!d->super)
        return;
    for (int i = 0; i < d->fields.n; i++) {
        Field *f = d->fields.v[i];
        if (!f->elide || !(f->flags & FF_OVERRIDE))
            continue;
        for (Decl *up = d->super->i.d; up; up = up->super ? up->super->i.d : NULL) {
            const Field *base = decl_member(r->c, up, f->name);
            if (base && !base->elide) {
                reach_field(r, f, true);
                break;
            }
        }
    }
}

static void mark_runtime_fields(Compiler *c, Decl *main) {
    Reach r = {.c = c};
    for (int i = 0; i < c->decls.n; i++)
        reach_declaration(&r, c->decls.v[i], main);

    /* An interface retained for reflection also retains its implementations. Wait until
     * all classes have their initial elision flags before exposing any of their methods. */
    for (int i = 0; i < c->decls.n; i++) {
        Decl *iface = c->decls.v[i];
        if (iface->k != D_INTERFACE)
            continue;
        bool trim = is_trimmed(iface);
        for (int j = 0; j < iface->fields.n; j++) {
            Field *f = iface->fields.v[j];
            if (!trim || meta_has(f->meta, ":keep"))
                reach_structural(&r, f->name, iface);
        }
    }

    /* Repeat only when an override adds a new body. */
    int done = 0;
    do {
        while (done < r.work.n) {
            Field *f = r.work.v[done++];
            r.native_input = f->owner && (f->owner->flags & DF_STD) &&
                             same_type_path(f->owner, "sys.io.FileInput");
            reach_expr(&r, f->expr);
        }
        for (int i = 0; i < c->decls.n; i++)
            reach_overrides(&r, c->decls.v[i]);
    } while (done < r.work.n);
    c->vm->pr.eof_elided = !r.eof_used;
}

/* ---- classes ---- */

static void add_interface(Gen *g, Class *class, Class *iface) {
    for (int i = 0; i < class->nif; i++) {
        if (class->ifaces[i] == iface)
            return;
    }
    Class **list = arena_alloc(g->ca, sizeof *list * (size_t)(class->nif + 1));
    if (class->nif)
        memcpy(list, class->ifaces, sizeof *list * (size_t)class->nif);
    list[class->nif++] = iface;
    class->ifaces = list;
}

/* The class of the program that an extern class with @:native is another view of. */
static Decl *find_aliased_class(Gen *g, Decl *d) {
    if (d->k != D_CLASS || !(d->flags & DF_EXTERN))
        return NULL;
    const Atom *want = find_native_name(d->meta);
    if (!want)
        return NULL;
    for (int i = 0; i < g->c->decls.n; i++) {
        Decl *other = g->c->decls.v[i];
        if (other->k != D_CLASS || other->flags & DF_EXTERN || other == d || TEMPLATE(other))
            continue;
        const Atom *native = find_native_name(other->meta);
        if ((native ? native : other->path) == want)
            return other;
    }
    return NULL;
}

/* The field behind one of such an extern class, inherited instance fields included. */
static Field *find_aliased_field(Gen *g, Field *f) {
    Decl *d = f->owner ? find_aliased_class(g, f->owner) : NULL;
    if (!d)
        return NULL;
    ensure(g->c, d, PH_FIELDS);
    if (f == f->owner->ctor)
        return d->ctor;
    bool is_static = (f->flags & FF_STATIC) != 0;
    for (; d; d = d->super && !is_static ? d->super->i.d : NULL) {
        int n = is_static ? d->statics.n : d->fields.n;
        for (int i = 0; i < n; i++) {
            Field *other = is_static ? d->statics.v[i] : d->fields.v[i];
            if (other->name == f->name && (other->kind == F_METHOD) == (f->kind == F_METHOD))
                return other;
        }
    }
    return NULL;
}

static int class_kind(const Decl *d) {
    switch (d->k) {
    case D_ENUM: return CK_ENUM;
    case D_INTERFACE: return CK_INTERFACE;
    case D_ABSTRACT: return CK_CORE;
    default: return CK_CLASS;
    }
}

/* Names of the parameters, and for values from the host their tags and shapes. */
static void describe_ctor_params(Gen *g, Ctor *ctor, const Type *t, bool of_library) {
    Compiler *c = g->c;
    int n = t->fn.n;
    ctor->n = n;
    ctor->args = arena_alloc(g->ca, sizeof *ctor->args * (size_t)(n + 1));
    ctor->opt = arena_alloc(g->ca, (size_t)n + 1);
    for (int i = 0; i < n; i++) {
        ctor->args[i] = t->fn.a[i].name;
        ctor->opt[i] = t->fn.a[i].opt;
    }
    if (c->is_macro)
        return;
    ctor->tags = arena_alloc(g->ca, sizeof *ctor->tags * (size_t)(n + 1));
    for (int i = 0; i < n; i++)
        ctor->tags[i] = make_tag(g, t->fn.a[i].t, t->fn.a[i].opt);
    if (of_library)
        return;
    Buf shape;
    buf_init(&shape, c->k->mem);
    for (int i = 0; i < n; i++)
        buf_printf(&shape, "%s;", copy_type_shape(g, t->fn.a[i].t));
    ctor->shape = arena_strndup(g->ca, buf_cstr(&shape), shape.n);
    buf_free(&shape);
}

/* The constructors of an enum in their order; Field.index becomes the place of each. */
static void add_enum_ctors(Gen *g, Class *class, Decl *d) {
    int n = 0;
    for (int i = 0; i < d->statics.n; i++) {
        if (d->statics.v[i]->kind == F_CTOR)
            n++;
    }
    class->ctors = arena_alloc(g->ca, sizeof *class->ctors * (size_t)(n + 1));
    for (int i = 0; i < d->statics.n; i++) {
        Field *f = d->statics.v[i];
        if (f->kind != F_CTOR)
            continue;
        Ctor *ctor = ANEW(g->ca, Ctor);
        const Type *t = ty_follow(g->c, field_type(g->c, f));
        ctor->name = runtime_name(g, f);
        ctor->index = class->nctors;
        f->index = class->nctors;
        ctor->en = class;
        if (t->k == TY_FUN)
            describe_ctor_params(g, ctor, t, (d->flags & DF_STD) != 0);
        class->ctors[class->nctors++] = ctor;
    }
}

typedef VEC(Atom *) Names;

/* A class whose members are being added. */
typedef struct ClassBuild {
    Class *class;
    Decl *d;
    bool typed;                  /* types are kept to check values from the host */
    bool native;                 /* see is_native_type() */
    Names instance_names, static_names;      /* what reflection answers */
} ClassBuild;

static void add_parents(Gen *g, Class *class, Decl *d) {
    if (d->super) {
        class->super = class_for(g, generic_class(g->c, d->super, d->pos));
        for (int i = 0; i < class->super->nif; i++)
            add_interface(g, class, class->super->ifaces[i]);
    }
    for (int i = 0; i < d->impl.n; i++) {
        Class *iface = class_for(g, d->impl.v[i]->i.d);
        add_interface(g, class, iface);
        for (int j = 0; j < iface->nif; j++)
            add_interface(g, class, iface->ifaces[j]);
    }
}

/* Room for the slots of the class, inherited ones first, and the inherited entries. A subclass can
 * then use the slot numbers of its parent. */
static void inherit_members(Gen *g, ClassBuild *b) {
    Class *class = b->class;
    const Class *super = class->super;
    size_t base = super ? (size_t)super->nfields : 0;
    size_t cap = base + (size_t)b->d->fields.n + 1;
    class->fnames = arena_alloc(g->ca, sizeof *class->fnames * cap);
    if (base)
        memcpy(class->fnames, super->fnames, sizeof *class->fnames * base);
    if (b->typed) {
        class->ftags = arena_alloc(g->ca, sizeof *class->ftags * cap);
        class->ftypes = arena_alloc(g->ca, sizeof *class->ftypes * cap);
        class->fshapes = arena_alloc(g->ca, sizeof *class->fshapes * cap);
        if (base && super->ftags) {
            memcpy(class->ftags, super->ftags, sizeof *class->ftags * base);
            memcpy(class->ftypes, super->ftypes, sizeof *class->ftypes * base);
            memcpy(class->fshapes, super->fshapes, sizeof *class->fshapes * base);
        }
    }
    class->nfields = (int)base;
    if (!super || !super->inst.e)
        return;
    for (uint32_t i = 0; i <= super->inst.mask; i++) {
        if (super->inst.e[i].name)
            table_put(g->ca, &class->inst, super->inst.e[i]);
    }
}

/* Does reflection name the member of a built-in type? */
static bool is_shown_member(const Field *f) {
    return (f->flags & FF_PUBLIC) && !meta_has(f->meta, ":noCompletion");
}

static void add_method(Gen *g, ClassBuild *b, Field *f, Atom *name, bool is_overload) {
    if (f->meth == M_MACRO || TEMPLATE_F(f) || is_only_inlined(f))
        return;
    Proto *p = proto_for(g, f);
    p->is_method = true;
    table_put(g->ca, &b->class->inst, (Entry){name, E_METHOD, 0, p});
    if (is_overload)
        return;      /* reflection names an overloaded method once */
    if (!b->native || is_shown_member(f) || f->name == ATOM(g->c, "get_length"))
        VPUSH(CA(g->c), &b->instance_names, f->flags & FF_OVERLOAD ? f->name : name);
}

/* A variable or dynamic function. One that a parent has too shares its slot. */
static void add_slot(Gen *g, ClassBuild *b, Field *f, Atom *name) {
    Class *class = b->class;
    const Entry *inherited = table_get(&class->inst, name);
    if (inherited && inherited->kind == E_FIELD_) {
        f->slot = inherited->idx;
        return;
    }
    f->slot = class->nfields;
    if (b->typed) {
        Type *t = field_type(g->c, f);
        class->ftags[f->slot] = make_tag(g, t, (f->flags & FF_OPTIONAL) != 0);
        class->ftypes[f->slot] = copy_type_text(g, t);
        class->fshapes[f->slot] = copy_type_shape(g, t);
    }
    class->fnames[class->nfields++] = name;
    table_put(g->ca, &class->inst, (Entry){name, E_FIELD_, f->slot, NULL});
    if (!b->native)
        VPUSH(CA(g->c), &b->instance_names, name);
}

static void add_instance_members(Gen *g, ClassBuild *b) {
    for (int i = 0; i < b->d->fields.n; i++) {
        Field *first = b->d->fields.v[i];
        for (int o = -1; o < first->overloads.n; o++) {
            Field *f = o < 0 ? first : first->overloads.v[o];
            if (f->elide)
                continue;
            Atom *name = runtime_name(g, f);
            if (f->flags & FF_ABSTRACT || b->d->k == D_INTERFACE)
                continue;
            if (is_method_field(f))
                add_method(g, b, f, name, o >= 0);
            else if (field_is_physical(f))
                add_slot(g, b, f, name);
        }
    }
}

/* Properties of extern classes work through functions that need not be declared. */
static void add_extern_accessors(Gen *g, Class *class, const Decl *d) {
    Compiler *c = g->c;
    for (int i = 0; i < d->fields.n; i++) {
        Field *f = d->fields.v[i];
        for (int set = 0; set < 2; set++) {
            if (is_method_field(f) || (set ? f->write : f->read) != ACC_CALL)
                continue;
            Atom *name = ATOM(c, hx_sprintf(c->k, "%s_%s", set ? "set" : "get", f->name->s));
            if (table_get(&class->inst, name))
                continue;
            Proto *p = ANEW(g->ca, Proto);
            p->name = name;
            p->cls = d->path->s;
            p->nargs = 1 + set;
            p->is_method = true;
            p->host = -1;
            p->foreign = !(d->flags & DF_STD);
            p->tags = arena_alloc(g->ca, sizeof *p->tags * 2);
            p->ret = make_tag(g, field_type(c, f), false);
            if (set)
                p->tags[0] = p->ret;
            VPUSH(g->ca, &g->p->protos, p);
            table_put(g->ca, &class->inst, (Entry){name, E_METHOD, 0, p});
        }
    }
}

static void add_static_members(Gen *g, ClassBuild *b) {
    Compiler *c = g->c;
    Class *class = b->class;
    Decl *d = b->d;
    for (int i = 0; i < d->statics.n; i++) {
        Field *f = d->statics.v[i];
        if (f->elide || f->flags & FF_LOCAL_STATIC || f->kind == F_CTOR)
            continue;
        if (is_method_field(f)) {
            if ((f->meth == M_MACRO && !c->is_macro) || !has_static_method(f))
                continue;
            Entry e = {runtime_name(g, f), E_SMETHOD, 0, NULL};
            e.p = proto_for(g, f);
            /* the interpreter of Haxe never looks Std.string up */
            if (f->meth == M_INLINE ||
                (!strcmp(f->name->s, "string") && same_type_path(d, "Std")))
                e.p->inlined = true;
            table_put(g->ca, &class->stat, e);
        } else {
            bool is_constant = f->read == ACC_INLINE && (d->k != D_CLASS || !f->constant);
            if (is_constant || !field_is_physical(f))
                continue;
            Entry e = {runtime_name(g, f), E_STATIC, global_index_for(g, f), NULL};
            table_put(g->ca, &class->stat, e);
        }
        if (!b->native || is_shown_member(f))
            VPUSH(CA(c), &b->static_names, f->flags & FF_OVERLOAD ? f->name : runtime_name(g, f));
    }
}

static Atom **copy_names(Gen *g, const Names *names) {
    Atom **copy = arena_alloc(g->ca, sizeof *copy * (size_t)(names->n + 1));
    if (names->n)
        memcpy(copy, names->v, sizeof *copy * (size_t)names->n);
    return copy;
}

/* Built-in types whose fields are not reflected. */
static bool is_closed_type(const Decl *d) {
    static const char *const names[] = {
        "EReg", "haxe.io.Bytes", "haxe.io.BytesBuffer", "StringBuf", "Date",
    };
    if (!(d->flags & DF_STD))
        return false;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (!strcmp(d->path->s, names[i]))
            return true;
    }
    return false;
}

/* The class at run time. Decl.rt is set before anything else is looked at, because members and
 * parents may lead back to this declaration. */
static Class *class_for(Gen *g, Decl *d) {
    if (d->rt)
        return d->rt;
    Compiler *c = g->c;
    Decl *real = find_aliased_class(g, d);
    if (real)
        return d->rt = class_for(g, real);
    if (d->k == D_TYPEDEF) {
        Type *t = ty_follow(c, ty_inst_monos(c, d));
        return d->rt = class_for(g, t->k == TY_INST ? t->i.d : c->d_dynamic);
    }

    Class *class = ANEW(g->ca, Class);
    d->rt = class;
    class->h.kind = O_CLASS;
    class->h.perm = 1;
    Atom *native_name = d->flags & DF_EXTERN ? NULL : find_native_name(d->meta);
    class->name = native_name ? native_name : d->path;
    class->core = core_kind_of(c, d);
    class->kind = class_kind(d);
    if (d->k == D_PARAM)
        return class;
    ensure(c, d, PH_FIELDS);
    if (TEMPLATE(d))
        return class;
    if (c->is_macro && d->k == D_CLASS) {
        for (int i = 0; i < d->fields.n; i++) {
            if (d->fields.v[i]->kind == F_VAR)
                type_field_body(c, d->fields.v[i]);
        }
    }
    if (d->k == D_ENUM) {
        add_enum_ctors(g, class, d);
        return class;
    }

    ClassBuild b = {.class = class, .d = d, .native = is_native_type(d)};
    b.typed = !c->is_macro && !(d->flags & DF_STD);
    add_parents(g, class, d);
    inherit_members(g, &b);
    if (d->k != D_ABSTRACT)
        add_instance_members(g, &b);
    if (b.typed && d->k == D_CLASS && d->flags & DF_EXTERN)
        add_extern_accessors(g, class, d);
    add_static_members(g, &b);
    class->nifields = b.instance_names.n;
    class->ifields = copy_names(g, &b.instance_names);
    class->nsfields = b.static_names.n;
    class->sfields = copy_names(g, &b.static_names);

    const Entry *text = table_get(&class->inst, ATOM(c, "toString"));
    if (text && text->kind == E_METHOD)
        class->to_string = text->p;
    if (text && text->kind == E_FIELD_)
        class->text_field = text->idx + 1;
    class->regex = d->flags & DF_STD && !strcmp(d->path->s, "EReg");
    class->closed = is_closed_type(d);
    class->plain_map = d->flags & DF_STD && class->nfields == 1 &&
                       (!strcmp(d->path->s, "haxe.ds.IntMap") ||
                        !strcmp(d->path->s, "haxe.ds.StringMap") ||
                        !strcmp(d->path->s, "haxe.ds.ObjectMap"));
    class->is_exception = !strcmp(d->path->s, "haxe.Exception") ||
                          (class->super && class->super->is_exception);
    return class;
}

static Class *find_vector_class(Gen *g) {
    for (int i = 0; i < g->c->decls.n; i++) {
        Decl *d = g->c->decls.v[i];
        if ((d->flags & DF_STD) && same_type_path(d, "eval.Vector"))
            return class_for(g, d);
    }
    return NULL;
}

/* d is haxe.ds.Vector. eval vectors share array storage but have a distinct runtime prototype.
 * The abstract's existing functions take the receiver as argument zero. */
static void build_vector_class(Gen *g, Decl *d) {
    static const char *const methods[] = {"copy", "map", "join", "toArray", "blit"};
    const size_t nmethods = sizeof methods / sizeof *methods;
    Compiler *c = g->c;
    Class *class = find_vector_class(g);
    if (!class)
        class = ANEW(g->ca, Class);
    /* The eval.Vector declaration, when loaded explicitly, already owns a static table. Replace its
     * reflection lists, retaining class identity. */
    class->nifields = class->nsfields = 0;
    g->p->c_vector = class;
    class->h.kind = O_CLASS;
    class->h.perm = 1;
    class->kind = CK_CLASS;
    class->name = ATOM(c, "eval.Vector");
    class->closed = true;
    class->ifields = arena_alloc(g->ca, sizeof *class->ifields * nmethods);
    for (size_t i = 0; i < nmethods; i++) {
        Atom *name = ATOM(c, methods[i]);
        Field *f = decl_member(c, d, name);
        if (!f)
            f = decl_static(c, d, name);
        if (!f || !f->expr)
            continue;
        class->ifields[class->nifields++] = name;
        table_put(g->ca, &class->inst, (Entry){name, E_METHOD, 0, proto_for(g, f)});
    }
    Field *copy = decl_static(c, d, ATOM(c, "fromArrayCopy"));
    if (copy && copy->expr) {
        class->sfields = arena_alloc(g->ca, sizeof *class->sfields);
        class->sfields[class->nsfields++] = copy->name;
        table_put(g->ca, &class->stat, (Entry){copy->name, E_SMETHOD, 0, proto_for(g, copy)});
    }
    Field *make = decl_static(c, d, ATOM(c, "make"));
    if (make && make->expr)
        class->ctor = proto_for(g, make);
    class_index_for(g, class, d->pos);
}

/* Do instances start with values that a constructor has to put there? */
static bool has_field_inits(Decl *d) {
    for (int i = 0; i < d->fields.n; i++) {
        const Field *f = d->fields.v[i];
        if (f->elide || !f->expr || f->owner != d)
            continue;
        if (f->kind == F_VAR || f->meth == M_DYNAMIC)
            return true;
    }
    return false;
}

/* The start of a constructor: gives the fields of d their initial values, the receiver is in
 * register 0. */
static void emit_field_inits(Fs *f, Decl *d) {
    for (int i = 0; i < d->fields.n; i++) {
        Field *field = d->fields.v[i];
        if (field->elide || !field->expr || field->owner != d)
            continue;
        if (is_method_field(field) || !field_is_physical(field))
            continue;
        int saved_top = f->top;
        f->at = field->pos;
        Jumps already_set = {0};
        if (field->kind == F_METHOD) {
            /* a subclass has already put its own version of a dynamic function there */
            int old = alloc_reg(f);
            emit(f, I_GETF, old, 0, add_site(f, runtime_name(f->g, field)));
            emit_jump(f, I_JNNULL, old, &already_set);
        }
        int value = expr_reg(f, field->expr);
        emit(f, I_SETF, 0, value, add_site(f, runtime_name(f->g, field)));
        patch_jumps_here(f, &already_set);
        f->top = saved_top;
    }
}

/* ---- finished functions ---- */

/* Library files whose functions never show up in a stack trace. */
static bool is_quiet_file(const char *path) {
    static const char *const names[] = {
        "Array.hx", "Date.hx", "EReg.hx", "Math.hx", "Reflect.hx", "Std.hx", "String.hx",
        "StringBuf.hx", "Sys.hx", "Type.hx",
        "haxe/ds/ArraySort.hx", "haxe/ds/IntMap.hx", "haxe/ds/ObjectMap.hx",
        "haxe/ds/StringMap.hx", "haxe/ds/NativeMap.hx", "haxe/ds/Vector.hx",
        "haxe/io/Bytes.hx", "haxe/io/BytesBuffer.hx", "haxe/NativeStackTrace.hx",
        "sys/FileSystem.hx", "sys/io/File.hx", "sys/io/FileInput.hx", "sys/io/FileOutput.hx",
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (!strcmp(path, names[i]))
            return true;
    }
    return false;
}

/* What a program keeps of a source file: its path and one line table that all its functions share.
 * The text goes away with the compiler, so the copy lives in the arena of the program. */
static SrcFile *kept_file_for(Gen *g, const Proto *p, SrcFile *file) {
    if (file->kept_by == g->p)
        return file->kept;
    file->kept_by = g->p;
    for (int i = g->p->protos.n - 1; i >= 0; i--) {
        const Proto *other = g->p->protos.v[i];
        if (other != p && other->file && other->file->nlines == file->nlines &&
            !strcmp(other->file->path, file->path))
            return file->kept = other->file;
    }
    SrcFile *kept = ANEW(g->ca, SrcFile);
    kept->path = arena_strndup(g->ca, file->path, strlen(file->path));
    kept->nlines = file->nlines;
    kept->len = file->len;
    kept->is_std = file->is_std;
    kept->quiet = is_quiet_file(kept->path);
    /* offsets count characters, since the text itself is not kept */
    kept->lines = arena_alloc(g->ca, sizeof *kept->lines * (size_t)(kept->nlines + 1));
    memcpy(kept->lines, file->text ? file->chars : file->lines,
           sizeof *kept->lines * (size_t)kept->nlines);
    for (int i = 0; i < file->marks.n; i++)
        VPUSH(g->ca, &kept->marks, file->marks.v[i]);
    return file->kept = kept;
}

/* Where the range of each instruction ends, in characters, for messages in the classic format. */
static int32_t *copy_range_ends(Gen *g, const Fs *f) {
    SrcFile *file = f->file;
    int32_t *ends = arena_alloc(g->ca, sizeof *ends * (size_t)f->code.n);
    for (int i = 0; i < f->code.n; i++) {
        Pos range = f->spans.v[i];
        int end = range.f == file && range.hi > range.lo ? range.hi : f->pos.v[i];
        if (end < 0)
            end = 0;
        if ((size_t)end > file->len)
            end = (int)file->len;
        ends[i] = file->text ? src_chars(file, end) : end;
    }
    return ends;
}

/* Turns byte offsets into character offsets. Only the first one is counted from the start of the
 * file; the instructions of a function are close together, so each other one is counted from the
 * one before it. */
static void convert_offsets_to_chars(int32_t *offsets, int n, SrcFile *file) {
    int length = (int)file->len;
    int bytes = 0, chars = 0;      /* the previous offset in both units */
    for (int i = 0; i < n; i++) {
        int to = offsets[i];
        if (to < 0)
            to = 0;
        if (to > length)
            to = length;
        if (!i)
            chars = src_chars(file, to);
        else if (to >= bytes)
            chars += (int)utf8_count(file->text + bytes, (size_t)(to - bytes));
        else
            chars -= (int)utf8_count(file->text + to, (size_t)(bytes - to));
        bytes = to;
        offsets[i] = chars;
    }
}

/* n elements of a list of the compiler, kept with the program; NULL when there are none. */
static void *keep_list(Gen *g, const void *list, int n, size_t size) {
    if (!n)
        return NULL;
    void *copy = arena_alloc(g->ca, size * (size_t)n);
    memcpy(copy, list, size * (size_t)n);
    return copy;
}

/* Moves everything a compiled function needs from the arena of the compiler to its prototype. */
static Proto *finish_proto(Fs *f, Proto *p, int nargs) {
    Gen *g = f->g;
    SrcFile *file = f->file;
    p->nargs = nargs;
    p->nregs = f->max + 12;      /* room for a call at the last register, see verify.c */
    p->ncode = f->code.n;
    p->code = keep_list(g, f->code.v, f->code.n, sizeof *p->code);
    p->pos = keep_list(g, f->pos.v, f->code.n, sizeof *p->pos);
    if (g->c->is_macro)
        p->spans = f->spans.v;
    else if (g->c->k->classic && file && f->spans.n == p->ncode)
        p->ends = copy_range_ends(g, f);
    if (file && file->text && src_chars(file, (int)file->len) != (int)file->len)
        convert_offsets_to_chars(p->pos, p->ncode, file);
    p->ninline = f->inline_sites.n;
    p->inline_sites = keep_list(g, f->inline_sites.v, p->ninline, sizeof *p->inline_sites);
    p->nh = f->handlers.n;
    p->h = keep_list(g, f->handlers.v, p->nh, sizeof *p->h);
    p->nsites = f->sites.n;
    p->sites = keep_list(g, f->sites.v, p->nsites, sizeof *p->sites);
    p->ncap = f->caps.n;
    p->caps = keep_list(g, f->caps.v, p->ncap, sizeof *p->caps);
    if (file) {
        p->file = kept_file_for(g, p, file);
        p->hidden = file->is_std && p->file->quiet;
    }
    return p;
}

static int find_proto_index(const Gen *g, const Proto *p) {
    int i = 0;
    while (g->p->protos.v[i] != p)
        i++;
    return i;
}

/* The nearest constructor, or NULL when there is none. One that only sets the initial values of
 * fields and calls the parent's is made when nobody wrote it. */
static Proto *ctor_proto_for(Gen *g, Decl *d) {
    Class *class = class_for(g, d);
    if (class->ctor)
        return class->ctor;
    if (d->ctor && d->ctor->owner == d) {
        if (d->ctor->elide)
            return NULL;
        return class->ctor = proto_for(g, d->ctor);
    }
    Proto *parent = d->super ? ctor_proto_for(g, generic_class(g->c, d->super, d->pos)) : NULL;
    if (!has_field_inits(d))
        return class->ctor = parent;

    Proto *p = ANEW(g->ca, Proto);
    p->name = ATOM(g->c, "new");
    p->cls = d->path->s;
    if (parent) {
        p->tags = parent->tags;
        p->sig = parent->sig;
    }
    VPUSH(g->ca, &g->p->protos, p);
    class->ctor = p;
    Fs f = {.g = g, .has_this = true, .file = d->pos.f, .at = d->pos};
    int nargs = parent ? parent->nargs : 1;
    for (int i = 0; i < nargs; i++)
        alloc_reg(&f);
    emit_field_inits(&f, d);
    if (parent) {
        int base = f.top;
        for (int i = 0; i < nargs; i++)
            emit(&f, I_MOVE, alloc_reg(&f), i, 0);
        int index = require_u16(g, find_proto_index(g, parent), d->pos);
        emit(&f, I_CALLF, base, nargs, index);
    }
    emit(&f, I_RETN, 0, 0, 0);
    return finish_proto(&f, p, nargs);
}

/* ---- variables ---- */

/* A variable that is assigned and also used by a function inside. Both share a cell on the heap,
 * and the register holds the cell in place of the value. */
static bool lives_in_cell(Var *v) {
    return v->captured && v->mutated;
}

/* Has the variable a register in this very function? Else it is captured from one around it. */
static bool is_own_var(Fs *f, Var *v) {
    return v->owner_fs == f && v->reg >= 0;
}

static bool is_untyped(Fs *f, Type *t) {
    t = ty_follow(CC(f), t);
    return t->k == TY_DYN ||
           (t->k == TY_INST && (t->i.d == CC(f)->d_dynamic || t->i.d->k == D_PARAM));
}

/* Index of a captured value, "this" or v. The functions between the owner and f capture it too,
 * each from the one around it. */
static int upvalue_index_for(Fs *f, Var *v, bool is_this) {
    for (int i = 0; i < f->upvars.n; i++) {
        const UpVar *known = &f->upvars.v[i];
        if (is_this ? known->is_this : known->v == v && !known->is_this)
            return i;
    }
    if (!f->up)
        FAIL(CC(f), "INTERNAL", f->at, "Variable %s is not reachable", v ? v->name->s : "this");
    CapDesc capture = {0};
    if (is_this ? f->up->has_this : is_own_var(f->up, v)) {
        capture.idx = (uint16_t)(is_this ? 0 : v->reg);
    } else {
        capture.up = true;
        capture.idx = (uint16_t)upvalue_index_for(f->up, v, is_this);
    }
    UpVar upvar = {v, is_this};
    VPUSH(CA(CC(f)), &f->upvars, upvar);
    VPUSH(CA(CC(f)), &f->caps, capture);
    return f->upvars.n - 1;
}

/* Register holding the variable, or its cell. A new one when it is captured. */
static int load_var_home(Fs *f, Var *v) {
    if (is_own_var(f, v))
        return v->reg;
    int r = alloc_reg(f);
    emit(f, I_GETUP, r, upvalue_index_for(f, v, false), 0);
    return r;
}

/* Register holding the value. It may be the variable itself, see expr_reg(). */
static int load_var(Fs *f, Var *v) {
    int home = load_var_home(f, v);
    if (!lives_in_cell(v))
        return home;
    /* a captured cell was just loaded into a temporary, the value can take its place */
    int r = home == f->top - 1 && !is_own_var(f, v) ? home : alloc_reg(f);
    emit(f, I_CGET, r, home, 0);
    return r;
}

static void store_var(Fs *f, Var *v, int src) {
    int saved_top = f->top;
    int home = load_var_home(f, v);
    if (lives_in_cell(v))
        emit(f, I_CSET, home, src, 0);
    else if (home != src)
        emit(f, I_MOVE, home, src, 0);
    f->top = saved_top;
}

/* Gives the variable the next register, which stays allocated. */
static void emit_var_decl(Fs *f, Var *v, TExpr *init) {
    int r = alloc_reg(f);
    if (init && v->self_rec && lives_in_cell(v)) {
        /* a function that calls itself captures the cell, so that has to exist first */
        emit(f, I_NULL, r, 0, 0);
        emit(f, I_CELL, r, r, 0);
        v->owner_fs = f;
        v->reg = r;
        int saved_top = f->top;
        int value = expr_reg(f, init);
        emit(f, I_CSET, r, value, 0);
        f->top = saved_top;
        return;
    }
    if (init) {
        int locals = f->locals;
        emit_expr_into(f, init, r);
        if (v->is_inline)
            f->locals = locals;      /* only visible closures take a number */
    } else {
        emit(f, I_NULL, r, 0, 0);
    }
    if (lives_in_cell(v))
        emit(f, I_CELL, r, r, 0);
    v->owner_fs = f;
    v->reg = r;
}

/* Register holding "this": the first one, or a new one when it is captured. */
static int load_this(Fs *f) {
    if (f->has_this)
        return 0;
    int r = alloc_reg(f);
    emit(f, I_GETUP, r, upvalue_index_for(f, NULL, true), 0);
    return r;
}

/* ---- looking at expressions ---- */

/* Float, or with ints also Int. */
static bool is_number_type(Fs *f, Type *t, bool ints) {
    t = ty_follow(CC(f), t);
    if (t->k != TY_INST)
        return false;
    return t->i.d == CC(f)->t_float->i.d || (ints && t->i.d == CC(f)->t_int->i.d);
}

/* The number v as a literal, -0.0 for zero included. *is_float tells how it is written. */
static bool is_number_literal(TExpr *e, int v, bool *is_float) {
    while (e->k == X_PAREN)
        e = e->a;
    if (e->k == X_UNOP && e->op == OP_NEG && v == 0 && e->a->k == X_FLOAT)
        e = e->a;
    *is_float = e->k == X_FLOAT;
    return (e->k == X_INT && e->i == v) || (e->k == X_FLOAT && e->f == v);
}

/* Adding zero and multiplying by one are not carried out: null and minus zero come through
 * unchanged. The operand that is left, or NULL when the operation counts.
 *
 * A float constant needs an operand declared as Float, because it would turn an Int into one. An
 * addition needs a number at all: with a string it would be a concatenation. */
static TExpr *find_identity_operand(Fs *f, TExpr *e) {
    const int op = e->op;
    const bool shift = op == OP_SHL || op == OP_SHR;
    if (op != OP_ADD && op != OP_SUB && op != OP_MULT && !shift)
        return NULL;
    const int identity = op == OP_MULT ? 1 : 0;
    bool is_float;
    if ((op == OP_ADD || op == OP_MULT) && is_number_literal(e->a, identity, &is_float)) {
        if (op == OP_MULT && !is_float)
            return e->b;
        if (is_number_type(f, e->b->t, !is_float))
            return e->b;
    }
    if (!is_number_literal(e->b, identity, &is_float))
        return NULL;
    if (is_float)
        return !shift && is_number_type(f, e->a->t, false) ? e->a : NULL;
    return op != OP_ADD || is_number_type(f, e->a->t, true) ? e->a : NULL;
}

/* Without parentheses and casts that check nothing. */
static TExpr *skip_wrappers(TExpr *e) {
    while (e->k == X_PAREN || (e->k == X_CAST && !e->flag))
        e = e->a;
    return e;
}

/* Also without operations that change nothing: the expression that code is produced for. */
static TExpr *skip_identities(Fs *f, TExpr *e) {
    for (;;) {
        e = skip_wrappers(e);
        TExpr *operand = e->k == X_BINOP ? find_identity_operand(f, e) : NULL;
        if (!operand)
            return e;
        e = operand;
    }
}

static bool is_string_type(Fs *f, Type *t) {
    t = ty_under(CC(f), t);
    return t->k == TY_INST && t->i.d == CC(f)->t_string->i.d;
}

/* A number kept in a register of this function can be stepped in place with I_ADDI. */
static bool steps_in_place(Fs *f, TExpr *e) {
    if (e->k != X_LOCAL || e->v->stat || !is_own_var(f, e->v) || lives_in_cell(e->v))
        return false;
    Type *t = e->v->type;
    return !is_untyped(f, t) && ty_follow(CC(f), t)->k == TY_INST && !is_string_type(f, t);
}

/* x += 1 and x = x + 1 for such a number. */
static bool is_increment(Fs *f, TExpr *e) {
    if (e->op != OP_ASSIGN && e->op != (OP_ADD | OP_ASSIGN_OP))
        return false;
    TExpr *target = skip_identities(f, e->a), *step = skip_identities(f, e->b);
    if (!steps_in_place(f, target))
        return false;
    if (e->op == OP_ASSIGN) {
        if (step->k != X_BINOP || step->op != OP_ADD)
            return false;
        const TExpr *first = skip_identities(f, step->a);
        if (first->k != X_LOCAL || first->v != target->v)
            return false;
        step = skip_identities(f, step->b);
    }
    return step->k == X_INT && step->i == 1;
}

static bool is_assignment(const TExpr *e) {
    return e->k == X_BINOP && (e->op == OP_ASSIGN || e->op & OP_ASSIGN_OP);
}

static bool is_step_operator(const TExpr *e) {
    return e->k == X_UNOP && (e->op == OP_INCR || e->op == OP_DECR);
}

/* Could evaluating e change local v? Functions inside do not count: a variable that they assign
 * lives in a cell. */
static bool may_write_local(TExpr *e, Var *v) {
    if (!e)
        return false;
    if (is_assignment(e) || is_step_operator(e)) {
        const TExpr *target = skip_wrappers(e->a);
        if (target->k == X_LOCAL && target->v == v)
            return true;
    }
    if (e->k == X_CALL && e->flag == 1 && e->nargs) {
        /* a method of an abstract may assign "this" */
        const TExpr *receiver = skip_wrappers(e->args[0]);
        if (receiver->k == X_LOCAL && receiver->v == v)
            return true;
    }
    if (e->k == X_INT || e->k == X_STRING || e->k == X_LOCAL || e->k == X_FUNC)
        return false;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        if (may_write_local(iter_children(e, i), v))
            return true;
    }
    return false;
}

/* Like expr_reg() for an operand that must keep its value while "later" runs. */
static int expr_reg_stable(Fs *f, TExpr *e, TExpr *later) {
    const TExpr *inner = skip_identities(f, e);
    if (inner->k == X_LOCAL && !lives_in_cell(inner->v) && is_own_var(f, inner->v) &&
        inner->v->mutated && may_write_local(later, inner->v)) {
        int r = alloc_reg(f);
        emit(f, I_MOVE, r, inner->v->reg, 0);
        return r;
    }
    return expr_reg(f, e);
}

/* One step computes it and writes the result at its end, so that it may go to a variable at once.
 * Anything longer could fail half way or read the variable after it was overwritten. */
static bool writes_result_last(Fs *f, TExpr *e) {
    e = skip_identities(f, e);
    switch (e->k) {
    case X_INT:
    case X_STRING:
    case X_FLOAT:
    case X_NULL:
    case X_BOOL:
    case X_LOCAL:
        return true;
    case X_ENUM_PARAM:
        return skip_identities(f, e->a)->k == X_LOCAL;
    case X_ARRAY: {
        const TExpr *array = skip_identities(f, e->a), *index = skip_identities(f, e->b);
        return array->k == X_LOCAL && (index->k == X_LOCAL || index->k == X_INT);
    }
    default:
        return false;
    }
}

/* The instruction of a binary operator, 0 for those that are more than one instruction. */
static const int bin_ops[OP_ASSIGN_OP] = {
    [OP_ADD] = I_ADD, [OP_SUB] = I_SUB, [OP_MULT] = I_MUL, [OP_DIV] = I_DIV, [OP_MOD] = I_MOD,
    [OP_SHL] = I_SHL, [OP_SHR] = I_SHR, [OP_USHR] = I_USHR,
    [OP_AND] = I_AND, [OP_OR] = I_OR, [OP_XOR] = I_XOR,
    [OP_EQ] = I_EQ, [OP_NEQ] = I_NEQ,
    [OP_LT] = I_LT, [OP_LTE] = I_LTE, [OP_GT] = I_GT, [OP_GTE] = I_GTE,
};

/* dst = a op the value of right. A constant becomes part of the instruction when it fits: an Int
 * of 16 bits in the N forms, a Float among the first 65536 constants in the K forms. */
static void emit_binary(Fs *f, int op, int dst, int a, TExpr *right, Pos at) {
    static const int with_int[I_XOR + 1] = {
        [I_ADD] = I_ADDN, [I_SUB] = I_SUBN, [I_MUL] = I_MULN, [I_MOD] = I_MODN,
        [I_SHL] = I_SHLN, [I_SHR] = I_SHRN, [I_USHR] = I_USHRN,
        [I_AND] = I_ANDN, [I_OR] = I_ORN, [I_XOR] = I_XORN,
    };
    static const int with_float[I_XOR + 1] = {
        [I_ADD] = I_ADDK, [I_SUB] = I_SUBK, [I_MUL] = I_MULK, [I_DIV] = I_DIVK,
    };
    const TExpr *constant = skip_identities(f, right);
    int c = -1;
    if (op <= I_XOR && constant->k == X_INT && with_int[op]) {
        if (constant->i >= 0 && constant->i <= UINT16_MAX) {
            op = with_int[op];
            c = (int)constant->i;
        }
    } else if (op <= I_XOR && constant->k == X_FLOAT && with_float[op]) {
        int index = constant_index_for(f->g, FLOATV(constant->f));
        if (index <= UINT16_MAX) {
            op = with_float[op];
            c = index;
        }
    }
    if (c < 0)
        c = expr_reg(f, right);
    f->at = at;
    emit(f, op, dst, a, c);
}

/* A value that cannot fail or do anything on its own. Reading a field of the local "host" could
 * fail: it is the object whose absence is being looked for. */
static bool is_quiet(TExpr *e, Var *host) {
    e = skip_wrappers(e);
    switch (e->k) {
    case X_INT:
    case X_FLOAT:
    case X_STRING:
    case X_BOOL:
    case X_NULL:
    case X_THIS:
    case X_TYPE:
    case X_LOCAL:
    case X_FUNC:
    case X_REGEX:
        return true;
    case X_FIELD: {
        const TExpr *object = e->a ? skip_wrappers(e->a) : NULL;
        return !object || object->k == X_THIS || object->k == X_TYPE ||
               (object->k == X_LOCAL && object->v != host);
    }
    case X_BINOP:
        return !is_assignment(e) && is_quiet(e->a, host) && is_quiet(e->b, host);
    case X_OBJECT:
    case X_ARRAYDECL:
        for (int i = 0; i < e->nargs; i++) {
            if (!is_quiet(e->args[i], host))
                return false;
        }
        return true;
    default:
        return false;
    }
}

static bool is_statement_list(TExpr *e) {
    e = skip_wrappers(e);
    return e->k == X_BLOCK && e->nargs > 1;
}

/* An object is missed before anything else is evaluated: r, which holds the host of a field or
 * call, is tested ahead of the operands. Nobody can tell the difference when none of them does
 * anything, and Haxe itself computes operands with statements of their own first. */
static void emit_receiver_check(Fs *f, TExpr *host, int r, TExpr **operands, int n, Pos p) {
    host = skip_wrappers(host);
    if (host->k == X_THIS || host->k == X_NEW || host->k == X_STRING || host->k == X_ARRAYDECL ||
        host->k == X_OBJECT || host->k == X_TYPE)
        return;      /* never null */
    Var *local = host->k == X_LOCAL ? host->v : NULL;
    bool all_quiet = true;
    for (int i = 0; i < n; i++) {
        if (is_statement_list(operands[i]))
            return;
        all_quiet = all_quiet && is_quiet(operands[i], local);
    }
    if (all_quiet)
        return;
    f->at = p;
    emit(f, I_SOME, r, 0, 0);
}

/* Does evaluating it take statements of its own? Those come before the object that the value is
 * stored in is looked at. */
static bool has_statements(TExpr *e) {
    e = skip_wrappers(e);
    if (is_statement_list(e) || e->k == X_IF || e->k == X_SWITCH || e->k == X_TRY)
        return true;
    if (e->k == X_FUNC || e->k == X_BLOCK)
        return false;
    int n = child_count(e);
    for (int i = 0; i < n; i++) {
        TExpr *child = iter_children(e, i);
        if (child && has_statements(child))
            return true;
    }
    return false;
}

/* Could "later" assign the local at the start of a chain like host.x[i].y? */
static bool may_move_receiver(TExpr *host, TExpr *later) {
    host = skip_wrappers(host);
    if (host->k == X_LOCAL)
        return may_write_local(later, host->v);
    return (host->k == X_FIELD || host->k == X_ARRAY) && host->a &&
           may_move_receiver(host->a, later);
}

/* ---- places: what can be assigned ---- */

typedef enum PlaceKind { PL_VAR, PL_FIELD, PL_STATIC, PL_INDEX } PlaceKind;

/* The target of an assignment with its object and index already evaluated, so that a compound
 * assignment reads and writes the same place. The registers have to stay allocated until then. */
typedef struct Place {
    PlaceKind k;
    Var *v;          /* PL_VAR */
    int host;        /* PL_FIELD, PL_INDEX: register of the object */
    int idx;         /* PL_INDEX: register of the index */
    int site;        /* PL_FIELD */
    int glob;        /* PL_STATIC */
} Place;

static bool is_static_field(TExpr *e) {
    return e->k == X_FIELD && !e->a && e->fld;
}

/* Evaluates the parts of a target. later: the value that is computed between this and the store,
 * or NULL. assign: the place is written without being read. FAILs for anything else. */
static Place eval_place(Fs *f, TExpr *e, TExpr *later, bool assign) {
    e = skip_identities(f, e);
    if (e->k == X_LOCAL) {
        if (e->v->stat)
            return (Place){.k = PL_STATIC, .glob = global_index_for(f->g, e->v->stat)};
        return (Place){.k = PL_VAR, .v = e->v};
    }
    if (e->k == X_ARRAY) {
        Place p = {.k = PL_INDEX};
        TExpr *rest[2] = {e->b, later};
        TExpr index_and_later = {.k = X_ARRAYDECL};
        index_and_later.args = rest;
        index_and_later.nargs = 2;
        p.host = expr_reg_stable(f, e->a, &index_and_later);
        if (later)
            emit_receiver_check(f, e->a, p.host, rest, 2, e->pos);
        p.idx = expr_reg_stable(f, e->b, later);
        return p;
    }
    if (is_static_field(e))
        return (Place){.k = PL_STATIC, .glob = global_index_for(f->g, e->fld)};
    if (e->k == X_FIELD) {
        Place p = {.k = PL_FIELD};
        p.host = expr_reg_stable(f, e->a, later);
        if (assign && later && is_program_member(e->fld))
            emit_receiver_check(f, e->a, p.host, &later, 1, e->pos);
        p.site = add_access_site(f, e, e->fld ? runtime_name(f->g, e->fld) : e->s, true);
        if (assign && e->fld && !e->fld->owner)
            f->sites.v[p.site].nul = NUL_FIELD;
        return p;
    }
    FAIL(CC(f), "ASSIGN_TARGET", e->pos, "Invalid assign");
}

/* Register holding the value of the place, for a variable maybe its own. */
static int load_place(Fs *f, const Place *p) {
    if (p->k == PL_VAR)
        return load_var(f, p->v);
    int r = alloc_reg(f);
    if (p->k == PL_STATIC)
        emit_d(f, I_GETS, r, p->glob);
    else if (p->k == PL_FIELD)
        emit(f, I_GETF, r, p->host, p->site);
    else
        emit(f, I_GETI, r, p->host, p->idx);
    return r;
}

static void store_place(Fs *f, const Place *p, int src) {
    switch (p->k) {
    case PL_VAR:
        store_var(f, p->v, src);
        break;
    case PL_STATIC:
        emit_d(f, I_SETS, src, p->glob);
        break;
    case PL_FIELD:
        emit(f, I_SETF, p->host, src, p->site);
        break;
    case PL_INDEX:
        emit(f, I_SETI, p->host, p->idx, src);
        break;
    }
}

/* ---- conditions ---- */

/* 1 or 0 for a condition that is decided already, else -1. Macros are not optimized. */
static int known_condition(Fs *f, TExpr *e) {
    return constant_condition(CC(f), e);
}

/* On eval, a plain field store used as a value can stay inside the binary expression when the
 * right block is split into statements. A read of the same field, a call or a local mutation
 * forces a temporary instead. In particular, compound assignments must retain the old value. */
static bool is_independent_value(TExpr *e, TExpr *field) {
    e = skip_wrappers(e);
    switch (e->k) {
    case X_LOCAL:
        return !e->v->stat;
    case X_FIELD:
        return field && e->s != field->s && (!e->a || is_quiet(e->a, NULL));
    case X_INT:
    case X_FLOAT:
    case X_BOOL:
    case X_STRING:
    case X_NULL:
        return true;
    case X_BINOP:
        return !is_assignment(e) && is_independent_value(e->a, field) &&
               is_independent_value(e->b, field);
    default:
        return false;
    }
}

/* The field that e does nothing but assign, maybe in one branch of a condition, else NULL. */
static TExpr *find_plain_store(TExpr *e) {
    e = skip_wrappers(e);
    if (e->k == X_IF && e->c && is_independent_value(e->a, NULL)) {
        if (is_independent_value(e->b, NULL))
            return find_plain_store(e->c);
        if (is_independent_value(e->c, NULL))
            return find_plain_store(e->b);
    }
    if (e->k != X_BINOP || e->op != OP_ASSIGN)
        return NULL;
    TExpr *target = skip_wrappers(e->a);
    if (target->k != X_FIELD || (target->a && !is_quiet(target->a, NULL)))
        return NULL;
    return is_independent_value(e->b, target) ? target : NULL;
}

/* When left stores a field and right is a block that only stores the same field before its value,
 * the stores of the block run ahead of the whole operation, as they do on eval. Emits them and
 * returns the value of the block; in every other case returns right and emits nothing. */
static TExpr *emit_split_operand(Fs *f, TExpr *left, TExpr *right) {
    TExpr *block = skip_wrappers(right);
    if (CC(f)->is_macro || (block->k != X_BLOCK && block->k != X_IF))
        return right;
    const TExpr *stored = find_plain_store(left);
    if (!stored)
        return right;
    if (block->k == X_IF) {
        int choice = known_condition(f, block->a);
        if (choice < 0 || !block->c)
            return right;
        block = skip_wrappers(choice ? block->b : block->c);
    }
    if (block->k != X_BLOCK || block->nargs < 2 || block->flag2)
        return right;
    for (int i = 0; i < block->nargs - 1; i++) {
        TExpr *step = skip_wrappers(block->args[i]);
        if (step->k == X_VAR && step->a && !step->v->stat)
            step = step->a;
        const TExpr *target = find_plain_store(step);
        if (!target || target->fld != stored->fld || target->s != stored->s)
            return right;
    }
    for (int i = 0; i < block->nargs - 1; i++)
        emit_stmt(f, block->args[i]);
    return block->args[block->nargs - 1];
}

/* Nothing after it in a block is reached. */
static bool leaves_block(Fs *f, const TExpr *e) {
    return !CC(f)->is_macro &&
           (e->k == X_RETURN || e->k == X_THROW || e->k == X_BREAK || e->k == X_CONTINUE);
}

static bool is_comparison(const TExpr *e) {
    return e->k == X_BINOP && e->op >= OP_EQ && e->op <= OP_LTE;
}

/* The first half of "compare and jump in one step". The caller has to add the I_JT or I_JF right
 * behind it: vm.c runs both as one, so nothing may come between them or jump to the second.
 * ORDER OP: the forms are found by their distance, so the comparisons have the same
 * order in I_EQ.., I_EQT.., I_EQNT.., I_EQF.. and I_EQNF... */
static int emit_fused_comparison(Fs *f, TExpr *e, bool when) {
    int a = expr_reg_stable(f, e->a, e->b);
    int op = bin_ops[e->op] - I_EQ + (when ? I_EQT : I_EQF);
    const TExpr *right = skip_identities(f, e->b);
    if (right->k == X_INT) {
        f->at = e->pos;
        emit_d(f, op + (I_EQNT - I_EQT), a, right->i);
    } else {
        int b = expr_reg(f, e->b);
        f->at = e->pos;
        emit(f, op, 0, a, b);
    }
    return a;
}

/* && and ||. The right side only runs when the left one does not decide. */
static void emit_jump_if_logical(Fs *f, TExpr *e, bool when, Jumps *out) {
    bool and = e->op == OP_BOOL_AND;
    bool deciding = !and;      /* the value of the left side that is the result at once */
    if (known_condition(f, e->a) == deciding) {
        if (deciding == when)
            emit_jump(f, I_JMP, 0, out);
    } else if (deciding == when) {
        emit_jump_if(f, e->a, when, out);
        emit_jump_if(f, e->b, when, out);
    } else {
        Jumps skip = {0};
        emit_jump_if(f, e->a, !when, &skip);
        emit_jump_if(f, e->b, when, out);
        patch_jumps_here(f, &skip);
    }
}

/* Goes to out when the condition is "when", else on with the next instruction. */
static void emit_jump_if(Fs *f, TExpr *e, bool when, Jumps *out) {
    Pos saved_at = f->at;
    if (e->pos.f)
        f->at = e->pos;
    e = skip_identities(f, e);
    int saved_top = f->top;
    if (e->k == X_BOOL) {
        if ((e->i != 0) == when)
            emit_jump(f, I_JMP, 0, out);
    } else if (e->k == X_UNOP && e->op == OP_NOT) {
        emit_jump_if(f, e->a, !when, out);
    } else if (e->k == X_BINOP && (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR)) {
        emit_jump_if_logical(f, e, when, out);
    } else if (e->k == X_BINOP && (e->op == OP_EQ || e->op == OP_NEQ) &&
               skip_identities(f, e->b)->k == X_NULL) {
        int r = expr_reg(f, e->a);
        emit_jump(f, (e->op == OP_EQ) == when ? I_JNULL : I_JNNULL, r, out);
    } else if (e->k == X_BLOCK && e->nargs) {
        for (int i = 0; i < e->nargs - 1; i++)
            emit_stmt(f, e->args[i]);
        emit_jump_if(f, e->args[e->nargs - 1], when, out);
    } else {
        int r;
        if (is_comparison(e)) {
            r = emit_fused_comparison(f, e, when);
        } else if (e->k == X_ENUM_IS) {
            int index;
            r = expr_reg(f, e->a);
            ctor_for(f->g, e->fld, &index);
            emit(f, when ? I_ENUMT : I_ENUMF, e->flag, r, index);
        } else {
            r = expr_reg(f, e);
        }
        emit_jump(f, when ? I_JT : I_JF, r, out);
    }
    f->top = saved_top;
    f->at = saved_at;
}

/* ---- calls ---- */

/* The arguments go to the next registers, one after the other. */
static void emit_args(Fs *f, TExpr **args, int n) {
    for (int i = 0; i < n; i++) {
        int r = alloc_reg(f);
        emit_expr_into(f, args[i], r);
        f->top = r + 1;
    }
}

/* Abstract methods that assign "this" receive a cell and the result is written back. */
static bool modifies_this(TExpr *e) {
    return e->k == X_CALL && e->flag == 1 && e->a->k == X_FIELD && e->a->fld &&
           e->a->fld->flags & FF_MOD_THIS && e->nargs;
}

/* May eval_place() be asked about it? */
static bool is_place(TExpr *e) {
    e = skip_wrappers(e);
    if (e->k == X_LOCAL || e->k == X_ARRAY)
        return true;
    return e->k == X_FIELD && e->flag != FA_ENUM && !(e->fld && e->fld->kind == F_METHOD);
}

/* Is it "this" of the method that is compiled for one class? */
static bool is_special_this(Fs *f, TExpr *e) {
    e = skip_wrappers(e);
    return f->special && e->k == X_LOCAL && e->v == f->special->f->expr->fn->args[0].v;
}

static bool has_inlines(Compiler *c, Decl *d) {
    for (; d; d = d->super ? d->super->i.d : NULL) {
        ensure(c, d, PH_FIELDS);
        for (int i = 0; i < d->fields.n; i++) {
            if (d->fields.v[i]->kind == F_METHOD && d->fields.v[i]->meth == M_INLINE)
                return true;
        }
    }
    return false;
}

/* The class that "this" stands for in a call of an inline method of a multi type abstract, or NULL
 * when the call only knows what the abstract is declared with. */
static Type *find_special_class(Fs *f, TExpr *e, const Field *method) {
    Compiler *c = CC(f);
    if (e->flag != 1 || !e->nargs || method->meth != M_INLINE || !(method->flags & FF_IMPL) ||
        method->flags & (FF_MOD_THIS | FF_OVERLOAD) || TEMPLATE_F(method))
        return NULL;
    const Decl *owner = method->owner;
    if (!owner || !(owner->flags & DF_MULTITYPE) || owner->flags & DF_STD)
        return NULL;
    if (!method->expr || method->expr->k != X_FUNC || !method->expr->fn->nargs)
        return NULL;

    TExpr *self = skip_wrappers(e->args[0]);
    if (is_special_this(f, self) && f->special->f->owner == owner)
        return f->special->as;
    if (self->k == X_LOCAL && !strcmp(self->v->name->s, "this"))
        return NULL;
    Type *t = ty_follow(c, e->args[0]->t);
    if (t->k != TY_INST || t->i.d != owner)
        return NULL;
    /* choosing the class must not decide types that are still open */
    int mark = trail_mark(c);
    Type *as = multi_type(c, t, NULL);
    trail_undo(c, mark);
    if (!as || as->k != TY_INST || as->i.d->k != D_CLASS || TEMPLATE(as->i.d))
        return NULL;
    return has_inlines(c, as->i.d) ? as : NULL;
}

/* The function to call for a method of an abstract. An inline one sees the receiver as it is known
 * here: when that is a multi type abstract, "this" stands for the class its parameters choose. */
static int impl_proto_index_for(Fs *f, TExpr *e, Field *method) {
    Gen *g = f->g;
    const int plain = proto_index_for(g, method);      /* types the body before specializing */
    Type *as = find_special_class(f, e, method);
    if (!as)
        return plain;
    for (int i = 0; i < g->specials.n; i++) {
        const Special *known = g->specials.v[i];
        if (known->f == method && known->as->i.d == as->i.d)
            return known->id;
    }
    const Proto *general = g->p->protos.v[plain];
    Proto *p = ANEW(g->ca, Proto);
    p->name = general->name;
    p->cls = general->cls;
    p->nargs = general->nargs;
    p->is_method = general->is_method;
    p->rest = general->rest;
    p->tags = general->tags;
    p->ret = general->ret;
    p->sig = general->sig;
    VPUSH(g->ca, &g->p->protos, p);
    Special *special = ANEW(CA(g->c), Special);
    *special = (Special){method, as, require_u16(g, g->p->protos.n - 1, method->pos)};
    VPUSH(CA(g->c), &g->specials, special);
    return special->id;
}

/* The inline method behind a call through what the abstract is declared with, NULL when there is
 * none. */
static Field *find_special_target(Fs *f, TExpr *callee, int nargs) {
    Compiler *c = CC(f);
    if (!callee->a || !is_special_this(f, callee->a))
        return NULL;
    if (callee->fld->owner && callee->fld->owner->k != D_INTERFACE)
        return NULL;
    Type *owner = NULL;
    Field *method = class_field(c, f->special->as, callee->fld->name, &owner);
    if (!method || method->kind != F_METHOD || method->meth != M_INLINE ||
        method->flags & (FF_OVERLOAD | FF_ABSTRACT) || TEMPLATE_F(method))
        return NULL;
    if (!method->owner || method->owner->k != D_CLASS || TEMPLATE(method->owner))
        return NULL;
    if (c->is_macro)
        type_field_body(c, method);
    const Type *t = ty_follow(c, field_type(c, method));
    if (!method->expr || method->expr->k != X_FUNC || t->k != TY_FUN || nargs > t->fn.n)
        return NULL;
    return method;
}

/* An inline local function that leaves a loop around its call: the body stands right here, so that
 * break and continue can jump. The result and the parameters take the next registers. */
static int emit_expansion(Fs *f, TExpr *e, TFunc *fn) {
    Expansion x = {.up = f->expansion, .dst = alloc_reg(f)};
    for (int i = 0; i < fn->nargs; i++) {
        TExpr *default_value = fn->args[i].def;
        int r = alloc_reg(f);
        if (i < e->nargs)
            emit_expr_into(f, e->args[i], r);
        else
            emit(f, I_NULL, r, 0, 0);
        if (default_value && default_value->k != X_NULL) {
            Jumps given = {0};
            emit_jump(f, I_JNNULL, r, &given);
            emit_expr_into(f, default_value, r);
            patch_jumps_here(f, &given);
        }
    }
    for (int i = 0; i < fn->nargs; i++) {
        Var *v = fn->args[i].v;
        v->reg = x.dst + 1 + i;
        v->owner_fs = f;
        if (lives_in_cell(v))
            emit(f, I_CELL, v->reg, v->reg, 0);
    }
    f->expansion = &x;
    emit_stmt(f, fn->body);
    f->expansion = x.up;
    emit(f, I_NULL, x.dst, 0, 0);      /* the end was reached without a return */
    patch_jumps_here(f, &x.end);
    f->top = x.dst + 1;
    return x.dst;
}

/* See modifies_this(). The method gets a cell with the value; what is in it afterwards goes back
 * to where the value came from, when that can be assigned at all. */
static int emit_modifying_call(Fs *f, TExpr *e, Field *method, TExpr *inlined) {
    TExpr *receiver = e->args[0];
    TExpr **args = e->args + 1;
    const int nargs = e->nargs - 1;
    int cell = alloc_reg(f);
    Place place = {0};
    bool write_back = is_place(receiver);
    if (write_back) {
        TExpr rest = {.k = X_ARRAYDECL, .args = args, .nargs = nargs};
        place = eval_place(f, receiver, &rest, false);
        int value = load_place(f, &place);
        emit(f, I_CELL, cell, value, 0);
    } else {
        emit_expr_into(f, receiver, cell);
        emit(f, I_CELL, cell, cell, 0);
    }
    int base = alloc_reg(f);
    emit(f, I_MOVE, base, cell, 0);
    emit_args(f, args, nargs);
    reserve_regs(f, base + e->nargs + 2);
    emit_call_insn(f, I_CALLF, base, e->nargs, proto_index_for(f->g, method), inlined);
    f->top = base + 1;
    if (write_back) {
        int value = alloc_reg(f);
        emit(f, I_CGET, value, cell, 0);
        store_place(f, &place, value);
    }
    emit(f, I_MOVE, cell, base, 0);
    f->top = cell + 1;
    return cell;
}

static int emit_super_call(Fs *f, TExpr *e, const TExpr *callee) {
    Gen *g = f->g;
    int base = alloc_reg(f);
    int self = load_this(f);
    emit(f, I_MOVE, base, self, 0);
    f->top = base + 1;
    emit_args(f, e->args, e->nargs);
    Proto *ctor = ctor_proto_for(g, generic_class(g->c, callee->t, e->pos));
    if (ctor) {
        int index = require_u16(g, find_proto_index(g, ctor), e->pos);
        emit(f, I_CALLF, base, e->nargs + 1, index);
    }
    f->top = base + 1;
    return base;
}

static int emit_enum_value(Fs *f, TExpr *e, Field *ctor) {
    int index;
    ctor_for(f->g, ctor, &index);
    int base = alloc_reg(f);
    f->top = base;      /* the value replaces the first argument */
    emit_args(f, e->args, e->nargs);
    f->top = base + 1;
    emit(f, I_MKENUM, base, e->nargs, index);
    return base;
}

/* A static method, or a method of an abstract with its receiver as the first argument. */
static int emit_static_call(Fs *f, TExpr *e, Field *method, TExpr *inlined) {
    Gen *g = f->g;
    /* A constant may reach Math through a static inline function. */
    if (!g->c->is_macro && method->owner &&
        (method->meth == M_INLINE || same_type_path(method->owner, "Math"))) {
        const TExpr *value = fold_const(g->c, e);
        if (value && value->k == X_INT) {
            int r = alloc_reg(f);
            emit_d(f, I_INT, r, value->i);
            return r;
        }
    }
    int base = f->top;
    emit_args(f, e->args, e->nargs);
    reserve_regs(f, base + 1);
    emit_call_insn(f, I_CALLF, base, e->nargs, impl_proto_index_for(f, e, method), inlined);
    f->top = base + 1;
    return base;
}

static int emit_method_call(Fs *f, TExpr *e, TExpr *callee, TExpr *inlined) {
    Gen *g = f->g;
    Field *method = callee->fld;
    const int nargs = e->nargs;
    int base = alloc_reg(f);
    Field *special = find_special_target(f, callee, nargs);
    if (special) {
        /* inlined, so nothing asks for an object */
        emit_expr_into(f, callee->a, base);
        f->top = base + 1;
        emit_args(f, e->args, nargs);
        f->at = e->pos;
        emit_call_insn(f, I_CALLF, base, nargs + 1, proto_index_for(g, special), e);
    } else if (callee->flag2 == CALL_SUPER) {
        /* super.method(): always the one of the parent */
        int self = load_this(f);
        emit(f, I_MOVE, base, self, 0);
        f->top = base + 1;
        emit_args(f, e->args, nargs);
        emit_call_insn(f, I_CALLF, base, nargs + 1, proto_index_for(g, method), inlined);
    } else {
        emit_expr_into(f, callee->a, base);
        f->top = base + 1;
        emit_receiver_check(f, callee->a, base, e->args, nargs, e->pos);
        emit_args(f, e->args, nargs);
        f->at = e->pos;
        /* inline methods are known up front, even without an object */
        if (method->meth == M_INLINE && method->expr &&
            (!(method->flags & FF_OVERLOAD) || is_only_inlined(method)) &&
            method->owner->k == D_CLASS) {
            emit_call_insn(f, I_CALLF, base, nargs + 1, proto_index_for(g, method), inlined);
        } else {
            int site = add_site(f, runtime_name(g, method));
            f->sites.v[site].want = sole_owner_name(g, method, true);
            emit_call_insn(f, I_CALLM, base, nargs, site, inlined);
        }
    }
    f->top = base + 1;
    return base;
}

/* A call of a field that is no method: the member is looked up at run time. */
static int emit_member_call(Fs *f, TExpr *e, TExpr *callee) {
    int base = alloc_reg(f);
    emit_expr_into(f, callee->a, base);
    f->top = base + 1;
    if (!callee->fld || callee->fld->owner)
        emit_receiver_check(f, callee->a, base, e->args, e->nargs, e->pos);
    emit_args(f, e->args, e->nargs);
    f->at = e->pos;
    Atom *name = callee->fld ? runtime_name(f->g, callee->fld) : callee->s;
    emit(f, I_CALLM, base, e->nargs, add_site(f, name));
    f->top = base + 1;
    return base;
}

/* Every kind of call. The function or receiver, the arguments and the result share a window that
 * starts at the first free register; that register is returned and stays allocated. */
static int emit_call_expr(Fs *f, TExpr *e) {
    TExpr *callee = skip_identities(f, e->a);
    bool local_inline = callee->k == X_LOCAL && callee->v->is_inline;
    if (local_inline && callee->v->inl && callee->v->inl->jumps)
        return emit_expansion(f, e, callee->v->inl);

    Field *field = callee->k == X_FIELD ? callee->fld : NULL;
    bool method_inline = field && field->kind == F_METHOD &&
                         (field->meth == M_INLINE || callee->flag2 == CALL_INLINE);
    TExpr *inlined = local_inline || method_inline ? e : NULL;

    if (modifies_this(e))
        return emit_modifying_call(f, e, field, inlined);
    if (callee->k == X_SUPER)
        return emit_super_call(f, e, callee);
    if (field && callee->flag == FA_ENUM)
        return emit_enum_value(f, e, field);
    if (field && is_method_field(field)) {
        if (!callee->a)
            return emit_static_call(f, e, field, inlined);
        return emit_method_call(f, e, callee, inlined);
    }
    if (callee->k == X_FIELD && callee->a)
        return emit_member_call(f, e, callee);

    /* a function value */
    int base = alloc_reg(f);
    emit_expr_into(f, callee, base);
    f->top = base + 1;
    emit_args(f, e->args, e->nargs);
    f->at = e->pos;
    emit_call_insn(f, I_CALL, base, e->nargs, 0, inlined);
    f->top = base + 1;
    return base;
}

/* ---- new objects, structures and closures ---- */

/* Concrete class behind "new" on a multi type abstract. *via receives the @:to function that was
 * chosen. FAILs when no function takes the parameters. */
static Decl *resolve_multitype_class(Gen *g, Type *t, Pos p, Field **via) {
    Compiler *c = g->c;
    t = ty_follow(c, t);
    Decl *d = t->i.d;
    const Type *chosen = multi_type(c, t, via);
    if (chosen)
        return chosen->k == TY_INST ? chosen->i.d : NULL;
    Type *under = ty_apply(c, &d->params, t->i.p, d->under);
    c->pr_monos.n = 0;
    if (d->params.n && ty_follow(c, t->i.p[0])->k == TY_MONO)
        FAIL(c, "ABSTRACT_TYPE", p,
             "Type parameters of multi type abstracts must be known (for %s)", ty_str(c, under));
    FAIL(c, "ABSTRACT_TYPE", p, "Abstract %s has no @:to function that accepts %s", decl_str(d),
         ty_str(c, under));
}

/* Returns the register of the object, the next free one. */
static int emit_new(Fs *f, TExpr *e) {
    Gen *g = f->g;
    Compiler *c = g->c;
    Decl *d = e->owner;
    if (!d)
        FAIL(c, "UNSUPPORTED", e->pos, "Cannot construct an unspecialized type parameter");
    int base = alloc_reg(f);
    if (d->flags & DF_MULTITYPE) {
        Field *via = NULL;
        bool of_library = (d->flags & DF_STD) != 0;
        d = resolve_multitype_class(g, e->t, e->pos, &via);
        if (!of_library) {
            /* the chosen conversion builds the instance from the constructor arguments */
            TExpr **args = arena_alloc(CA(c), sizeof *args * (size_t)(e->nargs + 1));
            args[0] = tx_null(c, e->pos);
            for (int i = 0; i < e->nargs; i++)
                args[i + 1] = e->args[i];
            TExpr *convert = tx_static(c, via, e->pos);
            emit_expr_into(f, tx_call(c, convert, args, e->nargs + 1, e->t, e->pos), base);
            return base;
        }
    }
    if (d == c->d_array) {
        emit(f, I_ARR, base, 0, 0);
        return base;
    }
    if (d == c->d_string) {
        emit_expr_into(f, e->args[0], base);
        return base;
    }
    ctor_proto_for(g, d);
    f->top = base + 1;
    emit_args(f, e->args, e->nargs);
    f->at = e->pos;
    emit(f, I_NEW, base, e->nargs, class_index_for(g, class_for(g, d), e->pos));
    f->top = base + 1;
    return base;
}

/* The field names of a structure. Only the latest shapes are compared: a program with very many
 * may get one twice, which is harmless. */
static int shape_index_for(Gen *g, Atom **names, int n, Pos p) {
    const size_t size = sizeof *names * (size_t)n;
    for (int i = g->p->shapes.n - 1; i >= 0 && i > g->p->shapes.n - 200; i--) {
        const Shape *known = &g->p->shapes.v[i];
        if (known->n == n && (!n || !memcmp(known->names, names, size)))
            return i;
    }
    Shape shape = {n, arena_alloc(g->ca, sizeof *names * (size_t)(n + 1))};
    if (n)
        memcpy(shape.names, names, size);
    VPUSH(g->ca, &g->p->shapes, shape);
    return require_u16(g, g->p->shapes.n - 1, p);
}

static void emit_type_ref(Fs *f, Decl *d, int dst) {
    emit_d(f, I_K, dst, constant_index_for(f->g, OBJV(class_for(f->g, d))));
}

/* Compiles the function at once, because it decides what this one has to capture. */
static void emit_closure(Fs *f, TExpr *e, int dst) {
    Gen *g = f->g;
    Fs inner = {.special = f->special, .file = e->pos.f, .at = e->pos};
    Proto *p = compile_function(g, f, e->fn, &inner, false, NULL);
    p->cls = "";
    VPUSH(g->ca, &g->p->protos, p);
    emit_d(f, I_CLOSURE, dst, g->p->protos.n - 1);
}

/* A function (a0, a1, ..) -> callee(a0, a1, ..) with these parameters. It stands for a constructor
 * or a method of the parent that is used as a value: neither exists as an object. */
static void emit_forwarder(Fs *f, TExpr *callee, Var **params, int n, Type *result, int dst) {
    Compiler *c = CC(f);
    TExpr *call = tx(c, X_CALL, result, callee->pos);
    call->a = callee;
    call->nargs = n;
    call->args = arena_alloc(CA(c), sizeof *call->args * (size_t)(n + 1));
    TFunc *fn = ANEW(CA(c), TFunc);
    fn->nargs = n;
    fn->args = arena_alloc(CA(c), sizeof *fn->args * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
        fn->args[i].v = params[i];
        call->args[i] = tx(c, X_LOCAL, params[i]->type, callee->pos);
        call->args[i]->v = params[i];
    }
    fn->body = tx(c, X_RETURN, c->t_dyn, callee->pos);
    fn->body->a = call;
    TExpr *function = tx(c, X_FUNC, callee->t, callee->pos);
    function->fn = fn;
    emit_closure(f, function, dst);
}

/* ---- switch ---- */

/* A case is a condition over a local that holds the subject. Many constants are looked up at once
 * instead of being compared in turn: the table leads to the first case that may take the value,
 * which asks again when its pattern wants more than the constant. */

/* One constant that a case starts by asking for: is this local equal to it? */
typedef struct CaseTest {
    TExpr *subject;
    int kind;          /* X_INT, X_STRING or X_ENUM_IS */
    TExpr *constant;
} CaseTest;

typedef struct CaseTests {
    CaseTest *v;
    int n, cap;
} CaseTests;

/* Adds the constants that decide whether e can hold. False when it depends on anything else, then
 * the caller has to drop what was added. *more is set when e asks for more than the constant. */
static bool collect_case_tests(Fs *f, TExpr *e, CaseTests *out, bool *more) {
    e = skip_identities(f, e);
    if (e->k == X_BINOP && e->op == OP_BOOL_AND) {
        *more = true;
        return collect_case_tests(f, e->a, out, more);
    }
    if (e->k == X_BINOP && e->op == OP_BOOL_OR)
        return collect_case_tests(f, e->a, out, more) && collect_case_tests(f, e->b, out, more);

    if (e->k != X_ENUM_IS && (e->k != X_BINOP || e->op != OP_EQ))
        return false;
    TExpr *subject = skip_identities(f, e->a);
    if (subject->k != X_LOCAL)
        return false;
    TExpr *constant = e->k == X_ENUM_IS ? e : skip_identities(f, e->b);
    bool fits = constant->k == X_ENUM_IS || constant->k == X_INT ||
                (constant->k == X_STRING && constant->s->len <= TABLE_TEXT);
    if (!fits)
        return false;
    /* one table is for one variable and one kind of constant */
    if (out->n && (out->v[0].subject->v != subject->v || out->v[0].kind != constant->k))
        return false;
    CaseTest test = {subject, constant->k, constant};
    VPUSH(CA(CC(f)), out, test);
    return true;
}

/* The jumps of I_TABI, I_TABS or I_TABE, see OpCode in vm.h. Cases are numbered as in the switch,
 * e->ncases stands for the default. */
typedef struct JumpTable {
    int start;         /* index of the first instruction behind the lookup, -1 without a table */
    int places;
    bool pairs;        /* I_TABS: every other instruction is a jump, the rest are texts */
    int *to;           /* the case of each place */
    int miss;          /* the case for values that are not in the table */
    bool *whole;       /* the constant is all that the case asks for */
} JumpTable;

static const JumpTable no_table = {.start = -1};

/* The questions of the cases in front of the first one that cannot take part. case_of gives the
 * case of each question. Returns the number of these cases. */
static int collect_table_cases(Fs *f, TExpr *e, CaseTests *all, int **case_of, bool *whole) {
    int cap = 0;
    for (int i = 0; i < e->ncases; i++) {
        const int before = all->n;
        bool more = false;
        whole[i] = false;
        /* the rest of an && follows behind it, see emit_case_test() */
        TExpr *first = skip_identities(f, e->cases[i].vals[0]);
        while (first->k == X_BINOP && first->op == OP_BOOL_AND)
            first = skip_identities(f, first->a);
        if (!collect_case_tests(f, first, all, &more)) {
            all->n = before;
            return i;
        }
        whole[i] = !more;
        if (all->n > cap) {
            cap = all->n * 2 + 8;
            int *grown = arena_alloc(CA(CC(f)), sizeof *grown * (size_t)cap);
            if (before)
                memcpy(grown, *case_of, sizeof *grown * (size_t)before);
            *case_of = grown;
        }
        for (int k = before; k < all->n; k++)
            (*case_of)[k] = i;
    }
    return e->ncases;
}

/* What the lookup instruction gets: a place for every number from "first" on, for every
 * constructor of an enum, or 1 << bits places for texts. */
typedef struct TableLayout {
    int op;
    int b;             /* first number, any constructor of the enum, or bits */
    int places;
} TableLayout;

/* False when the table would be too large or the first number does not fit the instruction. */
static bool lay_out_table(Fs *f, const CaseTests *all, TableLayout *out) {
    const int kind = all->v[0].kind;
    if (kind == X_INT) {
        int64_t lo = all->v[0].constant->i, hi = lo;
        for (int i = 1; i < all->n; i++) {
            int32_t value = all->v[i].constant->i;
            if (value < lo)
                lo = value;
            if (value > hi)
                hi = value;
        }
        if (hi - lo >= 4 * (int64_t)all->n + 16 || hi - lo >= 4096)
            return false;
        if (lo < INT16_MIN || lo > INT16_MAX)
            return false;
        *out = (TableLayout){I_TABI, (int)lo, (int)(hi - lo) + 1};
        return true;
    }
    if (kind == X_ENUM_IS) {
        int places = 0, index;
        for (int i = 0; i < all->n; i++) {
            const Ctor *ctor = ctor_for(f->g, all->v[i].constant->fld, &index);
            if (ctor->index >= places)
                places = ctor->index + 1;
        }
        ctor_for(f->g, all->v[0].constant->fld, &index);
        *out = (TableLayout){I_TABE, index, places};
        return places <= 4096;
    }
    int bits = 0;
    while ((1 << bits) < all->n * 2) {
        if (++bits > 12)
            return false;
    }
    *out = (TableLayout){I_TABS, bits, 1 << bits};
    return true;
}

/* The place of a constant. Texts get the first free one from their hash on; texts holds the
 * constant index at each place, -1 for free. find_table_target() in vm.c searches the same way. */
static int find_table_place(Fs *f, const TableLayout *layout, const TExpr *constant, int *texts) {
    if (layout->op == I_TABI)
        return constant->i - layout->b;
    if (layout->op == I_TABE) {
        int index;
        return ctor_for(f->g, constant->fld, &index)->index;
    }
    const Value text = str_atom(f->g->vm, constant->s);
    const int index = constant_index_for(f->g, text);
    const int mask = layout->places - 1;
    int place = (int)(str_hash(AS(Str, text)) & (uint32_t)mask);
    while (texts[place] >= 0 && texts[place] != index)
        place = (place + 1) & mask;
    texts[place] = index;
    return place;
}

/* Emits the lookup with open jumps, or nothing at all when comparing is as good. */
static JumpTable emit_jump_table(Fs *f, TExpr *e) {
    Compiler *c = CC(f);
    CaseTests all = {0};
    int *case_of = NULL;
    bool *whole = arena_alloc(CA(c), (size_t)e->ncases + 1);
    const int miss = collect_table_cases(f, e, &all, &case_of, whole);
    /* a few numbers are compared faster than looked up */
    if (all.n < 5 || (all.n < 10 && all.v[0].kind != X_STRING))
        return no_table;
    whole[miss] = false;
    TableLayout layout;
    if (!lay_out_table(f, &all, &layout))
        return no_table;

    const int places = layout.places;
    const bool pairs = layout.op == I_TABS;
    int *texts = NULL;
    if (pairs) {
        texts = arena_alloc(CA(c), sizeof *texts * (size_t)places);
        for (int i = 0; i < places; i++)
            texts[i] = -1;
    }
    JumpTable table = {.places = places, .pairs = pairs, .miss = miss, .whole = whole};
    table.to = arena_alloc(CA(c), sizeof *table.to * (size_t)places);
    for (int i = 0; i < places; i++)
        table.to[i] = miss;
    /* backwards, so that the first case with a constant wins */
    for (int i = all.n - 1; i >= 0; i--) {
        int place = find_table_place(f, &layout, all.v[i].constant, texts);
        table.to[place] = case_of[i];
    }

    const int subject = expr_reg(f, all.v[0].subject);
    emit(f, layout.op, subject, layout.b, pairs ? 0 : places);
    table.start = f->code.n;
    for (int i = 0; i < places; i++) {
        if (pairs && texts[i] < 0)
            emit_d(f, I_NOP, 0, 0);
        else if (pairs)
            emit_d(f, I_K, 0, texts[i]);
        emit_d(f, I_JMP, 0, 0);
    }
    emit_d(f, I_JMP, 0, 0);
    return table;
}

/* Leads the places of case i to the next instruction. Called twice for each case, in front of its
 * first question and behind it (after_test): only a case that the constant decides completely can
 * be entered behind the question. */
static void patch_table_case(Fs *f, const JumpTable *table, int i, bool after_test) {
    if (table->start < 0)
        return;
    const bool skips_test = i <= table->miss && table->whole[i];
    if (skips_test != after_test)
        return;
    const int here = f->code.n;
    const int stride = table->pairs ? 2 : 1;
    for (int k = 0; k < table->places; k++) {
        if (table->to[k] == i)
            f->code.v[table->start + stride * k + stride - 1].u.d = here;
    }
    if (table->miss == i)
        f->code.v[table->start + stride * table->places].u.d = here;
}

/* The condition of a case; the table may lead past the first of its questions. */
static void emit_case_test(Fs *f, TExpr *e, const TCase *k, const JumpTable *table, int i,
                           Jumps *no) {
    const TExpr *inner = skip_identities(f, e);
    if (inner->k == X_BINOP && inner->op == OP_BOOL_AND) {
        emit_case_test(f, inner->a, k, table, i, no);
        emit_jump_if(f, inner->b, false, no);
        return;
    }
    emit_jump_if(f, e, false, no);
    patch_table_case(f, table, i, true);
    for (int j = 1; j < k->n; j++)
        emit_stmt(f, k->vals[j]);      /* names the rest gives values to */
}

/* e as a value in dst, or with want_value false only for its effects. */
static void emit_branch(Fs *f, TExpr *e, int dst, bool want_value) {
    if (want_value)
        emit_expr_into(f, e, dst);
    else
        emit_stmt(f, e);
}

/* The cases are asked in their order. TCase.vals[0] is the condition, the others declare the names
 * that it gives values to. */
static void emit_switch(Fs *f, TExpr *e, int dst, bool want_value) {
    TExpr *body;
    if (constant_case(CC(f), e, &body)) {
        if (body)
            emit_branch(f, body, dst, want_value);
        else if (want_value)
            emit(f, I_NULL, dst, 0, 0);
        return;
    }
    int saved_top = f->top;
    Jumps end = {0};
    const JumpTable table = emit_jump_table(f, e);
    f->top = saved_top;
    for (int i = 0; i < e->ncases; i++) {
        const TCase *k = &e->cases[i];
        patch_table_case(f, &table, i, false);
        const bool enters_behind_test = table.start >= 0 && i <= table.miss && table.whole[i];
        Jumps next = {0};
        if (enters_behind_test) {
            emit_case_test(f, k->vals[0], k, &table, i, &next);
        } else {
            for (int j = 1; j < k->n; j++)
                emit_stmt(f, k->vals[j]);
            emit_jump_if(f, k->vals[0], false, &next);
        }
        emit_branch(f, k->body, dst, want_value);
        if (i < e->ncases - 1 || e->c || want_value)
            emit_jump(f, I_JMP, 0, &end);
        patch_jumps_here(f, &next);
        f->top = saved_top;
    }
    patch_table_case(f, &table, e->ncases, false);
    if (e->c)
        emit_branch(f, e->c, dst, want_value);
    else if (want_value)
        emit(f, I_NULL, dst, 0, 0);
    patch_jumps_here(f, &end);
    f->top = saved_top;
}

/* ---- try and throw ---- */

/* Choosing among the catches of a try. */
typedef struct Catching {
    Fs *f;
    TExpr *e;
    int thrown;        /* register of the thrown value, as it came */
    int caught;        /* register for the variable of the catch */
    Class *box;        /* haxe.ValueException, which carries values that are no exceptions */
    Jumps *body;       /* the jumps to the body of each catch */
} Catching;

static bool is_catch_all(Compiler *c, Type *t) {
    return t->k == TY_DYN ||
           (t->k == TY_INST && (t->i.d == c->d_dynamic || t->i.d->k == D_PARAM));
}

/* Goes to catch i when the value in register "from" is of the class. */
static void emit_catch_if_type(Catching *k, int from, Class *class, int i) {
    Fs *f = k->f;
    Jumps no = {0};
    int is_type = alloc_reg(f);
    emit(f, I_IS, is_type, from, class_index_for(f->g, class, k->e->pos));
    emit_jump(f, I_JF, is_type, &no);
    emit(f, I_MOVE, k->caught, from, 0);
    emit_jump(f, I_JMP, 0, &k->body[i]);
    patch_jumps_here(f, &no);
    f->top = is_type;
}

/* A ValueException is also caught by the type of what it carries: the last of the n catches in
 * plain is asked first. When none wants it, it goes to its own catch, or with own < 0 leaves
 * without a look at the later ones. */
static void emit_catch_by_content(Catching *k, const int *plain, int n, int own) {
    Fs *f = k->f;
    Jumps no = {0};
    int is_box = alloc_reg(f), content = alloc_reg(f);
    emit(f, I_IS, is_box, k->thrown, class_index_for(f->g, k->box, k->e->pos));
    emit_jump(f, I_JF, is_box, &no);
    emit(f, I_MOVE, content, k->thrown, 0);
    emit(f, I_STR, content, 0, 0);
    while (n-- > 0) {
        Class *class = class_for(f->g, k->e->catches[plain[n]].t->i.d);
        emit_catch_if_type(k, content, class, plain[n]);
    }
    if (own < 0) {
        emit(f, I_THROW, k->thrown, 1, 0);
    } else {
        emit(f, I_MOVE, k->caught, k->thrown, 0);
        emit_jump(f, I_JMP, 0, &k->body[own]);
    }
    patch_jumps_here(f, &no);
    f->top = is_box;
}

/* Catches are asked in their order, up to the first that takes everything: Dynamic or
 * haxe.Exception, which sees other values as a ValueException. I_THROW with b = 1 passes the value
 * on as if it had never been caught. */
static void emit_catch_selection(Catching *k) {
    Fs *f = k->f;
    Compiler *c = CC(f);
    const int n = k->e->ncases;
    int *plain = arena_alloc(CA(c), sizeof *plain * (size_t)(n + 1));
    int nplain = 0;      /* catches of types that are no exceptions, not yet asked for contents */
    int own = -1;        /* the first catch of ValueException */
    int all = 0;         /* the catch that takes everything, n when there is none */
    for (; all < n; all++) {
        Type *t = k->e->catches[all].t;
        if (is_catch_all(c, t))
            break;
        Class *class = class_for(f->g, t->i.d);
        if (class->is_exception && (!class->super || !class->super->is_exception))
            break;
        if (class == k->box) {
            emit_catch_by_content(k, plain, nplain, all);
            nplain = 0;
            if (own < 0)
                own = all;
            continue;
        }
        emit_catch_if_type(k, k->thrown, class, all);
        if (!class->is_exception)
            plain[nplain++] = all;
    }
    if (nplain)
        emit_catch_by_content(k, plain, nplain, -1);
    emit(f, I_MOVE, k->caught, k->thrown, 0);
    if (own >= 0 && (all == n || !nplain)) {
        /* anything else that is no exception yet becomes a ValueException */
        int boxed = alloc_reg(f);
        emit(f, I_MOVE, boxed, k->thrown, 0);
        emit(f, I_STR, boxed, 1, 0);
        emit_catch_if_type(k, boxed, k->box, own);
        f->top = boxed;
    }
    if (all == n) {
        emit(f, I_THROW, k->thrown, 1, 0);
        return;
    }
    if (!is_catch_all(c, k->e->catches[all].t))
        emit(f, I_STR, k->caught, 1, 0);
    emit_jump(f, I_JMP, 0, &k->body[all]);
}

/* "throw try a catch (e) b" throws a inside the try, so its own catches see it. Branches and blocks
 * pass the throw on to their values. ends_in_try() finds such a throw by its operand,
 * push_throw_inside() makes the statement that stands for it. */

/* Without parentheses and casts to the type that the value has anyway. */
static TExpr *skip_throw_wrappers(Fs *f, TExpr *e) {
    Compiler *c = CC(f);
    for (;;) {
        if (e->k == X_CAST) {
            if (e->flag || ty_has_mono(c, e->t) ||
                !ty_eq(c, ty_strip_null(c, e->t), ty_strip_null(c, e->a->t), EQ_STRICT))
                return e;
        } else if (e->k != X_PAREN) {
            return e;
        }
        e = e->a;
    }
}

static bool ends_in_try(Fs *f, TExpr *e) {
    e = skip_throw_wrappers(f, e);
    switch (e->k) {
    case X_TRY:
        return true;
    case X_IF:
        return e->c && (ends_in_try(f, e->b) || ends_in_try(f, e->c));
    case X_BLOCK:
        return e->nargs && ends_in_try(f, e->args[e->nargs - 1]);
    case X_SWITCH:
        for (int i = 0; i < e->ncases; i++) {
            if (ends_in_try(f, e->cases[i].body))
                return true;
        }
        return e->c && ends_in_try(f, e->c);
    default:
        return false;
    }
}

/* A copy of e that throws its value with the X_THROW "from". The tree itself stays as it is. */
static TExpr *push_throw_inside(Fs *f, TExpr *e, TExpr *from) {
    Compiler *c = CC(f);
    hx_enter(c->k, e->pos);
    e = skip_throw_wrappers(f, e);
    TExpr *copy = ANEW(CA(c), TExpr);
    *copy = *e;
    bool is_value = false;      /* e has no inner values, it is thrown itself */
    switch (e->k) {
    case X_IF:
        if (!e->c) {
            is_value = true;
            break;
        }
        copy->b = push_throw_inside(f, e->b, from);
        copy->c = push_throw_inside(f, e->c, from);
        break;
    case X_BLOCK:
        if (!e->nargs) {
            is_value = true;
            break;
        }
        copy->args = arena_alloc(CA(c), sizeof *copy->args * (size_t)e->nargs);
        memcpy(copy->args, e->args, sizeof *copy->args * (size_t)e->nargs);
        copy->args[e->nargs - 1] = push_throw_inside(f, e->args[e->nargs - 1], from);
        break;
    case X_SWITCH:
        copy->cases = arena_alloc(CA(c), sizeof *copy->cases * (size_t)(e->ncases + 1));
        for (int i = 0; i < e->ncases; i++) {
            copy->cases[i] = e->cases[i];
            copy->cases[i].body = push_throw_inside(f, e->cases[i].body, from);
        }
        if (e->c)
            copy->c = push_throw_inside(f, e->c, from);
        break;
    case X_TRY:
        copy->a = push_throw_inside(f, e->a, from);
        copy->catches = arena_alloc(CA(c), sizeof *copy->catches * (size_t)(e->ncases + 1));
        for (int i = 0; i < e->ncases; i++) {
            copy->catches[i] = e->catches[i];
            copy->catches[i].body = push_throw_inside(f, e->catches[i].body, from);
        }
        break;
    case X_THROW:
    case X_RETURN:
    case X_BREAK:
    case X_CONTINUE:
        break;      /* never has a value */
    default:
        is_value = true;
    }
    if (is_value) {
        *copy = *from;
        copy->a = e;
    }
    hx_leave(c->k);
    return copy;
}

static void emit_try(Fs *f, TExpr *e, int dst, bool want_value) {
    Compiler *c = CC(f);
    int saved_top = f->top;
    int thrown = alloc_reg(f);
    int from = f->code.n;
    emit_branch(f, e->a, dst, want_value);
    int to = f->code.n;
    Jumps end = {0};
    emit_jump(f, I_JMP, 0, &end);
    if (to > from) {
        Handler h = {from, to, f->code.n};
        VPUSH(CA(c), &f->handlers, h);
    }
    emit(f, I_CATCH, thrown, 0, 0);
    const size_t size = sizeof(Jumps) * (size_t)(e->ncases + 1);
    Catching k = {.f = f, .e = e, .thrown = thrown, .box = f->g->p->c_value_exception};
    k.caught = alloc_reg(f);
    k.body = arena_alloc(CA(c), size);
    memset(k.body, 0, size);
    emit_catch_selection(&k);
    for (int i = 0; i < e->ncases; i++) {
        if (!k.body[i].n)
            continue;      /* nothing leads here */
        patch_jumps_here(f, &k.body[i]);
        int body_top = f->top;
        Var *v = e->catches[i].v;
        if (lives_in_cell(v))
            emit(f, I_CELL, k.caught, k.caught, 0);
        v->owner_fs = f;
        v->reg = k.caught;
        emit_branch(f, e->catches[i].body, dst, want_value);
        emit_jump(f, I_JMP, 0, &end);
        f->top = body_top;
    }
    patch_jumps_here(f, &end);
    f->top = saved_top;
}

/* ---- values ---- */

static void emit_move(Fs *f, int dst, int src) {
    if (src != dst)
        emit(f, I_MOVE, dst, src, 0);
}

static void emit_local_into(Fs *f, Var *v, int dst) {
    if (v->stat) {
        emit_d(f, I_GETS, dst, global_index_for(f->g, v->stat));
        return;
    }
    int home = load_var_home(f, v);
    if (lives_in_cell(v))
        emit(f, I_CGET, dst, home, 0);
    else
        emit_move(f, dst, home);
}

/* A constructor of an enum that is not called: its value, or a function that makes one. */
static void emit_ctor_into(Fs *f, TExpr *e, int dst) {
    Compiler *c = CC(f);
    int index;
    const Ctor *ctor = ctor_for(f->g, e->fld, &index);
    if (!ctor->args) {
        emit(f, I_MKENUM, dst, 0, index);
        return;
    }
    Var **params = arena_alloc(CA(c), sizeof *params * (size_t)(ctor->n + 1));
    for (int i = 0; i < ctor->n; i++)
        params[i] = new_var(c, ctor->args[i], c->t_dyn, e->pos);
    emit_forwarder(f, e, params, ctor->n, e->t, dst);
}

/* super.method as a value: a function that calls it directly. */
static void emit_super_method_into(Fs *f, TExpr *e, int dst) {
    Compiler *c = CC(f);
    const Type *t = ty_follow(c, e->t);
    Var **params = arena_alloc(CA(c), sizeof *params * (size_t)(t->fn.n + 1));
    for (int i = 0; i < t->fn.n; i++)
        params[i] = new_var(c, ATOM(c, "a"), t->fn.a[i].t, e->pos);
    emit_forwarder(f, e, params, t->fn.n, t->fn.ret, dst);
}

static void emit_field_into(Fs *f, TExpr *e, int dst) {
    Field *field = e->fld;
    if (e->ncases) {
        /* the length of the array of a loop */
        emit(f, I_LEN, dst, expr_reg(f, e->a), 0);
    } else if (e->flag == FA_ENUM) {
        emit_ctor_into(f, e, dst);
    } else if (!e->a && field && is_method_field(field)) {
        emit_d(f, I_CLOSURE, dst, proto_index_for(f->g, field));
    } else if (!e->a && field) {
        emit_d(f, I_GETS, dst, global_index_for(f->g, field));
    } else if (e->flag2 == CALL_SUPER && field && is_method_field(field)) {
        emit_super_method_into(f, e, dst);
    } else {
        int object = expr_reg(f, e->a);
        f->at = e->pos;
        Atom *name = field ? runtime_name(f->g, field) : e->s;
        emit(f, I_GETF, dst, object, add_access_site(f, e, name, false));
    }
}

/* A call puts its result in the first register of its window. When dst is the last register in use
 * the window can start right there, and nothing has to be moved. */
static void emit_call_into(Fs *f, TExpr *e, int dst) {
    if (dst == f->top - 1 && !modifies_this(e)) {
        f->top = dst;
        emit_move(f, dst, emit_call_expr(f, e));
        f->top = dst + 1;
    } else {
        emit_move(f, dst, emit_call_expr(f, e));
    }
}

static void emit_new_into(Fs *f, TExpr *e, int dst) {
    if (dst == f->top - 1)
        f->top = dst;
    emit_move(f, dst, emit_new(f, e));
}

static void emit_object_into(Fs *f, TExpr *e, int dst) {
    int base = f->top;
    emit_args(f, e->args, e->nargs);
    reserve_regs(f, base + 1);
    emit(f, I_OBJ, dst, base, shape_index_for(f->g, e->names, e->nargs, e->pos));
}

/* Elements beyond the first 64 are added one by one, to keep the number of registers low. */
static void emit_array_into(Fs *f, TExpr *e, int dst) {
    enum { AT_ONCE = 64 };
    int base = f->top;
    int first = e->nargs < AT_ONCE ? e->nargs : AT_ONCE;
    emit_args(f, e->args, first);
    reserve_regs(f, base + 1);
    if (e->nargs <= AT_ONCE) {
        emit(f, I_ARR, dst, base, first);
        return;
    }
    emit(f, I_ARR, base, base, first);
    f->top = base + 1;
    for (int i = first; i < e->nargs; i++) {
        int element = expr_reg(f, e->args[i]);
        emit(f, I_PUSH, base, element, 0);
        f->top = base + 1;
    }
    emit(f, I_MOVE, dst, base, 0);
}

/* ++ and --. e->flag: the value is the one from before. want: the value is needed at all. */
static void emit_step_into(Fs *f, TExpr *e, int dst, bool want) {
    const bool postfix = e->flag;
    const int by = e->op == OP_INCR ? 1 : -1;
    Place place = eval_place(f, e->a, NULL, false);
    if (steps_in_place(f, skip_identities(f, e->a))) {
        int r = place.v->reg;
        if (postfix)
            emit(f, I_MOVE, dst, r, 0);
        emit(f, I_ADDI, r, r, (uint16_t)(int16_t)by);
        if (!postfix && want)
            emit(f, I_MOVE, dst, r, 0);
        return;
    }
    int old = load_place(f, &place);
    int stepped = alloc_reg(f);
    emit(f, I_ADDI, stepped, old, (uint16_t)(int16_t)by);
    /* the old value of something untyped is found by stepping back */
    bool step_back = postfix && is_untyped(f, e->a->t);
    if (old != dst && postfix && !step_back)
        emit(f, I_MOVE, dst, old, 0);
    store_place(f, &place, stepped);
    if (step_back)
        emit(f, I_ADDI, dst, stepped, (uint16_t)(int16_t)-by);
    if (!postfix && want)
        emit(f, I_MOVE, dst, stepped, 0);
}

/* a = b. The object and index of a come before b, except where b takes statements of its own or
 * could change the object: then b is computed first, as Haxe does. */
static void emit_assign_into(Fs *f, TExpr *e, int dst, bool want) {
    TExpr *target = skip_identities(f, e->a);
    if (target->k == X_FIELD && target->a && !is_static_field(target) && target->a->k != X_THIS &&
        (has_statements(e->b) || may_move_receiver(target->a, e->b))) {
        int value = alloc_reg(f);
        emit_expr_into(f, e->b, value);
        Place place = eval_place(f, target, NULL, true);
        f->at = e->pos;
        store_place(f, &place, value);
        if (want)
            emit(f, I_MOVE, dst, value, 0);
        return;
    }

    Place place = eval_place(f, e->a, e->b, true);
    if (place.k == PL_VAR && is_own_var(f, place.v) && !lives_in_cell(place.v)) {
        if (!want && writes_result_last(f, e->b)) {
            emit_expr_into(f, e->b, place.v->reg);
            return;
        }
        /* b may read the variable, or fail and leave it as it was */
        int saved_top = f->top;
        int value = alloc_reg(f);
        emit_expr_into(f, e->b, value);
        f->at = e->pos;
        emit(f, I_MOVE, place.v->reg, value, 0);
        if (want)
            emit(f, I_MOVE, dst, value, 0);
        f->top = saved_top;
        return;
    }
    int value = expr_reg(f, e->b);
    f->at = e->pos;
    store_place(f, &place, value);
    if (value != dst && want)
        emit(f, I_MOVE, dst, value, 0);
}

/* a op= b */
static void emit_compound_assign_into(Fs *f, TExpr *e, int dst, bool want) {
    Place place = eval_place(f, e->a, e->b, false);
    int left = load_place(f, &place);
    if (place.k == PL_VAR && left == place.v->reg && may_write_local(e->b, place.v)) {
        int copy = alloc_reg(f);
        emit(f, I_MOVE, copy, left, 0);
        left = copy;
    }
    int result = alloc_reg(f);
    emit_binary(f, bin_ops[e->op & ~OP_ASSIGN_OP], result, left, e->b, e->pos);
    store_place(f, &place, result);
    if (want)
        emit(f, I_MOVE, dst, result, 0);
}

/* && and || as a value. The second operand is the result as it is, null included, when the first
 * does not decide. */
static void emit_logical_into(Fs *f, TExpr *e, int dst) {
    const bool and = e->op == OP_BOOL_AND;
    const bool deciding = !and;      /* the first operand that is the result at once */
    TExpr *a = skip_identities(f, e->a), *b = skip_identities(f, e->b);
    if (a->k == X_BOOL && (a->i != 0) != deciding) {
        emit_expr_into(f, b, dst);
        return;
    }
    if (known_condition(f, a) == deciding) {
        emit(f, I_BOOL, dst, deciding, 0);
        return;
    }
    /* macros are not optimized */
    if (b->k == X_BOOL && (b->i != 0) != deciding && !CC(f)->is_macro) {
        emit_expr_into(f, a, dst);
        return;
    }
    Jumps decided = {0}, end = {0};
    emit_jump_if(f, a, deciding, &decided);
    emit_expr_into(f, b, dst);
    emit_jump(f, I_JMP, 0, &end);
    patch_jumps_here(f, &decided);
    emit(f, I_BOOL, dst, deciding, 0);
    patch_jumps_here(f, &end);
}

/* a ?? b as a value; emit_binop_effects() has the form without one. The left side is computed
 * once, into a register of its own because dst may hold an operand that b still reads. */
static void emit_null_coal_into(Fs *f, TExpr *e, int dst) {
    Jumps end = {0};
    int value = alloc_reg(f);
    emit_expr_into(f, e->a, value);
    emit_jump(f, I_JNNULL, value, &end);
    emit_expr_into(f, e->b, value);
    patch_jumps_here(f, &end);
    emit(f, I_MOVE, dst, value, 0);
}

static void emit_binop_into(Fs *f, TExpr *e, int dst, bool want) {
    TExpr *operand = find_identity_operand(f, e);
    if (operand) {
        emit_expr_into(f, operand, dst);
    } else if (is_increment(f, e)) {
        int r = skip_identities(f, e->a)->v->reg;
        emit(f, I_ADDI, r, r, 1);
        emit(f, I_MOVE, dst, r, 0);
    } else if (e->op == OP_ASSIGN) {
        emit_assign_into(f, e, dst, want);
    } else if (e->op & OP_ASSIGN_OP) {
        emit_compound_assign_into(f, e, dst, want);
    } else if (e->op == OP_BOOL_AND || e->op == OP_BOOL_OR) {
        emit_logical_into(f, e, dst);
    } else if (e->op == OP_NULL_COAL) {
        emit_null_coal_into(f, e, dst);
    } else {
        TExpr *right = emit_split_operand(f, e->a, e->b);
        int left = expr_reg_stable(f, e->a, right);
        emit_binary(f, bin_ops[e->op], dst, left, right, e->pos);
    }
}

/* The value of a block is that of its last expression. */
static void emit_block_into(Fs *f, TExpr *e, int dst) {
    for (int i = 0; i < e->nargs - 1; i++) {
        emit_stmt(f, e->args[i]);
        if (leaves_block(f, e->args[i])) {
            emit(f, I_NULL, dst, 0, 0);
            return;
        }
    }
    /* dst may be a live operand slot below; write it last */
    if (e->nargs)
        emit_expr_into(f, e->args[e->nargs - 1], dst);
    else
        emit(f, I_NULL, dst, 0, 0);
}

/* The value of a missing else is null. */
static void emit_else_into(Fs *f, TExpr *e, int dst) {
    if (e)
        emit_expr_into(f, e, dst);
    else
        emit(f, I_NULL, dst, 0, 0);
}

static void emit_if_into(Fs *f, TExpr *e, int dst) {
    const int known = known_condition(f, e->a);
    if (known == 1) {
        emit_expr_into(f, e->b, dst);
        return;
    }
    if (known == 0) {
        emit_else_into(f, e->c, dst);
        return;
    }
    Jumps no = {0}, end = {0};
    emit_jump_if(f, e->a, false, &no);
    emit_expr_into(f, e->b, dst);
    emit_jump(f, I_JMP, 0, &end);
    patch_jumps_here(f, &no);
    emit_else_into(f, e->c, dst);
    patch_jumps_here(f, &end);
}

/* See the head of the file. With Fs.discard set by emit_stmt() the value of an assignment or step
 * need not reach dst; that holds for e alone and not for its operands, so it is cleared at once. */
static void emit_expr_into(Fs *f, TExpr *e, int dst) {
    Compiler *c = CC(f);
    Pos saved_at = f->at;
    if (e->pos.f)
        f->at = e->pos;
    hx_enter(c->k, e->pos);
    int saved_top = f->top;
    const bool want = !f->discard;
    f->discard = false;
    switch ((XKind)e->k) {
    case X_INT:
        emit_d(f, I_INT, dst, e->i);
        break;
    case X_BOOL:
        emit(f, I_BOOL, dst, e->i != 0, 0);
        break;
    case X_NULL:
    case X_NOP:
        emit(f, I_NULL, dst, 0, 0);
        break;
    case X_FLOAT:
        emit_d(f, I_K, dst, constant_index_for(f->g, FLOATV(e->f)));
        break;
    case X_STRING:
        emit_d(f, I_K, dst, constant_index_for(f->g, str_atom(f->g->vm, e->s)));
        break;
    case X_THIS: {
        int self = load_this(f);
        emit(f, I_MOVE, dst, self, 0);
        break;
    }
    case X_LOCAL:
        emit_local_into(f, e->v, dst);
        break;
    case X_PAREN:
        emit_expr_into(f, e->a, dst);
        break;
    case X_CAST:
        emit_expr_into(f, e->a, dst);
        if (e->flag && e->d) {
            Class *class = class_for(f->g, e->d);
            if (class->core != CORE_DYNAMIC) {
                f->at = e->pos;
                emit_d(f, I_CAST, dst, class_index_for(f->g, class, e->pos));
            }
        }
        break;
    case X_ISTYPE: {
        int value = expr_reg(f, e->a);
        emit(f, I_IS, dst, value, class_index_for(f->g, class_for(f->g, e->d), e->pos));
        break;
    }
    case X_TYPE:
        emit_type_ref(f, e->d, dst);
        break;
    case X_ARRAY: {
        int array = expr_reg_stable(f, e->a, e->b);
        emit_receiver_check(f, e->a, array, &e->b, 1, e->pos);
        int index = expr_reg(f, e->b);
        f->at = e->pos;
        emit(f, I_GETI, dst, array, index);
        break;
    }
    case X_FIELD:
        emit_field_into(f, e, dst);
        break;
    case X_CALL:
        emit_call_into(f, e, dst);
        break;
    case X_NEW:
        emit_new_into(f, e, dst);
        break;
    case X_OBJECT:
        emit_object_into(f, e, dst);
        break;
    case X_ARRAYDECL:
        emit_array_into(f, e, dst);
        break;
    case X_FUNC:
        emit_closure(f, e, dst);
        break;
    case X_ENUM_IS: {
        int value = expr_reg(f, e->a), index;
        ctor_for(f->g, e->fld, &index);
        emit(f, e->flag ? I_ENUMISN : I_ENUMIS, dst, value, index);
        break;
    }
    case X_ENUM_PARAM: {
        int value = expr_reg(f, e->a);
        emit(f, I_ENUMP, dst, value, e->i);
        break;
    }
    case X_ENUM_INDEX: {
        int value = expr_reg(f, e->a);
        emit(f, I_ENUMIX, dst, value, 0);
        break;
    }
    case X_UNOP: {
        if (is_step_operator(e)) {
            emit_step_into(f, e, dst, want);
            break;
        }
        int operand = expr_reg(f, e->a);
        emit(f, e->op == OP_NEG ? I_NEG : e->op == OP_NOT ? I_NOT : I_BNOT, dst, operand, 0);
        break;
    }
    case X_BINOP:
        emit_binop_into(f, e, dst, want);
        break;
    case X_BLOCK:
        emit_block_into(f, e, dst);
        break;
    case X_IF:
        emit_if_into(f, e, dst);
        break;
    case X_SWITCH:
        emit_switch(f, e, dst, true);
        break;
    case X_TRY:
        emit_try(f, e, dst, true);
        break;
    case X_VAR:
    case X_WHILE:
    case X_RETURN:
    case X_BREAK:
    case X_CONTINUE:
    case X_THROW:
        emit_stmt(f, e);
        emit(f, I_NULL, dst, 0, 0);
        break;
    case X_IDENT:
        FAIL(c, "NAME_UNKNOWN", e->pos, "Unknown identifier: %s", e->s->s);
    default:
        FAIL(c, "UNSUPPORTED", e->pos, "Code generation for this expression is not implemented");
    }
    f->top = saved_top;
    f->at = saved_at;
    hx_leave(c->k);
}

/* See the head of the file: the result may be the register of a variable, which must not be
 * written to. */
static int expr_reg(Fs *f, TExpr *e) {
    const TExpr *inner = skip_identities(f, e);
    if (inner->k == X_LOCAL && !inner->v->stat)
        return load_var(f, inner->v);
    if (inner->k == X_THIS)
        return load_this(f);
    int r = alloc_reg(f);
    emit_expr_into(f, e, r);
    f->top = r + 1;
    return r;
}

/* ---- statements ---- */

/* Is the call or "new" free of effects, so that only the operands are left of it? Use the
 * declaration selected by the type checker, before virtual dispatch. Inline functions stand for
 * their bodies. Macros are not optimized. */
static bool is_droppable(Fs *f, TExpr *e) {
    if (CC(f)->is_macro)
        return false;
    if (e->k == X_NEW) {
        /* an inherited constructor says nothing about this class */
        return e->owner && e->owner->k == D_CLASS && !e->flag && e->fld &&
               e->fld->owner == e->owner && e->fld->meth == M_NORMAL && pure_field(e->fld);
    }
    const TExpr *callee = skip_wrappers(e->a);
    const Field *method = callee->k == X_FIELD ? callee->fld : NULL;
    if (!method || !method->owner)
        return false;
    const DeclKind owner = method->owner->k;
    if (owner != D_CLASS && owner != D_ABSTRACT && owner != D_INTERFACE)
        return false;
    return method->kind == F_METHOD && (method->meth == M_NORMAL || method->meth == M_DYNAMIC) &&
           callee->flag2 != CALL_INLINE && !modifies_this(e) && pure_field(method);
}

/* A temporary that nobody reads takes the value. */
static void emit_and_forget(Fs *f, TExpr *e) {
    emit_expr_into(f, e, alloc_reg(f));
}

/* The effects of several operands. None of them keeps a register. */
static void emit_effects(Fs *f, TExpr **operands, int n) {
    int saved_top = f->top;
    for (int i = 0; i < n; i++) {
        emit_stmt(f, operands[i]);
        f->top = saved_top;
    }
}

static void emit_if(Fs *f, TExpr *e) {
    const int known = known_condition(f, e->a);
    if (known == 1) {
        emit_stmt(f, e->b);
        return;
    }
    if (known == 0) {
        if (e->c)
            emit_stmt(f, e->c);
        return;
    }
    int saved_top = f->top;
    Jumps no = {0}, end = {0};
    emit_jump_if(f, e->a, false, &no);
    emit_stmt(f, e->b);
    f->top = saved_top;
    if (!e->c) {
        patch_jumps_here(f, &no);
        return;
    }
    emit_jump(f, I_JMP, 0, &end);
    patch_jumps_here(f, &no);
    emit_stmt(f, e->c);
    patch_jumps_here(f, &end);
}

/* while, or do-while without e->flag. The condition stands behind the body, so that each round
 * takes one jump; a while asks it once more in front of the loop. */
static void emit_while(Fs *f, TExpr *e) {
    if (e->flag && !known_condition(f, e->a))
        return;
    int saved_top = f->top;
    Loop loop = {.up = f->loop};
    f->loop = &loop;
    Jumps skip = {0}, again = {0};
    if (e->flag)
        emit_jump_if(f, e->a, false, &skip);
    int body = f->code.n;
    emit_stmt(f, e->b);
    f->top = saved_top;
    int condition = f->code.n;
    emit_jump_if(f, e->a, true, &again);
    patch_jumps_to(f, &again, body);
    patch_jumps_here(f, &skip);
    patch_jumps_to(f, &loop.cont, condition);
    patch_jumps_here(f, &loop.brk);
    f->loop = loop.up;
}

static void emit_return(Fs *f, TExpr *value) {
    if (f->expansion) {
        if (value)
            emit_expr_into(f, value, f->expansion->dst);
        emit_jump(f, I_JMP, 0, &f->expansion->end);
    } else if (value) {
        int r = expr_reg(f, value);
        emit(f, I_RET, r, 0, 0);
    } else {
        emit(f, I_RETN, 0, 0, 0);
    }
}

static void emit_throw(Fs *f, TExpr *e) {
    if (ends_in_try(f, e->a)) {
        emit_stmt(f, push_throw_inside(f, e->a, e));
        return;
    }
    int value = expr_reg(f, e->a);
    f->at = e->pos;
    emit(f, I_THROW, value, 0, 0);
}

static void emit_step(Fs *f, TExpr *e) {
    TExpr *target = skip_identities(f, e->a);
    if (steps_in_place(f, target)) {
        int by = e->op == OP_INCR ? 1 : -1;
        emit(f, I_ADDI, target->v->reg, target->v->reg, (uint16_t)(int16_t)by);
        return;
    }
    TExpr prefix = *e;
    prefix.flag = false;      /* nobody asks for the old value */
    int unused = alloc_reg(f);
    f->discard = true;
    emit_expr_into(f, &prefix, unused);
}

/* An assignment to a local that has its own register here. */
static void emit_local_assignment(Fs *f, TExpr *e, Var *v) {
    if (e->op == OP_ASSIGN) {
        const TExpr *value = skip_identities(f, e->b);
        /* a try or block may observe the old value while computing the new one */
        bool is_one_operation = value->k == X_BINOP && bin_ops[value->op & (OP_ASSIGN_OP - 1)] &&
                                !(value->op & OP_ASSIGN_OP);
        if (writes_result_last(f, e->b) || is_one_operation) {
            emit_expr_into(f, e->b, v->reg);
        } else {
            int r = expr_reg(f, e->b);
            emit(f, I_MOVE, v->reg, r, 0);
        }
    } else if (may_write_local(e->b, v)) {
        emit_and_forget(f, e);
    } else {
        emit_binary(f, bin_ops[e->op & ~OP_ASSIGN_OP], v->reg, v->reg, e->b, e->pos);
    }
}

static void emit_binop_effects(Fs *f, TExpr *e) {
    if (is_assignment(e)) {
        const TExpr *target = skip_identities(f, e->a);
        if (is_increment(f, e)) {
            emit(f, I_ADDI, target->v->reg, target->v->reg, 1);
        } else if (target->k == X_LOCAL && !target->v->stat && is_own_var(f, target->v) &&
                   !lives_in_cell(target->v)) {
            emit_local_assignment(f, e, target->v);
        } else {
            int unused = alloc_reg(f);
            f->discard = true;
            emit_expr_into(f, e, unused);
        }
        return;
    }

    Jumps end = {0};
    switch (e->op) {
    case OP_BOOL_AND:
    case OP_BOOL_OR:
        if (known_condition(f, e->a) == (e->op == OP_BOOL_OR))
            return;
        emit_jump_if(f, e->a, e->op == OP_BOOL_OR, &end);
        emit_stmt(f, e->b);
        patch_jumps_here(f, &end);
        break;
    case OP_NULL_COAL:
        /* only the left value decides whether the right side runs; neither is kept */
        emit_jump(f, I_JNNULL, expr_reg(f, e->a), &end);
        emit_stmt(f, e->b);
        patch_jumps_here(f, &end);
        break;
    default: {
        /* the operation itself has no effect */
        TExpr *operands[2] = {e->a, e->b};
        emit_effects(f, operands, 2);
    }
    }
}

/* A call or "new" whose result is not used. */
static void emit_call_effects(Fs *f, TExpr *e) {
    const Field *callee = e->k == X_CALL && e->a->k == X_FIELD ? e->a->fld : NULL;
    if (callee && callee->kind == F_CTOR && callee->owner && callee->owner->k == D_ENUM) {
        /* nobody can tell that an enum value was not made */
        emit_effects(f, e->args, e->nargs);
        return;
    }
    if (is_droppable(f, e)) {
        /* the object and the arguments keep their effects */
        TExpr *host = e->k == X_CALL ? skip_wrappers(e->a)->a : NULL;
        if (host)
            emit_effects(f, &host, 1);
        emit_effects(f, e->args, e->nargs);
        return;
    }
    emit_and_forget(f, e);
}

/* Only the effects of e. The register of a variable that it declares stays allocated, everything
 * else above the old f->top is free again. */
static void emit_stmt(Fs *f, TExpr *e) {
    Compiler *c = CC(f);
    Pos saved_at = f->at;
    if (e->pos.f)
        f->at = e->pos;
    hx_enter(c->k, e->pos);
    int kept_top = f->top;
    switch ((XKind)e->k) {
    case X_INT:
    case X_BOOL:
    case X_NULL:
    case X_FLOAT:
    case X_STRING:
    case X_LOCAL:
    case X_THIS:
    case X_TYPE:
    case X_NOP:
    case X_IDENT:
    case X_SUPER:
        break;
    case X_PAREN:
        emit_stmt(f, e->a);
        if (e->a->k == X_VAR)      /* metadata on a declaration */
            kept_top = f->top;
        break;
    case X_CAST:
        if (e->flag)
            emit_and_forget(f, e);      /* the check may fail */
        else
            emit_stmt(f, e->a);
        break;
    case X_VAR:
        if (e->v->is_inline && e->v->inl && e->v->inl->jumps)
            break;      /* only its calls produce code */
        emit_var_decl(f, e->v, e->a);
        kept_top = f->top;
        break;
    case X_BLOCK:
        for (int i = 0; i < e->nargs; i++) {
            emit_stmt(f, e->args[i]);
            if (leaves_block(f, e->args[i]))
                break;
        }
        break;
    case X_IF:
        emit_if(f, e);
        break;
    case X_WHILE:
        emit_while(f, e);
        break;
    case X_BREAK:
    case X_CONTINUE:
        if (!f->loop)
            FAIL(c, "UNSUPPORTED", e->pos,
                 "Leaving a loop from a function inside it is not implemented");
        emit_jump(f, I_JMP, 0, e->k == X_BREAK ? &f->loop->brk : &f->loop->cont);
        break;
    case X_RETURN:
        emit_return(f, e->a);
        break;
    case X_THROW:
        emit_throw(f, e);
        break;
    case X_SWITCH:
        emit_switch(f, e, 0, false);
        break;
    case X_TRY:
        emit_try(f, e, 0, false);
        break;
    case X_UNOP:
        if (is_step_operator(e))
            emit_step(f, e);
        else
            emit_stmt(f, e->a);
        break;
    case X_BINOP:
        emit_binop_effects(f, e);
        break;
    /* reading alone has no effect, only the parts may; macros run as they are written */
    case X_FIELD:
        if (c->is_macro)
            emit_and_forget(f, e);
        else if (e->a)
            emit_stmt(f, e->a);
        break;
    case X_ARRAY: {
        TExpr *operands[2] = {e->a, e->b};
        emit_effects(f, operands, 2);
        break;
    }
    case X_CALL:
    case X_NEW:
        emit_call_effects(f, e);
        break;
    case X_ARRAYDECL: {
        /* unknown names of untyped code do not matter where nothing reads them */
        bool only_names = e->nargs > 0;
        for (int i = 0; i < e->nargs; i++)
            only_names = only_names && e->args[i]->k == X_IDENT;
        if (!only_names)
            emit_and_forget(f, e);
        break;
    }
    default:
        emit_and_forget(f, e);
    }
    f->top = kept_top;
    f->at = saved_at;
    hx_leave(c->k);
}

/* ---- functions ---- */

/* The body of a constructor starts with the initial values of the fields. A parent without a
 * constructor has nobody else to run its own, unless a class further up has one: that is called
 * through all of them. */
static void emit_all_field_inits(Fs *f, Decl *d) {
    Compiler *c = CC(f);
    emit_field_inits(f, d);
    for (Decl *parent = d; parent->super;) {
        parent = generic_class(c, parent->super, parent->pos);
        if (parent->ctor)
            return;
    }
    for (Decl *parent = d; parent->super;) {
        parent = generic_class(c, parent->super, parent->pos);
        emit_field_inits(f, parent);
    }
}

/* Gives the parameters their default values and puts those that need one into a cell. */
static void emit_params(Fs *f, const TFunc *fn, Field *field) {
    const Atom *ctor_name = ATOM(CC(f), "new");
    for (int i = 0; i < fn->nargs; i++) {
        Var *v = fn->args[i].v;
        TExpr *default_value = fn->args[i].def;
        if (default_value && default_value->k != X_NULL) {
            Jumps given = {0};
            emit_jump(f, I_JNNULL, v->reg, &given);
            emit_expr_into(f, default_value, v->reg);
            patch_jumps_here(f, &given);
        }
        if (field && i == 0 && field->flags & FF_MOD_THIS && is_in_abstract(field) &&
            field->name != ctor_name)
            v->captured = v->mutated = true;      /* arrives as a cell, see modifies_this() */
        else if (lives_in_cell(v))
            emit(f, I_CELL, v->reg, v->reg, 0);
    }
}

/* Compiles fn with the fresh state f, in which the caller has set special, file and at. field: the
 * method that it is the body of, whose prototype exists already; NULL for a function inside "up",
 * which gets a new one. */
static Proto *compile_function(Gen *g, Fs *up, TFunc *fn, Fs *f, bool has_this, Field *field) {
    Compiler *c = g->c;
    f->up = up;
    f->g = g;
    f->fn = fn;
    f->has_this = has_this;
    int saved_depth = c->k->depth;
    if (has_this)
        alloc_reg(f);
    for (int i = 0; i < fn->nargs; i++) {
        Var *v = fn->args[i].v;
        v->reg = alloc_reg(f);
        v->owner_fs = f;
    }
    const int nargs = f->top;
    emit_params(f, fn, field);
    if (field && field->owner && field->owner->k != D_ABSTRACT && field->name == ATOM(c, "new"))
        emit_all_field_inits(f, field->owner);
    emit_stmt(f, fn->body);
    /* falling off the end counts as the closing brace */
    f->at.lo = fn->body->pos.hi ? fn->body->pos.hi - 1 : 0;
    emit(f, I_RETN, 0, 0, 0);

    Proto *p;
    if (field)
        p = g->p->protos.v[f->special ? f->special->id : field->fnid];
    else
        p = ANEW(g->ca, Proto);
    if (!p->name) {
        p->name = fn->name ? fn->name : ATOM(c, "<anonymous>");
        p->cls = "";
        p->local = up ? ++up->locals : 1;
    }
    finish_proto(f, p, nargs);
    c->k->depth = saved_depth;
    return p;
}

/* Compiles the bodies that were asked for. Each may ask for more functions of both kinds;
 * specialized ones wait until no other is left. */
static void compile_pending(Gen *g) {
    Compiler *c = g->c;
    int done = 0;
    while (done < g->funcs.n || g->nspecial < g->specials.n) {
        const Special *special = NULL;
        Field *field;
        if (done < g->funcs.n) {
            field = g->funcs.v[done++];
        } else {
            special = g->specials.v[g->nspecial++];
            field = special->f;
        }
        Fs f = {.special = special, .file = field->pos.f, .at = field->pos};
        bool has_this = !(field->flags & FF_STATIC) && !is_in_abstract(field) &&
                        field->name != ATOM(c, "__init__");
        Scope *saved_scope = c->sc;
        c->sc = field->scope;
        compile_function(g, NULL, field->expr->fn, &f, has_this, field);
        c->sc = saved_scope;
    }
    g->funcs.n = 0;
}

/* ---- initialization order ---- */

/* A type comes after everything its initializers may touch: the types they name, and those named in
 * the static functions and constructors they reach. Each function counts once. */
typedef struct Order {
    Compiler *c;
    VEC(Decl *) out;
    bool look;             /* only looks: typedefs as well, and everything stays as it was */
    VEC(Field *) marked;   /* with look: the fields whose "ordered" has to be cleared again */
} Order;

static void order_decl(Order *o, Decl *d);
static void order_expr(Order *o, TExpr *e);

static void order_field(Order *o, Field *f) {
    if (!f || f->ordered)
        return;
    f->ordered = true;
    if (o->look)
        VPUSH(CA(o->c), &o->marked, f);
    order_expr(o, f->expr);
}

static void order_expr(Order *o, TExpr *e) {
    if (!e)
        return;
    /* Type dependencies are collected before local statics are promoted. Count an initializer here
     * only if its enclosing body was reached. */
    if (e->k == X_BLOCK && e->flag && e->v && e->v->stat)
        order_field(o, e->v->stat);
    if (e->k == X_TYPE && e->d)
        order_decl(o, e->d);
    if (e->k == X_FIELD && e->fld && e->fld->owner && !e->a) {
        if (e->fld->meth != M_INLINE)
            order_decl(o, e->fld->owner);
        order_field(o, e->fld);
    }
    if (e->k == X_CALL && e->a && e->a->k == X_FIELD && e->a->a) {
        /* The body of an inlined method stands in the caller; other methods of objects are not
         * followed. */
        Field *method = e->a->fld;
        if (method && method->kind == F_METHOD &&
            (method->meth == M_INLINE || e->a->flag2 == CALL_INLINE))
            order_field(o, method);
    }
    if (e->k == X_FUNC) {
        order_expr(o, e->fn->body);
        return;
    }
    int n = child_count(e);
    for (int i = 0; i < n; i++)
        order_expr(o, iter_children(e, i));
    if (e->k == X_NEW && e->owner) {
        order_decl(o, e->owner);
        for (Decl *d = e->owner; d; d = d->super ? d->super->i.d : NULL) {
            if (d->ctor && d->ctor->ordered)
                break;
            order_field(o, d->ctor);
        }
    }
}

/* The filter processes instance fields, statics, the constructor, then __init__. Each promoted
 * field goes to the front of the static list. */
static int local_phase(const Field *f) {
    if (!f || !f->owner)
        return 0;
    if (f == f->owner->init)
        return 3;
    if (f->owner->k == D_ABSTRACT)
        return 1;
    if (f == f->owner->ctor)
        return 2;
    return (f->flags & FF_STATIC) != 0;
}

/* qsort: static variables of functions, those of the function processed last first. */
static int compare_local_statics(const void *a, const void *b) {
    const Field *x = *(Field *const *)a, *y = *(Field *const *)b;
    const Field *x_function = ((Scope *)x->scope)->field;
    const Field *y_function = ((Scope *)y->scope)->field;
    int by_phase = local_phase(y_function) - local_phase(x_function);
    if (by_phase)
        return by_phase;
    int x_seq = x_function ? x_function->seq : 0;
    int y_seq = y_function ? y_function->seq : 0;
    if (x_seq != y_seq)
        return y_seq - x_seq;
    return y->seq - x->seq;
}

/* A declaration with its place among those of its module. */
typedef struct Listed {
    Decl *d;
    int at;
} Listed;

/* Part by part: a package comes before those inside it. */
static int compare_packages(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    if (*a == *b)
        return 0;
    if (!*a)
        return -1;
    if (!*b)
        return 1;
    if (*a == '.')
        return -1;
    if (*b == '.')
        return 1;
    return (unsigned char)*a - (unsigned char)*b;
}

/* qsort: by package and module name; within a module by place. */
static int compare_modules(const void *a, const void *b) {
    const Listed *x = a, *y = b;
    const Module *m = x->d->mod, *k = y->d->mod;
    if (m == k || !m || !k)
        return x->at - y->at;
    int order = compare_packages(m->pack ? m->pack->s : "", k->pack ? k->pack->s : "");
    if (!order)
        order = strcmp(m->name->s, k->name->s);
    return order ? order : x->at - y->at;
}

/* Follows the initial values of the static variables of d by name. The static variables that come
 * out of functions are no part of that; they move to the front of d->statics. */
static void order_statics(Order *o, Decl *d) {
    const int total = d->statics.n;
    Field **sorted = arena_alloc(CA(o->c), sizeof *sorted * (size_t)total);
    int n = 0, end = total;
    for (int i = 0; i < total; i++) {
        Field *f = d->statics.v[i];
        if (f->flags & FF_LOCAL_STATIC)
            sorted[--end] = f;
        else
            sorted[n++] = f;
    }
    const int locals = total - n;
    if (locals && !o->look) {
        qsort(sorted + n, (size_t)locals, sizeof *sorted, compare_local_statics);
        memcpy(d->statics.v, sorted + n, sizeof *sorted * (size_t)locals);
        /* declaration order for the others: they are sorted by name only below */
        memcpy(d->statics.v + locals, sorted, sizeof *sorted * (size_t)n);
    }
    qsort(sorted, (size_t)n, sizeof *sorted, compare_field_names);
    /* A function body contributes only when another initializer reaches it. */
    for (int i = 0; i < n; i++) {
        if (sorted[i]->expr && sorted[i]->expr->k != X_FUNC)
            order_expr(o, sorted[i]->expr);
    }
}

static void order_decl(Order *o, Decl *d) {
    if (d->k == D_PARAM || (d->k == D_TYPEDEF && !o->look) || d->flags & DF_FLAT_CHECKED)
        return;
    d->flags |= DF_FLAT_CHECKED;
    if (d->super)
        order_decl(o, d->super->i.d);
    for (int i = 0; i < d->impl.n; i++)
        order_decl(o, d->impl.v[i]->i.d);
    if (d->init)
        order_expr(o, d->init->expr);
    if (d->k != D_ENUM && d->k != D_TYPEDEF && d->statics.n)
        order_statics(o, d);
    VPUSH(CA(o->c), &o->out, d);
}

/* The place of a type for compare_modules(): as written, module level fields last. */
static Listed list_decl(Decl *d, int i) {
    return (Listed){d, d->flags & DF_MODULE_FIELDS ? INT_MAX : i};
}

static void order_all(Order *o) {
    Compiler *c = o->c;
    const int n = c->decls.n;
    if (!n)
        return;
    Listed *all = arena_alloc(CA(c), sizeof *all * (size_t)n);
    for (int i = 0; i < n; i++)
        all[i] = list_decl(c->decls.v[i], i);
    qsort(all, (size_t)n, sizeof *all, compare_modules);
    for (int i = 0; i < n; i++)
        order_decl(o, all[i].d);
}

Decl **decl_order(Compiler *c, int *n) {
    Order o = {.c = c, .look = true};
    order_all(&o);
    for (int i = 0; i < o.out.n; i++)
        o.out.v[i]->flags &= ~DF_FLAT_CHECKED;
    for (int i = 0; i < o.marked.n; i++)
        o.marked.v[i]->ordered = false;
    *n = o.out.n;
    return o.out.v;
}

/* ---- metadata ---- */

static Value number_value(const TExpr *e) {
    return e->k == X_FLOAT ? FLOATV(e->f) : INTV(e->i);
}

/* An argument of metadata that haxe.rtti.Meta shows at run time. FAILs unless it is constant. */
static Value eval_meta_value(Gen *g, Expr *e) {
    Compiler *c = g->c;
    switch (e->k) {
    case E_INT:
        return number_value(type_expr(c, e, WVAL));
    case E_FLOAT:
        return FLOATV(type_expr(c, e, WVAL)->f);
    case E_STRING:
        return str_atom(g->vm, e->name);
    case E_IDENT:
        if (!strcmp(e->name->s, "true"))
            return BOOLV(true);
        if (!strcmp(e->name->s, "false"))
            return BOOLV(false);
        if (!strcmp(e->name->s, "null"))
            return NULLV;
        FAIL(c, "METADATA", e->pos, "Invalid constant :  %s", e->name->s);
    case E_UNOP: {
        const TExpr *value = fold_const(c, type_expr(c, e, WVAL));
        if (value)
            return number_value(value);
        break;
    }
    case E_ARRAYDECL: {
        Arr *a = arr_new(g->vm, e->args.n);
        for (int i = 0; i < e->args.n; i++)
            arr_push(g->vm, a, eval_meta_value(g, e->args.v[i]));
        return OBJV(a);
    }
    case E_OBJECT: {
        AnonO *o = anon_new(g->vm, e->fields.n);
        for (int i = 0; i < e->fields.n; i++)
            anon_set(g->vm, o, e->fields.v[i].name, eval_meta_value(g, e->fields.v[i].e));
        return OBJV(o);
    }
    default:
        break;
    }
    FAIL(c, "METADATA", e->pos, "Constant value expected");
}

static void check_duplicate_meta(Compiler *c, const Meta *list) {
    for (const Meta *m = list; m; m = m->next) {
        for (const Meta *before = list; before != m; before = before->next) {
            if (before->name == m->name && m->name->s[0] != ':' && m->pos.f && before->pos.f)
                FAIL(c, "METADATA", m->pos, "Duplicate metadata '%s'", m->name->s);
        }
    }
}

/* An object with a field for each entry, NULL without any. Names with a colon belong to the
 * compiler and are left out. */
static AnonO *build_meta_object(Gen *g, Meta *list) {
    check_duplicate_meta(g->c, list);
    AnonO *o = NULL;
    for (const Meta *m = list; m; m = m->next) {
        if (m->name->s[0] == ':')
            continue;
        if (!o)
            o = anon_new(g->vm, 2);
        Value args = NULLV;
        if (m->params.n) {
            Arr *a = arr_new(g->vm, m->params.n);
            for (int i = 0; i < m->params.n; i++)
                arr_push(g->vm, a, eval_meta_value(g, m->params.v[i]));
            args = OBJV(a);
        }
        anon_set(g->vm, o, m->name, args);
    }
    return o;
}

static void check_native_meta(Compiler *c, Meta *list) {
    const Meta *native = meta_find(list, ":native");
    if (native && native->params.n && native->params.v[0]->k != E_STRING)
        FAIL(c, "METADATA", native->pos, "String expected");
}

/* Notes the metadata of a member in *members, which is created with the first one. */
static void add_member_meta(Gen *g, AnonO **members, const Field *member) {
    AnonO *meta = build_meta_object(g, member->meta);
    if (!meta)
        return;
    if (!*members)
        *members = anon_new(g->vm, 2);
    anon_set(g->vm, *members, member->name, OBJV(meta));
}

/* What haxe.rtti.Meta returns for d: the objects "obj", "fields" and "statics", as far as there is
 * anything in them. The constructor is the field "_", constructors of enums count as fields. */
static void build_class_meta(Gen *g, Decl *d, Class *class) {
    Compiler *c = g->c;
    if (d->flags & DF_STD)
        return;
    check_native_meta(c, d->meta);
    for (int i = 0; i < d->fields.n; i++)
        check_native_meta(c, d->fields.v[i]->meta);
    for (int i = 0; i < d->statics.n; i++)
        check_native_meta(c, d->statics.v[i]->meta);

    AnonO *own = build_meta_object(g, d->meta), *fields = NULL, *statics = NULL;
    AnonO *ctor = d->ctor ? build_meta_object(g, d->ctor->meta) : NULL;
    if (ctor) {
        fields = anon_new(g->vm, 2);
        anon_set(g->vm, fields, ATOM(c, "_"), OBJV(ctor));
    }
    for (int i = 0; i < d->fields.n; i++)
        add_member_meta(g, &fields, d->fields.v[i]);
    for (int i = 0; i < d->statics.n; i++)
        add_member_meta(g, d->k == D_ENUM ? &fields : &statics, d->statics.v[i]);
    if (!own && !fields && !statics)
        return;

    class->meta = anon_new(g->vm, 3);
    if (own)
        anon_set(g->vm, class->meta, ATOM(c, "obj"), OBJV(own));
    if (fields)
        anon_set(g->vm, class->meta, ATOM(c, "fields"), OBJV(fields));
    if (statics)
        anon_set(g->vm, class->meta, ATOM(c, "statics"), OBJV(statics));
}

/* ---- the whole program ---- */

/* The classes that the VM itself makes objects of. */
static void add_runtime_classes(Gen *g, bool with_exceptions) {
    Compiler *c = g->c;
    Program *p = g->p;
    p->c_string = class_for(g, c->d_string);
    p->c_array = class_for(g, c->d_array);
    p->c_enum_value = class_for(g, c->d_enumvalue);
    if (!with_exceptions)
        return;
    Decl *exception = std_type(c, "haxe.Exception");
    Decl *value_exception = std_type(c, "haxe.ValueException");
    p->c_exception = class_for(g, exception);
    p->c_value_exception = class_for(g, value_exception);
    ctor_proto_for(g, exception);
    ctor_proto_for(g, value_exception);
}

/* A function that the compiler adds. It is not in the program's list yet. */
static Proto *new_init_proto(Gen *g) {
    Proto *p = ANEW(g->ca, Proto);
    p->name = ATOM(g->c, "<init>");
    p->cls = "";
    return p;
}

/* A static variable whose initial value has to be computed when the program starts. */
static bool has_storage(Field *f) {
    if (!f->expr || is_method_field(f))
        return false;
    bool is_replaced = f->read == ACC_INLINE ? f->slot < 0 : f->constant != NULL;
    if (is_replaced)
        return false;
    return field_is_physical(f) || f->flags & FF_LOCAL_STATIC;
}

/* Members of abstracts are plain functions. In the program they also belong to a class of their
 * own, together with the statics, which code finds as "_Module.Name_Impl_". */
static void add_abstract_members(Gen *g, Decl *d, const Class *statics) {
    Compiler *c = g->c;
    Class *impl = NULL;
    Names names = {0};
    if (!(d->flags & (DF_STD | DF_CORE | DF_EXTERN))) {
        impl = ANEW(g->ca, Class);
        impl->h.kind = O_CLASS;
        impl->h.perm = 1;
        impl->kind = CK_CLASS;
        impl->core = CORE_OTHER;
        impl->name = d->impl_path ? d->impl_path : ATOM(c, impl_class_path(c, d));
        for (uint32_t i = 0; statics->stat.n && i <= statics->stat.mask; i++) {
            if (statics->stat.e[i].name)
                table_put(g->ca, &impl->stat, statics->stat.e[i]);
        }
        for (int i = 0; i < statics->nsfields; i++)
            VPUSH(CA(c), &names, statics->sfields[i]);
    }
    for (int i = 0; i <= d->fields.n; i++) {
        const bool is_ctor = i == d->fields.n;
        Field *method = is_ctor ? d->ctor : d->fields.v[i];
        if (!method || !method->expr || is_only_inlined(method) ||
            (!is_ctor && (!is_method_field(method) || TEMPLATE_F(method))))
            continue;
        Proto *p = proto_for(g, method);
        if (!impl)
            continue;
        Atom *name = is_ctor ? ATOM(c, "_new") : runtime_name(g, method);
        table_put(g->ca, &impl->stat, (Entry){name, E_SMETHOD, 0, p});
        VPUSH(CA(c), &names, name);
    }
    if (!impl || !names.n)
        return;
    impl->nsfields = names.n;
    impl->sfields = copy_names(g, &names);
    class_index_for(g, impl, d->pos);
}

/* Makes the class of d with everything that exists even when no code asks for it. */
static void add_decl(Gen *g, Decl *d) {
    Class *class = class_for(g, d);
    g->c->sc = d->mod->scope;
    if (TEMPLATE(d))
        return;      /* only its static members exist */
    class_index_for(g, class, d->pos);
    build_class_meta(g, d, class);
    if (d->flags & DF_STD && same_type_path(d, "haxe.ds.Vector"))
        build_vector_class(g, d);
    if (d->k == D_CLASS && !(d->flags & DF_EXTERN))
        ctor_proto_for(g, d);
    if (d->k == D_ABSTRACT)
        add_abstract_members(g, d, class);
}

/* The function that sets up the static variables. Its code knows one source file only, so each run
 * of initializers from one file has a body of its own, which "all" calls. */
typedef struct InitCode {
    Gen *g;
    Fs part;
    Fs all;
} InitCode;

static void finish_init_part(InitCode *init) {
    Gen *g = init->g;
    Fs *part = &init->part, *all = &init->all;
    if (part->code.n) {
        emit(part, I_RETN, 0, 0, 0);
        Proto *p = new_init_proto(g);
        VPUSH(g->ca, &g->p->protos, p);
        const int index = g->p->protos.n - 1;
        const int unused = alloc_reg(all);
        finish_proto(part, p, 0);
        emit(all, I_CALLF, unused, 0, index);
        all->top = unused;
    }
    *part = (Fs){.g = g};
}

static void start_initializer(InitCode *init, const Field *field) {
    if (init->part.file != field->pos.f)
        finish_init_part(init);
    init->part.file = field->pos.f;
    init->part.at = field->pos;
}

/* The static variables of d, then its __init__. */
static void add_initializers(InitCode *init, Decl *d) {
    Gen *g = init->g;
    Fs *f = &init->part;
    g->c->sc = d->mod->scope;
    if (d->k == D_ENUM)
        return;
    for (int i = 0; i < d->statics.n; i++) {
        Field *variable = d->statics.v[i];
        if (variable->elide || !has_storage(variable))
            continue;
        start_initializer(init, variable);
        int saved_top = f->top;
        int value = expr_reg(f, variable->expr);
        emit_d(f, I_SETS, value, global_index_for(g, variable));
        f->top = saved_top;
    }
    if (d->init) {
        start_initializer(init, d->init);
        int unused = alloc_reg(f);
        emit(f, I_CALLF, unused, 0, proto_index_for(g, d->init));
        f->top = unused;
    }
}

static const char *keep_message(Gen *g, const char *message) {
    return arena_strndup(g->ca, message, strlen(message));
}

/* Sets Program.main. entry: the static "main" of the main type. One that cannot run leaves its
 * message in Program.no_main, which is reported when the program is started. */
static void add_entry(Gen *g, const Decl *main, Field *entry) {
    Compiler *c = g->c;
    Program *p = g->p;
    if (is_method_field(entry)) {
        if (has_static_method(entry))
            p->main = proto_for(g, entry);
        else if (g->vm->invocation && entry->flags & FF_EXTERN)
            p->no_main = keep_message(
                g, hx_sprintf(c->k, "Field index for main not found on prototype %s",
                              main->path->s));
        else
            p->no_main = "error[NO_MAIN] The main method has no runtime implementation";
        return;
    }
    /* a variable or dynamic function: a function that calls its value */
    Fs f = {.g = g, .file = entry->pos.f, .at = entry->npos};
    TExpr *callee = tx_static(c, entry, entry->npos);
    emit_stmt(&f, tx_call(c, callee, NULL, 0, c->t_void, entry->npos));
    emit(&f, I_RETN, 0, 0, 0);
    p->main = ANEW(g->ca, Proto);
    p->main->name = entry->name;
    p->main->cls = "";
    p->main->hidden = true;
    VPUSH(g->ca, &p->protos, p->main);
    finish_proto(&f, p->main, 0);
}

/* The message for a program that has no "main" at all, NULL when none was asked for. */
const char *explain_missing_entry(Compiler *c, Arena *arena, const Decl *main) {
    const char *message;
    if (c->main_name && (!main || main->flags & DF_MODULE_FIELDS)) {
        const char *dot = strrchr(c->main_name, '.');
        const char *type = dot ? dot + 1 : c->main_name;
        message = hx_sprintf(c->k, "error[NO_MAIN] Module %s does not define type %s", c->main_name,
                             type);
    } else if (main) {
        SrcFile *file = main->npos.f;
        message = hx_sprintf(
            c->k, "%s:%d:%d: error[NO_MAIN] Invalid -main : %s does not have static function main",
            file ? file->path : "", file ? src_line(file, main->npos.lo) : 1,
            file ? src_col(file, main->npos.lo) : 1, main->path->s);
    } else {
        return NULL;
    }
    return arena_strndup(arena, message, strlen(message));
}

/* The static variables with what the host has to know to access them. Those of the library stay
 * without a description. */
static void describe_globals(Gen *g) {
    Program *p = g->p;
    const int n = g->globals.n;
    const size_t room = (size_t)(n + 1);
    p->nglobals = n;
    p->globals = arena_alloc(g->ca, sizeof *p->globals * room);
    p->gtags = arena_alloc(g->ca, sizeof *p->gtags * room);
    p->gtypes = arena_alloc(g->ca, sizeof *p->gtypes * room);
    p->gshapes = arena_alloc(g->ca, sizeof *p->gshapes * room);
    for (int i = 0; i < n; i++) {
        Field *variable = g->globals.v[i];
        if (!variable || (variable->owner && variable->owner->flags & DF_STD))
            continue;
        Type *t = field_type(g->c, variable);
        p->gtags[i] = make_tag(g, t, false);
        p->gtypes[i] = copy_type_text(g, t);
        p->gshapes[i] = copy_type_shape(g, t);
    }
}

/* The collector rests meanwhile: new objects are not reachable from the program yet. */
void generate(Compiler *c, VM *vm, Decl *main) {
    Gen g = {.c = c, .vm = vm, .p = &vm->pr, .ca = &vm->code};
    Program *p = g.p;
    bool saved_gc_off = vm->gc_off;
    vm->gc_off = true;
    if (c->prune_std)
        mark_runtime_fields(c, main);
    add_runtime_classes(&g, c->catch_support);

    Order o = {.c = c};
    order_all(&o);
    Proto *init_proto = new_init_proto(&g);
    InitCode init = {.g = &g, .part = {.g = &g}, .all = {.g = &g}};
    /* all classes come first, an initializer may use any of them */
    for (int i = 0; i < o.out.n; i++)
        add_decl(&g, o.out.v[i]);
    for (int i = 0; i < o.out.n; i++)
        add_initializers(&init, o.out.v[i]);
    finish_init_part(&init);
    emit(&init.all, I_RETN, 0, 0, 0);

    Field *entry = main ? decl_static(c, main, ATOM(c, "main")) : NULL;
    if (entry)
        add_entry(&g, main, entry);
    compile_pending(&g);
    VPUSH(g.ca, &p->protos, init_proto);
    finish_proto(&init.all, init_proto, 0);
    p->init = init_proto;
    if (!entry)
        p->no_main = explain_missing_entry(c, g.ca, main);
    describe_globals(&g);
    /* class names still live in the arena of the compiler */
    for (int i = 0; i < p->protos.n; i++) {
        Proto *proto = p->protos.v[i];
        if (proto->cls)
            proto->cls = arena_strndup(g.ca, proto->cls, strlen(proto->cls));
    }
    vm->gc_off = saved_gc_off;
}

/* ---- the compile time machine ---- */

/* Here the program is never complete: it grows with what macros need, and new code runs at once. */
static Gen *macro_gen(Compiler *c, VM *vm) {
    if (c->codegen)
        return c->codegen;
    Gen *g = ANEW(CA(c), Gen);
    c->codegen = g;
    g->c = c;
    g->vm = vm;
    g->p = &vm->pr;
    g->ca = &vm->code;
    add_runtime_classes(g, true);
    return g;
}

static bool has_new_decls(const Gen *g) {
    return g->seen_decls < g->c->decls.n || g->seen_wanted != g->c->wanted;
}

/* A type of the program at compile time, with its initializers when all of it is there. */
static void adopt_decl(Gen *g, Decl *d) {
    Compiler *c = g->c;
    Class *class = class_for(g, d);
    if (!TEMPLATE(d)) {
        class_index_for(g, class, d->pos);
        if (d->k == D_CLASS && !(d->flags & DF_EXTERN))
            ctor_proto_for(g, d);
    }
    if (!is_adopted_whole(d))
        return;
    for (int i = 0; i < d->statics.n; i++) {
        if (has_storage(d->statics.v[i]))
            VPUSH(CA(c), &g->program_inits, d->statics.v[i]);
    }
    if (d->init)
        VPUSH(CA(c), &g->program_inits, d->init);
}

/* Takes over the types that came with new modules: all of them exist at run time and have their
 * static variables set, used or not. */
static void adopt_new_decls(Gen *g) {
    Compiler *c = g->c;
    VEC(Listed) all = {0};
    while (has_new_decls(g)) {      /* typing a class may bring more */
        g->seen_decls = c->decls.n;
        g->seen_wanted = c->wanted;
        for (int i = 0; i < c->decls.n; i++) {
            Decl *d = c->decls.v[i];
            if (d->taken || d->flags & DF_STD || (d->mod && d->mod->idle))
                continue;
            d->taken = true;
            type_class(c, d);
            VPUSH(CA(c), &all, list_decl(d, i));
        }
    }
    if (!all.n)
        return;
    /* which templates are used the way they are written */
    for (int i = 0; i < all.n; i++)
        generic_walk_class(c, all.v[i].d);
    qsort(all.v, (size_t)all.n, sizeof *all.v, compare_modules);
    Order o = {.c = c};
    for (int i = 0; i < all.n; i++)
        order_decl(&o, all.v[i].d);
    for (int i = 0; i < o.out.n; i++) {
        Decl *d = o.out.v[i];
        if (d->taken && d->phase >= PH_TYPED)
            adopt_decl(g, d);
    }
}

/* A function that sets one static variable or calls one __init__. */
static Proto *compile_initializer(Gen *g, Field *field) {
    Fs f = {.g = g, .at = field->pos, .file = field->pos.f};
    Scope *saved_scope = g->c->sc;
    g->c->sc = field->scope;
    if (is_method_field(field)) {
        int unused = alloc_reg(&f);
        emit(&f, I_CALLF, unused, 0, proto_index_for(g, field));
    } else {
        int value = expr_reg(&f, field->expr);
        emit_d(&f, I_SETS, value, global_index_for(g, field));
    }
    emit(&f, I_RETN, 0, 0, 0);
    g->c->sc = saved_scope;
    Proto *p = new_init_proto(g);
    finish_proto(&f, p, 0);
    return p;
}

/* Makes room for the static variables that were added; the others keep their values. */
static void grow_globals(Gen *g) {
    Program *p = g->p;
    if (g->globals.n <= p->nglobals)
        return;
    Value *grown = arena_alloc(g->ca, sizeof *grown * (size_t)(g->globals.n + 1));
    if (p->nglobals)
        memcpy(grown, p->globals, sizeof *grown * (size_t)p->nglobals);
    p->globals = grown;
    p->nglobals = g->globals.n;
}

static void verify_or_fail(Gen *g, Proto *p) {
    const char *fault = verify_proto(g->p, p, g->ca);
    if (fault)
        FAIL(g->c, "INTERNAL", (Pos){0}, "%s", fault);
}

/* Emits everything reachable and runs new static initializers: those of the library, inner ones
 * first, then those of the program. False when one of them throws. */
static bool settle_program(Gen *g) {
    Compiler *c = g->c;
    Program *p = g->p;
    VEC(Proto *) library = {0}, program = {0};
    /* compiling an initializer may need more functions, types and initializers */
    for (;;) {
        adopt_new_decls(g);
        compile_pending(g);
        if (program.n < g->program_inits.n) {
            Proto *init = compile_initializer(g, g->program_inits.v[program.n]);
            VPUSH(CA(c), &program, init);
        } else if (library.n < g->library_inits.n) {
            Proto *init = compile_initializer(g, g->library_inits.v[library.n]);
            VPUSH(CA(c), &library, init);
        } else if (!has_new_decls(g)) {
            break;
        }
    }
    g->library_inits.n = g->program_inits.n = 0;
    grow_globals(g);

    for (; g->verified < p->protos.n; g->verified++)
        verify_or_fail(g, p->protos.v[g->verified]);
    for (int i = 0; i < library.n; i++)
        verify_or_fail(g, library.v[i]);
    for (int i = 0; i < program.n; i++)
        verify_or_fail(g, program.v[i]);

    Value ignored;
    /* an initializer that another one asked for was noted after it */
    for (int i = library.n - 1; i >= 0; i--) {
        if (!vm_call_proto(g->vm, library.v[i], NULL, 0, &ignored))
            return false;
    }
    for (int i = 0; i < program.n; i++) {
        if (!vm_call_proto(g->vm, program.v[i], NULL, 0, &ignored))
            return false;
    }
    return true;
}

Proto *code_add(Compiler *c, VM *vm, Field *f) {
    bool saved_gc_off = vm->gc_off;
    vm->gc_off = true;
    Gen *g = macro_gen(c, vm);
    Proto *p = proto_for(g, f);
    bool ok = settle_program(g);
    vm->gc_off = saved_gc_off;
    return ok ? p : NULL;
}

Class *code_class(Compiler *c, VM *vm, Decl *d) {
    Gen *g = macro_gen(c, vm);
    if (d->rt && d->k == D_ENUM && ((Class *)d->rt)->h.flag)
        return d->rt;
    bool saved_gc_off = vm->gc_off;
    vm->gc_off = true;
    Class *class = class_for(g, d);
    if (d->k == D_CLASS) {
        ctor_proto_for(g, d);
        class_index_for(g, class, d->pos);
    }
    if (d->k == D_ENUM) {
        /* registered constructors are roots of their shared values */
        int index;
        class->h.flag = 1;
        for (int i = 0; i < d->statics.n; i++) {
            if (d->statics.v[i]->kind == F_CTOR)
                ctor_for(g, d->statics.v[i], &index);
        }
    }
    if (!settle_program(g))
        FAIL(c, "MACRO_CONTEXT", d->pos, "Uncaught exception in a static initializer");
    vm->gc_off = saved_gc_off;
    return class;
}
