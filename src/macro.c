/* Syntax trees as data: conversion shared by macro arguments, "macro" quotations and "case macro"
 * patterns. The three walk a tree in the same way (cv_*) and differ only in what a node is made of,
 * so everything specific to a mode sits in the node builders at the top. The way back from values
 * to syntax is unquote.c.
 *
 * Sections: enum values and handles, node builders, types, declarations, expressions, entry points.
 *
 * Constructors and fields are looked up by name in haxe.macro.Expr and haxe.macro.Type; their
 * argument order here has to follow those declarations. */
#include "macro.h"

#include <stdio.h>

/* ---- enum values and handles ---- */

Decl *macro_decl(Compiler *c, const char *mod, const char *name) {
    Module *m = load_module(c, ATOM(c, mod), (Pos){0}, true);
    Atom *a = ATOM(c, name);
    for (int i = 0; i < m->types.n; i++) {
        if (m->types.v[i]->name == a)
            return m->types.v[i];
    }
    FAIL(c, "INTERNAL", (Pos){0}, "Missing type %s.%s", mod, name);
}

/* See mk_enum() for the spelling of type. */
static Decl *load_enum_decl(Compiler *c, const char *type) {
    if (!strncmp(type, "Context.", 8))
        return macro_decl(c, "haxe.macro.Context", type + 8);
    const char *dot = strchr(type, '.');
    if (dot)
        return macro_decl(c, "haxe.macro.Type", dot + 1);
    return macro_decl(c, "haxe.macro.Expr", type);
}

/* A constructor without parameters has one shared value for the whole life of the machine. */
static Value shared_enum_value(Mac *m, Ctor *ctor) {
    if (ctor->single.t == V_NULL) {
        EnumV *e = (EnumV *)vm_alloc(m->vm, sizeof *e, O_ENUM);
        e->c = ctor;
        ctor->single = OBJV(e);
    }
    return ctor->single;
}

Value mk_enum(Mac *m, const char *type, const char *name, Value *a, int n) {
    Decl *d = load_enum_decl(m->mc, type);
    ensure(m->mc, d, PH_FIELDS);
    Class *k = code_class(m->mc, m->vm, d);
    for (int i = 0; i < k->nctors; i++) {
        Ctor *ctor = k->ctors[i];
        if (strcmp(ctor->name->s, name))
            continue;
        if (!ctor->n)
            return shared_enum_value(m, ctor);

        EnumV *e = (EnumV *)vm_alloc(m->vm, sizeof *e + sizeof(Value) * (size_t)ctor->n, O_ENUM);
        e->c = ctor;
        e->n = ctor->n;
        for (int j = 0; j < ctor->n; j++)
            e->a[j] = j < n ? a[j] : NULLV;
        return OBJV(e);
    }
    FAIL(m->mc, "INTERNAL", (Pos){0}, "Missing constructor %s.%s", type, name);
}

Value mk_handle(Mac *m, HandleTag tag, void *p) {
    Handle *h = (Handle *)vm_alloc(m->vm, sizeof *h, O_HANDLE);
    h->tag = tag;
    h->p = p;
    return OBJV(h);
}

Value mk_pos(Mac *m, Pos p) {
    /* class_of() needs the class as soon as the first position exists */
    if (!m->vm->pr.c_pos)
        m->vm->pr.c_pos = code_class(m->mc, m->vm, load_enum_decl(m->mc, "Position"));
    Value v = mk_handle(m, H_POS, p.f);
    AS(Handle, v)->lo = p.lo;
    AS(Handle, v)->hi = p.hi;
    return v;
}

/* ---- node builders ---- */

static Expr *new_expr(Cv *x, EKind k, Pos p) {
    return mk_expr(x->c->k, k, p);
}

static Nd null_node(Cv *x, Pos p) {
    if (x->mode == CV_VALUE)
        return (Nd){NULLV, NULL};
    return (Nd){NULLV, mk_ident(x->c->k, "null", p)};
}

static Nd bool_node(Cv *x, bool b, Pos p) {
    if (x->mode == CV_VALUE)
        return (Nd){BOOLV(b), NULL};
    return (Nd){NULLV, mk_ident(x->c->k, b ? "true" : "false", p)};
}

static Nd text_node(Cv *x, Atom *a, Pos p) {
    if (x->mode == CV_VALUE)
        return (Nd){str_atom(x->m->vm, a), NULL};
    Expr *e = new_expr(x, E_STRING, p);
    e->name = a;
    return (Nd){NULLV, e};
}

/* Names written as $name come from a variable of the quoting code. */
static Nd name_node(Cv *x, Atom *a, Pos p) {
    if (!a)
        return null_node(x, p);
    if (x->mode != CV_VALUE && a->s[0] == '$' && a->len > 1)
        return (Nd){NULLV, mk_ident(x->c->k, a->s + 1, p)};
    return text_node(x, a, p);
}

/* A field of a structure. "?name" marks one that is left out when its value is null. */
typedef struct NamedNode {
    const char *name;
    Nd node;
} NamedNode;

static Nd object_node(Cv *x, Pos p, const NamedNode *fields, int n) {
    if (x->mode == CV_VALUE) {
        AnonO *o = anon_new(x->m->vm, n);
        for (int i = 0; i < n; i++) {
            const bool optional = *fields[i].name == '?';
            Value v = fields[i].node.v;
            if (!optional || v.t != V_NULL)
                anon_set(x->m->vm, o, ATOM(x->c, fields[i].name + optional), v);
        }
        return (Nd){OBJV(o), NULL};
    }

    Expr *e = new_expr(x, E_OBJECT, p);
    for (int i = 0; i < n; i++) {
        const bool optional = *fields[i].name == '?';
        Expr *value = fields[i].node.e;
        if (!value)
            continue; /* positions never take part in patterns */
        if (optional && value->k == E_IDENT && !strcmp(value->name->s, "null"))
            continue;
        ObjField f = {.name = ATOM(x->c, fields[i].name + optional), .pos = p, .e = value};
        VPUSH(CA(x->c), &e->fields, f);
    }
    return (Nd){NULLV, e};
}
/* OBJ(x, p, {"name", node}, ...): the list is written out twice but evaluated once, the second copy
 * only stands inside sizeof. The same holds for EN. */
#define OBJ(x, p, ...)                                                                             \
    object_node((x), (p), (NamedNode[]){__VA_ARGS__},                                              \
                (int)(sizeof((NamedNode[]){__VA_ARGS__}) / sizeof(NamedNode)))

/* A constructor call: the value itself, code that refers to the constructor directly no matter what
 * the quoting module imports, or a pattern that names it. */
static Nd enum_node(Cv *x, Pos p, const char *type, const char *name, const Nd *args, int n) {
    if (x->mode == CV_VALUE) {
        Value v[8];
        for (int i = 0; i < n; i++)
            v[i] = args[i].v;
        return (Nd){mk_enum(x->m, type, name, v, n), NULL};
    }

    Expr *ctor;
    if (x->mode == CV_PAT) {
        ctor = mk_ident(x->c->k, name, p);
    } else {
        Decl *d = load_enum_decl(x->c, type);
        ensure(x->c, d, PH_FIELDS);
        ctor = new_expr(x, E_TYPED, p);
        ctor->typed = tx_static(x->c, decl_static(x->c, d, ATOM(x->c, name)), p);
    }
    if (!n)
        return (Nd){NULLV, ctor};
    Expr *call = new_expr(x, E_CALL, p);
    call->a = ctor;
    for (int i = 0; i < n; i++)
        VPUSH(CA(x->c), &call->args, args[i].e);
    return (Nd){NULLV, call};
}
#define EN(x, p, type, name, ...)                                                                  \
    enum_node((x), (p), (type), (name), (Nd[]){__VA_ARGS__},                                       \
              (int)(sizeof((Nd[]){__VA_ARGS__}) / sizeof(Nd)))
#define EN0(x, p, type, name) enum_node((x), (p), (type), (name), NULL, 0)

/* An array under construction. */
typedef struct NodeList {
    Cv *x;
    Nd n;
} NodeList;

static NodeList new_list(Cv *x, Pos p) {
    NodeList l = {.x = x};
    if (x->mode == CV_VALUE)
        l.n.v = OBJV(arr_new(x->m->vm, 4));
    else
        l.n.e = new_expr(x, E_ARRAYDECL, p);
    return l;
}

static void list_add(NodeList *l, Nd v) {
    if (l->x->mode == CV_VALUE)
        arr_push(l->x->m->vm, AS(Arr, l->n.v), v.v);
    else
        VPUSH(CA(l->x->c), &l->n.e->args, v.e);
}

/* Call of a function of the support class haxe.macro.Reify. */
static Expr *reify_call(Cv *x, const char *name, Expr **a, int n, Pos p) {
    Decl *d = macro_decl(x->c, "haxe.macro.Reify", "Reify");
    ensure(x->c, d, PH_FIELDS);
    Expr *e = new_expr(x, E_CALL, p);
    e->a = new_expr(x, E_TYPED, p);
    e->a->typed = tx_static(x->c, decl_static(x->c, d, ATOM(x->c, name)), p);
    for (int i = 0; i < n; i++)
        VPUSH(CA(x->c), &e->args, a[i]);
    return e;
}

static Expr *int_expr(Cv *x, int v, Pos p) {
    Expr *e = new_expr(x, E_INT, p);
    e->name = ATOM(x->c, hx_sprintf(x->c->k, "%d", v));
    return e;
}

/* The number under which generated code names a file, see reify_pos() in context.c. */
static int ensure_file_id(Mac *m, Compiler *c, SrcFile *f) {
    for (int i = 0; i < m->files.n; i++) {
        if (m->files.v[i] == f)
            return i;
    }
    VPUSH(CA(c), &m->files, f);
    return m->files.n - 1;
}

/* Has no expression in patterns: object_node() leaves the field out. */
static Nd pos_node(Cv *x, Pos p) {
    if (x->fix)
        p = x->within ? (Pos){x->fix->f, x->fix->lo + p.lo, x->fix->lo + p.hi} : *x->fix;
    if (x->mode == CV_VALUE)
        return (Nd){mk_pos(x->m, p), NULL};
    if (x->mode == CV_PAT)
        return (Nd){NULLV, NULL};
    if (x->at)
        return (Nd){NULLV, x->at};

    Expr *path = new_expr(x, E_STRING, p);
    path->name = ATOM(x->c, p.f ? p.f->path : "?");
    int id = p.f && x->c->is_macro ? ensure_file_id(mac_get(x->c), x->c, p.f) : 0;
    Expr *a[4] = {int_expr(x, id, p), path, int_expr(x, p.lo, p), int_expr(x, p.hi, p)};
    return (Nd){NULLV, reify_call(x, "pos", a, 4, p)};
}

/* A position that is optional in haxe.macro.Expr: only values have it,
 * so quoted code stays short. */
static Nd extra_pos_node(Cv *x, Pos where, Pos p) {
    return x->mode == CV_VALUE ? pos_node(x, where) : null_node(x, p);
}

/* ---- types ---- */

static Expr *path_step(Cv *x, Expr *on, Atom *name, Pos p) {
    Expr *r = new_expr(x, on ? E_FIELD : E_IDENT, p);
    r->a = on;
    r->name = name;
    r->npos = p;
    return r;
}

static NodeList type_args(Cv *x, TypePath *t, Pos p, NodeList l) {
    for (int i = 0; i < t->params.n; i++) {
        TypeArg *a = &t->params.v[i];
        if (a->t)
            list_add(&l, EN(x, p, "TypeParam", "TPType", cv_ctype(x, a->t)));
        else
            list_add(&l, EN(x, p, "TypeParam", "TPExpr", cv_expr(x, a->e)));
    }
    return l;
}

/* $name alone in place of a type path, in a quotation. */
static bool is_path_variable(Cv *x, const TypePath *t) {
    return x->mode != CV_VALUE && t->name->s[0] == '$' && !t->pack.n && !t->sub;
}

static Nd path_node(Cv *x, TypePath *t, Pos p) {
    if (is_path_variable(x, t)) {
        Expr *on = mk_ident(x->c->k, t->name->s + 1, p);
        if (!t->params.n)
            return (Nd){NULLV, on};
        /* the written parameters replace those of the value */
        NodeList params = type_args(x, t, p, new_list(x, p));
        return OBJ(x, p, {"pack", {NULLV, path_step(x, on, ATOM(x->c, "pack"), p)}},
                   {"name", {NULLV, path_step(x, on, ATOM(x->c, "name"), p)}},
                   {"sub", {NULLV, path_step(x, on, ATOM(x->c, "sub"), p)}},
                   {"params", params.n});
    }

    NodeList pack = new_list(x, p), params = new_list(x, p);
    for (int i = 0; i < t->pack.n; i++)
        list_add(&pack, name_node(x, t->pack.v[i], p));
    params = type_args(x, t, p, params);
    if (x->mode == CV_VALUE)
        return OBJ(x, p, {"pack", pack.n}, {"name", name_node(x, t->name, p)},
                   {"params", params.n}, {"?sub", name_node(x, t->sub, p)},
                   {"pos", pos_node(x, t->pos)});
    return OBJ(x, p, {"pack", pack.n}, {"name", name_node(x, t->name, p)}, {"params", params.n},
               {"?sub", name_node(x, t->sub, p)});
}

static NodeList ctype_list(Cv *x, const CType *t, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < t->args.n; i++)
        list_add(&l, cv_ctype(x, t->args.v[i]));
    return l;
}

static CType *type_syntax(Compiler *c, Type *t, Pos p);

Nd cv_ctype(Cv *x, CType *t) {
    if (!t)
        return null_node(x, (Pos){0});
    Pos p = t->pos;
    switch (t->k) {
    case CT_PATH:
        if (is_path_variable(x, &t->path) && !t->path.params.n)
            return (Nd){NULLV, mk_ident(x->c->k, t->path.name->s + 1, p)};
        return EN(x, p, "ComplexType", "TPath", path_node(x, &t->path, p));
    case CT_FUN: {
        NodeList args = ctype_list(x, t, p);
        return EN(x, p, "ComplexType", "TFunction", args.n, cv_ctype(x, t->ret));
    }
    case CT_ANON:
        return EN(x, p, "ComplexType", "TAnonymous", cv_fields(x, t->fields.v, t->fields.n));
    case CT_PARENT:
        return EN(x, p, "ComplexType", "TParent", cv_ctype(x, t->ret));
    case CT_EXTEND: {
        NodeList paths = new_list(x, p);
        for (int i = 0; i < t->ext.n; i++)
            list_add(&paths, path_node(x, t->ext.v[i], p));
        return EN(x, p, "ComplexType", "TExtend", paths.n,
                  cv_fields(x, t->fields.v, t->fields.n));
    }
    case CT_OPTIONAL:
        return EN(x, p, "ComplexType", "TOptional", cv_ctype(x, t->ret));
    case CT_NAMED:
        return EN(x, p, "ComplexType", "TNamed", name_node(x, t->name, p), cv_ctype(x, t->ret));
    case CT_INTER: {
        NodeList types = ctype_list(x, t, p);
        return EN(x, p, "ComplexType", "TIntersection", types.n);
    }
    case CT_TYPED: {
        CType *written = type_syntax(x->c, t->typed, p);
        return written ? cv_ctype(x, written) : null_node(x, p);
    }
    default:
        break;
    }
    FAIL(x->c, "UNSUPPORTED", p, "This type cannot be quoted yet");
}

static Nd ctype_or_null(Cv *x, CType *t, Pos p) {
    return t ? cv_ctype(x, t) : null_node(x, p);
}

static CType *new_ctype(Compiler *c, CTKind k, Pos p) {
    CType *t = ANEW(CA(c), CType);
    t->k = (uint8_t)k;
    t->pos = p;
    return t;
}

/* The path of a declaration with its arguments. A type parameter and a private type have only
 * their name. NULL when an argument is not known, so there is no way to write it. */
static CType *inst_syntax(Compiler *c, Type *t, Pos p) {
    Decl *d = t->i.d;
    CType *r = new_ctype(c, CT_PATH, p);
    r->path.pos = (Pos){0};
    const bool hidden = d->flags & DF_PRIVATE && d->mod;
    const char *s = d->k == D_PARAM || hidden ? "" : d->mod->pack->s;
    while (*s) {
        const char *end = strchr(s, '.');
        size_t n = end ? (size_t)(end - s) : strlen(s);
        VPUSH(CA(c), &r->path.pack, atom_n(c->at, s, n));
        s += n + (end != NULL);
    }
    if (d->k == D_PARAM || hidden || d->mod->name == d->name) {
        r->path.name = d->name;
    } else {
        r->path.name = d->mod->name;
        r->path.sub = d->name;
    }

    for (int i = 0; i < d->params.n; i++) {
        Type *arg = ty_resolve(t->i.p[i]);
        if (arg->k == TY_INST && arg->i.d->flags & DF_CONST_PARAM) {
            /* a constant as an argument: its declaration keeps the expression in scope */
            TypeArg constant = {.e = (Expr *)arg->i.d->scope};
            VPUSH(CA(c), &r->path.params, constant);
            continue;
        }
        TypeArg a = {.t = type_syntax(c, t->i.p[i], p)};
        if (!a.t)
            return NULL;
        VPUSH(CA(c), &r->path.params, a);
    }
    return r;
}

/* Arguments are wrapped as ?name:Type, optional outside, named inside. fill_method() unwraps them
 * in the same order. */
static CType *function_syntax(Compiler *c, Type *t, Pos p) {
    CType *r = new_ctype(c, CT_FUN, p);
    for (int i = 0; i < t->fn.n; i++) {
        const TArg *arg = &t->fn.a[i];
        CType *a = type_syntax(c, arg->t, p);
        if (!a)
            return NULL;
        if (arg->name && arg->name->len) {
            CType *named = new_ctype(c, CT_NAMED, p);
            named->name = arg->name;
            named->ret = a;
            a = named;
        }
        if (arg->opt) {
            CType *optional = new_ctype(c, CT_OPTIONAL, p);
            optional->ret = a;
            a = optional;
        }
        VPUSH(CA(c), &r->args, a);
    }
    r->ret = type_syntax(c, t->fn.ret, p);
    return r->ret ? r : NULL;
}

/* call: the word for a property with an accessor function, "get" or "set". */
static const char *accessor_word(AccKind k, const char *call) {
    switch (k) {
    case ACC_NO: return "null";
    case ACC_NEVER: return "never";
    case ACC_CALL: return call;
    default: return "default";
    }
}

/* Turns a declaration whose type is a function type into a method without a body. */
static void fill_method(Compiler *c, FieldDecl *d) {
    const CType *type = d->type;
    d->kind = FD_FUN;
    d->fn = ANEW(CA(c), Func);
    d->fn->ret = type->ret;
    for (int i = 0; i < type->args.n; i++) {
        CType *t = type->args.v[i];
        FunArg a = {.name = ATOM(c, "")};
        if (t->k == CT_OPTIONAL) {
            a.opt = true;
            t = t->ret;
        }
        if (t->k == CT_NAMED) {
            a.name = t->name;
            t = t->ret;
        }
        a.type = t;
        VPUSH(CA(c), &d->fn->args, a);
    }
}

static FieldDecl *field_syntax(Compiler *c, Field *f, Pos p) {
    FieldDecl *d = ANEW(CA(c), FieldDecl);
    d->name = f->name;
    d->pos = f->pos;
    d->meta = f->meta;
    if (f->flags & FF_FINAL) {
        d->flags |= AC_FINAL;
        VPUSH(CA(c), &d->access, ((Access){.k = AC_FINAL}));
    }
    if (f->flags & FF_PUBLIC) {
        d->flags |= AC_PUBLIC;
        VPUSH(CA(c), &d->access, ((Access){.k = AC_PUBLIC}));
    }
    d->type = type_syntax(c, field_type(c, f), p);
    if (f->kind == F_METHOD && d->type && d->type->k == CT_FUN) {
        fill_method(c, d);
    } else {
        d->kind = FD_PROP;
        d->get = ATOM(c, accessor_word(f->read, "get"));
        d->set = ATOM(c, accessor_word(f->write, "set"));
    }
    return d;
}

/* Structures are written back in descending name order. */
static CType *structure_syntax(Compiler *c, Type *t, Pos p) {
    CType *r = new_ctype(c, CT_ANON, p);
    for (int i = 0; i < t->an->f.n; i++)
        VPUSH(CA(c), &r->fields, field_syntax(c, t->an->f.v[i], p));

    FieldDecl **v = r->fields.v;
    for (int i = 1; i < r->fields.n; i++) {
        for (int k = i; k > 0 && strcmp(v[k - 1]->name->s, v[k]->name->s) < 0; k--) {
            FieldDecl *moved = v[k];
            v[k] = v[k - 1];
            v[k - 1] = moved;
        }
    }
    return r;
}

/* A type that is already resolved, written the way a program would name it. NULL while it, or a
 * part that has to be written, is unknown. */
static CType *type_syntax(Compiler *c, Type *t, Pos p) {
    t = ty_resolve(t);
    switch (t->k) {
    case TY_MONO:
        return NULL;
    case TY_DYN: {
        CType *r = new_ctype(c, CT_PATH, p);
        r->path.name = ATOM(c, "Dynamic");
        if (t->dyn) {
            TypeArg a = {.t = type_syntax(c, t->dyn, p)};
            if (a.t)
                VPUSH(CA(c), &r->path.params, a);
        }
        return r;
    }
    case TY_INST:
        return inst_syntax(c, t, p);
    case TY_FUN:
        return function_syntax(c, t, p);
    case TY_ANON: {
        const Decl *statics = statics_typedef(c, t);
        return statics ? inst_syntax(c, statics->self, p) : structure_syntax(c, t, p);
    }
    }
    return NULL;
}

CType *ctype_of(Compiler *c, Type *t, Pos p) {
    return type_syntax(c, t, p);
}

/* ---- declarations ---- */

Nd cv_metas(Cv *x, Meta *m) {
    NodeList l = new_list(x, (Pos){0});
    for (; m; m = m->next) {
        NodeList params = new_list(x, m->pos);
        for (int i = 0; i < m->params.n; i++)
            list_add(&params, cv_expr(x, m->params.v[i]));
        list_add(&l, OBJ(x, m->pos, {"name", text_node(x, m->name, m->pos)}, {"params", params.n},
                         {"pos", pos_node(x, m->pos)}));
    }
    return l.n;
}

/* Values always have the list, quotations only when something is in it. */
static Nd metas_or_null(Cv *x, Meta *m, Pos p) {
    return x->mode == CV_VALUE || m ? cv_metas(x, m) : null_node(x, p);
}

static Nd expr_or_null(Cv *x, Expr *e, Pos p) {
    return e ? cv_expr(x, e) : null_node(x, p);
}

/* A structure lists its fields in the order they are set, which reflection and tracing show. That
 * is why the three forms are written out. */
static Nd type_params_node(Cv *x, TPDecls *t, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < t->n; i++) {
        TypeParamDecl *d = &t->v[i];
        NodeList bounds = new_list(x, d->pos), none = new_list(x, d->pos);
        if (d->whole) {
            list_add(&bounds, cv_ctype(x, d->whole));
        } else {
            for (int k = 0; k < d->constraints.n; k++)
                list_add(&bounds, cv_ctype(x, d->constraints.v[k]));
        }

        if (d->def)
            list_add(&l, OBJ(x, d->pos, {"name", name_node(x, d->name, d->pos)},
                             {"defaultType", cv_ctype(x, d->def)}, {"params", none.n},
                             {"constraints", bounds.n}, {"meta", cv_metas(x, d->meta)}));
        else if (x->mode != CV_VALUE)
            list_add(&l, OBJ(x, d->pos, {"name", name_node(x, d->name, d->pos)},
                             {"params", none.n}, {"constraints", bounds.n},
                             {"meta", cv_metas(x, d->meta)}));
        else
            list_add(&l, OBJ(x, d->pos, {"name", name_node(x, d->name, d->pos)},
                             {"params", none.n}, {"constraints", bounds.n},
                             {"meta", cv_metas(x, d->meta)}, {"name_pos", pos_node(x, d->pos)}));
    }
    return l.n;
}

static Nd function_node(Cv *x, Func *f, Pos p) {
    NodeList args = new_list(x, p);
    for (int i = 0; i < f->args.n; i++) {
        FunArg *a = &f->args.v[i];
        list_add(&args, OBJ(x, a->pos, {"name", name_node(x, a->name, a->pos)},
                            {"opt", bool_node(x, a->opt, a->pos)},
                            {"type", ctype_or_null(x, a->type, a->pos)},
                            {x->mode == CV_VALUE ? "value" : "?value",
                             expr_or_null(x, a->value, a->pos)},
                            {"?meta", metas_or_null(x, a->meta, p)},
                            {"?name_pos", extra_pos_node(x, a->pos, p)}));
    }
    return OBJ(x, p, {"args", args.n}, {"ret", ctype_or_null(x, f->ret, p)},
               {"expr", expr_or_null(x, f->body, p)},
               {"params", type_params_node(x, &f->params, p)});
}

/* ORDER ACCESS: the same pairs the other way round are in unquote.c. */
static const struct {
    int flag;           /* AC_* */
    const char *name;
} access_names[] = {
    {AC_PUBLIC, "APublic"},
    {AC_PRIVATE, "APrivate"},
    {AC_STATIC, "AStatic"},
    {AC_OVERRIDE, "AOverride"},
    {AC_DYNAMIC, "ADynamic"},
    {AC_INLINE, "AInline"},
    {AC_MACRO, "AMacro"},
    {AC_FINAL, "AFinal"},
    {AC_EXTERN, "AExtern"},
    {AC_ABSTRACT, "AAbstract"},
    {AC_OVERLOAD, "AOverload"},
};

static NodeList access_list(Cv *x, const FieldDecl *f, Pos p) {
    NodeList l = new_list(x, p);
    for (int k = 0; k < f->access.n; k++) {
        for (size_t j = 0; j < sizeof access_names / sizeof *access_names; j++) {
            if (access_names[j].flag == f->access.v[k].k)
                list_add(&l, EN0(x, p, "Access", access_names[j].name));
        }
    }
    return l;
}

static Nd field_kind_node(Cv *x, FieldDecl *f, Pos p) {
    if (f->kind == FD_FUN)
        return EN(x, p, "FieldType", "FFun", function_node(x, f->fn, p));
    if (f->kind == FD_PROP)
        return EN(x, p, "FieldType", "FProp", name_node(x, f->get, p), name_node(x, f->set, p),
                  ctype_or_null(x, f->type, p), expr_or_null(x, f->init, p));
    return EN(x, p, "FieldType", "FVar", ctype_or_null(x, f->type, p), expr_or_null(x, f->init, p));
}

Nd cv_fields(Cv *x, FieldDecl **v, int n) {
    const bool value = x->mode == CV_VALUE; /* doc and access are always there in values */
    NodeList l = new_list(x, n ? v[0]->pos : (Pos){0});
    for (int i = 0; i < n; i++) {
        FieldDecl *f = v[i];
        Pos p = f->pos;
        NodeList access = access_list(x, f, p);
        Nd kind = field_kind_node(x, f, p);
        list_add(&l, OBJ(x, p, {"name", name_node(x, f->name, p)},
                         {value ? "doc" : "?doc",
                          f->doc ? text_node(x, f->doc, p) : null_node(x, p)},
                         {value ? "access" : "?access",
                          value || f->access.n ? access.n : null_node(x, p)},
                         {"kind", kind}, {"pos", pos_node(x, p)},
                         {"?meta", metas_or_null(x, f->meta, p)},
                         {"?name_pos", extra_pos_node(x, f->npos, p)}));
    }
    return l.n;
}

/* The TypeDefinition of "macro class ...". What an interface extends counts as its interfaces. */
static Nd class_node(Cv *x, TypeDecl *d) {
    Pos p = d->pos;
    NodeList interfaces = new_list(x, p), pack = new_list(x, p);
    bool is_interface = d->k == TD_INTERFACE;
    for (int i = 0; i < d->implements.n; i++)
        list_add(&interfaces, path_node(x, d->implements.v[i], p));
    for (int i = 0; is_interface && i < d->extends.n; i++)
        list_add(&interfaces, path_node(x, d->extends.v[i], p));

    Nd super;
    if (!is_interface && d->extends.n)
        super = path_node(x, d->extends.v[0], p);
    else
        super = null_node(x, p);
    /* TDClass(superClass, interfaces, isInterface, isFinal, isAbstract) */
    Nd kind = EN(x, p, "TypeDefKind", "TDClass", super, interfaces.n, bool_node(x, is_interface, p),
                 bool_node(x, false, p), bool_node(x, false, p));
    return OBJ(x, p, {"pack", pack.n}, {"name", name_node(x, d->name, p)}, {"pos", pos_node(x, p)},
               {"meta", cv_metas(x, d->meta)}, {"params", type_params_node(x, &d->params, p)},
               {"isExtern", bool_node(x, false, p)}, {"kind", kind},
               {"fields", cv_fields(x, d->fields.v, d->fields.n)});
}

/* ---- expressions ---- */

/* ORDER OPERATOR: names of the operators (OP_* in lexer.h) in haxe.macro.Expr.Binop and Unop.
 * unquote.c holds the same two tables for the way back; a new operator needs both. */
static const char *const binops[] = {
    [OP_ADD] = "OpAdd",
    [OP_MULT] = "OpMult",
    [OP_DIV] = "OpDiv",
    [OP_SUB] = "OpSub",
    [OP_ASSIGN] = "OpAssign",
    [OP_EQ] = "OpEq",
    [OP_NEQ] = "OpNotEq",
    [OP_GT] = "OpGt",
    [OP_GTE] = "OpGte",
    [OP_LT] = "OpLt",
    [OP_LTE] = "OpLte",
    [OP_AND] = "OpAnd",
    [OP_OR] = "OpOr",
    [OP_XOR] = "OpXor",
    [OP_BOOL_AND] = "OpBoolAnd",
    [OP_BOOL_OR] = "OpBoolOr",
    [OP_SHL] = "OpShl",
    [OP_SHR] = "OpShr",
    [OP_USHR] = "OpUShr",
    [OP_MOD] = "OpMod",
    [OP_INTERVAL] = "OpInterval",
    [OP_ARROW] = "OpArrow",
    [OP_IN] = "OpIn",
    [OP_NULL_COAL] = "OpNullCoal",
};
static const char *const unops[] = {
    [OP_INCR] = "OpIncrement",
    [OP_DECR] = "OpDecrement",
    [OP_NOT] = "OpNot",
    [OP_NEG] = "OpNeg",
    [OP_NEGBITS] = "OpNegBits",
    [OP_SPREAD] = "OpSpread",
};

/* An operator as a finished value, without a conversion around it. */
Value op_val(Mac *m, int op, bool unary) {
    if (unary)
        return mk_enum(m, "Unop", unops[op], NULL, 0);
    if (!(op & OP_ASSIGN_OP))
        return mk_enum(m, "Binop", binops[op], NULL, 0);
    Value inner = op_val(m, op & ~OP_ASSIGN_OP, false);
    return mk_enum(m, "Binop", "OpAssignOp", &inner, 1);
}

Nd cv_binop(Cv *x, int op, Pos p) {
    if (op & OP_ASSIGN_OP)
        return EN(x, p, "Binop", "OpAssignOp", cv_binop(x, op & ~OP_ASSIGN_OP, p));
    return EN0(x, p, "Binop", binops[op]);
}

Nd cv_unop(Cv *x, int op, Pos p) {
    return EN0(x, p, "Unop", unops[op]);
}

/* Whether the expression is `$name{...}`, which only means something in quotations. */
static bool is_reification(Cv *x, Expr *e, const char *name) {
    return x->mode != CV_VALUE && e->k == E_META && !strcmp(e->meta->name->s, name) && e->a;
}

/* A list may be given as a whole by $a{...}. Next to other elements that is one array more. */
static Nd expr_list(Cv *x, ExprVec *v, Pos p) {
    if (v->n == 1 && is_reification(x, v->v[0], "$a")) {
        Expr *whole = v->v[0]->a;
        return whole->k == E_ARRAYDECL ? expr_list(x, &whole->args, p) : (Nd){NULLV, whole};
    }
    NodeList l = new_list(x, p);
    for (int i = 0; i < v->n; i++)
        list_add(&l, cv_expr(x, v->v[i]));
    return l.n;
}

/* An ExprDef together with its position: a whole Expr. */
static Nd expr_node(Cv *x, Nd def, Pos p) {
    return OBJ(x, p, {"expr", def}, {"pos", pos_node(x, p)});
}

/* The constant kind named by $v{(x:String)}, or NULL. */
static const char *literal_kind(const CType *t) {
    if (t->k != CT_PATH || t->path.pack.n)
        return NULL;
    const char *name = t->path.name->s;
    if (!strcmp(name, "String"))
        return "CString";
    if (!strcmp(name, "Int"))
        return "CInt";
    if (!strcmp(name, "Float"))
        return "CFloat";
    return NULL;
}

/* `$name{...}` inside a quotation. *hit is false for a name without a meaning here, which stays
 * ordinary metadata. */
static Nd reify_node(Cv *x, Expr *e, bool *hit) {
    const char *s = e->meta->name->s;
    Pos p = e->pos;
    const Nd inner = {NULLV, e->a};
    *hit = true;
    if (!strcmp(s, "$") || !strcmp(s, "$e"))
        return inner;
    if (!strcmp(s, "$i")) {
        if (p.hi - p.lo > 4)
            p.lo += 2; /* the braces, not the mark */
        Nd ident = EN(x, p, "Constant", "CIdent", inner);
        return expr_node(x, EN(x, p, "ExprDef", "EConst", ident), p);
    }
    if (!strcmp(s, "$b"))
        return expr_node(x, EN(x, p, "ExprDef", "EBlock", inner), p);
    if (!strcmp(s, "$a")) {
        /* the elements of a literal are code already, anything else is an array of code */
        Nd elements = e->a->k == E_ARRAYDECL ? expr_list(x, &e->a->args, p) : inner;
        return expr_node(x, EN(x, p, "ExprDef", "EArrayDecl", elements), p);
    }
    if (!strcmp(s, "$v") && e->a && e->a->k == E_PAREN && e->a->a && e->a->a->k == E_CHECKTYPE) {
        /* $v{(x:String)} names the kind of literal, so it can be matched as well */
        const Expr *check = e->a->a;
        const char *kind = literal_kind(check->t);
        if (kind) {
            Nd literal = EN(x, p, "Constant", kind, ((Nd){NULLV, check->a}));
            return expr_node(x, EN(x, p, "ExprDef", "EConst", literal), p);
        }
    }
    if (!strcmp(s, "$v") || !strcmp(s, "$p")) {
        if (x->mode == CV_PAT)
            FAIL(x->c, "PATTERN", p, "Unrecognized pattern: %s", s);
        Expr *a[2] = {e->a, pos_node(x, p).e};
        return (Nd){NULLV, reify_call(x, s[1] == 'v' ? "value" : "path", a, 2, p)};
    }
    *hit = false;
    return (Nd){NULLV, NULL};
}

/* Macros see the digit separators of a number. e->name has them removed, so the source text counts
 * when it is the same number apart from them. */
Atom *as_written(Compiler *c, Expr *e) {
    const char *s = e->pos.f ? e->pos.f->text : NULL;
    if (!s || e->pos.lo < 0 || (size_t)e->pos.hi > e->pos.f->len)
        return e->name;
    s += e->pos.lo;
    int n = e->pos.hi - e->pos.lo;
    if (e->suffix) {
        int k = (int)e->suffix->len;
        if (n <= k || memcmp(s + n - k, e->suffix->s, (size_t)k))
            return e->name;
        n -= k;
        if (s[n - 1] == '_')
            n--;
    }
    if (n <= (int)e->name->len)
        return e->name;

    size_t matched = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] == '_')
            continue;
        if (matched >= e->name->len || s[i] != e->name->s[matched])
            return e->name;
        matched++;
    }
    return matched == e->name->len ? atom_n(c->at, s, (size_t)n) : e->name;
}

static Nd number_node(Cv *x, const char *kind, Expr *e, Pos p) {
    return EN(x, p, "ExprDef", "EConst",
              EN(x, p, "Constant", kind, text_node(x, as_written(x->c, e), p),
                 e->suffix ? text_node(x, e->suffix, p) : null_node(x, p)));
}

static Nd object_fields_node(Cv *x, Expr *e, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < e->fields.n; i++) {
        ObjField *f = &e->fields.v[i];
        const char *quotes = f->quoted ? "Quoted" : "Unquoted";
        list_add(&l, OBJ(x, f->pos, {"field", name_node(x, f->name, f->pos)},
                         {"expr", cv_expr(x, f->e)},
                         {"quotes", EN0(x, f->pos, "QuoteStatus", quotes)},
                         {"?name_pos", extra_pos_node(x, f->pos, p)}));
    }
    return l.n;
}

static Nd vars_node(Cv *x, Expr *e, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < e->vars.n; i++) {
        VarDecl *v = &e->vars.v[i];
        list_add(&l, OBJ(x, v->pos, {"name", name_node(x, v->name, v->pos)},
                         {"namePos", pos_node(x, v->pos)},
                         {"type", ctype_or_null(x, v->type, v->pos)},
                         {"expr", expr_or_null(x, v->init, v->pos)},
                         {"isFinal", bool_node(x, v->is_final, v->pos)},
                         {"isStatic", bool_node(x, v->is_static, v->pos)},
                         {"meta", cv_metas(x, v->meta)}));
    }
    return l.n;
}

static Nd function_kind_node(Cv *x, Expr *e, Pos p) {
    if (e->flag == FK_ARROW)
        return EN0(x, p, "FunctionKind", "FArrow");
    if (e->name)
        return EN(x, p, "FunctionKind", "FNamed", name_node(x, e->name, p),
                  bool_node(x, e->flag2, p));
    return EN0(x, p, "FunctionKind", "FAnonymous");
}

static Nd cases_node(Cv *x, Expr *e, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < e->cases.n; i++) {
        Case *q = &e->cases.v[i];
        list_add(&l, OBJ(x, q->pos, {"values", expr_list(x, &q->pats, q->pos)},
                         {"guard", expr_or_null(x, q->guard, q->pos)},
                         {"expr", expr_or_null(x, q->body, q->pos)},
                         {"?pos", extra_pos_node(x, q->pos, p)}));
    }
    return l.n;
}

/* null: no default. An expression without a definition: a default with an empty body. */
static Nd default_node(Cv *x, Expr *e, Pos p) {
    if (!e->has_default)
        return null_node(x, p);
    if (e->b)
        return cv_expr(x, e->b);
    return OBJ(x, p, {"expr", null_node(x, p)}, {"pos", pos_node(x, p)});
}

static Nd catches_node(Cv *x, Expr *e, Pos p) {
    NodeList l = new_list(x, p);
    for (int i = 0; i < e->catches.n; i++) {
        Catch *q = &e->catches.v[i];
        list_add(&l, OBJ(x, q->pos, {"name", name_node(x, q->name, q->pos)},
                         {"type", ctype_or_null(x, q->type, q->pos)}, {"expr", cv_expr(x, q->body)},
                         {"?pos", extra_pos_node(x, q->pos, p)},
                         {"?name_pos", extra_pos_node(x, q->pos, p)}));
    }
    return l.n;
}

/* Typed code inside a quotation comes from a quotation inside it and refers to a static field.
 * Name that field by its whole path. */
static Expr *static_field_path(Cv *x, const TExpr *t, Pos p) {
    if (t->k != X_FIELD || !t->fld || !t->fld->owner)
        FAIL(x->c, "MACRO_CONTEXT", p, "Typed expressions cannot be quoted");
    Decl *owner = t->fld->owner;
    Expr *path = NULL;
    const char *s = owner->mod->path->s;
    for (;;) {
        const char *dot = strchr(s, '.');
        Atom *part = atom_n(x->c->at, s, dot ? (size_t)(dot - s) : strlen(s));
        path = path_step(x, path, part, p);
        if (!dot)
            break;
        s = dot + 1;
    }
    if (owner->mod->name != owner->name)
        path = path_step(x, path, owner->name, p);
    return path_step(x, path, t->fld->name, p);
}

/* Typed code travels through macros by number, as @:storedTypedExpr number. */
static Expr *store_typed(Cv *x, TExpr *typed, Pos p) {
    Compiler *c = x->c;
    VPUSH(CA(c), &x->m->stored, typed);
    Expr *number = int_expr(x, FIRST_STORED_EXPR + x->m->stored.n - 1, p);
    Meta *meta = ANEW(CA(c), Meta); /* synthetic, so without a position: the payload has the span */
    meta->name = ATOM(c, ":storedTypedExpr");
    Expr *e = new_expr(x, E_META, p);
    e->meta = meta;
    e->a = number;
    return e;
}

/* One case per kind of expression. Those that stand for a whole Expr already return through
 * `whole`, the others make an ExprDef that gets its position at the end. */
Nd cv_expr(Cv *x, Expr *e) {
    if (!e)
        return null_node(x, (Pos){0});
    Pos p = e->pos;
    Compiler *c = x->c;
    Nd d;
    hx_enter(c->k, p);
    switch ((EKind)e->k) {
    case E_INT:
        d = number_node(x, "CInt", e, p);
        break;
    case E_FLOAT:
        d = number_node(x, "CFloat", e, p);
        break;
    case E_STRING:
        d = EN(x, p, "ExprDef", "EConst",
               EN(x, p, "Constant", "CString", text_node(x, e->name, p),
                  EN0(x, p, "StringLiteralKind", e->flag ? "SingleQuotes" : "DoubleQuotes")));
        break;
    case E_REGEX:
        d = EN(x, p, "ExprDef", "EConst",
               EN(x, p, "Constant", "CRegexp", text_node(x, e->name, p),
                  text_node(x, e->suffix ? e->suffix : ATOM(c, ""), p)));
        break;
    case E_IDENT:
        if (x->mode != CV_VALUE && e->name->s[0] == '$' && e->name->len > 1) {
            d = (Nd){NULLV, mk_ident(c->k, e->name->s + 1, p)};
            goto whole;
        }
        d = EN(x, p, "ExprDef", "EConst",
               EN(x, p, "Constant", "CIdent", text_node(x, e->name, p)));
        break;
    case E_ARRAY:
        d = EN(x, p, "ExprDef", "EArray", cv_expr(x, e->a), cv_expr(x, e->b));
        break;
    case E_BINOP:
        d = EN(x, p, "ExprDef", "EBinop", cv_binop(x, e->op, p), cv_expr(x, e->a),
               cv_expr(x, e->b));
        break;
    case E_FIELD:
        d = EN(x, p, "ExprDef", "EField", cv_expr(x, e->a), name_node(x, e->name, p),
               EN0(x, p, "EFieldKind", e->flag ? "Safe" : "Normal"));
        break;
    case E_PAREN:
        d = EN(x, p, "ExprDef", "EParenthesis", cv_expr(x, e->a));
        break;
    case E_OBJECT:
        d = EN(x, p, "ExprDef", "EObjectDecl", object_fields_node(x, e, p));
        break;
    case E_ARRAYDECL:
        d = EN(x, p, "ExprDef", "EArrayDecl", expr_list(x, &e->args, p));
        break;
    case E_CALL:
        d = EN(x, p, "ExprDef", "ECall", cv_expr(x, e->a), expr_list(x, &e->args, p));
        break;
    case E_NEW:
        d = EN(x, p, "ExprDef", "ENew", path_node(x, e->path, p), expr_list(x, &e->args, p));
        break;
    case E_UNOP:
        d = EN(x, p, "ExprDef", "EUnop", cv_unop(x, e->op, p), bool_node(x, e->flag, p),
               cv_expr(x, e->a));
        break;
    case E_VARS:
        d = EN(x, p, "ExprDef", "EVars", vars_node(x, e, p));
        break;
    case E_FUNCTION: {
        Nd kind = function_kind_node(x, e, p);
        d = EN(x, p, "ExprDef", "EFunction", kind, function_node(x, e->fn, p));
        break;
    }
    case E_BLOCK:
        d = EN(x, p, "ExprDef", "EBlock", expr_list(x, &e->args, p));
        break;
    case E_FOR:
        d = EN(x, p, "ExprDef", "EFor", cv_expr(x, e->a), cv_expr(x, e->b));
        break;
    case E_IF:
        d = EN(x, p, "ExprDef", "EIf", cv_expr(x, e->a), cv_expr(x, e->b),
               expr_or_null(x, e->c, p));
        break;
    case E_WHILE:
        d = EN(x, p, "ExprDef", "EWhile", cv_expr(x, e->a), cv_expr(x, e->b),
               bool_node(x, e->flag, p));
        break;
    case E_SWITCH: {
        /* the subject is converted last, so the first mistake reported is one in a case */
        Nd cases = cases_node(x, e, p);
        Nd otherwise = default_node(x, e, p);
        d = EN(x, p, "ExprDef", "ESwitch", cv_expr(x, e->a), cases, otherwise);
        break;
    }
    case E_TRY: {
        Nd catches = catches_node(x, e, p);
        d = EN(x, p, "ExprDef", "ETry", cv_expr(x, e->a), catches);
        break;
    }
    case E_RETURN:
        d = EN(x, p, "ExprDef", "EReturn", expr_or_null(x, e->a, p));
        break;
    case E_BREAK:
        d = EN0(x, p, "ExprDef", "EBreak");
        break;
    case E_CONTINUE:
        d = EN0(x, p, "ExprDef", "EContinue");
        break;
    case E_UNTYPED:
        d = EN(x, p, "ExprDef", "EUntyped", cv_expr(x, e->a));
        break;
    case E_THROW:
        d = EN(x, p, "ExprDef", "EThrow", cv_expr(x, e->a));
        break;
    case E_CAST:
        d = EN(x, p, "ExprDef", "ECast", cv_expr(x, e->a), ctype_or_null(x, e->t, p));
        break;
    case E_TERNARY:
        d = EN(x, p, "ExprDef", "ETernary", cv_expr(x, e->a), cv_expr(x, e->b), cv_expr(x, e->c));
        break;
    case E_CHECKTYPE:
        d = EN(x, p, "ExprDef", "ECheckType", cv_expr(x, e->a), cv_ctype(x, e->t));
        break;
    case E_IS:
        d = EN(x, p, "ExprDef", "EIs", cv_expr(x, e->a), cv_ctype(x, e->t));
        break;
    case E_META: {
        const Meta *meta = e->meta;
        if (x->mode != CV_VALUE && meta->name->s[0] == '$') {
            bool hit;
            d = reify_node(x, e, &hit);
            if (hit)
                goto whole;
        }
        if (x->mode == CV_CODE && !strcmp(meta->name->s, ":pos") && meta->params.n == 1) {
            /* @:pos(p) gives everything in it the position p */
            Expr *outer = x->at;
            x->at = meta->params.v[0];
            d = cv_expr(x, e->a);
            x->at = outer;
            goto whole;
        }
        NodeList params = new_list(x, p);
        for (int i = 0; i < meta->params.n; i++)
            list_add(&params, cv_expr(x, meta->params.v[i]));
        Nd entry = OBJ(x, p, {"name", text_node(x, meta->name, p)}, {"params", params.n},
                       {"pos", pos_node(x, meta->pos)});
        d = EN(x, p, "ExprDef", "EMeta", entry, cv_expr(x, e->a));
        break;
    }
    case E_MACRO: /* a quotation inside: convert the code that it stands for */
        d = cv_expr(x, quote(c, e, CV_CODE));
        goto whole;
    case E_TYPED:
        if (x->mode == CV_VALUE)
            d = cv_expr(x, store_typed(x, e->typed, p));
        else
            d = cv_expr(x, static_field_path(x, e->typed, p));
        goto whole;
    default:
        FAIL(c, "UNSUPPORTED", p, "This expression cannot be quoted yet");
    }
    hx_leave(c->k);
    return expr_node(x, d, p);

whole:
    hx_leave(c->k);
    return d;
}

/* ---- entry points ---- */

/* Code (or a pattern) that builds (or matches) the quoted tree. Code also says which type it has,
 * a pattern gets that from the value it is matched with. */
Expr *quote(Compiler *c, Expr *e, int mode) {
    Cv x = {.c = c, .mode = mode};
    const char *type;
    Expr *code;
    switch (e->flag) {
    case MQ_TYPE:
        code = cv_ctype(&x, e->t).e;
        type = "ComplexType";
        break;
    case MQ_CLASS:
        code = class_node(&x, e->decl).e;
        type = "TypeDefinition";
        break;
    default:
        code = cv_expr(&x, e->a).e;
        type = "Expr";
        break;
    }
    if (mode == CV_PAT)
        return code;
    Expr *check = mk_expr(c->k, E_CHECKTYPE, e->pos);
    check->a = code;
    check->t = new_ctype(c, CT_TYPED, e->pos);
    check->t->typed = ty_inst(c, macro_decl(c, "haxe.macro.Expr", type), NULL);
    return check;
}

TExpr *type_macro_quote(Compiler *c, Expr *e, WithType w) {
    (void)w;
    return type_expr(c, quote(c, e, CV_CODE), WVAL);
}

Expr *macro_pattern(Compiler *c, Expr *e) {
    return quote(c, e, CV_PAT);
}
